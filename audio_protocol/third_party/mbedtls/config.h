// third_party/mbedtls/include/mbedtls/config_hi3516.h
/*
 * MbedTLS配置 for hi3516cv610 - 音频传输专用
 * 只启用必要的功能，最小化资源占用
 */

#ifndef MBEDTLS_CONFIG_HI3516_H
#define MBEDTLS_CONFIG_HI3516_H

// ==================== 系统配置 ====================
#define MBEDTLS_HAVE_ASM
#define MBEDTLS_HAVE_TIME
#define MBEDTLS_HAVE_TIME_DATE
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_FPRINTF_ALT
#define MBEDTLS_PLATFORM_PRINTF_ALT
#define MBEDTLS_PLATFORM_SNPRINTF_ALT

// ==================== 数学库配置 ====================
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_NO_DEFAULT_ENTROPY_SOURCES
#define MBEDTLS_ENTROPY_C
#define MBEDTLS_CTR_DRBG_C

// ==================== 对称加密配置 ====================
// 只启用AES（本项目只需要AES-CTR）
#define MBEDTLS_AES_C
#define MBEDTLS_AES_ROM_TABLES          // 使用ROM中的S盒，节省RAM
#define MBEDTLS_AES_FEWER_TABLES        // 使用更少的表，节省空间

// 禁用不需要的对称加密算法
#undef MBEDTLS_ARC4_C
#undef MBEDTLS_BLOWFISH_C
#undef MBEDTLS_CAMELLIA_C
#undef MBEDTLS_DES_C
#undef MBEDTLS_GCM_C           // 注意：如果不需要GCM可以禁用
#undef MBEDTLS_NIST_KW_C
#undef MBEDTLS_CHACHA20_C
#undef MBEDTLS_CHACHAPOLY_C
#undef MBEDTLS_POLY1305_C

// ==================== 非对称加密配置 ====================
// 本项目不需要非对称加密，全部禁用
#undef MBEDTLS_RSA_C
#undef MBEDTLS_DHM_C
#undef MBEDTLS_ECDH_C
#undef MBEDTLS_ECDSA_C
#undef MBEDTLS_ECP_C
#undef MBEDTLS_PKCS1_V15
#undef MBEDTLS_PKCS1_V21

// ==================== 哈希算法配置 ====================
// 禁用所有哈希（AES-CTR不需要哈希）
#undef MBEDTLS_MD5_C
#undef MBEDTLS_RIPEMD160_C
#undef MBEDTLS_SHA1_C
#undef MBEDTLS_SHA256_C
#undef MBEDTLS_SHA512_C
#undef MBEDTLS_SHA3_C

// ==================== SSL/TLS配置 ====================
// 禁用所有SSL/TLS（本项目不需要）
#undef MBEDTLS_SSL_CACHE_C
#undef MBEDTLS_SSL_COOKIE_C
#undef MBEDTLS_SSL_TICKET_C
#undef MBEDTLS_SSL_CLI_C
#undef MBEDTLS_SSL_SRV_C
#undef MBEDTLS_SSL_TLS_C

// ==================== X.509配置 ====================
// 禁用X.509证书支持
#undef MBEDTLS_X509_USE_C
#undef MBEDTLS_X509_CREATE_C
#undef MBEDTLS_X509_CRT_PARSE_C
#undef MBEDTLS_X509_CRL_PARSE_C
#undef MBEDTLS_X509_CSR_PARSE_C
#undef MBEDTLS_X509_CSR_WRITE_C

// ==================== 其他功能配置 ====================
// 禁用调试功能
#undef MBEDTLS_DEBUG_C

// 禁用错误字符串（节省空间）
#undef MBEDTLS_ERROR_C

// 禁用版本检查
#undef MBEDTLS_VERSION_C

// 禁用自检
#undef MBEDTLS_SELF_TEST

// 内存分配使用标准库
#define MBEDTLS_PLATFORM_STD_CALLOC calloc
#define MBEDTLS_PLATFORM_STD_FREE   free
#define MBEDTLS_PLATFORM_STD_MALLOC malloc
#define MBEDTLS_PLATFORM_STD_REALLOC realloc

// 平台函数
#define MBEDTLS_PLATFORM_STD_EXIT   exit
#define MBEDTLS_PLATFORM_STD_FPRINTF fprintf
#define MBEDTLS_PLATFORM_STD_PRINTF  printf
#define MBEDTLS_PLATFORM_STD_SNPRINTF snprintf

// 启用CBC和CTR模式
#define MBEDTLS_CIPHER_MODE_CBC
#define MBEDTLS_CIPHER_MODE_CTR

// 密钥长度（AES-128足够）
#define MBEDTLS_AES_ONLY_128_BIT_KEY_LENGTH

// 优化配置
#define MBEDTLS_AESNI_C            // 如果有AES-NI指令集
#undef MBEDTLS_AES_ALT            // 不使用硬件加速
#undef MBEDTLS_PADLOCK_C

#endif /* MBEDTLS_CONFIG_HI3516_H */