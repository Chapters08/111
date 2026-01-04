#ifndef MQTT_PROTOCOL_H
#define MQTT_PROTOCOL_H

#include "audio_common.h"

#ifdef __cplusplus
extern "C" {
#endif

// ==================== MQTT配置结构 ====================

/**
 * MQTT协议配置
 */
typedef struct {
    char endpoint[256];              // 服务器端点（host:port）
    char client_id[64];              // 客户端ID
    char username[64];               // 用户名
    char password[64];               // 密码
    char publish_topic[256];         // 发布主题
    char subscribe_topic[256];       // 订阅主题（可选）
    int keepalive_interval;          // 心跳间隔（秒）
    bool use_tls;                    // 是否使用TLS
    char ca_cert_path[512];          // CA证书路径（TLS时使用）
    char client_cert_path[512];      // 客户端证书路径（可选）
    char client_key_path[512];       // 客户端密钥路径（可选）
    
    // 重连配置
    int reconnect_interval;          // 重连间隔（秒）
    int max_reconnect_attempts;      // 最大重连次数（0为无限）
    
    // 缓冲区配置
    size_t send_buffer_size;         // 发送缓冲区大小
    size_t receive_buffer_size;      // 接收缓冲区大小
} mqtt_config_t;

// ==================== MQTT事件类型 ====================

// /**
//  * MQTT连接事件
//  */
// typedef enum {
//     MQTT_EVENT_CONNECTED = 0,        // 连接成功
//     MQTT_EVENT_DISCONNECTED,         // 连接断开
//     MQTT_EVENT_SUBSCRIBED,           // 订阅成功
//     MQTT_EVENT_UNSUBSCRIBED,         // 取消订阅成功
//     MQTT_EVENT_PUBLISHED,            // 发布成功
//     MQTT_EVENT_MESSAGE_RECEIVED,     // 收到消息
//     MQTT_EVENT_ERROR                 // 发生错误
// } mqtt_event_type_t;

/**
 * MQTT错误码
 */
typedef enum {
    MQTT_ERROR_NONE = 0,
    MQTT_ERROR_CONNECT_FAILED,       // 连接失败
    MQTT_ERROR_SUBSCRIBE_FAILED,     // 订阅失败
    MQTT_ERROR_PUBLISH_FAILED,       // 发布失败
    MQTT_ERROR_TIMEOUT,              // 超时
    MQTT_ERROR_NETWORK,              // 网络错误
    MQTT_ERROR_PROTOCOL,             // 协议错误
    MQTT_ERROR_AUTH,                 // 认证错误
    MQTT_ERROR_TLS                   // TLS错误
} mqtt_error_t;

/**
 * MQTT消息结构
 */
typedef struct {
    char topic[256];                 // 主题
    char *payload;                   // 消息内容
    size_t payload_len;              // 消息长度
    int qos;                         // QoS等级
    bool retained;                   // 是否为保留消息
} mqtt_message_t;

// ==================== 回调函数类型 ====================

// /**
//  * MQTT事件回调
//  * @param user_data 用户数据
//  * @param event_type 事件类型
//  * @param message 消息（对于MQTT_EVENT_MESSAGE_RECEIVED事件）
//  * @param error 错误信息（对于MQTT_EVENT_ERROR事件）
//  */
// typedef void (*mqtt_event_callback_t)(void *user_data,
//                                      mqtt_event_type_t event_type,
//                                      const mqtt_message_t *message,
//                                      mqtt_error_t error);

// // ==================== MQTT客户端句柄 ====================

// // 前向声明
// typedef struct mqtt_client mqtt_client_t;

// /**
//  * 创建MQTT客户端
//  * @param config 配置
//  * @param event_callback 事件回调
//  * @param user_data 用户数据
//  * @return MQTT客户端句柄
//  */
// mqtt_client_t *mqtt_client_create(const mqtt_config_t *config,
//                                  mqtt_event_callback_t event_callback,
//                                  void *user_data);

// /**
//  * 销毁MQTT客户端
//  * @param client MQTT客户端句柄
//  */
// void mqtt_client_destroy(mqtt_client_t *client);

// /**
//  * 连接MQTT服务器
//  * @param client MQTT客户端句柄
//  * @return 成功返回true
//  */
// bool mqtt_client_connect(mqtt_client_t *client);

// /**
//  * 断开MQTT连接
//  * @param client MQTT客户端句柄
//  */
// void mqtt_client_disconnect(mqtt_client_t *client);

// /**
//  * 订阅主题
//  * @param client MQTT客户端句柄
//  * @param topic 主题
//  * @param qos QoS等级（0,1,2）
//  * @return 成功返回true
//  */
// bool mqtt_client_subscribe(mqtt_client_t *client,
//                           const char *topic,
//                           int qos);

// /**
//  * 取消订阅
//  * @param client MQTT客户端句柄
//  * @param topic 主题
//  * @return 成功返回true
//  */
// bool mqtt_client_unsubscribe(mqtt_client_t *client,
//                             const char *topic);

// /**
//  * 发布消息
//  * @param client MQTT客户端句柄
//  * @param topic 主题
//  * @param payload 消息内容
//  * @param payload_len 消息长度
//  * @param qos QoS等级
//  * @param retained 是否保留
//  * @return 成功返回true
//  */
// bool mqtt_client_publish(mqtt_client_t *client,
//                         const char *topic,
//                         const void *payload,
//                         size_t payload_len,
//                         int qos,
//                         bool retained);

// /**
//  * 检查是否已连接
//  * @param client MQTT客户端句柄
//  * @return 已连接返回true
//  */
// bool mqtt_client_is_connected(mqtt_client_t *client);

// /**
//  * 获取最后错误信息
//  * @param client MQTT客户端句柄
//  * @return 错误描述
//  */
// const char *mqtt_client_get_last_error(mqtt_client_t *client);

// /**
//  * 轮询函数（必须在主循环中调用）
//  * @param client MQTT客户端句柄
//  * @param timeout_ms 超时时间（毫秒）
//  */
// void mqtt_client_poll(mqtt_client_t *client, int timeout_ms);

// /**
//  * 设置遗嘱消息
//  * @param client MQTT客户端句柄
//  * @param topic 遗嘱主题
//  * @param payload 遗嘱消息
//  * @param payload_len 消息长度
//  * @param qos QoS等级
//  * @param retained 是否保留
//  * @return 成功返回true
//  */
// bool mqtt_client_set_will(mqtt_client_t *client,
//                          const char *topic,
//                          const void *payload,
//                          size_t payload_len,
//                          int qos,
//                          bool retained);

// /**
//  * 清除遗嘱消息
//  * @param client MQTT客户端句柄
//  */
// void mqtt_client_clear_will(mqtt_client_t *client);

// ==================== 工具函数 ====================

/**
 * 解析MQTT端点
 * @param endpoint 端点字符串（格式：host:port）
 * @param host 输出主机名
 * @param host_len 主机名缓冲区长度
 * @param port 输出端口
 * @return 成功返回true
 */
bool mqtt_parse_endpoint(const char *endpoint,
                        char *host, size_t host_len,
                        int *port);

// /**
//  * 构建MQTT URL
//  * @param config 配置
//  * @param url 输出URL缓冲区
//  * @param url_len 缓冲区长度
//  * @return 成功返回true
//  */
// bool mqtt_build_url(const mqtt_config_t *config,
//                    char *url, size_t url_len);

/**
 * 获取MQTT错误描述
 * @param error 错误码
 * @return 错误描述字符串
 */
const char *mqtt_error_to_string(mqtt_error_t error);

#ifdef __cplusplus
}
#endif

#endif // MQTT_PROTOCOL_H