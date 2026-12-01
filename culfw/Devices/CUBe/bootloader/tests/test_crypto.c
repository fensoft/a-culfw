#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../recovery_crypto.h"
#include "signature_vectors.h"
static void check(const uint8_t *digest, const char *hex) {
  char result[65];
  for (int i=0;i<32;i++) sprintf(result+2*i,"%02x",digest[i]);
  assert(strcmp(result,hex)==0);
}
int main(void) {
  rec_sha256 s; uint8_t digest[32];
  rec_sha_init(&s); rec_sha_update(&s,"abc",3); rec_sha_final(&s,digest);
  check(digest,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  rec_sha_init(&s); rec_sha_final(&s,digest);
  check(digest,"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  rec_sha_init(&s);
  for(int i=0;i<1000;i++) rec_sha_update(&s,"a",1);
  rec_sha_final(&s,digest);
  check(digest,"41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
  puts("SHA256 vectors OK");
  assert(rec_signature_verify(test_public_key,test_abc_digest,test_abc_signature));
  /* Exercise complete point addition: Q = G and Q = -G are valid keys. */
  assert(rec_signature_verify(test_generator_public_key,test_abc_digest,test_generator_signature));
  assert(rec_signature_verify(test_negative_generator_public_key,test_abc_digest,test_negative_generator_signature));
  uint8_t signature[64], public_key[64], bad_digest[32];
  memcpy(signature,test_abc_signature,64); signature[0]^=1;
  assert(!rec_signature_verify(test_public_key,test_abc_digest,signature));
  memcpy(bad_digest,test_abc_digest,32); bad_digest[0]^=1;
  assert(!rec_signature_verify(test_public_key,bad_digest,test_abc_signature));
  memset(public_key,0,64);
  assert(!rec_signature_verify(public_key,test_abc_digest,test_abc_signature));
  memcpy(public_key,test_public_key,64); public_key[0]^=1;
  assert(!rec_signature_verify(public_key,test_abc_digest,test_abc_signature));
  memset(signature,0,64);
  assert(!rec_signature_verify(test_public_key,test_abc_digest,signature));
  memset(signature,255,64);
  assert(!rec_signature_verify(test_public_key,test_abc_digest,signature));
  for(unsigned side=0;side<2;side++) {
    memcpy(signature,test_abc_signature,64); memset(signature+32*side,0,32);
    assert(!rec_signature_verify(test_public_key,test_abc_digest,signature));
    memcpy(signature,test_abc_signature,64); memset(signature+32*side,255,32);
    assert(!rec_signature_verify(test_public_key,test_abc_digest,signature));
  }
  puts("P-256 signatures, digest binding, invalid public points and scalar ranges OK");
}
