#ifndef CUL_INPUT_H
#define CUL_INPUT_H
#include <stdint.h>
typedef struct { char line[128]; uint8_t length, dropping; } cul_input_t;
/* Each TCP connection owns its assembler. Never dispatch a truncated line. */
static inline int cul_input_feed(cul_input_t *s, uint8_t c)
{
  if (c == '\r' || c == '\n') {
    if (s->dropping) { s->length = s->dropping = 0; return -1; }
    if (!s->length) return 0;
    s->line[s->length] = 0; s->length = 0; return 1;
  }
  if (c < 32 || c == 127 || s->length == sizeof(s->line) - 1) s->dropping = 1;
  if (!s->dropping) s->line[s->length++] = c;
  return 0;
}
#endif
