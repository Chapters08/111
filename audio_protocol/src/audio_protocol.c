#include "audio_protocol.h"
#include "audio_protocol_internal.h"
#include "audio_common.h"
#include <stdlib.h>

// 协议操作函数表声明
audio_protocol_ops_t mqtt_protocol_ops;
audio_protocol_ops_t websocket_protocol_ops;



// 创建协议实例
// MQTT协议创建
audio_protocol_t *audio_protocol_create_mqtt_udp(
    const audio_protocol_config_t *base_config,
    const mqtt_config_t *mqtt_config) {
    
    if (base_config == NULL || mqtt_config == NULL) {
        AUDIO_ERROR("参数不能为NULL");
        return NULL;
    }
    
    // 检查协议类型
    if (base_config->protocol_type != PROTOCOL_MQTT_UDP) {
        AUDIO_ERROR("协议类型不匹配，期望MQTT_UDP，实际为%d", 
                   base_config->protocol_type);
        return NULL;
    }
    
    // 使用MQTT协议操作函数表
    return mqtt_protocol_ops.create(base_config, mqtt_config);
}

// WebSocket协议创建
audio_protocol_t *audio_protocol_create_websocket(
    const audio_protocol_config_t *base_config,
    const websocket_config_t *ws_config) {
    
    if (base_config == NULL || ws_config == NULL) {
        AUDIO_ERROR("参数不能为NULL");
        return NULL;
    }
    
    // 检查协议类型
    if (base_config->protocol_type != PROTOCOL_WEBSOCKET) {
        AUDIO_ERROR("协议类型不匹配，期望WEBSOCKET，实际为%d", 
                   base_config->protocol_type);
        return NULL;
    }
    
    // 使用WebSocket协议操作函数表
    return websocket_protocol_ops.create(base_config, ws_config);
}

// 兼容性创建函数
audio_protocol_t *audio_protocol_create(
    const audio_protocol_config_t *base_config,
    const mqtt_config_t *mqtt_config,
    const websocket_config_t *ws_config) {
    
    if (base_config == NULL) {
        AUDIO_ERROR("基础配置不能为NULL");
        return NULL;
    }
    
    switch (base_config->protocol_type) {
        case PROTOCOL_MQTT_UDP:
            if (mqtt_config == NULL) {
                AUDIO_ERROR("MQTT配置不能为NULL");
                return NULL;
            }
            return audio_protocol_create_mqtt_udp(base_config, mqtt_config);
            
        case PROTOCOL_WEBSOCKET:
            if (ws_config == NULL) {
                AUDIO_ERROR("WebSocket配置不能为NULL");
                return NULL;
            }
            return audio_protocol_create_websocket(base_config, ws_config);
            
        default:
            AUDIO_ERROR("不支持的协议类型: %d", base_config->protocol_type);
            return NULL;
    }
}

// 销毁协议实例
void audio_protocol_destroy(audio_protocol_t *protocol) {
    if (protocol == NULL) return;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->destroy) {
        internal->ops->destroy(protocol);
    } else {
        audio_log(LOG_LEVEL_WARN, "协议实例没有销毁函数");
        free(protocol);
    }
}

// 启动协议连接
bool audio_protocol_start(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->start) {
        return internal->ops->start(protocol);
    }
    
    return false;
}

// 停止协议连接
void audio_protocol_stop(audio_protocol_t *protocol) {
    if (protocol == NULL) return;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->stop) {
        internal->ops->stop(protocol);
    }
}

// 打开音频传输通道
bool audio_protocol_open_audio_channel(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->open_audio_channel) {
        return internal->ops->open_audio_channel(protocol);
    }
    
    return false;
}

// 关闭音频传输通道
void audio_protocol_close_audio_channel(audio_protocol_t *protocol) {
    if (protocol == NULL) return;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->close_audio_channel) {
        internal->ops->close_audio_channel(protocol);
    }
}

// 检查音频通道是否已打开
bool audio_protocol_is_channel_open(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->is_channel_open) {
        return internal->ops->is_channel_open(protocol);
    }
    
    return false;
}

// 发送音频数据
bool audio_protocol_send_audio(audio_protocol_t *protocol,
                               const audio_packet_t *packet) {
    if (protocol == NULL || packet == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_audio) {
        return internal->ops->send_audio(protocol, packet);
    }
    
    return false;
}

// 发送JSON消息
bool audio_protocol_send_json(audio_protocol_t *protocol,
                              const char *json_message) {
    if (protocol == NULL || json_message == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_json) {
        return internal->ops->send_json(protocol, json_message);
    }
    
    return false;
}

// 发送hello消息
bool audio_protocol_send_hello(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_hello) {
        return internal->ops->send_hello(protocol);
    }
    
    return false;
}

// 发送goodbye消息
bool audio_protocol_send_goodbye(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_goodbye) {
        return internal->ops->send_goodbye(protocol);
    }
    
    return false;
}

// 发送开始监听消息
bool audio_protocol_send_start_listening(audio_protocol_t *protocol,
                                         listening_mode_t mode) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_start_listening) {
        return internal->ops->send_start_listening(protocol, mode);
    }
    
    return false;
}

// 发送停止监听消息
bool audio_protocol_send_stop_listening(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_stop_listening) {
        return internal->ops->send_stop_listening(protocol);
    }
    
    return false;
}

// 发送唤醒词检测消息
bool audio_protocol_send_wakeword_detected(audio_protocol_t *protocol,
                                           const char *wakeword) {
    if (protocol == NULL || wakeword == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_wakeword_detected) {
        return internal->ops->send_wakeword_detected(protocol, wakeword);
    }
    
    return false;
}

// 发送中断说话消息
bool audio_protocol_send_abort_speaking(audio_protocol_t *protocol,
                                        abort_reason_t reason) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_abort_speaking) {
        return internal->ops->send_abort_speaking(protocol, reason);
    }
    
    return false;
}

// 发送MCP消息
bool audio_protocol_send_mcp_message(audio_protocol_t *protocol,
                                     const char *mcp_payload) {
    if (protocol == NULL || mcp_payload == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->send_mcp_message) {
        return internal->ops->send_mcp_message(protocol, mcp_payload);
    }
    
    return false;
}

// 检查连接状态
bool audio_protocol_is_connected(audio_protocol_t *protocol) {
    if (protocol == NULL) return false;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->is_connected) {
        return internal->ops->is_connected(protocol);
    }
    
    return false;
}

// 获取会话ID
const char *audio_protocol_get_session_id(audio_protocol_t *protocol) {
    if (protocol == NULL) return "";
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->get_session_id) {
        return internal->ops->get_session_id(protocol);
    }
    
    return "";
}

// 获取状态信息
const char *audio_protocol_get_status(audio_protocol_t *protocol) {
    if (protocol == NULL) return "NULL";
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->get_status) {
        return internal->ops->get_status(protocol);
    }
    
    return "未知状态";
}

// 获取最后错误信息
const char *audio_protocol_get_last_error(audio_protocol_t *protocol) {
    if (protocol == NULL) return "NULL";
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->get_last_error) {
        return internal->ops->get_last_error(protocol);
    }
    
    return "未知错误";
}

// 轮询函数
void audio_protocol_poll(audio_protocol_t *protocol, int timeout_ms) {
    if (protocol == NULL) return;
    
    audio_protocol_internal_t *internal = (audio_protocol_internal_t *)protocol;
    
    if (internal->ops && internal->ops->poll) {
        internal->ops->poll(protocol, timeout_ms);
    }
}