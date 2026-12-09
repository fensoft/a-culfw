#ifndef CUBE_RETAINED_H
#define CUBE_RETAINED_H
#include <stdint.h>
#define CUBE_BOOT_GUARD_ADDRESS 0x20f3a4
/* Sealed reset counter, safe before C initialization; no telemetry storage. */
static inline int cube_boot_guard_valid(const volatile uint32_t *g) {
  return g[0]==0xb007c071u && g[2]==(g[0]^g[1]^0x4a524e31u);
}
static inline void cube_boot_guard_set(volatile uint32_t *g,uint32_t value) {
  g[2]=0;g[0]=0xb007c071u;g[1]=value;g[2]=g[0]^value^0x4a524e31u;
}
static inline uint8_t cube_boot_guard_enter(volatile uint32_t *g,uint32_t reset) {
  uint32_t type=(reset>>8)&7,n=cube_boot_guard_valid(g)?g[1]:0;
  if(type<2)n=0;
  else if(type==2 || (type==3 && (n&256)))n=(n&255)<255?(n&255)+1:255;
  cube_boot_guard_set(g,n&255);
  return (uint8_t)n;
}
static inline void cube_boot_guard_healthy(volatile uint32_t *g) { cube_boot_guard_set(g,0); }
static inline void cube_boot_guard_reset_pending(volatile uint32_t *g) {
  cube_boot_guard_set(g,(cube_boot_guard_valid(g)?g[1]&255:0)|256);
}
#endif
