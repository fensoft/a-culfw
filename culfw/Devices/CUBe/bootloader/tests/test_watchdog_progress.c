#include <assert.h>
#include <stdint.h>
static unsigned watchdog_feeds,watchdog_configurations;
void cube_test_watchdog_control(uint32_t value) {
  assert(value==0xa5000001u); ++watchdog_feeds;
}
void cube_test_watchdog_mode(uint32_t value) {
  (void)value; ++watchdog_configurations;
}
#define main recovery_test_main
/* The reused test's main relies on C99's implicit return 0 for main. Its
 * renamed result is intentionally ignored below, without changing that test. */
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"
#endif
#include "test_recovery.c"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#undef main
int main(int argc,char **argv) {
  recovery_test_main(argc,argv);
  assert(watchdog_feeds>1000);
  assert(watchdog_configurations==0);
  watchdog_feeds=0;
  assert(rec_signature_verify(test_public_key,test_abc_digest,test_abc_signature));
  /* Not merely the wrapper's before/after feed: scalar work must progress. */
  assert(watchdog_feeds>=250);
  assert(watchdog_configurations==0);
  return 0;
}
