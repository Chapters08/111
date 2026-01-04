#ifndef AUDIO_COMMON_H
#define AUDIO_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==================== 日志系统 ====================

typedef enum {
    LOG_LEVEL_ERROR = 0,
    LOG_LEVEL_WARN,
    LOG_LEVEL_INFO,
    LOG_LEVEL_DEBUG,
    LOG_LEVEL_TRACE
} log_level_t;

void _audio_log_impl(log_level_t level, const char *file, int line,
                    const char *func, const char *fmt, ...);

#define AUDIO_LOG(level, ...) \
    _audio_log_impl(level, __FILE__, __LINE__, __func__, __VA_ARGS__)

#define AUDIO_ERROR(...)   AUDIO_LOG(LOG_LEVEL_ERROR, __VA_ARGS__)
#define AUDIO_WARN(...)    AUDIO_LOG(LOG_LEVEL_WARN, __VA_ARGS__)
#define AUDIO_INFO(...)    AUDIO_LOG(LOG_LEVEL_INFO, __VA_ARGS__)
#define AUDIO_DEBUG(...)   AUDIO_LOG(LOG_LEVEL_DEBUG, __VA_ARGS__)
#define AUDIO_TRACE(...)   AUDIO_LOG(LOG_LEVEL_TRACE, __VA_ARGS__)

void audio_log_set_level(log_level_t level);

// ==================== 错误码 ====================

typedef enum {
    AUDIO_OK = 0,
    AUDIO_ERR_NETWORK,
    AUDIO_ERR_TIMEOUT,
    AUDIO_ERR_AUTH,
    AUDIO_ERR_PROTOCOL,
    AUDIO_ERR_MEMORY,
    AUDIO_ERR_PARAM,
    AUDIO_ERR_STATE,
    AUDIO_ERR_ENCRYPT,
    AUDIO_ERR_DECRYPT,
    AUDIO_ERR_NOT_READY,
    AUDIO_ERR_OPERATION,
    AUDIO_ERR_UNKNOWN
} audio_error_t;

const char *audio_error_to_string(audio_error_t error);

// ==================== 通用类型 ====================

typedef uint64_t audio_timestamp_t;

audio_timestamp_t audio_get_timestamp_ms(void);
void audio_sleep_ms(uint32_t ms);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_COMMON_H