#ifndef WEBSOCKET_PROTOCOL_H
#define WEBSOCKET_PROTOCOL_H

#include "audio_common.h"

#ifdef __cplusplus
extern "C" {
#endif

// WebSocket配置结构
typedef struct {
    char url[512];
    char token[256];
    int version;
    char headers[1024];
    bool verify_peer;
    char ca_cert_path[512];
    char client_cert_path[512];
    char client_key_path[512];
    size_t frame_buffer_size;
    size_t message_buffer_size;
    int reconnect_interval;
    int max_reconnect_attempts;
} websocket_config_t;

// 二进制协议格式
typedef struct {
    uint16_t version;
    uint16_t type;
    uint32_t reserved;
    uint32_t timestamp;
    uint32_t payload_size;
    uint8_t payload[];
} __attribute__((packed)) ws_binary_protocol2_t;

typedef struct {
    uint8_t type;
    uint8_t reserved;
    uint16_t payload_size;
    uint8_t payload[];
} __attribute__((packed)) ws_binary_protocol3_t;

// 工具函数
size_t ws_build_protocol2_packet(uint16_t type,
                                uint32_t timestamp,
                                const uint8_t *payload,
                                size_t payload_len,
                                uint8_t *buffer,
                                size_t buffer_len);

size_t ws_build_protocol3_packet(uint8_t type,
                                const uint8_t *payload,
                                size_t payload_len,
                                uint8_t *buffer,
                                size_t buffer_len);

bool ws_parse_protocol2_packet(const uint8_t *data,
                              size_t data_len,
                              uint16_t *type,
                              uint32_t *timestamp,
                              const uint8_t **payload,
                              size_t *payload_len);

bool ws_parse_protocol3_packet(const uint8_t *data,
                              size_t data_len,
                              uint8_t *type,
                              const uint8_t **payload,
                              size_t *payload_len);

#ifdef __cplusplus
}
#endif

#endif // WEBSOCKET_PROTOCOL_H





// #ifndef WEBSOCKET_PROTOCOL_H
// #define WEBSOCKET_PROTOCOL_H

// #include "audio_common.h"

// #ifdef __cplusplus
// extern "C" {
// #endif

// // ==================== WebSocket配置结构 ====================

// /**
//  * WebSocket协议配置
//  */
// typedef struct {
//     char url[512];                   // WebSocket URL
//     char token[256];                 // 认证token
//     int version;                     // 协议版本（1,2,3）
    
//     // HTTP头部
//     char headers[1024];              // 额外的HTTP头部（格式：Header1: Value1\r\nHeader2: Value2）
    
//     // TLS配置
//     bool verify_peer;                // 是否验证对端证书
//     char ca_cert_path[512];          // CA证书路径
//     char client_cert_path[512];      // 客户端证书路径
//     char client_key_path[512];       // 客户端密钥路径
    
//     // 缓冲区配置
//     size_t frame_buffer_size;        // 帧缓冲区大小
//     size_t message_buffer_size;      // 消息缓冲区大小
    
//     // 重连配置
//     int reconnect_interval;          // 重连间隔（秒）
//     int max_reconnect_attempts;      // 最大重连次数
// } websocket_config_t;

// // ==================== WebSocket事件类型 ====================

// /**
//  * WebSocket事件类型
//  */
// typedef enum {
//     WS_EVENT_CONNECTED = 0,          // 连接成功
//     WS_EVENT_DISCONNECTED,           // 连接断开
//     WS_EVENT_TEXT_MESSAGE_RECEIVED,  // 收到文本消息
//     WS_EVENT_BINARY_MESSAGE_RECEIVED,// 收到二进制消息
//     WS_EVENT_ERROR,                  // 发生错误
//     WS_EVENT_PING,                   // 收到ping
//     WS_EVENT_PONG                    // 收到pong
// } websocket_event_type_t;

// /**
//  * WebSocket错误码
//  */
// typedef enum {
//     WS_ERROR_NONE = 0,
//     WS_ERROR_CONNECT_FAILED,         // 连接失败
//     WS_ERROR_HANDSHAKE_FAILED,       // 握手失败
//     WS_ERROR_SEND_FAILED,            // 发送失败
//     WS_ERROR_RECEIVE_FAILED,         // 接收失败
//     WS_ERROR_TIMEOUT,                // 超时
//     WS_ERROR_PROTOCOL,               // 协议错误
//     WS_ERROR_TLS                     // TLS错误
// } websocket_error_t;

// /**
//  * WebSocket消息结构
//  */
// typedef struct {
//     union {
//         char *text;                  // 文本消息
//         uint8_t *binary;             // 二进制消息
//     } data;
//     size_t data_len;                 // 数据长度
//     bool is_binary;                  // 是否为二进制消息
// } websocket_message_t;

// // ==================== 回调函数类型 ====================

// /**
//  * WebSocket事件回调
//  * @param user_data 用户数据
//  * @param event_type 事件类型
//  * @param message 消息（对于消息事件）
//  * @param error 错误信息（对于错误事件）
//  */
// typedef void (*websocket_event_callback_t)(void *user_data,
//                                           websocket_event_type_t event_type,
//                                           const websocket_message_t *message,
//                                           websocket_error_t error);

// // ==================== WebSocket客户端句柄 ====================

// // 前向声明
// typedef struct websocket_client websocket_client_t;

// /**
//  * 创建WebSocket客户端
//  * @param config 配置
//  * @param event_callback 事件回调
//  * @param user_data 用户数据
//  * @return WebSocket客户端句柄
//  */
// websocket_client_t *websocket_client_create(const websocket_config_t *config,
//                                            websocket_event_callback_t event_callback,
//                                            void *user_data);

// /**
//  * 销毁WebSocket客户端
//  * @param client WebSocket客户端句柄
//  */
// void websocket_client_destroy(websocket_client_t *client);

// /**
//  * 连接WebSocket服务器
//  * @param client WebSocket客户端句柄
//  * @return 成功返回true
//  */
// bool websocket_client_connect(websocket_client_t *client);

// /**
//  * 断开WebSocket连接
//  * @param client WebSocket客户端句柄
//  */
// void websocket_client_disconnect(websocket_client_t *client);

// /**
//  * 发送文本消息
//  * @param client WebSocket客户端句柄
//  * @param text 文本消息
//  * @return 成功返回true
//  */
// bool websocket_client_send_text(websocket_client_t *client,
//                                const char *text);

// /**
//  * 发送二进制消息
//  * @param client WebSocket客户端句柄
//  * @param data 二进制数据
//  * @param data_len 数据长度
//  * @return 成功返回true
//  */
// bool websocket_client_send_binary(websocket_client_t *client,
//                                  const uint8_t *data,
//                                  size_t data_len);

// /**
//  * 发送ping帧
//  * @param client WebSocket客户端句柄
//  * @param data ping数据（可选）
//  * @param data_len 数据长度
//  * @return 成功返回true
//  */
// bool websocket_client_send_ping(websocket_client_t *client,
//                                const uint8_t *data,
//                                size_t data_len);

// /**
//  * 发送pong帧
//  * @param client WebSocket客户端句柄
//  * @param data pong数据
//  * @param data_len 数据长度
//  * @return 成功返回true
//  */
// bool websocket_client_send_pong(websocket_client_t *client,
//                                const uint8_t *data,
//                                size_t data_len);

// /**
//  * 检查是否已连接
//  * @param client WebSocket客户端句柄
//  * @return 已连接返回true
//  */
// bool websocket_client_is_connected(websocket_client_t *client);

// /**
//  * 获取最后错误信息
//  * @param client WebSocket客户端句柄
//  * @return 错误描述
//  */
// const char *websocket_client_get_last_error(websocket_client_t *client);

// /**
//  * 轮询函数（必须在主循环中调用）
//  * @param client WebSocket客户端句柄
//  * @param timeout_ms 超时时间（毫秒）
//  */
// void websocket_client_poll(websocket_client_t *client, int timeout_ms);

// /**
//  * 设置HTTP头部
//  * @param client WebSocket客户端句柄
//  * @param name 头部名称
//  * @param value 头部值
//  * @return 成功返回true
//  */
// bool websocket_client_set_header(websocket_client_t *client,
//                                 const char *name,
//                                 const char *value);

// /**
//  * 移除HTTP头部
//  * @param client WebSocket客户端句柄
//  * @param name 头部名称
//  */
// void websocket_client_remove_header(websocket_client_t *client,
//                                    const char *name);

// // ==================== 二进制协议支持 ====================

// /**
//  * 二进制协议2格式（仿原设计）
//  */
// typedef struct {
//     uint16_t version;                // 协议版本（大端序）
//     uint16_t type;                   // 消息类型（大端序）
//     uint32_t reserved;               // 保留字段（大端序）
//     uint32_t timestamp;              // 时间戳（大端序）
//     uint32_t payload_size;           // 负载大小（大端序）
//     uint8_t payload[];               // 负载数据
// } __attribute__((packed)) ws_binary_protocol2_t;

// /**
//  * 二进制协议3格式（仿原设计）
//  */
// typedef struct {
//     uint8_t type;                    // 消息类型
//     uint8_t reserved;                // 保留字段
//     uint16_t payload_size;           // 负载大小（大端序）
//     uint8_t payload[];               // 负载数据
// } __attribute__((packed)) ws_binary_protocol3_t;

// /**
//  * 构建二进制协议2数据包
//  * @param type 消息类型
//  * @param timestamp 时间戳
//  * @param payload 负载数据
//  * @param payload_len 负载长度
//  * @param buffer 输出缓冲区
//  * @param buffer_len 缓冲区长度
//  * @return 成功返回数据包大小，失败返回0
//  */
// size_t ws_build_protocol2_packet(uint16_t type,
//                                 uint32_t timestamp,
//                                 const uint8_t *payload,
//                                 size_t payload_len,
//                                 uint8_t *buffer,
//                                 size_t buffer_len);

// /**
//  * 构建二进制协议3数据包
//  * @param type 消息类型
//  * @param payload 负载数据
//  * @param payload_len 负载长度
//  * @param buffer 输出缓冲区
//  * @param buffer_len 缓冲区长度
//  * @return 成功返回数据包大小，失败返回0
//  */
// size_t ws_build_protocol3_packet(uint8_t type,
//                                 const uint8_t *payload,
//                                 size_t payload_len,
//                                 uint8_t *buffer,
//                                 size_t buffer_len);

// /**
//  * 解析二进制协议2数据包
//  * @param data 数据
//  * @param data_len 数据长度
//  * @param type 输出消息类型
//  * @param timestamp 输出时间戳
//  * @param payload 输出负载指针
//  * @param payload_len 输出负载长度
//  * @return 成功返回true
//  */
// bool ws_parse_protocol2_packet(const uint8_t *data,
//                               size_t data_len,
//                               uint16_t *type,
//                               uint32_t *timestamp,
//                               const uint8_t **payload,
//                               size_t *payload_len);

// /**
//  * 解析二进制协议3数据包
//  * @param data 数据
//  * @param data_len 数据长度
//  * @param type 输出消息类型
//  * @param payload 输出负载指针
//  * @param payload_len 输出负载长度
//  * @return 成功返回true
//  */
// bool ws_parse_protocol3_packet(const uint8_t *data,
//                               size_t data_len,
//                               uint8_t *type,
//                               const uint8_t **payload,
//                               size_t *payload_len);

// // ==================== 工具函数 ====================

// /**
//  * 获取WebSocket错误描述
//  * @param error 错误码
//  * @return 错误描述字符串
//  */
// const char *websocket_error_to_string(websocket_error_t error);

// /**
//  * 检查URL是否为安全的WebSocket（wss://）
//  * @param url URL
//  * @return 安全返回true
//  */
// bool websocket_is_secure_url(const char *url);

// /**
//  * 构建WebSocket握手头部
//  * @param config 配置
//  * @param headers 输出头部缓冲区
//  * @param headers_len 缓冲区长度
//  * @return 成功返回true
//  */
// bool websocket_build_handshake_headers(const websocket_config_t *config,
//                                       char *headers,
//                                       size_t headers_len);

// #ifdef __cplusplus
// }
// #endif

// #endif // WEBSOCKET_PROTOCOL_H