#ifndef CUBE_RECOVERY_CRYPTO_H
#define CUBE_RECOVERY_CRYPTO_H
#include <stdint.h>
#include <stddef.h>
typedef struct { uint32_t h[8]; uint64_t bytes; uint8_t block[64]; } rec_sha256;
void rec_sha_init(rec_sha256 *s);
void rec_sha_update(rec_sha256 *s, const void *data, size_t length);
void rec_sha_final(rec_sha256 *s, uint8_t digest[32]);
/* P-256 x||y public point and r||s signature, both in big-endian byte order. */
int rec_signature_verify(const uint8_t public_key[64],const uint8_t digest[32],const uint8_t signature[64]);
#endif
