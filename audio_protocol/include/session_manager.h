#ifndef SESSION_MANAGER_H
#define SESSION_MANAGER_H

#include "audio_common.h"
#include "audio_encrypt.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// 会话状态
typedef struct {
    char session_id[64];                // 会话ID
    char device_id[64];                 // 设备ID
    
    // 音频参数
    int server_sample_rate;             // 服务器采样率
    int server_frame_duration_ms;       // 服务器帧时长
    
    // 网络配置
    char udp_server[256];               // UDP服务器地址
    int udp_port;                       // UDP服务器端口
    
    // 加密
    audio_encrypt_ctx_t encrypt_ctx;    // 加密上下文
    
    // 状态
    time_t last_activity_time;          // 最后活动时间
    uint32_t total_packets_sent;        // 总发送包数
    uint32_t total_packets_received;    // 总接收包数
    uint32_t error_count;               // 错误计数
    
    // 用户数据
    void *user_data;                    // 用户自定义数据
} session_t;

/**
 * 初始化会话
 * @param session 会话结构体
 * @param device_id 设备ID
 */
void session_init(session_t *session, const char *device_id);

/**
 * 清理会话
 * @param session 会话结构体
 */
void session_cleanup(session_t *session);

/**
 * 生成新的会话ID
 * @param session 会话结构体
 */
void session_generate_id(session_t *session);

/**
 * 更新活动时间
 * @param session 会话结构体
 */
void session_update_activity(session_t *session);

/**
 * 检查会话是否超时
 * @param session 会话结构体
 * @param timeout_seconds 超时时间（秒）
 * @return 超时返回true
 */
bool session_is_timeout(const session_t *session, int timeout_seconds);

/**
 * 设置UDP服务器信息
 * @param session 会话结构体
 * @param server 服务器地址
 * @param port 服务器端口
 */
void session_set_udp_server(session_t *session,
                           const char *server,
                           int port);

/**
 * 设置音频参数
 * @param session 会话结构体
 * @param sample_rate 采样率
 * @param frame_duration_ms 帧时长（毫秒）
 */
void session_set_audio_params(session_t *session,
                             int sample_rate,
                             int frame_duration_ms);

/**
 * 获取会话状态字符串
 * @param session 会话结构体
 * @param buffer 输出缓冲区
 * @param buffer_size 缓冲区大小
 */
void session_get_status_string(const session_t *session,
                              char *buffer,
                              size_t buffer_size);

/**
 * 验证会话ID
 * @param session 会话结构体
 * @param session_id 要验证的会话ID
 * @return 匹配返回true
 */
bool session_validate_id(const session_t *session, const char *session_id);

/**
 * 复制会话（深拷贝）
 * @param dest 目标会话
 * @param src 源会话
 * @return 成功返回true
 */
bool session_copy(session_t *dest, const session_t *src);

#ifdef __cplusplus
}
#endif

#endif // SESSION_MANAGER_H