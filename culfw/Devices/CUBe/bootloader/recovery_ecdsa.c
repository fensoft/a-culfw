/* Verification only: no signing secret, key generation or RNG is used here. */
#include "recovery_crypto.h"
#define uECC_PLATFORM 0
#define uECC_WORD_SIZE 4
#define uECC_OPTIMIZATION_LEVEL 1
#define uECC_SUPPORTS_secp160r1 0
#define uECC_SUPPORTS_secp192r1 0
#define uECC_SUPPORTS_secp224r1 0
#define uECC_SUPPORTS_secp256r1 1
#define uECC_SUPPORTS_secp256k1 0
#define uECC_SUPPORTS_x25519 0
#define uECC_SUPPORTS_ed25519 0
#define uECC_SUPPORTS_SHA256 0
#define uECC_SUPPORTS_SHA512 0
#define uECC_SUPPORT_COMPRESSED_POINT 0
#define CUBE_ECC_VERIFY_ONLY 1
#include "third_party/micro-ecc/uECC.c"

int rec_signature_verify(const uint8_t public_key[64],const uint8_t digest[32],const uint8_t signature[64]) {
  return uECC_valid_public_key(public_key,uECC_secp256r1()) &&
    uECC_verify(public_key,digest,32,signature,uECC_secp256r1());
}
