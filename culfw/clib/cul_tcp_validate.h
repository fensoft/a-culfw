#ifndef CUL_TCP_VALIDATE_H
#define CUL_TCP_VALIDATE_H

#include <string.h>

/* TCP-only lexical firewall, not authentication. USB retains the original CUL
 * grammar. Validate the ENTIRE terminated line before first-character dispatch:
 * AskSin/MAX and several other handlers interpret unknown tails as radio OFF.
 * The transport must reject embedded NUL, controls and overlong/pipelined input
 * before calling this string API (a NUL cannot be distinguished from its end).
 *
 * Formats below follow CUBe main.c's fntab and its actual handlers. Hex packet
 * bodies are bounded here; protocol checksums/semantics stay with the handler.
 * Bare A/Z and explicit x are OFF spellings; arbitrary garbage is NOT an alias.
 * Credentials and fast-RF ASCII payloads deliberately retain printable text.
 * Future protocols/subcommands need an explicit grammar here, not a fallback.
 * No heap, mutable static storage, hardware calls, or installed configuration.
 */
#define CUL_TCP_COMMAND_MAX 511u

static inline int cul_tcp_hex(const char *s, unsigned n, unsigned lo, unsigned hi)
{
  unsigned i;
  if (n < lo || n > hi || (n & 1u)) return 0;
  for (i = 0; i < n; ++i)
    if (!((s[i] >= '0' && s[i] <= '9') ||
          (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F'))) return 0;
  return 1;
}

static inline int cul_tcp_decimal(const char *s, unsigned n, unsigned max, int zero)
{
  unsigned i, value = 0;
  if (!n || n > 5) return 0;
  for (i = 0; i < n; ++i) {
    if (s[i] < '0' || s[i] > '9') return 0;
    value = value * 10u + (unsigned)(s[i] - '0');
    if (value > max) return 0;
  }
  return zero || value != 0;
}

/* fromhex variable tails accept separators between complete bytes. Do not use
 * for fixed-offset forms (e.g. Cw, W) whose handler advances by raw characters. */
static inline int cul_tcp_hex_payload(const char *s, unsigned n, unsigned lo, unsigned hi)
{
  unsigned i, digits = 0;
  for (i = 0; i < n; ++i) {
    if (s[i] == ' ' || s[i] == ':') {
      if (!digits || (digits & 1u) || i+1 == n) return 0;
    } else {
      if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') ||
            (s[i] >= 'A' && s[i] <= 'F'))) return 0;
      ++digits;
    }
  }
  return digits >= lo && digits <= hi && !(digits & 1u);
}

static inline int cul_tcp_ipv4(const char *s)
{
  unsigned part;
  for (part = 0; part < 4; ++part) {
    unsigned value = 0, digits = 0;
    while (*s >= '0' && *s <= '9') {
      value = value * 10u + (unsigned)(*s++ - '0');
      if (++digits > 3 || value > 255) return 0;
    }
    if (!digits || (part < 3 ? *s++ != '.' : *s != 0)) return 0;
  }
  return 1;
}

static inline int cul_tcp_command_valid_inline(const char *line)
{
  unsigned n = 0, stars = 0, i;
  const char *s = line;
  if (!s) return 0;
  while (s[n]) {
    unsigned char c = (unsigned char)s[n];
    if (n == CUL_TCP_COMMAND_MAX || c < 32 || c > 126) return 0;
    ++n;
  }
  if (!n) return 0;
  /* At most three chained radio selectors, exactly as fntab1..3. Board-global
   * maintenance/settings are not present in secondary radio command tables. */
  while (*s == '*') { ++s; --n; if (++stars > 3 || !n) return 0; }
  if (stars && !strchr("bCFiAZNEGMKLUYRTVWXfhz", *s)) return 0;
  switch (s[0]) {
  case '?': case 'V': case 't': case 'm': return n == 1;
  case 'B':
    /* BFF is an intentional infinite-loop test, never a TCP command. */
    return n == 1 || (n == 3 && s[1] == '0' && s[2] >= '0' && s[2] <= '2');
  case 'e': return n == 1 || (n == 2 && s[1] == 'x');
  case 'C': return cul_tcp_hex(s+1,n-1,2,2) ||
      (n == 6 && s[1] == 'w' && cul_tcp_hex(s+2,n-2,4,4));
  case 'X': case 'x': return n == 1 || cul_tcp_hex(s+1,n-1,2,2);
  case 'l': return cul_tcp_hex(s+1,n-1,2,2);
  case 'R':
    if (n == 2 && (s[1] == 'M' || s[1] == 'P')) return 1;
    if (n == 3 && s[1] == 'i' && strchr("mdangNop",s[2])) return 1;
    return cul_tcp_hex(s+1,n-1,2,4);
  case 'W':
    if (n >= 4 && s[1] == 'i') {
      switch (s[2]) {
      case 'a': case 'n': case 'g': case 'N': return cul_tcp_ipv4(s+3);
      case 'm': return cul_tcp_hex(s+3,n-3,12,12);
      case 'o': return cul_tcp_hex(s+3,n-3,2,2);
      case 'p': return cul_tcp_decimal(s+3,n-3,65535,0);
      case 'd': return n == 4 && (s[3] == '0' || s[3] == '1');
      default: return 0;
      }
    }
    return cul_tcp_hex(s+1,n-1,4,510);
  case 'q':
      if (n == 2 && strchr("dlxgsr",s[1])) return 1;
    if (n == 3 && (s[1] == 'e' || s[1] == 'j') && s[2] >= '0' && s[2] <= '7') return 1;
    if (n == 6 && s[1] == 'h') return cul_tcp_hex(s+2,n-2,4,4);
    if (n == 8 && (s[1] == 'f' || s[1] == 's')) return cul_tcp_hex(s+2,n-2,6,6);
    if (!strcmp(s,"qm") || !strcmp(s,"qmshow") || !strcmp(s,"qmsave")) return 1;
    if (n >= 4 && !strncmp(s,"qmip",4)) return cul_tcp_ipv4(s+4);
    if (n >= 6 && !strncmp(s,"qmport",6)) return cul_tcp_decimal(s+6,n-6,65535,0);
    if (n >= 6 && (!strncmp(s,"qmuser",6) || !strncmp(s,"qmpass",6))) return n <= 102;
    return 0;
  case 'Z':
    if (n == 1) return 1;
    if (n == 2 && (s[1] == 'r' || s[1] == 'x')) return 1;
    if (n == 8 && (s[1] == 'a' || s[1] == 'w')) return cul_tcp_hex(s+2,n-2,6,6);
    return n >= 4 && (s[1] == 's' || s[1] == 'f') && cul_tcp_hex_payload(s+2,n-2,2,58);
  case 'A': case 'E': case 'L':
    if (n == 1 && s[0] == 'A') return 1;
    if (n == 2 && (s[1] == 'r' || s[1] == 'x' || (s[0] == 'A' && s[1] == 'R'))) return 1;
    return n >= 4 && s[1] == 's' && (s[0] == 'L' ? cul_tcp_hex_payload(s+2,n-2,22,22) :
        cul_tcp_hex_payload(s+2,n-2,2,s[0]=='A'?98:58));
  case 'F': return cul_tcp_hex_payload(s+1,n-1,8,10);
  case 'T': return cul_tcp_hex_payload(s+1,n-1,2,10);
  case 'M': return cul_tcp_hex_payload(s+1,n-1,18,18);
  case 'K': return cul_tcp_hex_payload(s+1,n-1,2,22);
  case 'G': return cul_tcp_hex_payload(s+1,n-1,14,32);
  case 'h': return n == 12 && s[1] == 's' && cul_tcp_hex(s+2,n-2,10,10);
  case 'U': return cul_tcp_hex(s+1,n-1,6,6);
  case 'N': return (n == 2 && s[1] == 'x') ||
      (n >= 2 && s[1] == 'r' && (n == 2 || cul_tcp_decimal(s+2,n-2,255,1)));
  case 'b': return n >= 3 && (s[1] == 'r' || s[1] == 's') &&
      ((s[2] == 's' || s[2] == 't') ? (s[1] == 'r' ? n == 3 : cul_tcp_hex(s+3,n-3,2,508)) :
       (n == 3 && s[1] == 'r' && s[2] == 'x'));
  case 'z':
    if (n == 2 && (s[1] == 'x' || s[1] == 'i')) return 1;
    if ((n == 2 || (n == 3 && strchr("149",s[2]))) && (s[1] == 'r' || s[1] == 'm')) return 1;
    if (n == 12 && s[1] == 'i') return cul_tcp_hex(s+2,n-2,10,10);
    return n >= 4 && s[1] == 's' && cul_tcp_hex(s+2,n-2,2,510);
  case 'i':
    if (n == 2 && (s[1] == 'r' || s[1] == 'x')) return 1;
    if (n >= 3 && (s[1] == 't' || s[1] == 'c')) return cul_tcp_decimal(s+2,n-2,65535,1);
    if (s[1] == 'f') return (n == 3 && s[2] == '0') || cul_tcp_hex(s+2,n-2,6,6);
    if (n >= 4 && !strncmp(s,"isr",3)) return cul_tcp_decimal(s+3,n-3,255,1);
    if (n >= 4 && (!strncmp(s,"ish",3) || !strncmp(s,"ise",3))) return cul_tcp_hex(s+3,n-3,2,508);
    if (n >= 3 && s[1] == 's') {
      for (i = 2; i < n; ++i) if (!strchr("012DFdf",s[i])) return 0;
      return 1;
    }
    return 0;
  case 'Y':
    if (n == 2 && s[1] == 'x') return 1;
    if (n == 16 && s[1] == 's') return cul_tcp_hex(s+2,n-2,14,14);
    return n >= 3 && (s[1] == 'r' || s[1] == 't') && cul_tcp_decimal(s+2,n-2,s[1]=='r'?255:65535,1);
  case 'k':
    if (n == 3 && s[1] == 'r' && (s[2] == 'S' || s[2] == 'E')) return 1;
    if (n == 4 && s[1] == 'r' && s[2] == 'S' && (s[3] == '1' || s[3] == '2')) return 1;
    return n == 16 && (s[1] == 't' || s[1] == 's') && cul_tcp_hex(s+2,8,8,8) &&
        cul_tcp_decimal(s+10,5,99999,1) && (s[15] == 'J' || s[15] == 'N');
  case 'f':
    /* fastrf.c deliberately transmits literal ASCII, not hex. */
    return (n == 2 && (s[1] == 'r' || s[1] == 'x')) || (n > 2 && s[1] == 's');
  case 'O':
    if (n == 2 && strchr("ictf",s[1])) return 1;
    if (n == 3 && ((s[1] == 'R' && strchr("mb",s[2])) ||
        (s[1] == 'r' && strchr("bBS",s[2])) || (s[1] == 'H' && s[2] == 'o') ||
        (s[1] == 'C' && strchr("sra",s[2])))) return 1;
    if (n == 5 && s[1] == 'w' && (s[2] == 'b' || s[2] == 'B')) return cul_tcp_hex(s+3,n-3,2,2);
    if (n == 18 && s[1] == 'm') return cul_tcp_hex(s+2,n-2,16,16);
    return n >= 4 && s[1] == 'H' && s[2] == 't' && cul_tcp_decimal(s+3,n-3,65535,1);
  default: return 0;
  }
}
/* Out-of-line entry lets the Cube build the pure parser as Thumb without
 * changing the ARM network/interrupt code or allocating any runtime state. */
int cul_tcp_command_valid(const char *line);
#endif
