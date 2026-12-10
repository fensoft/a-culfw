#ifndef CUBE_RETAINED_H
#define CUBE_RETAINED_H
#define CUBE_RETAINED_ADDRESS 0x20f3b0
#define CUBE_RETAINED_END 0x20f400
#define CUBE_BOOT_GUARD_ADDRESS 0x20f3a4
#define CUBE_RETAINED_HEARTBEAT 0x48425431
#define CUBE_RETAINED_READY 0x52445931
#define CUBE_RETAINED_SEED 0x43524432
#ifndef __ASSEMBLY__
#include <stdint.h>
#ifndef CUBE_RETAINED_RECORD
#define CUBE_RETAINED_RECORD ((volatile uint32_t *)CUBE_RETAINED_ADDRESS)
#endif
#ifndef CUBE_BOOT_GUARD_RECORD
#define CUBE_BOOT_GUARD_RECORD ((volatile uint32_t *)CUBE_BOOT_GUARD_ADDRESS)
#endif
/* Shared with the stackless fault recorder: 19 payload words and seal last. */
static inline uint32_t cube_retained_checksum(const volatile uint32_t *p) {
  uint32_t v=CUBE_RETAINED_SEED; unsigned i;
  for(i=0;i<19;++i) v^=p[i];
  return v;
}
static inline int cube_retained_valid(const volatile uint32_t *p) {
  uint32_t k=p[18];
  if(k!=CUBE_RETAINED_HEARTBEAT && k!=CUBE_RETAINED_READY &&
     !(k>=1 && k<=3 && (p[15]&31)==(k==1?27:23))) return 0;
  return p[19]==cube_retained_checksum(p);
}
static inline void cube_retained_seal(volatile uint32_t *p) {
  p[19]=cube_retained_checksum(p);
}
static inline uint8_t cube_retained_failures(const volatile uint32_t *p,uint32_t reset) {
  uint32_t n=0;
  if (((reset>>8)&7)!=2) return 0;
  if(cube_retained_valid(p) && (p[18]==CUBE_RETAINED_HEARTBEAT || p[18]==CUBE_RETAINED_READY))
    n=(p[9]&1)?0:p[8];
  return n>=255?255:(uint8_t)(n+1);
}
static inline void cube_retained_ready(volatile uint32_t *p,uint32_t boot_id,uint8_t failures) {
  unsigned i; p[19]=0;
  for(i=0;i<19;++i)p[i]=0;
  p[0]=0x43554245u;p[1]=4; /* explicit retained layout/capability ABI */
  p[8]=failures;p[10]=boot_id;p[18]=CUBE_RETAINED_READY;
  cube_retained_seal(p);
}
/* Separate12B guard survives the exception handler's complete80B overwrite.
 * Pre-C helpers use no globals, initialized data, peripheral IO or library. */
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
#endif
