#ifndef AUDIO_ENCRYPT_H
#define AUDIO_ENCRYPT_H

#include "audio_common.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// 加密上下文
typedef struct {
    void *aes_ctx;     // AES上下文
    uint8_t aes_nonce[16];          // AES nonce
    uint32_t local_sequence;        // 本地序列号
    uint32_t remote_sequence;       // 远程序列号
} audio_encrypt_ctx_t;

/**
 * 初始化加密上下文
 * @param ctx 加密上下文
 * @param key_hex 密钥（十六进制字符串）
 * @param nonce_hex nonce（十六进制字符串）
 * @return 成功返回AUDIO_OK
 */
audio_error_t audio_encrypt_init(audio_encrypt_ctx_t *ctx,
                                const char *key_hex,
                                const char *nonce_hex);

/**
 * 清理加密上下文
 * @param ctx 加密上下文
 */
void audio_encrypt_cleanup(audio_encrypt_ctx_t *ctx);

/**
 * 加密音频数据
 * @param ctx 加密上下文
 * @param plaintext 明文数据
 * @param plaintext_len 明文长度
 * @param timestamp 时间戳
 * @param ciphertext 输出密文缓冲区
 * @param ciphertext_size 密文缓冲区大小
 * @return 成功返回加密后数据长度，失败返回0
 */
size_t audio_encrypt_data(audio_encrypt_ctx_t *ctx,
                         const uint8_t *plaintext,
                         size_t plaintext_len,
                         uint32_t timestamp,
                         uint8_t *ciphertext,
                         size_t ciphertext_size);

/**
 * 解密音频数据
 * @param ctx 加密上下文
 * @param ciphertext 密文数据
 * @param ciphertext_len 密文长度
 * @param timestamp 输出时间戳
 * @param sequence 输出序列号
 * @param plaintext 输出明文缓冲区
 * @param plaintext_size 明文缓冲区大小
 * @return 成功返回解密后数据长度，失败返回0
 */
size_t audio_decrypt_data(audio_encrypt_ctx_t *ctx,
                         const uint8_t *ciphertext,
                         size_t ciphertext_len,
                         uint32_t *timestamp,
                         uint32_t *sequence,
                         uint8_t *plaintext,
                         size_t plaintext_size);

/**
 * 生成随机密钥和nonce
 * @param key_hex 输出密钥缓冲区（至少33字节）
 * @param nonce_hex 输出nonce缓冲区（至少33字节）
 */
void audio_encrypt_generate_random_key(char *key_hex, char *nonce_hex);

#ifdef __cplusplus
}
#endif

#endif // AUDIO_ENCRYPT_H