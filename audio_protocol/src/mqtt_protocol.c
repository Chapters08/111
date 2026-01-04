#include "mqtt_protocol.h"
#include "audio_protocol_internal.h"
#include "audio_common.h"
#include "audio_encrypt.h"
#include "session_manager.h"
#include "mongoose.h"
#include "cJSON.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <unistd.h>

// 事件标志
#define MQTT_EVENT_CONNECTED       (1 << 0)
#define MQTT_EVENT_DISCONNECTED    (1 << 1)
#define MQTT_EVENT_HELLO_RECEIVED  (1 << 2)
#define MQTT_EVENT_GOODBYE         (1 << 3)

// 重连配置
#define DEFAULT_RECONNECT_BASE_INTERVAL 1    // 1秒
#define DEFAULT_RECONNECT_MAX_INTERVAL  300  // 300秒
#define DEFAULT_RECONNECT_MAX_ATTEMPTS  0    // 0表示无限重试

// 超时配置
#define HEARTBEAT_TIMEOUT_FACTOR   2         // 心跳超时倍数
#define CHANNEL_TIMEOUT_SECONDS    120       // 音频通道超时

// MQTT内部上下文
typedef struct {
    // 第一部分：配置（只读，启动后不变）
    audio_protocol_config_t base_config;
    mqtt_config_t mqtt_config;
    
    // 第二部分：网络连接（动态变化）
    struct mg_mgr mgr;           // Mongoose管理器
    struct mg_connection *mqtt_conn; // MQTT TCP连接
    struct mg_connection *udp_conn;  // UDP音频连接
    
    // 第三部分：会话状态（业务逻辑）
    session_t session;           // 会话管理
    bool audio_channel_opened;   // 音频通道状态
    bool is_connecting;          // 连接中标志
    bool is_running;             // 运行状态
    bool is_destroying;          // 销毁中标志
    
    // 第四部分：线程同步（多线程安全）
    volatile uint32_t event_flags; // 事件标志位
    pthread_mutex_t event_mutex;   // 事件互斥锁
    pthread_cond_t event_cond;     // 事件条件变量
    
    // 第五部分：定时器管理（时间相关）
    struct mg_timer reconnect_timer; // 重连定时器
    struct mg_timer heartbeat_timer; // 心跳定时器
    time_t last_reconnect_time;      // 上次重连时间
    time_t last_incoming_time;       // 上次接收时间
    time_t last_outgoing_time;       // 上次发送时间
    time_t last_ping_time;           // 上次心跳时间
    
    // 第六部分：重连管理（网络恢复）
    int reconnect_attempts;          // 重连尝试次数
    int reconnect_base_interval;     // 基础重连间隔
    int reconnect_max_interval;      // 最大重连间隔
    int reconnect_max_attempts;      // 最大重连次数
    
    // 第七部分：统计信息（监控调试）
    uint32_t packets_sent;           // 发送包数
    uint32_t packets_received;       // 接收包数
    uint32_t connection_errors;      // 连接错误数
    
    // 第八部分：错误状态（错误处理）
    char last_error[256];            // 最后错误信息
    char status_msg[128];            // 状态信息
    
    // 第九部分：消息缓存（可靠性）
    char *pending_message;           // 待发消息缓存
    size_t pending_message_len;      // 缓存消息长度
    
} mqtt_protocol_ctx_t;

// ==================== 工具函数 ====================

static void set_status(mqtt_protocol_ctx_t *ctx, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(ctx->status_msg, sizeof(ctx->status_msg), fmt, args);
    va_end(args);
    
    audio_log(LOG_LEVEL_INFO, "MQTT状态: %s", ctx->status_msg);
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "status_changed",
                                 ctx->status_msg);
    }
}

static void set_error(mqtt_protocol_ctx_t *ctx, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(ctx->last_error, sizeof(ctx->last_error), fmt, args);
    va_end(args);
    
    audio_log(LOG_LEVEL_ERROR, "MQTT错误: %s", ctx->last_error);
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "error",
                                 ctx->last_error);
    }
}

static void set_event_flag(mqtt_protocol_ctx_t *ctx, uint32_t flag) {
    if (ctx == NULL) return;

    pthread_mutex_lock(&ctx->event_mutex);
    ctx->event_flags |= flag;
    pthread_cond_signal(&ctx->event_cond);
    pthread_mutex_unlock(&ctx->event_mutex);
}

static bool wait_event_flag(mqtt_protocol_ctx_t *ctx, uint32_t flag, int timeout_ms) {
    if (ctx == NULL) return false;
    
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += (timeout_ms % 1000) * 1000000;
    ts.tv_sec += timeout_ms / 1000 + ts.tv_nsec / 1000000000;
    ts.tv_nsec %= 1000000000;
    
    pthread_mutex_lock(&ctx->event_mutex);
    
    bool success = true;
    while (!(ctx->event_flags & flag)) {
        if (pthread_cond_timedwait(&ctx->event_cond, &ctx->event_mutex, &ts) != 0) {
            success = false;
            break;
        }
    }
    
    if (success) {
        ctx->event_flags &= ~flag;
    }
    
    pthread_mutex_unlock(&ctx->event_mutex);
    return success;
}

static void clear_event_flags(mqtt_protocol_ctx_t *ctx) {
    if (ctx == NULL) return;
    
    pthread_mutex_lock(&ctx->event_mutex);
    ctx->event_flags = 0;
    pthread_mutex_unlock(&ctx->event_mutex);
}

static void update_activity_time(mqtt_protocol_ctx_t *ctx) {
    if (ctx == NULL) return;
    
    ctx->last_incoming_time = time(NULL);
    session_update_activity(&ctx->session);
}

static bool is_connected(mqtt_protocol_ctx_t *ctx) {
    return ctx != NULL && 
           ctx->mqtt_conn != NULL && 
           !ctx->mqtt_conn->is_closing &&
           ctx->is_running;
}

static int calculate_reconnect_delay(mqtt_protocol_ctx_t *ctx) {
    if (ctx->reconnect_attempts == 0) {
        return ctx->reconnect_base_interval;
    }
    
    // 指数退避算法
    int delay = ctx->reconnect_base_interval * (1 << (ctx->reconnect_attempts - 1));
    if (delay > ctx->reconnect_max_interval) {
        delay = ctx->reconnect_max_interval;
    }
    
    // 添加随机抖动避免同时重连
    delay += rand() % (delay / 4 + 1);
    
    return delay;
}

// ==================== Mongoose事件处理器 ====================

static void mqtt_event_handler(struct mg_connection *c, int ev,
                              void *ev_data, void *fn_data) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)fn_data;
    if (ctx == NULL || ctx->is_destroying) return;
    
    switch (ev) {
        case MG_EV_CONNECT: {
            int *err = (int *)ev_data;
            if (*err != 0) {
                set_error(ctx, "TCP连接失败: %s", strerror(*err));
                set_event_flag(ctx, MQTT_EVENT_DISCONNECTED);
            }
            break;
        }
            
        case MG_EV_MQTT_OPEN:
            AUDIO_INFO("MQTT连接成功");
            set_status(ctx, "MQTT已连接");
            set_event_flag(ctx, MQTT_EVENT_CONNECTED);
            
            ctx->reconnect_attempts = 0;
            ctx->is_connecting = false;
            ctx->last_incoming_time = time(NULL);
            ctx->last_ping_time = time(NULL);
            
            // 订阅主题
            if (ctx->mqtt_config.publish_topic[0] != '\0') {
                struct mg_str topic = mg_str(ctx->mqtt_config.publish_topic);
                struct mg_mqtt_opts opts = { 
                    .topic = topic, 
                    .qos = 1,
                    .identifier = 1  // 订阅ID
                };
                
                if (mg_mqtt_sub(c, &opts) == 0) {
                    AUDIO_INFO("已订阅主题: %s", ctx->mqtt_config.publish_topic);
                } else {
                    AUDIO_WARN("订阅主题失败: %s", ctx->mqtt_config.publish_topic);
                }
            }
            
            if (ctx->base_config.on_event) {
                ctx->base_config.on_event(ctx->base_config.user_data,
                                         "connected", NULL);
            }
            break;
            
        case MG_EV_MQTT_MSG: {
            struct mg_mqtt_message *msg = (struct mg_mqtt_message *)ev_data;
            update_activity_time(ctx);
            
            char topic_buf[256], payload_buf[4096];
            int topic_len = snprintf(topic_buf, sizeof(topic_buf), "%.*s",
                                    (int)msg->topic.len, msg->topic.ptr);
            int payload_len = snprintf(payload_buf, sizeof(payload_buf), "%.*s",
                                      (int)msg->data.len, msg->data.ptr);
            
            AUDIO_DEBUG("收到MQTT消息: topic=%.*s, len=%d", 
                       (int)msg->topic.len, msg->topic.ptr, payload_len);
            
            // 解析JSON消息
            cJSON *root = cJSON_Parse(payload_buf);
            if (root == NULL) {
                AUDIO_WARN("无效的JSON消息: %s", payload_buf);
                break;
            }
            
            cJSON *type = cJSON_GetObjectItem(root, "type");
            if (cJSON_IsString(type)) {
                const char *type_str = type->valuestring;
                
                if (strcmp(type_str, "hello") == 0) {
                    // 解析服务器hello响应
                    cJSON *transport = cJSON_GetObjectItem(root, "transport");
                    if (transport && strcmp(transport->valuestring, "udp") == 0) {
                        cJSON *session_id = cJSON_GetObjectItem(root, "session_id");
                        if (cJSON_IsString(session_id)) {
                            strncpy(ctx->session.session_id, session_id->valuestring,
                                   sizeof(ctx->session.session_id) - 1);
                            AUDIO_INFO("会话ID: %s", ctx->session.session_id);
                        }
                        
                        cJSON *audio_params = cJSON_GetObjectItem(root, "audio_params");
                        if (cJSON_IsObject(audio_params)) {
                            cJSON *sample_rate = cJSON_GetObjectItem(audio_params, "sample_rate");
                            cJSON *frame_duration = cJSON_GetObjectItem(audio_params, "frame_duration");
                            
                            if (cJSON_IsNumber(sample_rate)) {
                                session_set_audio_params(&ctx->session, 
                                                       sample_rate->valueint,
                                                       ctx->session.server_frame_duration_ms);
                            }
                            if (cJSON_IsNumber(frame_duration)) {
                                session_set_audio_params(&ctx->session,
                                                       ctx->session.server_sample_rate,
                                                       frame_duration->valueint);
                            }
                        }
                        
                        cJSON *udp = cJSON_GetObjectItem(root, "udp");
                        if (cJSON_IsObject(udp)) {
                            cJSON *server = cJSON_GetObjectItem(udp, "server");
                            cJSON *port = cJSON_GetObjectItem(udp, "port");
                            cJSON *key = cJSON_GetObjectItem(udp, "key");
                            cJSON *nonce = cJSON_GetObjectItem(udp, "nonce");
                            
                            if (server && port && key && nonce) {
                                session_set_udp_server(&ctx->session,
                                                      server->valuestring,
                                                      port->valueint);
                                
                                // 初始化加密
                                audio_error_t err = audio_encrypt_init(
                                    &ctx->session.encrypt_ctx,
                                    key->valuestring,
                                    nonce->valuestring);
                                
                                if (err == AUDIO_OK) {
                                    AUDIO_INFO("UDP服务器: %s:%d, 加密已初始化",
                                             server->valuestring, port->valueint);
                                } else {
                                    AUDIO_ERROR("加密初始化失败: %s", 
                                              audio_error_to_string(err));
                                }
                            }
                        }
                        
                        set_event_flag(ctx, MQTT_EVENT_HELLO_RECEIVED);
                        AUDIO_INFO("收到服务器hello响应");
                    } else {
                        AUDIO_WARN("不支持的传输协议: %s", 
                                  transport ? transport->valuestring : "null");
                    }
                } 
                else if (strcmp(type_str, "goodbye") == 0) {
                    AUDIO_INFO("收到goodbye消息");
                    set_event_flag(ctx, MQTT_EVENT_GOODBYE);
                    
                    cJSON *session_id = cJSON_GetObjectItem(root, "session_id");
                    if (session_id && session_validate_id(&ctx->session, session_id->valuestring)) {
                        // 关闭音频通道
                        ctx->audio_channel_opened = false;
                        if (ctx->base_config.on_event) {
                            ctx->base_config.on_event(ctx->base_config.user_data,
                                                     "audio_channel_closed", NULL);
                        }
                    }
                }
                else if (strcmp(type_str, "ping") == 0) {
                    // 响应ping消息
                    cJSON *response = cJSON_CreateObject();
                    cJSON_AddStringToObject(response, "type", "pong");
                    cJSON_AddStringToObject(response, "session_id", ctx->session.session_id);
                    
                    char *json_str = cJSON_PrintUnformatted(response);
                    if (json_str) {
                        mg_mqtt_pub(c, ctx->mqtt_config.publish_topic, 
                                   json_str, strlen(json_str), 1, false);
                        free(json_str);
                    }
                    cJSON_Delete(response);
                }
                else {
                    // 其他JSON消息传递给上层
                    if (ctx->base_config.on_json_message) {
                        ctx->base_config.on_json_message(ctx->base_config.user_data,
                                                        payload_buf);
                    }
                }
            }
            
            cJSON_Delete(root);
            break;
        }
            
        case MG_EV_MQTT_CMD: {
            int cmd = *(int *)ev_data;
            if (cmd == MQTT_CMD_PINGRESP) {
                // 收到心跳响应
                ctx->last_ping_time = time(NULL);
                AUDIO_DEBUG("收到心跳响应");
            }
            break;
        }
            
        case MG_EV_CLOSE:
            AUDIO_INFO("MQTT连接关闭");
            set_status(ctx, "连接断开");
            set_event_flag(ctx, MQTT_EVENT_DISCONNECTED);
            ctx->mqtt_conn = NULL;
            ctx->is_connecting = false;
            
            if (ctx->base_config.on_event && !ctx->pending_disconnect) {
                ctx->base_config.on_event(ctx->base_config.user_data,
                                         "disconnected", NULL);
            }
            ctx->pending_disconnect = false;
            break;
            
        case MG_EV_ERROR:
            set_error(ctx, "网络错误");
            break;
    }
}

static void udp_event_handler(struct mg_connection *c, int ev,
                             void *ev_data, void *fn_data) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)fn_data;
    if (ctx == NULL || ctx->is_destroying) return;
    
    if (ev == MG_EV_READ) {
        struct mg_io_recv *recv = (struct mg_io_recv *)ev_data;
        update_activity_time(ctx);
        
        // 处理加密的音频数据
        uint32_t timestamp, sequence;
        uint8_t decrypted[4096];
        
        size_t decrypted_size = audio_decrypt_data(
            &ctx->session.encrypt_ctx,
            (uint8_t *)recv->buf,
            recv->len,
            &timestamp,
            &sequence,
            decrypted,
            sizeof(decrypted));
        
        if (decrypted_size > 0) {
            session_increment_packets_received(&ctx->session);
            ctx->packets_received++;
            
            // 创建音频数据包
            audio_packet_t packet = {
                .sample_rate = ctx->session.server_sample_rate,
                .frame_duration_ms = ctx->session.server_frame_duration_ms,
                .timestamp = timestamp,
                .payload = decrypted,
                .payload_size = decrypted_size
            };
            
            // 调用音频接收回调
            if (ctx->base_config.on_audio_received) {
                ctx->base_config.on_audio_received(ctx->base_config.user_data, &packet);
            }
            
            AUDIO_DEBUG("收到UDP音频: 序列号=%u, 时间戳=%u, 大小=%zu", 
                       sequence, timestamp, decrypted_size);
        } else {
            AUDIO_WARN("解密UDP数据失败");
            session_increment_error_count(&ctx->session);
        }
    }
    
    else if (ev == MG_EV_CLOSE) {
        AUDIO_INFO("UDP连接关闭");
        ctx->udp_conn = NULL;
    }
}

// ==================== 定时器回调 ====================

static void heartbeat_timer_cb(void *arg) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)arg;
    
    if (ctx->mqtt_conn && !ctx->mqtt_conn->is_closing) {
        // 发送心跳
        mg_mqtt_ping(ctx->mqtt_conn);
        ctx->last_outgoing_time = time(NULL);
        audio_log(LOG_LEVEL_DEBUG, "发送心跳ping");
        
        // 检查超时
        time_t now = time(NULL);
        if (now - ctx->last_incoming_time > ctx->mqtt_config.keepalive_interval * 2) {
            audio_log(LOG_LEVEL_WARN, "心跳超时，可能需要重连");
        }
    }
}

static void reconnect_timer_cb(void *arg) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)arg;
    if (ctx == NULL || ctx->is_destroying || !ctx->is_running) {
        return;
    }
    
    // 检查是否需要重连
    bool need_reconnect = (ctx->mqtt_conn == NULL || 
                          ctx->mqtt_conn->is_closing) && 
                          !ctx->is_connecting;
    
    if (need_reconnect) {
        time_t now = time(NULL);
        
        // 检查重连限制
        if (ctx->reconnect_max_attempts > 0 && 
            ctx->reconnect_attempts >= ctx->reconnect_max_attempts) {
            AUDIO_ERROR("达到最大重连次数: %d", ctx->reconnect_attempts);
            return;
        }
        
        // 计算重连延迟
        int delay = calculate_reconnect_delay(ctx);
        if (now - ctx->last_reconnect_time >= delay) {
            ctx->reconnect_attempts++;
            ctx->last_reconnect_time = now;
            ctx->is_connecting = true;
            
            AUDIO_INFO("尝试第%d次重连 (延迟%d秒)...", 
                      ctx->reconnect_attempts, delay);
            
            // 构建MQTT URL
            char url[512];
            snprintf(url, sizeof(url), "mqtt://%s", ctx->mqtt_config.endpoint);
            
            // 重新连接
            ctx->mqtt_conn = mg_mqtt_connect(&ctx->mgr, url, mqtt_event_handler, ctx);
            if (ctx->mqtt_conn) {
                struct mg_mqtt_opts opts = {
                    .client_id = mg_str(ctx->mqtt_config.client_id),
                    .keepalive = ctx->mqtt_config.keepalive_interval,
                    .clean_session = true,
                    .version = 4
                };
                
                if (ctx->mqtt_config.username[0] != '\0') {
                    opts.user_name = mg_str(ctx->mqtt_config.username);
                }
                if (ctx->mqtt_config.password[0] != '\0') {
                    opts.password = mg_str(ctx->mqtt_config.password);
                }
                
                mg_mqtt_login(ctx->mqtt_conn, &opts);
                AUDIO_DEBUG("已发送MQTT登录请求");
            } else {
                AUDIO_ERROR("创建MQTT连接失败");
                ctx->is_connecting = false;
            }
        }
    }
}

// ==================== 协议实现函数 ====================

// 解析服务器hello响应（仿原ParseServerHello）
static char *build_hello_message(mqtt_protocol_ctx_t *ctx) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "hello");
    cJSON_AddNumberToObject(root, "version", 3);
    cJSON_AddStringToObject(root, "transport", "udp");
    
    // features
    cJSON *features = cJSON_CreateObject();
    cJSON_AddBoolToObject(features, "aec", true);
    cJSON_AddBoolToObject(features, "mcp", true);
    cJSON_AddItemToObject(root, "features", features);
    
    // audio_params
    cJSON *audio_params = cJSON_CreateObject();
    cJSON_AddStringToObject(audio_params, "format", "opus");
    cJSON_AddNumberToObject(audio_params, "sample_rate",
                           ctx->base_config.audio_sample_rate);
    cJSON_AddNumberToObject(audio_params, "channels",
                           ctx->base_config.audio_channels);
    cJSON_AddNumberToObject(audio_params, "frame_duration",
                           ctx->base_config.frame_duration_ms);
    cJSON_AddItemToObject(root, "audio_params", audio_params);
    
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    
    return json_str;
}

// 建立UDP连接
static bool connect_udp_server(mqtt_protocol_ctx_t *ctx) {
    if (ctx == NULL || ctx->session.udp_server[0] == '\0' || ctx->session.udp_port == 0) {
        AUDIO_ERROR("UDP服务器配置不完整");
        return false;
    }
    
    if (ctx->udp_conn != NULL) {
        mg_connection_destroy(ctx->udp_conn);
        ctx->udp_conn = NULL;
    }
    
    char url[512];
    snprintf(url, sizeof(url), "udp://%s:%d",
             ctx->session.udp_server, ctx->session.udp_port);
    
    AUDIO_INFO("连接UDP服务器: %s", url);
    set_status(ctx, "正在连接UDP服务器");
    
    ctx->udp_conn = mg_connect(&ctx->mgr, url, udp_event_handler, ctx);
    if (ctx->udp_conn == NULL) {
        set_error(ctx, "连接UDP服务器失败");
        return false;
    }
    
    // 设置UDP缓冲区大小
    int buf_size = 65536; // 64KB
    setsockopt(ctx->udp_conn->fd, SOL_SOCKET, SO_RCVBUF, &buf_size, sizeof(buf_size));
    setsockopt(ctx->udp_conn->fd, SOL_SOCKET, SO_SNDBUF, &buf_size, sizeof(buf_size));
    
    AUDIO_INFO("UDP连接成功");
    return true;
}

static void check_timeouts(mqtt_protocol_ctx_t *ctx) {
    if (ctx == NULL) return;
    
    time_t now = time(NULL);
    
    // 检查音频通道超时
    if (ctx->audio_channel_opened) {
        time_t idle_time = now - ctx->last_incoming_time;
        if (idle_time > CHANNEL_TIMEOUT_SECONDS) {
            AUDIO_WARN("音频通道超时: %ld秒未收到数据", idle_time);
            
            // 自动关闭音频通道
            if (ctx->base_config.on_event) {
                ctx->base_config.on_event(ctx->base_config.user_data,
                                         "channel_timeout", NULL);
            }
            
            // 发送goodbye消息
            if (ctx->mqtt_conn && !ctx->mqtt_conn->is_closing) {
                char goodbye[256];
                snprintf(goodbye, sizeof(goodbye),
                        "{\"session_id\":\"%s\",\"type\":\"goodbye\",\"reason\":\"timeout\"}",
                        ctx->session.session_id);
                
                struct mg_str topic = mg_str(ctx->mqtt_config.publish_topic);
                struct mg_str message = mg_str(goodbye);
                struct mg_mqtt_opts opts = {
                    .topic = topic,
                    .message = message,
                    .qos = 1,
                    .retain = false
                };
                
                mg_mqtt_pub(ctx->mqtt_conn, &opts);
            }
            
            // 关闭UDP连接
            if (ctx->udp_conn) {
                mg_connection_destroy(ctx->udp_conn);
                ctx->udp_conn = NULL;
            }
            
            ctx->audio_channel_opened = false;
            set_status(ctx, "音频通道超时关闭");
        }
    }
}

// ==================== 公开API实现 ====================

static audio_protocol_t *mqtt_protocol_create_impl(
    const audio_protocol_config_t *base_config,
    const void *protocol_config) {
    
    if (base_config == NULL || protocol_config == NULL) {
        AUDIO_ERROR("创建MQTT协议: 参数不能为NULL");
        return NULL;
    }
    
    const mqtt_config_t *mqtt_config = (const mqtt_config_t *)protocol_config;
    
    // 验证配置
    if (mqtt_config->endpoint[0] == '\0') {
        AUDIO_ERROR("创建MQTT协议: 端点地址为空");
        return NULL;
    }
    
    if (mqtt_config->client_id[0] == '\0') {
        AUDIO_ERROR("创建MQTT协议: 客户端ID为空");
        return NULL;
    }
    
    // 分配上下文
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)calloc(1, sizeof(mqtt_protocol_ctx_t));
    if (ctx == NULL) {
        AUDIO_ERROR("创建MQTT协议: 内存分配失败");
        return NULL;
    }
    
    // 复制配置
    memcpy(&ctx->base_config, base_config, sizeof(audio_protocol_config_t));
    memcpy(&ctx->mqtt_config, mqtt_config, sizeof(mqtt_config_t));
    
    // 初始化同步原语
    if (pthread_mutex_init(&ctx->event_mutex, NULL) != 0) {
        free(ctx);
        AUDIO_ERROR("创建MQTT协议: 初始化互斥锁失败");
        return NULL;
    }
    
    if (pthread_cond_init(&ctx->event_cond, NULL) != 0) {
        pthread_mutex_destroy(&ctx->event_mutex);
        free(ctx);
        AUDIO_ERROR("创建MQTT协议: 初始化条件变量失败");
        return NULL;
    }
    
    // 初始化Mongoose
    mg_mgr_init(&ctx->mgr);
    
    // 初始化会话
    session_init(&ctx->session, ctx->base_config.device_id);
    
    // 初始化状态
    ctx->is_running = false;
    ctx->is_destroying = false;
    ctx->audio_channel_opened = false;
    ctx->is_connecting = false;
    ctx->pending_disconnect = false;
    
    ctx->last_incoming_time = time(NULL);
    ctx->last_outgoing_time = time(NULL);
    ctx->last_reconnect_time = 0;
    ctx->last_ping_time = 0;
    
    // 重连配置
    ctx->reconnect_attempts = 0;
    ctx->reconnect_base_interval = DEFAULT_RECONNECT_BASE_INTERVAL;
    ctx->reconnect_max_interval = DEFAULT_RECONNECT_MAX_INTERVAL;
    ctx->reconnect_max_attempts = DEFAULT_RECONNECT_MAX_ATTEMPTS;
    
    // 统计信息
    ctx->packets_sent = 0;
    ctx->packets_received = 0;
    ctx->connection_errors = 0;
    
    // 设置状态
    set_status(ctx, "已创建");
    
    AUDIO_INFO("MQTT协议实例创建成功, 端点: %s, 客户端ID: %s", 
              mqtt_config->endpoint, mqtt_config->client_id);
    
    return (audio_protocol_t *)ctx;
}

static void mqtt_protocol_destroy_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    AUDIO_INFO("销毁MQTT协议实例...");
    ctx->is_destroying = true;
    
    // 停止协议
    mqtt_protocol_stop_impl(protocol);
    
    // 清理UDP连接
    if (ctx->udp_conn) {
        mg_connection_destroy(ctx->udp_conn);
        ctx->udp_conn = NULL;
    }
    
    // 停止定时器
    mg_timer_free(&ctx->heartbeat_timer);
    mg_timer_free(&ctx->reconnect_timer);
    
    // 清理Mongoose
    mg_mgr_free(&ctx->mgr);
    
    // 清理会话
    session_cleanup(&ctx->session);
    
    // 清理同步原语
    pthread_mutex_destroy(&ctx->event_mutex);
    pthread_cond_destroy(&ctx->event_cond);
    
    // 清理待发送消息
    if (ctx->pending_message) {
        free(ctx->pending_message);
        ctx->pending_message = NULL;
    }
    
    free(ctx);
    AUDIO_INFO("MQTT协议实例已销毁");
}

static bool mqtt_protocol_start_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    if (ctx->is_running) {
        AUDIO_WARN("MQTT协议已经在运行");
        return true;
    }
    
    ctx->is_running = true;
    ctx->pending_disconnect = false;
    
    // 构建MQTT URL
    char url[512];
    snprintf(url, sizeof(url), "mqtt://%s", ctx->mqtt_config.endpoint);
    
    AUDIO_INFO("连接到MQTT服务器: %s", url);
    set_status(ctx, "正在连接MQTT服务器");
    
    // 连接MQTT
    ctx->mqtt_conn = mg_mqtt_connect(&ctx->mgr, url, mqtt_event_handler, ctx);
    if (ctx->mqtt_conn == NULL) {
        set_error(ctx, "创建MQTT连接失败");
        ctx->is_running = false;
        return false;
    }
    
    // 设置MQTT选项
    struct mg_mqtt_opts opts = {
        .client_id = mg_str(ctx->mqtt_config.client_id),
        .keepalive = ctx->mqtt_config.keepalive_interval,
        .clean_session = true,
        .version = 4
    };
    
    if (ctx->mqtt_config.username[0] != '\0') {
        opts.user_name = mg_str(ctx->mqtt_config.username);
    }
    if (ctx->mqtt_config.password[0] != '\0') {
        opts.password = mg_str(ctx->mqtt_config.password);
    }
    
    mg_mqtt_login(ctx->mqtt_conn, &opts);
    
    // 启动定时器
    mg_timer_init(&ctx->heartbeat_timer, 
                  ctx->mqtt_config.keepalive_interval * 1000,
                  MG_TIMER_REPEAT, heartbeat_timer_cb, ctx);
    
    mg_timer_init(&ctx->reconnect_timer, 1000,
                  MG_TIMER_REPEAT, reconnect_timer_cb, ctx);
    
    // 等待连接建立
    set_status(ctx, "等待MQTT连接响应");
    if (!wait_event_flag(ctx, MQTT_EVENT_CONNECTED, 10000)) {
        set_error(ctx, "MQTT连接超时");
        mqtt_protocol_stop_impl(protocol);
        return false;
    }
    
    set_status(ctx, "MQTT连接成功");
    return true;
}

static void mqtt_protocol_stop_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    AUDIO_INFO("停止MQTT协议...");
    
    ctx->is_running = false;
    ctx->pending_disconnect = true;
    
    // 关闭音频通道
    if (ctx->audio_channel_opened) {
        mqtt_protocol_close_audio_channel_impl(protocol);
    }
    
    // 断开MQTT连接
    if (ctx->mqtt_conn) {
        mg_mqtt_disconnect(ctx->mqtt_conn, NULL);
        ctx->mqtt_conn = NULL;
    }
    
    // 断开UDP连接
    if (ctx->udp_conn) {
        mg_connection_destroy(ctx->udp_conn);
        ctx->udp_conn = NULL;
    }
    
    set_status(ctx, "已停止");
}

static bool mqtt_protocol_open_audio_channel_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    // 确保MQTT连接
    if (!is_connected(ctx)) {
        AUDIO_INFO("MQTT未连接，尝试连接...");
        if (!mqtt_protocol_start_impl(protocol)) {
            return false;
        }
    }
    
    // 发送hello消息
    char *hello_msg = build_hello_message(ctx);
    if (hello_msg == NULL) {
        AUDIO_ERROR("构建hello消息失败");
        return false;
    }
    
    bool success = mqtt_protocol_send_json_impl(protocol, hello_msg);
    free(hello_msg);
    
    if (!success) {
        AUDIO_ERROR("发送hello消息失败");
        return false;
    }
    
    // 等待服务器响应
    set_status(ctx, "等待服务器hello响应");
    AUDIO_INFO("已发送hello消息，等待服务器响应...");
    
    clear_event_flags(ctx);
    if (!wait_event_flag(ctx, MQTT_EVENT_HELLO_RECEIVED, 10000)) {
        set_error(ctx, "等待服务器响应超时");
        return false;
    }
    
    // 建立UDP连接
    if (!connect_udp_server(ctx)) {
        return false;
    }
    
    ctx->audio_channel_opened = true;
    set_status(ctx, "音频通道已建立");
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "audio_channel_opened", NULL);
    }
    
    AUDIO_INFO("音频通道建立成功，会话ID: %s", ctx->session.session_id);
    return true;
}

static void mqtt_protocol_close_audio_channel_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    if (!ctx->audio_channel_opened) {
        return;
    }
    
    AUDIO_INFO("关闭音频通道...");
    
    // 发送goodbye消息
    if (ctx->mqtt_conn && !ctx->mqtt_conn->is_closing) {
        char goodbye_msg[256];
        snprintf(goodbye_msg, sizeof(goodbye_msg),
                "{\"session_id\":\"%s\",\"type\":\"goodbye\"}",
                ctx->session.session_id);
        
        mqtt_protocol_send_json_impl(protocol, goodbye_msg);
    }
    
    // 关闭UDP连接
    if (ctx->udp_conn) {
        mg_connection_destroy(ctx->udp_conn);
        ctx->udp_conn = NULL;
    }
    
    // 清理加密上下文
    audio_encrypt_cleanup(&ctx->session.encrypt_ctx);
    
    ctx->audio_channel_opened = false;
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "audio_channel_closed", NULL);
    }
    
    set_status(ctx, "音频通道已关闭");
    AUDIO_INFO("音频通道关闭完成");
}

static bool mqtt_protocol_is_channel_open_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    return ctx->audio_channel_opened && 
           ctx->is_running && 
           is_connected(ctx) &&
           !session_is_timeout(&ctx->session, CHANNEL_TIMEOUT_SECONDS);
}

static bool mqtt_protocol_send_audio_impl(audio_protocol_t *protocol,
                                         const audio_packet_t *packet) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL || packet == NULL) return false;
    
    if (!ctx->audio_channel_opened || ctx->udp_conn == NULL) {
        set_error(ctx, "音频通道未就绪");
        return false;
    }
    
    if (!audio_encrypt_is_initialized(&ctx->session.encrypt_ctx)) {
        set_error(ctx, "加密未初始化");
        return false;
    }
    
    // 加密音频数据
    uint8_t encrypted[4096];
    size_t encrypted_size = audio_encrypt_data(
        &ctx->session.encrypt_ctx,
        packet->payload,
        packet->payload_size,
        packet->timestamp,
        encrypted,
        sizeof(encrypted));
    
    if (encrypted_size == 0) {
        set_error(ctx, "音频加密失败");
        return false;
    }
    
    // 通过UDP发送
    int sent = mg_send(ctx->udp_conn, encrypted, encrypted_size);
    if (sent <= 0) {
        set_error(ctx, "发送UDP数据失败");
        return false;
    }
    
    // 更新统计
    ctx->last_outgoing_time = time(NULL);
    ctx->packets_sent++;
    session_increment_packets_sent(&ctx->session);
    
    AUDIO_DEBUG("发送音频: 序列号=%u, 时间戳=%u, 大小=%zu", 
               audio_encrypt_get_local_sequence(&ctx->session.encrypt_ctx),
               packet->timestamp, packet->payload_size);
    
    return true;
}

static bool mqtt_protocol_send_json_impl(audio_protocol_t *protocol,
                                        const char *json_message) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL || json_message == NULL) return false;
    
    if (!is_connected(ctx)) {
        set_error(ctx, "MQTT连接未就绪");
        return false;
    }
    
    struct mg_str topic = mg_str(ctx->mqtt_config.publish_topic);
    struct mg_str message = mg_str(json_message);
    
    struct mg_mqtt_opts opts = {
        .topic = topic,
        .message = message,
        .qos = 1,
        .retain = false
    };
    
    bool success = (mg_mqtt_pub(ctx->mqtt_conn, &opts) == 0);
    if (success) {
        ctx->last_outgoing_time = time(NULL);
        AUDIO_DEBUG("发送JSON消息: %s", json_message);
    } else {
        set_error(ctx, "发送JSON消息失败");
        
        // 缓存消息以便重发
        if (ctx->pending_message) {
            free(ctx->pending_message);
        }
        ctx->pending_message = strdup(json_message);
        ctx->pending_message_len = strlen(json_message);
    }
    
    return success;
}

static bool mqtt_protocol_send_hello_impl(audio_protocol_t *protocol) {
    return mqtt_protocol_open_audio_channel_impl(protocol);
}

static bool mqtt_protocol_send_goodbye_impl(audio_protocol_t *protocol) {
    mqtt_protocol_close_audio_channel_impl(protocol);
    return true;
}

static bool mqtt_protocol_send_start_listening_impl(audio_protocol_t *protocol,
                                                   listening_mode_t mode) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    const char *mode_str = "manual";
    if (mode == LISTENING_MODE_AUTO_STOP) mode_str = "auto";
    else if (mode == LISTENING_MODE_REALTIME) mode_str = "realtime";
    
    char message[512];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"start\",\"mode\":\"%s\"}",
            ctx->session.session_id, mode_str);
    
    return mqtt_protocol_send_json_impl(protocol, message);
}

static bool mqtt_protocol_send_stop_listening_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    char message[256];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"stop\"}",
            ctx->session.session_id);
    
    return mqtt_protocol_send_json_impl(protocol, message);
}

static bool mqtt_protocol_send_wakeword_detected_impl(audio_protocol_t *protocol,
                                                     const char *wakeword) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL || wakeword == NULL) return false;
    
    char message[512];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"detect\",\"text\":\"%s\"}",
            ctx->session.session_id, wakeword);
    
    return mqtt_protocol_send_json_impl(protocol, message);
}

static bool mqtt_protocol_send_abort_speaking_impl(audio_protocol_t *protocol,
                                                  abort_reason_t reason) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    char message[512];
    
    if (reason == ABORT_REASON_WAKE_WORD_DETECTED) {
        snprintf(message, sizeof(message),
                "{\"session_id\":\"%s\",\"type\":\"abort\",\"reason\":\"wake_word_detected\"}",
                ctx->session.session_id);
    } else {
        snprintf(message, sizeof(message),
                "{\"session_id\":\"%s\",\"type\":\"abort\"}",
                ctx->session.session_id);
    }
    
    return mqtt_protocol_send_json_impl(protocol, message);
}

static bool mqtt_protocol_send_mcp_message_impl(audio_protocol_t *protocol,
                                               const char *mcp_payload) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL || mcp_payload == NULL) return false;
    
    char message[1024];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":%s}",
            ctx->session.session_id, mcp_payload);
    
    return mqtt_protocol_send_json_impl(protocol, message);
}

static bool mqtt_protocol_is_connected_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    return is_connected(ctx);
}

static const char *mqtt_protocol_get_session_id_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    return ctx ? ctx->session.session_id : "";
}

static const char *mqtt_protocol_get_status_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    return ctx ? ctx->status_msg : "NULL";
}

static const char *mqtt_protocol_get_last_error_impl(audio_protocol_t *protocol) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    return ctx ? ctx->last_error : "NULL";
}

static void mqtt_protocol_poll_impl(audio_protocol_t *protocol, int timeout_ms) {
    mqtt_protocol_ctx_t *ctx = (mqtt_protocol_ctx_t *)protocol;
    if (ctx == NULL || ctx->is_destroying) return;
    
    // 处理Mongoose事件
    mg_mgr_poll(&ctx->mgr, timeout_ms);
    
    // 检查超时
    check_timeouts(ctx);
    
    // 重发缓存的失败消息
    if (ctx->pending_message && is_connected(ctx)) {
        AUDIO_INFO("重发缓存的失败消息...");
        if (mqtt_protocol_send_json_impl(protocol, ctx->pending_message)) {
            free(ctx->pending_message);
            ctx->pending_message = NULL;
            ctx->pending_message_len = 0;
        }
    }
}

// ==================== 函数表定义 ====================

audio_protocol_ops_t mqtt_protocol_ops = {
    .create = mqtt_protocol_create_impl,
    .destroy = mqtt_protocol_destroy_impl,
    .start = mqtt_protocol_start_impl,
    .stop = mqtt_protocol_stop_impl,
    .open_audio_channel = mqtt_protocol_open_audio_channel_impl,
    .close_audio_channel = mqtt_protocol_close_audio_channel_impl,
    .is_channel_open = mqtt_protocol_is_channel_open_impl,
    .send_audio = mqtt_protocol_send_audio_impl,
    .send_json = mqtt_protocol_send_json_impl,
    .send_hello = mqtt_protocol_send_hello_impl,
    .send_goodbye = mqtt_protocol_send_goodbye_impl,
    .send_start_listening = mqtt_protocol_send_start_listening_impl,
    .send_stop_listening = mqtt_protocol_send_stop_listening_impl,
    .send_wakeword_detected = mqtt_protocol_send_wakeword_detected_impl,
    .send_abort_speaking = mqtt_protocol_send_abort_speaking_impl,
    .send_mcp_message = mqtt_protocol_send_mcp_message_impl,
    .is_connected = mqtt_protocol_is_connected_impl,
    .get_session_id = mqtt_protocol_get_session_id_impl,
    .get_status = mqtt_protocol_get_status_impl,
    .get_last_error = mqtt_protocol_get_last_error_impl,
    .poll = mqtt_protocol_poll_impl
};