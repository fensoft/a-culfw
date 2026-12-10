#include <stdio.h>
#include <string.h>
#include "../../../clib/cul_tcp_validate.h"

static unsigned checks, failures;
static void check(const char *line, int expected)
{
  ++checks;
  if (!!cul_tcp_command_valid(line) != expected) {
    fprintf(stderr, "TCP grammar: expected %d for [%s]\n", expected, line ? line : "NULL");
    ++failures;
  }
}

int main(void)
{
  static const char *valid[] = {
    "?", "V", "t", "m", "B", "B00", "B01", "B02", "e", "ex",
    "Rim", "Rid", "Ria", "Rin", "Rig", "RiN", "Rio", "Rip", "RM", "RP",
    "R00", "R0123", "W0012", "W01020304", "Wid1", "Wia192.0.2.7",
    "Win255.255.255.0", "Wig192.0.2.1", "WiN198.51.100.1", "Wip2323",
    "WioFF", "Wim008041ABCDEF", "C35", "C99", "Cw0D21", "X", "X00", "X21",
    "l02", "x09", "x", "qd", "ql", "qx", "qg", "qs", "qr", "qh0F07",
    "qe0", "qe7", "qj0", "qj7", "qf000000", "qs000100",
    "qm", "qmshow", "qmsave", "qmip192.0.2.2", "qmport1883", "qmport65535",
    "qmuser", "qmpass", "qmuserdemo user", "qmpassA: b/@!<>[];=", "qmuserAccept:",
    "Z", "Zr", "Zx", "Za123456", "ZwABCDEF", "Zs0B010440123456ABCDEF0300", "Zf0B010440123456ABCDEF0300",
    "A", "Ar", "AR", "Ax", "As09000000123456ABCDEF", "F12345678", "T01", "T011234", "T12345678",
    "M010203040506070809", "K0102", "G0843E540202040A78DE80F80", "hs1234567890",
    "Er", "Ex", "Es0100", "Lr", "Lx", "Ls0102030405060708090A0B", "Nr1", "Nx", "brs", "brt", "brx",
    "bss0102", "bst0102", "zr", "zm4", "zx", "zi", "zi0102030405", "zs0102",
    "ir", "ix", "if0", "if10B071", "it420", "isr6", "is0F0F0F0F0F0F", "ish01020304",
    "YsAD200AE3A29842", "Yr6", "Yt1240", "Yx", "U123456", "fr", "fx", "fshello world",
    "Oi", "ORm", "ORb", "Oc", "Orb", "OrB", "OrS", "Owb01", "OwBFF", "Om0123456789ABCDEF",
    "OHo", "OHt60", "Ot", "OCs", "OCr", "OCa", "Of", "*C35", "***X21",
    "kt30F96E0110000J", "ksB0F96E0105000N", "krS", "krE", "krS1", "krS2",
    "F12:34:56:78", "T12 34 56 78", "Zs0B 01 04 40 12 34 56 AB CD EF 03 00",
    "As09:00:00:00:12:34:56:AB:CD:EF", "K01 02"
  };
  static const char *invalid[] = {
    "", " ", " V", "V ", "VERSION", "t123", "BFF", "Bff", "Boot", "B01junk", "B03",
    "en", "exit", "eX", "exjunk", "Accept: application/sdp", "From: <sip:demo@example.test>",
    "To: <sip:demo@example.test>", "Max-Forwards: 70", "GET / HTTP/1.0", "OPTIONS sip:demo SIP/2.0",
    "Via: SIP/2.0/TCP example.test", "Host: example.test", "Content-Length: 0", "Call-ID: 50000",
    "CSeq: 42 OPTIONS", "Connection: close", "User-Agent: scanner", "EHLO", "HELP", "QUIT",
    "MAIL FROM:<test@example.test>", "RCPT TO:<test@example.test>", "DATA", "SSH-2.0-scanner",
    "C", "C3", "C35garbage", "Cw0D", "F", "From:", "T", "To:", "M", "Max-Forwards:",
    "Zunknown", "Za", "Zrjunk", "As", "Aunknown", "qe8", "qe00", "qj", "qh",
    "qh0F0700", "qf00000", "qmshowjunk", "qmsavejunk", "qmport0", "qmport65536", "qmport1883junk",
    "qmip999.1.1.1", "qmip1.2.3", "qmip1.2.3.4junk", "Wia1.2.3.999", "Wip99999", "Wim0011",
    "\001V", "V\177", "V\200", "V\nB01", "qmusera\tb", "qmpassa\rb", "****C35", "*e", "*B01"
  };
  unsigned i;
  char long_line[514];
  for (i = 0; i < sizeof(valid)/sizeof(valid[0]); ++i) check(valid[i], 1);
  for (i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) check(invalid[i], 0);
  for (i = 0; i < 8; ++i) {
    char query[] = "qe0";
    query[2] += (char)i; check(query, 1);
    query[1] = 'j'; check(query, 1);
  }
  check(NULL, 0);
  memset(long_line, 'a', sizeof(long_line));
  memcpy(long_line, "qmpass", 6); long_line[103] = 0; check(long_line, 0);
  memset(long_line, 'a', sizeof(long_line)); long_line[513] = 0; check(long_line, 0);
  printf("TCP grammar: %u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
