#include "session_manager.h"
#include "audio_common.h"
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <stdio.h>

// ==================== 内部工具函数 ====================

// 生成随机十六进制字符
static char random_hex_char(void) {
    static const char hex_chars[] = "0123456789ABCDEF";
    return hex_chars[rand() % 16];
}

// 生成随机十六进制字符串
static void generate_random_hex(char *buffer, size_t length) {
    for (size_t i = 0; i < length; i++) {
        buffer[i] = random_hex_char();
    }
    buffer[length] = '\0';
}

// 初始化会话
void session_init(session_t *session, const char *device_id) {
    if (session == NULL) {
        AUDIO_ERROR("会话指针为NULL");
        return;
    }
    
    memset(session, 0, sizeof(session_t));
    
    // 设置设备ID
    if (device_id != NULL) {
        strncpy(session->device_id, device_id, sizeof(session->device_id) - 1);
        session->device_id[sizeof(session->device_id) - 1] = '\0';
    } else {
        strcpy(session->device_id, "unknown_device");
    }
    
    // 生成初始会话ID
    session_generate_id(session);
    
    // 设置默认音频参数
    session->server_sample_rate = 24000;
    session->server_frame_duration_ms = 60;
    
    // 初始化加密上下文
    memset(&session->encrypt_ctx, 0, sizeof(audio_encrypt_ctx_t));
    
    // 初始化活动时间
    session->last_activity_time = time(NULL);
    
    // 初始化统计信息
    session->total_packets_sent = 0;
    session->total_packets_received = 0;
    session->error_count = 0;
    
    AUDIO_INFO("会话初始化完成, 设备ID: %s, 会话ID: %s", 
              session->device_id, session->session_id);
}


// 清理会话
void session_cleanup(session_t *session) {
    if (session == NULL) {
        return;
    }
    
    AUDIO_DEBUG("清理会话: %s", session->session_id);
    
    // 清理加密上下文
    audio_encrypt_cleanup(&session->encrypt_ctx);
    
    // 清空敏感数据
    memset(session->session_id, 0, sizeof(session->session_id));
    memset(session->device_id, 0, sizeof(session->device_id));
    memset(session->udp_server, 0, sizeof(session->udp_server));
    memset(&session->encrypt_ctx, 0, sizeof(audio_encrypt_ctx_t));
    
    // 重置统计信息
    session->total_packets_sent = 0;
    session->total_packets_received = 0;
    session->error_count = 0;
    
    AUDIO_INFO("会话清理完成");
}

// 生成会话ID
void session_generate_id(session_t *session) {
    if (session == NULL) {
        return;
    }
    
    // 生成基于时间和随机数的会话ID
    time_t now = time(NULL);
    unsigned int rand_num = rand();
    
    snprintf(session->session_id, sizeof(session->session_id),
             "%lx-%08x-%08x",
             (unsigned long)now,
             rand_num,
             (unsigned int)(now ^ rand_num));
    
    AUDIO_DEBUG("生成新会话ID: %s", session->session_id);
}


// 更新活动时间
void session_update_activity(session_t *session) {
    if (session == NULL) {
        return;
    }
    
    session->last_activity_time = time(NULL);
}

// 检查会话是否超时
bool session_is_timeout(const session_t *session, int timeout_seconds) {
    if (session == NULL) {
        return true;
    }
    
    time_t now = time(NULL);
    time_t elapsed = now - session->last_activity_time;
    
    if (elapsed > timeout_seconds) {
        AUDIO_WARN("会话超时: %ld秒未活动 (会话ID: %s)", 
                  elapsed, session->session_id);
        return true;
    }
    
    return false;
}

// 验证会话ID
bool session_validate_id(const session_t *session, const char *session_id) {
    if (session == NULL || session_id == NULL) {
        return false;
    }
    
    bool valid = (strcmp(session->session_id, session_id) == 0);
    
    if (!valid) {
        AUDIO_WARN("会话ID验证失败: 期望=%s, 实际=%s", 
                  session->session_id, session_id);
    } else {
        AUDIO_DEBUG("会话ID验证成功: %s", session_id);
    }
    
    return valid;
}

// 复制会话状态
bool session_copy(session_t *dest, const session_t *src) {
    if (dest == NULL || src == NULL) {
        AUDIO_ERROR("复制会话失败: dest=%p, src=%p", dest, src);
        return false;
    }
    
    // 复制基本数据
    memcpy(dest, src, sizeof(session_t));
    
    // 注意：加密上下文需要特殊处理
    // 这里只是浅复制，实际使用时可能需要重新初始化加密
    dest->encrypt_ctx = src->encrypt_ctx;
    
    AUDIO_DEBUG("复制会话: 从 %s 到新会话", src->session_id);
    return true;
}

// 获取会话状态字符串
const char *session_get_status_string(session_t *session) {
    if (session == NULL) return "NULL";
    
    static char status[256];
    time_t now = time(NULL);
    time_t idle_time = now - session->last_activity_time;
    
    snprintf(status, sizeof(status),
            "会话ID: %s, "
            "空闲时间: %ld秒, "
            "UDP服务器: %s:%d",
            session->session_id,
            idle_time,
            session->udp_server,
            session->udp_port);
    
    return status;
}

// 设置UDP服务器信息
void session_set_udp_server(session_t *session,
                           const char *server,
                           int port) {
    if (session == NULL || server == NULL) {
        AUDIO_ERROR("无效参数: session=%p, server=%p", session, server);
        return;
    }
    
    if (port <= 0 || port > 65535) {
        AUDIO_ERROR("无效的端口号: %d", port);
        return;
    }
    
    strncpy(session->udp_server, server, sizeof(session->udp_server) - 1);
    session->udp_server[sizeof(session->udp_server) - 1] = '\0';
    session->udp_port = port;
    
    AUDIO_INFO("设置UDP服务器: %s:%d (会话ID: %s)", 
              server, port, session->session_id);
}

// 获取音频参数
void session_get_status_string(const session_t *session,
                              char *buffer,
                              size_t buffer_size) {
    if (session == NULL || buffer == NULL || buffer_size == 0) {
        if (buffer && buffer_size > 0) {
            buffer[0] = '\0';
        }
        return;
    }
    
    time_t now = time(NULL);
    time_t idle_time = now - session->last_activity_time;
    
    snprintf(buffer, buffer_size,
             "会话状态:\n"
             "  会话ID: %s\n"
             "  设备ID: %s\n"
             "  音频参数: %dHz/%dms\n"
             "  UDP服务器: %s:%d\n"
             "  加密状态: %s\n"
             "  序列号: 本地=%u, 远程=%u\n"
             "  统计: 发送=%u, 接收=%u, 错误=%u\n"
             "  空闲时间: %ld秒",
             session->session_id,
             session->device_id,
             session->server_sample_rate,
             session->server_frame_duration_ms,
             session->udp_server,
             session->udp_port,
             session->encrypt_ctx.aes_ctx ? "已初始化" : "未初始化",
             session->encrypt_ctx.local_sequence,
             session->encrypt_ctx.remote_sequence,
             session->total_packets_sent,
             session->total_packets_received,
             session->error_count,
             idle_time);
}

// 设置音频参数
void session_set_audio_params(session_t *session,
                             int sample_rate,
                             int frame_duration_ms) {
    if (session == NULL) {
        return;
    }
    
    if (sample_rate <= 0 || frame_duration_ms <= 0) {
        AUDIO_ERROR("无效的音频参数: 采样率=%d, 帧时长=%d", 
                   sample_rate, frame_duration_ms);
        return;
    }
    
    session->server_sample_rate = sample_rate;
    session->server_frame_duration_ms = frame_duration_ms;
    
    AUDIO_DEBUG("设置音频参数: 采样率=%dHz, 帧时长=%dms (会话ID: %s)", 
               sample_rate, frame_duration_ms, session->session_id);
}

// 新增工具函数
void session_increment_packets_sent(session_t *session) {
    if (session) {
        session->total_packets_sent++;
        session_update_activity(session);
    }
}

void session_increment_packets_received(session_t *session) {
    if (session) {
        session->total_packets_received++;
        session_update_activity(session);
    }
}

void session_increment_error_count(session_t *session) {
    if (session) {
        session->error_count++;
        AUDIO_WARN("会话错误计数增加: %u (会话ID: %s)", 
                  session->error_count, session->session_id);
    }
}

void session_reset_statistics(session_t *session) {
    if (session) {
        session->total_packets_sent = 0;
        session->total_packets_received = 0;
        session->error_count = 0;
        AUDIO_INFO("重置会话统计信息 (会话ID: %s)", session->session_id);
    }
}

const char *session_get_id(const session_t *session) {
    return session ? session->session_id : "";
}

int session_get_sample_rate(const session_t *session) {
    return session ? session->server_sample_rate : 0;
}

int session_get_frame_duration(const session_t *session) {
    return session ? session->server_frame_duration_ms : 0;
}

const char *session_get_udp_server(const session_t *session) {
    return session ? session->udp_server : "";
}

int session_get_udp_port(const session_t *session) {
    return session ? session->udp_port : 0;
}

audio_encrypt_ctx_t *session_get_encrypt_ctx(session_t *session) {
    return session ? &session->encrypt_ctx : NULL;
}

uint32_t session_get_local_sequence(const session_t *session) {
    return session ? session->encrypt_ctx.local_sequence : 0;
}

uint32_t session_get_remote_sequence(const session_t *session) {
    return session ? session->encrypt_ctx.remote_sequence : 0;
}

void session_set_local_sequence(session_t *session, uint32_t sequence) {
    if (session) {
        session->encrypt_ctx.local_sequence = sequence;
    }
}

void session_set_remote_sequence(session_t *session, uint32_t sequence) {
    if (session) {
        session->encrypt_ctx.remote_sequence = sequence;
    }
}

bool session_is_encryption_ready(const session_t *session) {
    return session && session->encrypt_ctx.aes_ctx != NULL;
}

time_t session_get_last_activity(const session_t *session) {
    return session ? session->last_activity_time : 0;
}

uint32_t session_get_packets_sent(const session_t *session) {
    return session ? session->total_packets_sent : 0;
}

uint32_t session_get_packets_received(const session_t *session) {
    return session ? session->total_packets_received : 0;
}

uint32_t session_get_error_count(const session_t *session) {
    return session ? session->error_count : 0;
}

void session_set_user_data(session_t *session, void *user_data) {
    if (session) {
        session->user_data = user_data;
    }
}

void *session_get_user_data(const session_t *session) {
    return session ? session->user_data : NULL;
}