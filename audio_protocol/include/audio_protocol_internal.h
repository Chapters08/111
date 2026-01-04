// audio_protocol_internal.h
#ifndef AUDIO_PROTOCOL_INTERNAL_H
#define AUDIO_PROTOCOL_INTERNAL_H

#include "audio_common.h"
#include "audio_encrypt.h"
#include "session_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

// ==================== 二进制协议格式（仿原设计） ====================

typedef struct {
    uint16_t version;
    uint16_t type;
    uint32_t reserved;
    uint32_t timestamp;
    uint32_t payload_size;
    uint8_t payload[];
} __attribute__((packed)) binary_protocol2_t;

typedef struct {
    uint8_t type;
    uint8_t reserved;
    uint16_t payload_size;
    uint8_t payload[];
} __attribute__((packed)) binary_protocol3_t;

// ==================== 协议操作函数表 ====================

typedef struct audio_protocol audio_protocol_t;

/**
 * @brief 协议操作函数表
 * 是一个函数指针表，在C语言中实现了一种面向对象编程中的多态机制。
 * 1. 一致性：所有协议必须实现完整函数表
 * 2. 分组性：相关函数放在一起
 * 3. 可空性：某些函数允许为NULL（如stop）
 */
typedef struct {
    // 基础操作
    audio_protocol_t *(*create)(const audio_protocol_config_t *base_config,
                               const void *protocol_config);
    void (*destroy)(audio_protocol_t *protocol);
    bool (*start)(audio_protocol_t *protocol);
    void (*stop)(audio_protocol_t *protocol);
    
    // 音频通道操作
    bool (*open_audio_channel)(audio_protocol_t *protocol);
    void (*close_audio_channel)(audio_protocol_t *protocol);
    bool (*is_channel_open)(audio_protocol_t *protocol);
    
    // 数据发送
    bool (*send_audio)(audio_protocol_t *protocol, const audio_packet_t *packet);
    bool (*send_json)(audio_protocol_t *protocol, const char *json_message);
    
    // 高级控制
    bool (*send_hello)(audio_protocol_t *protocol);
    bool (*send_goodbye)(audio_protocol_t *protocol);
    bool (*send_start_listening)(audio_protocol_t *protocol, listening_mode_t mode);
    bool (*send_stop_listening)(audio_protocol_t *protocol);
    bool (*send_wakeword_detected)(audio_protocol_t *protocol, const char *wakeword);
    bool (*send_abort_speaking)(audio_protocol_t *protocol, abort_reason_t reason);
    bool (*send_mcp_message)(audio_protocol_t *protocol, const char *mcp_payload);
    
    // 状态查询
    bool (*is_connected)(audio_protocol_t *protocol);
    const char *(*get_session_id)(audio_protocol_t *protocol);
    const char *(*get_status)(audio_protocol_t *protocol);
    const char *(*get_last_error)(audio_protocol_t *protocol);
    
    // 事件循环
    void (*poll)(audio_protocol_t *protocol, int timeout_ms);
} audio_protocol_ops_t;

// ==================== 内部协议结构 ====================

typedef struct audio_protocol_internal {
    audio_protocol_ops_t *ops;  //函数表
    void *impl_data;  // 协议实现的具体数据
} audio_protocol_internal_t;

// ==================== 协议操作函数表声明 ====================

extern audio_protocol_ops_t mqtt_protocol_ops;
extern audio_protocol_ops_t websocket_protocol_ops;

#ifdef __cplusplus
}
#endif

#endif // AUDIO_PROTOCOL_INTERNAL_H