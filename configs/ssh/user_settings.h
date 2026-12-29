/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user_settings.h
 * @brief wolfSSH 使用 NetX TCP 回调、硬件熵和单线程 wolfCrypt。
 */
#ifndef WCH_SSH_SETTINGS_H
#define WCH_SSH_SETTINGS_H
#define WOLFCRYPT_ONLY
#define SINGLE_THREADED
#define WOLFSSL_WOLFSSH
#define WOLFSSH_USER_IO
#define WOLFSSH_NO_HMAC_SHA2_512
#define NO_WRITEV
#define NO_DEV_RANDOM
#define NO_ERROR_STRINGS
#define NO_WOLFSSL_DIR
#define NO_WOLFSSH_DIR
#define WOLFSSL_NO_SOCK
#define NO_ASN_TIME
#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_MD5
#define NO_SHA
#define NO_DES3
#define NO_RC4
#define NO_PWDBASED
#define NO_PKCS12
#define NO_PKCS8
#define HAVE_ECC
#define ECC_TIMING_RESISTANT
#define WOLFSSL_SP_MATH
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_SMALL
#define WOLFSSL_SP_NO_3072
#define WOLFSSL_SP_NO_2048
#define WOLFSSL_SP_NO_4096
#define WOLFSSL_SP_NO_384
#define WOLFSSL_SP_NO_521
#define WOLFSSL_SHA256_SMALL
#define WOLFSSL_AES_SMALL_TABLES
#define WOLFSSL_AES_COUNTER
#define WOLFSSL_AES_DIRECT
#define NO_AES_CBC
#define HAVE_HASHDRBG
#define DEFAULT_WINDOW_SZ 8192
#define DEFAULT_MAX_PACKET_SZ 4096
#define CUSTOM_RAND_GENERATE_SEED ssh_entropy
extern int ssh_entropy(unsigned char *output, unsigned int size);
#ifndef WCH_SSH_PEER
/* WCH newlib 没有符号链接。本例只使用 SFTP 包接口，文件辅助函数在链接时移除。 */
#define lstat stat
#define NO_CERTS
#define NO_WOLFSSH_SERVER
#define WOLFSSH_SFTP
#else
#define NO_FILESYSTEM
#define NO_WOLFSSH_CLIENT
#endif
#endif
