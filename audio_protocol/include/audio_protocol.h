#ifndef AUDIO_PROTOCOL_H
#define AUDIO_PROTOCOL_H

#include "audio_common.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// 音频数据包
typedef struct {
    int sample_rate;              // 采样率
    int frame_duration_ms;        // 帧时长（毫秒）
    uint32_t timestamp;           // 时间戳
    uint8_t *payload;             // 音频数据
    size_t payload_size;          // 数据大小
} audio_packet_t;

// 协议类型
typedef enum {
    PROTOCOL_MQTT_UDP = 0,        // MQTT控制 + UDP音频
    PROTOCOL_WEBSOCKET            // WebSocket全双工
} protocol_type_t;

// 监听模式
typedef enum {
    LISTENING_MODE_AUTO_STOP = 0,  // 自动停止
    LISTENING_MODE_MANUAL_STOP,    // 手动停止
    LISTENING_MODE_REALTIME        // 实时模式（需要AEC）
} listening_mode_t;

// 中断原因
typedef enum {
    ABORT_REASON_NONE = 0,
    ABORT_REASON_WAKE_WORD_DETECTED
} abort_reason_t;

// ==================== 回调函数定义 ====================

// 音频数据回调
typedef void (*audio_receive_callback_t)(void *user_data,
                                         const audio_packet_t *packet);

// JSON消息回调
typedef void (*json_message_callback_t)(void *user_data,
                                        const char *json_message);

// 事件回调
typedef void (*protocol_event_callback_t)(void *user_data,
                                         const char *event_name,
                                         const char *event_data);

// ==================== 配置结构 ====================

// 基础配置
typedef struct {
    protocol_type_t protocol_type;   // 协议类型
    char device_id[64];              // 设备ID
    char session_id[64];             // 会话ID（输出）
    
    // 音频参数
    int audio_sample_rate;           // 音频采样率
    int audio_channels;              // 音频通道数
    int frame_duration_ms;           // 帧时长
    
    // 回调函数
    audio_receive_callback_t on_audio_received;
    json_message_callback_t on_json_message;
    protocol_event_callback_t on_event;
    void *user_data;
} audio_protocol_config_t;

// MQTT配置
typedef struct {
    char endpoint[256];              // 服务器端点（host:port）
    char client_id[64];              // 客户端ID
    char username[64];               // 用户名
    char password[64];               // 密码
    char publish_topic[256];         // 发布主题
    int keepalive_interval;          // 心跳间隔（秒）
} mqtt_config_t;

// WebSocket配置
typedef struct {
    char url[512];                   // WebSocket URL
    char token[256];                 // 认证token
    int version;                     // 协议版本（1,2,3）
} websocket_config_t;

// ==================== 协议句柄和API ====================

// 协议句柄（不透明类型）
// 应用层只看到这个类型 不知道内部结构
typedef struct audio_protocol audio_protocol_t;

/**
 * 创建MQTT+UDP协议实例
 * @param base_config 基础配置
 * @param mqtt_config MQTT配置
 * @return 协议句柄，失败返回NULL
 */
audio_protocol_t *audio_protocol_create_mqtt_udp(
    const audio_protocol_config_t *base_config,
    const mqtt_config_t *mqtt_config);

/**
 * 创建WebSocket协议实例
 * @param base_config 基础配置
 * @param ws_config WebSocket配置
 * @return 协议句柄，失败返回NULL
 */
audio_protocol_t *audio_protocol_create_websocket(
    const audio_protocol_config_t *base_config,
    const websocket_config_t *ws_config);

    // 兼容性函数
audio_protocol_t *audio_protocol_create(
    const audio_protocol_config_t *base_config,
    const mqtt_config_t *mqtt_config,
    const websocket_config_t *ws_config);
/**
 * 销毁协议实例
 */
void audio_protocol_destroy(audio_protocol_t *protocol);

/**
 * 启动协议连接
 */
bool audio_protocol_start(audio_protocol_t *protocol);

/**
 * 停止协议连接
 */
void audio_protocol_stop(audio_protocol_t *protocol);

/**
 * 打开音频传输通道（发送hello握手）
 */
bool audio_protocol_open_audio_channel(audio_protocol_t *protocol);

/**
 * 关闭音频传输通道（发送goodbye）
 */
void audio_protocol_close_audio_channel(audio_protocol_t *protocol);

/**
 * 检查音频通道是否已打开
 */
bool audio_protocol_is_channel_open(audio_protocol_t *protocol);

/**
 * 发送音频数据
 */
bool audio_protocol_send_audio(audio_protocol_t *protocol,
                               const audio_packet_t *packet);

/**
 * 发送JSON消息
 */
bool audio_protocol_send_json(audio_protocol_t *protocol,
                              const char *json_message);

// ==================== 高级控制API（仿原设计） ====================

/**
 * 发送hello消息（初始化握手）
 */
bool audio_protocol_send_hello(audio_protocol_t *protocol);

/**
 * 发送goodbye消息（结束会话）
 */
bool audio_protocol_send_goodbye(audio_protocol_t *protocol);

/**
 * 发送开始监听消息
 */
bool audio_protocol_send_start_listening(audio_protocol_t *protocol,
                                         listening_mode_t mode);

/**
 * 发送停止监听消息
 */
bool audio_protocol_send_stop_listening(audio_protocol_t *protocol);

/**
 * 发送唤醒词检测消息
 */
bool audio_protocol_send_wakeword_detected(audio_protocol_t *protocol,
                                           const char *wakeword);

/**
 * 发送中断说话消息
 */
bool audio_protocol_send_abort_speaking(audio_protocol_t *protocol,
                                        abort_reason_t reason);

/**
 * 发送MCP消息
 */
bool audio_protocol_send_mcp_message(audio_protocol_t *protocol,
                                     const char *mcp_payload);

// ==================== 状态查询API ====================

bool audio_protocol_is_connected(audio_protocol_t *protocol);
const char *audio_protocol_get_session_id(audio_protocol_t *protocol);
const char *audio_protocol_get_status(audio_protocol_t *protocol);
const char *audio_protocol_get_last_error(audio_protocol_t *protocol);

/**
 * 轮询函数（必须在主循环中调用）
 */
void audio_protocol_poll(audio_protocol_t *protocol, int timeout_ms);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_PROTOCOL_H