#include "audio_common.h"
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <string.h>

static log_level_t g_log_level = LOG_LEVEL_INFO;
static FILE *g_log_file = NULL;

void audio_log_set_level(log_level_t level) {
    g_log_level = level;
}

void audio_log_set_file(FILE *file) {
    g_log_file = file;
}

void _audio_log_impl(log_level_t level, const char *file, int line,
                    const char *func, const char *fmt, ...) {
    if (level > g_log_level) {
        return;
    }
    
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", tm);
    
    const char *level_str[] = {
        "ERROR", "WARN", "INFO", "DEBUG", "TRACE"
    };
    
    FILE *output = g_log_file ? g_log_file : stdout;
    
    // 输出日志头
    fprintf(output, "[%s] [%s] [%s:%d %s] ", 
            timestamp, level_str[level], file, line, func);
    
    // 输出日志内容
    va_list args;
    va_start(args, fmt);
    vfprintf(output, fmt, args);
    va_end(args);
    
    fprintf(output, "\n");
    fflush(output);
}

const char *audio_error_to_string(audio_error_t error) {
    static const char *error_strings[] = {
        "成功",
        "网络错误",
        "超时",
        "认证失败",
        "协议错误",
        "内存错误",
        "参数错误",
        "状态错误",
        "加密错误",
        "解密错误",
        "未就绪",
        "操作错误",
        "未知错误"
    };
    
    if (error < 0 || error >= (int)(sizeof(error_strings) / sizeof(error_strings[0]))) {
        return "无效错误码";
    }
    
    return error_strings[error];
}

audio_timestamp_t audio_get_timestamp_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (audio_timestamp_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void audio_sleep_ms(uint32_t ms) {
    struct timespec req = {
        .tv_sec = ms / 1000,
        .tv_nsec = (ms % 1000) * 1000000
    };
    nanosleep(&req, NULL);
}