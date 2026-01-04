#include "audio_encrypt.h"
#include "audio_common.h"
#include "mbedtls/aes.h"
#include "mbedtls/platform.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <arpa/inet.h>

// ==================== 内部类型定义 ====================

// 实际的AES上下文包装
typedef struct {
    mbedtls_aes_context aes_ctx;
    uint8_t key[32];                // 存储密钥用于调试
    uint8_t nonce[16];              // 存储原始nonce
} aes_context_wrapper_t;

// ==================== 工具函数 ====================

// 十六进制字符转换
static uint8_t hex_char_to_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    AUDIO_WARN("无效的十六进制字符: %c (0x%02x)", c, c);
    return 0;
}

// 解码十六进制字符串（仿原DecodeHexString）
static uint8_t *decode_hex_string(const char *hex_str, size_t *out_len) {
    if (hex_str == NULL) {
        AUDIO_ERROR("十六进制字符串为NULL");
        return NULL;
    }
    
    size_t hex_len = strlen(hex_str);
    if (hex_len == 0 || hex_len % 2 != 0) {
        AUDIO_ERROR("无效的十六进制字符串长度: %zu", hex_len);
        return NULL;
    }
    
    size_t byte_len = hex_len / 2;
    uint8_t *bytes = (uint8_t *)malloc(byte_len);
    if (bytes == NULL) {
        AUDIO_ERROR("分配内存失败: %zu 字节", byte_len);
        return NULL;
    }
    
    for (size_t i = 0; i < byte_len; i++) {
        uint8_t high = hex_char_to_value(hex_str[i * 2]);
        uint8_t low = hex_char_to_value(hex_str[i * 2 + 1]);
        bytes[i] = (high << 4) | low;
    }
    
    if (out_len) {
        *out_len = byte_len;
    }
    
    AUDIO_DEBUG("解码十六进制字符串: %s -> %zu 字节", hex_str, byte_len);
    return bytes;
}

// 编码字节为十六进制字符串
static char *encode_hex_string(const uint8_t *bytes, size_t byte_len) {
    if (bytes == NULL || byte_len == 0) {
        return NULL;
    }
    
    char *hex_str = (char *)malloc(byte_len * 2 + 1);
    if (hex_str == NULL) {
        AUDIO_ERROR("分配内存失败: %zu 字节", byte_len * 2 + 1);
        return NULL;
    }
    
    static const char hex_chars[] = "0123456789ABCDEF";
    for (size_t i = 0; i < byte_len; i++) {
        hex_str[i * 2] = hex_chars[(bytes[i] >> 4) & 0x0F];
        hex_str[i * 2 + 1] = hex_chars[bytes[i] & 0x0F];
    }
    hex_str[byte_len * 2] = '\0';
    
    return hex_str;
}



// ==================== 公共接口实现 ====================

audio_error_t audio_encrypt_init(audio_encrypt_ctx_t *ctx,
                                const char *key_hex,
                                const char *nonce_hex) {
    if (ctx == NULL || key_hex == NULL || nonce_hex == NULL) {
        AUDIO_ERROR("无效参数: ctx=%p, key_hex=%p, nonce_hex=%p", 
                   ctx, key_hex, nonce_hex);
        return AUDIO_ERR_PARAM;
    }
    
    // 解码密钥
    size_t key_len;
    uint8_t *key_bytes = decode_hex_string(key_hex, &key_len);
    if (key_bytes == NULL) {
        AUDIO_ERROR("解码密钥失败: %s", key_hex);
        return AUDIO_ERR_DECRYPT;
    }
    
    // 解码nonce
    size_t nonce_len;
    uint8_t *nonce_bytes = decode_hex_string(nonce_hex, &nonce_len);
    if (nonce_bytes == NULL) {
        free(key_bytes);
        AUDIO_ERROR("解码nonce失败: %s", nonce_hex);
        return AUDIO_ERR_DECRYPT;
    }
    
    // 检查长度
    if (key_len != 16 && key_len != 32) {
        free(key_bytes);
        free(nonce_bytes);
        AUDIO_ERROR("不支持的密钥长度: %zu (支持16或32字节)", key_len);
        return AUDIO_ERR_PARAM;
    }
    
    if (nonce_len != 16) {
        free(key_bytes);
        free(nonce_bytes);
        AUDIO_ERROR("不支持的nonce长度: %zu (必须16字节)", nonce_len);
        return AUDIO_ERR_PARAM;
    }
    
    // 分配AES上下文包装器
    aes_context_wrapper_t *wrapper = (aes_context_wrapper_t *)malloc(sizeof(aes_context_wrapper_t));
    if (wrapper == NULL) {
        free(key_bytes);
        free(nonce_bytes);
        AUDIO_ERROR("分配AES上下文失败");
        return AUDIO_ERR_MEMORY;
    }
    
    memset(wrapper, 0, sizeof(aes_context_wrapper_t));
    
    // 保存密钥和nonce
    memcpy(wrapper->key, key_bytes, key_len);
    memcpy(wrapper->nonce, nonce_bytes, nonce_len);
    
    // 初始化mbedtls AES上下文
    mbedtls_aes_init(&wrapper->aes_ctx);
    
    // 设置AES密钥
    int ret = mbedtls_aes_setkey_enc(&wrapper->aes_ctx, key_bytes, key_len * 8);
    if (ret != 0) {
        free(key_bytes);
        free(nonce_bytes);
        free(wrapper);
        AUDIO_ERROR("设置AES密钥失败: %d", ret);
        return AUDIO_ERR_ENCRYPT;
    }
    
    // 保存到加密上下文
    ctx->aes_ctx = wrapper;
    memcpy(ctx->aes_nonce, nonce_bytes, 16);
    ctx->local_sequence = 0;
    ctx->remote_sequence = 0;
    
    // 清理临时内存
    free(key_bytes);
    free(nonce_bytes);
    
    // 记录调试信息
    char *key_str = encode_hex_string(wrapper->key, key_len);
    char *nonce_str = encode_hex_string(wrapper->nonce, 16);
    if (key_str && nonce_str) {
        AUDIO_INFO("加密模块初始化成功: 密钥长度=%zu, 密钥=%s, nonce=%s", 
                  key_len, key_str, nonce_str);
        free(key_str);
        free(nonce_str);
    }
    
    return AUDIO_OK;
}

void audio_encrypt_cleanup(audio_encrypt_ctx_t *ctx) {
    if (ctx == NULL || ctx->aes_ctx == NULL) {
        return;
    }
    
    aes_context_wrapper_t *wrapper = (aes_context_wrapper_t *)ctx->aes_ctx;
    
    // 清理mbedtls AES上下文
    mbedtls_aes_free(&wrapper->aes_ctx);
    
    // 清空敏感数据
    memset(wrapper->key, 0, sizeof(wrapper->key));
    memset(wrapper->nonce, 0, sizeof(wrapper->nonce));
    memset(ctx->aes_nonce, 0, sizeof(ctx->aes_nonce));
    
    // 释放内存
    free(wrapper);
    ctx->aes_ctx = NULL;
    
    // 重置序列号
    ctx->local_sequence = 0;
    ctx->remote_sequence = 0;
    
    AUDIO_INFO("加密模块清理完成");
}

size_t audio_encrypt_data(audio_encrypt_ctx_t *ctx,
                         const uint8_t *plaintext,
                         size_t plaintext_len,
                         uint32_t timestamp,
                         uint8_t *ciphertext,
                         size_t ciphertext_size) {
    if (ctx == NULL || ctx->aes_ctx == NULL || 
        plaintext == NULL || ciphertext == NULL) {
        AUDIO_ERROR("无效参数");
        return 0;
    }
    
    if (plaintext_len == 0) {
        AUDIO_WARN("明文长度为零");
        return 0;
    }
    
    // 检查输出缓冲区大小
    size_t required_size = 16 + plaintext_len; // nonce + 加密数据
    if (ciphertext_size < required_size) {
        AUDIO_ERROR("输出缓冲区太小: %zu < %zu", ciphertext_size, required_size);
        return 0;
    }
    
    aes_context_wrapper_t *wrapper = (aes_context_wrapper_t *)ctx->aes_ctx;
    
    // 准备nonce（仿原设计格式）
    uint8_t nonce[16];
    memcpy(nonce, ctx->aes_nonce, 16);
    
    // 设置数据包长度（大端序）
    *(uint16_t *)&nonce[2] = htons(plaintext_len);
    
    // 设置时间戳（大端序）
    *(uint32_t *)&nonce[8] = htonl(timestamp);
    
    // 设置序列号（大端序）并递增
    ctx->local_sequence++;
    *(uint32_t *)&nonce[12] = htonl(ctx->local_sequence);
    
    // 复制nonce到输出
    memcpy(ciphertext, nonce, 16);
    
    // 执行AES-CTR加密
    size_t nc_off = 0;
    uint8_t stream_block[16] = {0};
    
    int ret = mbedtls_aes_crypt_ctr(&wrapper->aes_ctx,
                                   plaintext_len,
                                   &nc_off,
                                   nonce,
                                   stream_block,
                                   plaintext,
                                   ciphertext + 16);
    
    if (ret != 0) {
        AUDIO_ERROR("AES-CTR加密失败: %d", ret);
        ctx->local_sequence--; // 恢复序列号
        return 0;
    }
    
    AUDIO_DEBUG("加密成功: 序列号=%u, 时间戳=%u, 大小=%zu", 
               ctx->local_sequence, timestamp, plaintext_len);
    
    return required_size;
}

size_t audio_decrypt_data(audio_encrypt_ctx_t *ctx,
                         const uint8_t *ciphertext,
                         size_t ciphertext_len,
                         uint32_t *timestamp,
                         uint32_t *sequence,
                         uint8_t *plaintext,
                         size_t plaintext_size) {
    if (ctx == NULL || ctx->aes_ctx == NULL || 
        ciphertext == NULL || plaintext == NULL) {
        AUDIO_ERROR("无效参数");
        return 0;
    }
    
    // 检查数据包大小
    if (ciphertext_len < 16) {
        AUDIO_ERROR("密文太小: %zu < 16", ciphertext_len);
        return 0;
    }
    
    // 检查数据包类型（仿原设计）
    if (ciphertext[0] != 0x01) {
        AUDIO_WARN("无效的数据包类型: 0x%02x (期望0x01)", ciphertext[0]);
        return 0;
    }
    
    size_t encrypted_size = ciphertext_len - 16;
    if (plaintext_size < encrypted_size) {
        AUDIO_ERROR("明文缓冲区太小: %zu < %zu", plaintext_size, encrypted_size);
        return 0;
    }
    
    aes_context_wrapper_t *wrapper = (aes_context_wrapper_t *)ctx->aes_ctx;
    
    // 提取时间戳和序列号
    uint32_t received_timestamp = ntohl(*(uint32_t *)&ciphertext[8]);
    uint32_t received_sequence = ntohl(*(uint32_t *)&ciphertext[12]);
    
    // 检查序列号
    if (received_sequence <= ctx->remote_sequence) {
        AUDIO_WARN("收到旧的序列号: %u (当前=%u)", 
                  received_sequence, ctx->remote_sequence);
        // 可以选择继续处理或丢弃
    } else if (received_sequence > ctx->remote_sequence + 100) {
        AUDIO_WARN("序列号跳变过大: %u -> %u", 
                  ctx->remote_sequence, received_sequence);
        // 可能是丢包严重，但仍继续处理
    }
    
    // 准备解密
    size_t nc_off = 0;
    uint8_t stream_block[16] = {0};
    uint8_t nonce[16];
    memcpy(nonce, ciphertext, 16); // 使用接收到的nonce
    
    // 执行AES-CTR解密
    int ret = mbedtls_aes_crypt_ctr(&wrapper->aes_ctx,
                                   encrypted_size,
                                   &nc_off,
                                   nonce,
                                   stream_block,
                                   ciphertext + 16, // 加密数据
                                   plaintext);
    
    if (ret != 0) {
        AUDIO_ERROR("AES-CTR解密失败: %d", ret);
        return 0;
    }
    
    // 输出时间戳和序列号
    if (timestamp) {
        *timestamp = received_timestamp;
    }
    
    if (sequence) {
        *sequence = received_sequence;
    }
    
    // 更新远程序列号
    if (received_sequence > ctx->remote_sequence) {
        ctx->remote_sequence = received_sequence;
    }
    
    AUDIO_DEBUG("解密成功: 序列号=%u, 时间戳=%u, 大小=%zu", 
               received_sequence, received_timestamp, encrypted_size);
    
    return encrypted_size;
}

void audio_encrypt_generate_random_key(char *key_hex, char *nonce_hex) {
    if (key_hex == NULL || nonce_hex == NULL) {
        AUDIO_ERROR("输出缓冲区为NULL");
        return;
    }
    
    // 生成随机密钥（16字节 = 128位）
    uint8_t key[16];
    for (int i = 0; i < 16; i++) {
        key[i] = rand() & 0xFF;
    }
    
    // 生成随机nonce（16字节）
    uint8_t nonce[16];
    for (int i = 0; i < 16; i++) {
        nonce[i] = rand() & 0xFF;
    }
    
    // 编码为十六进制字符串
    char *key_str = encode_hex_string(key, 16);
    char *nonce_str = encode_hex_string(nonce, 16);
    
    if (key_str && nonce_str) {
        strcpy(key_hex, key_str);
        strcpy(nonce_hex, nonce_str);
        
        AUDIO_INFO("生成随机密钥: %s, nonce: %s", key_str, nonce_str);
        
        free(key_str);
        free(nonce_str);
    } else {
        key_hex[0] = '\0';
        nonce_hex[0] = '\0';
        AUDIO_ERROR("生成随机密钥失败");
    }
}

// ==================== 新增工具函数 ====================

bool audio_encrypt_is_initialized(const audio_encrypt_ctx_t *ctx) {
    return ctx != NULL && ctx->aes_ctx != NULL;
}

const uint8_t *audio_encrypt_get_nonce(const audio_encrypt_ctx_t *ctx) {
    return ctx ? ctx->aes_nonce : NULL;
}

uint32_t audio_encrypt_get_local_sequence(const audio_encrypt_ctx_t *ctx) {
    return ctx ? ctx->local_sequence : 0;
}

uint32_t audio_encrypt_get_remote_sequence(const audio_encrypt_ctx_t *ctx) {
    return ctx ? ctx->remote_sequence : 0;
}

void audio_encrypt_reset_sequence(audio_encrypt_ctx_t *ctx) {
    if (ctx) {
        ctx->local_sequence = 0;
        ctx->remote_sequence = 0;
        AUDIO_INFO("重置加密序列号");
    }
}

audio_error_t audio_encrypt_change_key(audio_encrypt_ctx_t *ctx,
                                      const char *new_key_hex,
                                      const char *new_nonce_hex) {
    if (ctx == NULL || new_key_hex == NULL || new_nonce_hex == NULL) {
        return AUDIO_ERR_PARAM;
    }
    
    // 保存当前状态
    audio_encrypt_ctx_t old_ctx = *ctx;
    
    // 尝试初始化新密钥
    audio_error_t err = audio_encrypt_init(ctx, new_key_hex, new_nonce_hex);
    if (err != AUDIO_OK) {
        // 恢复旧状态
        *ctx = old_ctx;
        AUDIO_ERROR("更换密钥失败，已恢复原密钥");
        return err;
    }
    
    AUDIO_INFO("成功更换加密密钥");
    return AUDIO_OK;
}

// 验证加密/解密完整性
bool audio_encrypt_self_test(void) {
    AUDIO_INFO("开始加密自检...");
    
    audio_encrypt_ctx_t ctx;
    char key_hex[33], nonce_hex[33];
    
    // 生成测试密钥
    audio_encrypt_generate_random_key(key_hex, nonce_hex);
    
    // 初始化加密
    audio_error_t err = audio_encrypt_init(&ctx, key_hex, nonce_hex);
    if (err != AUDIO_OK) {
        AUDIO_ERROR("加密自检失败: 初始化错误 %d", err);
        return false;
    }
    
    // 测试数据
    const char *test_text = "Hello, AES-CTR Encryption Test!";
    size_t text_len = strlen(test_text);
    uint8_t ciphertext[1024];
    uint8_t decrypted[1024];
    
    // 加密
    size_t encrypted_size = audio_encrypt_data(&ctx, 
                                              (uint8_t *)test_text, text_len,
                                              1234567890, // 测试时间戳
                                              ciphertext, sizeof(ciphertext));
    if (encrypted_size == 0) {
        AUDIO_ERROR("加密自检失败: 加密错误");
        audio_encrypt_cleanup(&ctx);
        return false;
    }
    
    // 解密
    uint32_t timestamp, sequence;
    size_t decrypted_size = audio_decrypt_data(&ctx,
                                              ciphertext, encrypted_size,
                                              &timestamp, &sequence,
                                              decrypted, sizeof(decrypted));
    if (decrypted_size != text_len) {
        AUDIO_ERROR("加密自检失败: 解密大小不匹配 %zu != %zu", 
                   decrypted_size, text_len);
        audio_encrypt_cleanup(&ctx);
        return false;
    }
    
    // 验证数据
    if (memcmp(test_text, decrypted, text_len) != 0) {
        AUDIO_ERROR("加密自检失败: 数据不匹配");
        audio_encrypt_cleanup(&ctx);
        return false;
    }
    
    // 验证时间戳和序列号
    if (timestamp != 1234567890 || sequence != 1) {
        AUDIO_ERROR("加密自检失败: 元数据错误 timestamp=%u, sequence=%u", 
                   timestamp, sequence);
        audio_encrypt_cleanup(&ctx);
        return false;
    }
    
    audio_encrypt_cleanup(&ctx);
    AUDIO_INFO("加密自检通过！");
    return true;
}