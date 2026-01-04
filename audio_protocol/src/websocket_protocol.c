#include "websocket_protocol.h"
#include "audio_protocol_internal.h"
#include "audio_common.h"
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
#define WS_EVENT_CONNECTED        (1 << 0)
#define WS_EVENT_DISCONNECTED     (1 << 1)
#define WS_EVENT_HELLO_RECEIVED   (1 << 2)

// WebSocket内部上下文
typedef struct {
    // 配置
    audio_protocol_config_t base_config;
    websocket_config_t ws_config;
    
    // Mongoose
    struct mg_mgr mgr;
    struct mg_connection *ws_conn;
    
    // 状态
    session_t session;
    bool audio_channel_opened;
    bool is_connecting;
    int protocol_version;
    
    // 事件同步
    volatile uint32_t event_flags;
    pthread_mutex_t event_mutex;
    pthread_cond_t event_cond;
    
    // 定时器
    struct mg_timer reconnect_timer;
    time_t last_reconnect_time;
    time_t last_incoming_time;
    time_t last_outgoing_time;
    
    // 重连管理
    int reconnect_attempts;
    int reconnect_base_interval;
    int reconnect_max_interval;
    int reconnect_max_attempts;
    
    // 统计
    uint32_t packets_sent;
    uint32_t packets_received;
    uint32_t connection_errors;
    
    // 运行状态
    bool is_running;
    bool is_destroying;
    bool pending_disconnect;
    
    // 错误和状态
    char last_error[256];
    char status_msg[128];
    
    // 二进制协议状态
    uint32_t local_sequence;
    uint32_t remote_sequence;
    
} websocket_protocol_ctx_t;

// ==================== 工具函数 ====================

static void ws_set_status(websocket_protocol_ctx_t *ctx, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(ctx->status_msg, sizeof(ctx->status_msg), fmt, args);
    va_end(args);
    
    audio_log(LOG_LEVEL_INFO, "WebSocket状态: %s", ctx->status_msg);
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "status_changed",
                                 ctx->status_msg);
    }
}

static void ws_set_error(websocket_protocol_ctx_t *ctx, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(ctx->last_error, sizeof(ctx->last_error), fmt, args);
    va_end(args);
    
    audio_log(LOG_LEVEL_ERROR, "WebSocket错误: %s", ctx->last_error);
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "error",
                                 ctx->last_error);
    }
}

static void ws_set_event_flag(websocket_protocol_ctx_t *ctx, uint32_t flag) {
    pthread_mutex_lock(&ctx->event_mutex);
    ctx->event_flags |= flag;
    pthread_cond_signal(&ctx->event_cond);
    pthread_mutex_unlock(&ctx->event_mutex);
}

static bool ws_wait_event_flag(websocket_protocol_ctx_t *ctx, uint32_t flag, int timeout_ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += (timeout_ms % 1000) * 1000000;
    ts.tv_sec += timeout_ms / 1000 + ts.tv_nsec / 1000000000;
    ts.tv_nsec %= 1000000000;
    
    pthread_mutex_lock(&ctx->event_mutex);
    
    while (!(ctx->event_flags & flag)) {
        if (pthread_cond_timedwait(&ctx->event_cond, &ctx->event_mutex, &ts) != 0) {
            pthread_mutex_unlock(&ctx->event_mutex);
            return false;
        }
    }
    
    ctx->event_flags &= ~flag;
    pthread_mutex_unlock(&ctx->event_mutex);
    return true;
}

// ==================== Mongoose事件处理器 ====================

static void ws_event_handler(struct mg_connection *c, int ev,
                            void *ev_data, void *fn_data) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)fn_data;
    if (ctx == NULL || ctx->is_destroying) return;
    
    switch (ev) {
        case MG_EV_CONNECT: {
            int *err = (int *)ev_data;
            if (*err != 0) {
                set_error(ctx, "WebSocket连接失败: %s", strerror(*err));
                set_event_flag(ctx, WS_EVENT_DISCONNECTED);
            }
            break;
        }
            
        case MG_EV_WS_OPEN:
            AUDIO_INFO("WebSocket连接成功");
            set_status(ctx, "WebSocket已连接");
            set_event_flag(ctx, WS_EVENT_CONNECTED);
            
            ctx->reconnect_attempts = 0;
            ctx->is_connecting = false;
            ctx->last_incoming_time = time(NULL);
            
            // 发送hello消息
            char *hello_msg = ws_build_hello_message(ctx);
            if (hello_msg) {
                mg_ws_send(c, hello_msg, strlen(hello_msg), WEBSOCKET_OP_TEXT);
                free(hello_msg);
                AUDIO_INFO("已发送hello消息");
            }
            
            if (ctx->base_config.on_event) {
                ctx->base_config.on_event(ctx->base_config.user_data,
                                         "connected", NULL);
            }
            break;
            
        case MG_EV_WS_MSG: {
            struct mg_ws_message *wm = (struct mg_ws_message *)ev_data;
            update_activity_time(ctx);
            
            if (wm->flags & WEBSOCKET_OP_TEXT) {
                // 文本消息（JSON）
                char json_buf[4096];
                snprintf(json_buf, sizeof(json_buf), "%.*s",
                        (int)wm->data.len, wm->data.ptr);
                
                AUDIO_DEBUG("收到WebSocket文本消息: %s", json_buf);
                
                // 解析JSON消息
                cJSON *root = cJSON_Parse(json_buf);
                if (root == NULL) {
                    AUDIO_WARN("无效的JSON消息");
                    break;
                }
                
                cJSON *type = cJSON_GetObjectItem(root, "type");
                if (cJSON_IsString(type)) {
                    const char *type_str = type->valuestring;
                    
                    if (strcmp(type_str, "hello") == 0) {
                        // 解析服务器hello响应
                        cJSON *transport = cJSON_GetObjectItem(root, "transport");
                        if (transport && strcmp(transport->valuestring, "websocket") == 0) {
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
                            
                            set_event_flag(ctx, WS_EVENT_HELLO_RECEIVED);
                            ctx->audio_channel_opened = true;
                            AUDIO_INFO("收到服务器hello响应，音频通道就绪");
                        }
                    } else {
                        // 其他JSON消息传递给上层
                        if (ctx->base_config.on_json_message) {
                            ctx->base_config.on_json_message(ctx->base_config.user_data,
                                                            json_buf);
                        }
                    }
                }
                
                cJSON_Delete(root);
            } 
            else if (wm->flags & WEBSOCKET_OP_BINARY) {
                // 二进制消息（音频数据）
                ctx->packets_received++;
                session_increment_packets_received(&ctx->session);
                
                // 根据协议版本处理二进制数据
                audio_packet_t packet = {0};
                bool parsed = false;
                
                if (ctx->protocol_version == 2) {
                    // BinaryProtocol2格式
                    if (wm->data.len >= sizeof(ws_binary_protocol2_t)) {
                        ws_binary_protocol2_t *bp2 = (ws_binary_protocol2_t *)wm->data.ptr;
                        packet.timestamp = ntohl(bp2->timestamp);
                        packet.payload_size = ntohl(bp2->payload_size);
                        
                        if (wm->data.len >= sizeof(ws_binary_protocol2_t) + packet.payload_size) {
                            packet.payload = (uint8_t *)bp2->payload;
                            parsed = true;
                        }
                    }
                } 
                else if (ctx->protocol_version == 3) {
                    // BinaryProtocol3格式
                    if (wm->data.len >= sizeof(ws_binary_protocol3_t)) {
                        ws_binary_protocol3_t *bp3 = (ws_binary_protocol3_t *)wm->data.ptr;
                        packet.payload_size = ntohs(bp3->payload_size);
                        
                        if (wm->data.len >= sizeof(ws_binary_protocol3_t) + packet.payload_size) {
                            packet.payload = (uint8_t *)bp3->payload;
                            parsed = true;
                        }
                    }
                } 
                else {
                    // 版本1或默认：原始OPUS数据
                    packet.payload = (uint8_t *)wm->data.ptr;
                    packet.payload_size = wm->data.len;
                    parsed = true;
                }
                
                if (parsed) {
                    packet.sample_rate = ctx->session.server_sample_rate;
                    packet.frame_duration_ms = ctx->session.server_frame_duration_ms;
                    
                    if (ctx->base_config.on_audio_received) {
                        ctx->base_config.on_audio_received(ctx->base_config.user_data, &packet);
                    }
                    
                    AUDIO_DEBUG("收到WebSocket音频: 大小=%zu, 版本=%d", 
                               packet.payload_size, ctx->protocol_version);
                } else {
                    AUDIO_WARN("解析WebSocket二进制数据失败");
                }
            }
            break;
        }
            
        case MG_EV_CLOSE:
            AUDIO_INFO("WebSocket连接关闭");
            set_status(ctx, "连接断开");
            set_event_flag(ctx, WS_EVENT_DISCONNECTED);
            ctx->ws_conn = NULL;
            ctx->is_connecting = false;
            ctx->audio_channel_opened = false;
            
            if (ctx->base_config.on_event && !ctx->pending_disconnect) {
                ctx->base_config.on_event(ctx->base_config.user_data,
                                         "disconnected", NULL);
            }
            ctx->pending_disconnect = false;
            break;
            
        case MG_EV_ERROR:
            set_error(ctx, "WebSocket错误");
            break;
    }
}

// ==================== 协议实现函数 ====================

// 构建hello消息
static char *ws_build_hello_message(websocket_protocol_ctx_t *ctx) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "hello");
    cJSON_AddNumberToObject(root, "version", ctx->protocol_version);
    cJSON_AddStringToObject(root, "transport", "websocket");
    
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

// 构建二进制音频数据包
static bool ws_build_binary_packet(websocket_protocol_ctx_t *ctx,
                                  const audio_packet_t *packet,
                                  uint8_t *buffer, size_t *buffer_size) {
    if (ctx->protocol_version == 2) {
        // BinaryProtocol2格式
        if (*buffer_size < sizeof(binary_protocol2_t) + packet->payload_size) {
            return false;
        }
        
        binary_protocol2_t *bp2 = (binary_protocol2_t *)buffer;
        bp2->version = htons(2);
        bp2->type = 0; // 0表示OPUS音频
        bp2->reserved = 0;
        bp2->timestamp = htonl(packet->timestamp);
        bp2->payload_size = htonl(packet->payload_size);
        
        memcpy(bp2->payload, packet->payload, packet->payload_size);
        *buffer_size = sizeof(binary_protocol2_t) + packet->payload_size;
        
        return true;
    } else if (ctx->protocol_version == 3) {
        // BinaryProtocol3格式
        if (*buffer_size < sizeof(binary_protocol3_t) + packet->payload_size) {
            return false;
        }
        
        binary_protocol3_t *bp3 = (binary_protocol3_t *)buffer;
        bp3->type = 0; // 0表示OPUS音频
        bp3->reserved = 0;
        bp3->payload_size = htons(packet->payload_size);
        
        memcpy(bp3->payload, packet->payload, packet->payload_size);
        *buffer_size = sizeof(binary_protocol3_t) + packet->payload_size;
        
        return true;
    } else {
        // 版本1：原始OPUS数据
        if (*buffer_size < packet->payload_size) {
            return false;
        }
        
        memcpy(buffer, packet->payload, packet->payload_size);
        *buffer_size = packet->payload_size;
        
        return true;
    }
}

// ==================== 公开API实现 ====================

static audio_protocol_t *websocket_protocol_create_impl(
    const audio_protocol_config_t *base_config,
    const websocket_config_t *ws_config) {
    
    websocket_protocol_ctx_t *ctx = calloc(1, sizeof(websocket_protocol_ctx_t));
    if (ctx == NULL) {
        return NULL;
    }
    
    // 复制配置
    memcpy(&ctx->base_config, base_config, sizeof(audio_protocol_config_t));
    memcpy(&ctx->ws_config, ws_config, sizeof(websocket_config_t));
    
    // 设置协议版本
    ctx->protocol_version = ws_config->version;
    if (ctx->protocol_version == 0) {
        ctx->protocol_version = 1; // 默认版本
    }
    
    // 初始化互斥锁和条件变量
    pthread_mutex_init(&ctx->event_mutex, NULL);
    pthread_cond_init(&ctx->event_cond, NULL);
    
    // 初始化Mongoose
    mg_mgr_init(&ctx->mgr);
    
    // 初始化状态
    ctx->is_running = false;
    ctx->audio_channel_opened = false;
    ctx->last_incoming_time = time(NULL);
    ctx->local_sequence = 0;
    ctx->remote_sequence = 0;
    
    ws_set_status(ctx, "已创建");
    
    audio_log(LOG_LEVEL_INFO, "WebSocket协议实例创建成功, 版本: %d",
             ctx->protocol_version);
    
    return (audio_protocol_t *)ctx;
}

static void websocket_protocol_destroy_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    ctx->is_destroying = true;
    
    // 停止连接
    websocket_protocol_stop_impl(protocol);
    
    // 清理Mongoose
    mg_mgr_free(&ctx->mgr);
    
    // 清理同步原语
    pthread_mutex_destroy(&ctx->event_mutex);
    pthread_cond_destroy(&ctx->event_cond);
    
    free(ctx);
    audio_log(LOG_LEVEL_INFO, "WebSocket协议实例已销毁");
}

static bool websocket_protocol_start_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    if (ctx->is_running) {
        return true;
    }
    
    ctx->is_running = true;
    
    audio_log(LOG_LEVEL_INFO, "连接到WebSocket服务器: %s", ctx->ws_config.url);
    ws_set_status(ctx, "正在连接WebSocket服务器");
    
    // 连接WebSocket
    ctx->ws_conn = mg_ws_connect(&ctx->mgr, ctx->ws_config.url,
                                ws_event_handler, ctx, NULL);
    if (ctx->ws_conn == NULL) {
        ws_set_error(ctx, "创建WebSocket连接失败");
        return false;
    }
    
    // 设置HTTP头部
    if (ctx->ws_config.token[0] != '\0') {
        char auth_header[512];
        if (strstr(ctx->ws_config.token, " ") == NULL) {
            snprintf(auth_header, sizeof(auth_header), "Bearer %s",
                    ctx->ws_config.token);
        } else {
            snprintf(auth_header, sizeof(auth_header), "%s",
                    ctx->ws_config.token);
        }
        mg_ws_connect_set_header(ctx->ws_conn, "Authorization",
                                auth_header);
    }
    
    // 设置协议版本头部
    char version_header[32];
    snprintf(version_header, sizeof(version_header), "%d",
            ctx->protocol_version);
    mg_ws_connect_set_header(ctx->ws_conn, "Protocol-Version",
                            version_header);
    
    // 等待连接建立
    if (!ws_wait_event_flag(ctx, WS_EVENT_CONNECTED, 10000)) {
        ws_set_error(ctx, "WebSocket连接超时");
        return false;
    }
    
    return true;
}

static void websocket_protocol_stop_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    ctx->is_running = false;
    
    if (ctx->ws_conn) {
        mg_ws_close(ctx->ws_conn, 1000, "normal closure");
        ctx->ws_conn = NULL;
    }
    
    ws_set_status(ctx, "已停止");
}

static bool websocket_protocol_open_audio_channel_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    if (!ctx->is_running) {
        if (!websocket_protocol_start_impl(protocol)) {
            return false;
        }
    }
    
    // 发送hello消息
    char *hello_msg = ws_build_hello_message(ctx);
    if (hello_msg == NULL) {
        return false;
    }
    
    bool success = websocket_protocol_send_json_impl(protocol, hello_msg);
    free(hello_msg);
    
    if (!success) {
        return false;
    }
    
    // 等待服务器响应
    ws_set_status(ctx, "等待服务器hello响应");
    if (!ws_wait_event_flag(ctx, WS_EVENT_HELLO_RECEIVED, 10000)) {
        ws_set_error(ctx, "等待服务器响应超时");
        return false;
    }
    
    ctx->audio_channel_opened = true;
    ws_set_status(ctx, "音频通道已建立");
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "audio_channel_opened",
                                 NULL);
    }
    
    return true;
}

static void websocket_protocol_close_audio_channel_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    // 发送goodbye消息
    char goodbye_msg[256];
    snprintf(goodbye_msg, sizeof(goodbye_msg),
            "{\"session_id\":\"%s\",\"type\":\"goodbye\"}",
            ctx->session_id);
    
    websocket_protocol_send_json_impl(protocol, goodbye_msg);
    
    ctx->audio_channel_opened = false;
    
    if (ctx->base_config.on_event) {
        ctx->base_config.on_event(ctx->base_config.user_data,
                                 "audio_channel_closed",
                                 NULL);
    }
    
    ws_set_status(ctx, "音频通道已关闭");
}

static bool websocket_protocol_is_channel_open_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    return ctx->audio_channel_opened && ctx->is_running;
}

static bool websocket_protocol_send_audio_impl(audio_protocol_t *protocol,
                                              const audio_packet_t *packet) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL || packet == NULL) return false;
    
    if (!ctx->audio_channel_opened || ctx->ws_conn == NULL) {
        ws_set_error(ctx, "音频通道未就绪");
        return false;
    }
    
    // 构建二进制数据包
    uint8_t buffer[4096];
    size_t buffer_size = sizeof(buffer);
    
    if (!ws_build_binary_packet(ctx, packet, buffer, &buffer_size)) {
        ws_set_error(ctx, "构建二进制数据包失败");
        return false;
    }
    
    // 发送二进制数据
    bool success = mg_ws_send(ctx->ws_conn, buffer, buffer_size,
                             WEBSOCKET_OP_BINARY) == 0;
    
    if (success) {
        ctx->local_sequence++;
        audio_log(LOG_LEVEL_DEBUG, "发送音频数据, 序列号: %u, 大小: %zu",
                 ctx->local_sequence, buffer_size);
    } else {
        ws_set_error(ctx, "发送音频数据失败");
    }
    
    return success;
}

static bool websocket_protocol_send_json_impl(audio_protocol_t *protocol,
                                             const char *json_message) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL || json_message == NULL) return false;
    
    if (ctx->ws_conn == NULL || ctx->ws_conn->is_closing) {
        ws_set_error(ctx, "WebSocket连接未就绪");
        return false;
    }
    
    bool success = mg_ws_send(ctx->ws_conn, json_message, strlen(json_message),
                             WEBSOCKET_OP_TEXT) == 0;
    
    if (success) {
        audio_log(LOG_LEVEL_DEBUG, "发送JSON消息: %s", json_message);
    } else {
        ws_set_error(ctx, "发送JSON消息失败");
    }
    
    return success;
}

static void websocket_protocol_poll_impl(audio_protocol_t *protocol, int timeout_ms) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return;
    
    mg_mgr_poll(&ctx->mgr, timeout_ms);
    
    // 检查超时
    time_t now = time(NULL);
    if (now - ctx->last_incoming_time > 120) { // 120秒超时
        audio_log(LOG_LEVEL_WARN, "音频通道超时");
        websocket_protocol_close_audio_channel_impl(protocol);
    }
}

// ==================== 高级控制API实现 ====================

static bool websocket_protocol_send_hello_impl(audio_protocol_t *protocol) {
    return websocket_protocol_open_audio_channel_impl(protocol);
}

static bool websocket_protocol_send_goodbye_impl(audio_protocol_t *protocol) {
    websocket_protocol_close_audio_channel_impl(protocol);
    return true;
}

static bool websocket_protocol_send_start_listening_impl(audio_protocol_t *protocol,
                                                        listening_mode_t mode) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    
    const char *mode_str = "manual";
    if (mode == LISTENING_MODE_AUTO_STOP) mode_str = "auto";
    else if (mode == LISTENING_MODE_REALTIME) mode_str = "realtime";
    
    char message[512];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"start\",\"mode\":\"%s\"}",
            ctx->session_id, mode_str);
    
    return websocket_protocol_send_json_impl(protocol, message);
}

static bool websocket_protocol_send_stop_listening_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    
    char message[256];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"stop\"}",
            ctx->session_id);
    
    return websocket_protocol_send_json_impl(protocol, message);
}

static bool websocket_protocol_send_wakeword_detected_impl(audio_protocol_t *protocol,
                                                          const char *wakeword) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    
    char message[512];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"detect\",\"text\":\"%s\"}",
            ctx->session_id, wakeword);
    
    return websocket_protocol_send_json_impl(protocol, message);
}

static bool websocket_protocol_send_abort_speaking_impl(audio_protocol_t *protocol,
                                                       abort_reason_t reason) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    
    char message[512];
    if (reason == ABORT_REASON_WAKE_WORD_DETECTED) {
        snprintf(message, sizeof(message),
                "{\"session_id\":\"%s\",\"type\":\"abort\",\"reason\":\"wake_word_detected\"}",
                ctx->session_id);
    } else {
        snprintf(message, sizeof(message),
                "{\"session_id\":\"%s\",\"type\":\"abort\"}",
                ctx->session_id);
    }
    
    return websocket_protocol_send_json_impl(protocol, message);
}

static bool websocket_protocol_send_mcp_message_impl(audio_protocol_t *protocol,
                                                    const char *mcp_payload) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    
    char message[1024];
    snprintf(message, sizeof(message),
            "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":%s}",
            ctx->session_id, mcp_payload);
    
    return websocket_protocol_send_json_impl(protocol, message);
}

// ==================== 状态查询 ====================

static bool websocket_protocol_is_connected_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return false;
    
    return ctx->ws_conn != NULL && !ctx->ws_conn->is_closing;
}

static const char *websocket_protocol_get_session_id_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return "";
    
    return ctx->session_id;
}

static const char *websocket_protocol_get_status_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return "NULL";
    
    return ctx->status_msg;
}

static const char *websocket_protocol_get_last_error_impl(audio_protocol_t *protocol) {
    websocket_protocol_ctx_t *ctx = (websocket_protocol_ctx_t *)protocol;
    if (ctx == NULL) return "NULL";
    
    return ctx->last_error;
}

// ==================== 函数表 ====================

audio_protocol_ops_t websocket_protocol_ops = {
    .create = websocket_protocol_create_impl,
    .destroy = websocket_protocol_destroy_impl,
    .start = websocket_protocol_start_impl,
    .stop = websocket_protocol_stop_impl,
    .open_audio_channel = websocket_protocol_open_audio_channel_impl,
    .close_audio_channel = websocket_protocol_close_audio_channel_impl,
    .is_channel_open = websocket_protocol_is_channel_open_impl,
    .send_audio = websocket_protocol_send_audio_impl,
    .send_json = websocket_protocol_send_json_impl,
    .send_hello = websocket_protocol_send_hello_impl,
    .send_goodbye = websocket_protocol_send_goodbye_impl,
    .send_start_listening = websocket_protocol_send_start_listening_impl,
    .send_stop_listening = websocket_protocol_send_stop_listening_impl,
    .send_wakeword_detected = websocket_protocol_send_wakeword_detected_impl,
    .send_abort_speaking = websocket_protocol_send_abort_speaking_impl,
    .send_mcp_message = websocket_protocol_send_mcp_message_impl,
    .is_connected = websocket_protocol_is_connected_impl,
    .get_session_id = websocket_protocol_get_session_id_impl,
    .get_status = websocket_protocol_get_status_impl,
    .get_last_error = websocket_protocol_get_last_error_impl,
    .poll = websocket_protocol_poll_impl
};