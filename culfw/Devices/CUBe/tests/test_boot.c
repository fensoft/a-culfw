/* Exercise boot requests without accessing the SAM7 peripherals. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <setjmp.h>
#define HAS_SAMBA_BOOT
#define HAS_USB
#define BOARD_MCK 48000000
#define AT91C_ISRAM (&ram_marker)
#define AT91C_RSTC_PROCRST 1u
#define AT91C_RSTC_PERRST 4u
#define AT91C_RSTC_EXTRST 8u
static jmp_buf reset_target;
static unsigned char ram_marker;
static unsigned int clears, initialized, disconnected, delays, errors;
static unsigned char clear_error, still_set;
typedef struct { uint32_t RSTC_RCR; } reset_registers;
static reset_registers *reset_controller(void) { longjmp(reset_target, 1); return NULL; }
#define AT91C_BASE_RSTC reset_controller()
static void FLASHD_Initialize(unsigned int clock) { assert(clock == BOARD_MCK); ++initialized; }
static unsigned char FLASHD_ClearGPNVM(unsigned char bit) { assert(bit == 2); ++clears; return clear_error; }
static unsigned char FLASHD_IsGPNVMSet(unsigned char bit) { assert(bit == 2); return still_set; }
static void USBD_Disconnect(void) { ++disconnected; }
static void my_delay_ms(unsigned int ms) { assert(ms == 250); ++delays; }
#define PSTR(s) (s)
#define DS_P(s) do { (void)(s); ++errors; } while (0)
static void boot(uint8_t bl) {
#include "../../../clib/sam7_boot.inc"
}
static void request(uint8_t mode, int expect_reset) {
  clears = initialized = disconnected = delays = errors = 0;
  ram_marker = 0x55;
  int reset = setjmp(reset_target);
  if (!reset) boot(mode);
  assert(!!reset == expect_reset);
  assert(disconnected == (unsigned int)expect_reset);
  assert(delays == (expect_reset ? 4u : 0u));
}
int main(void) {
  request(0, 1); assert(ram_marker == 0x55 && clears == 0);
  request(1, 1); assert(ram_marker == 0xaa && clears == 0);
  request(2, 1); assert(ram_marker == 0 && clears == 1 && initialized == 1 && errors == 0);
  clear_error = 1;
  request(2, 0); assert(ram_marker == 0x55 && errors == 1);
  clear_error = 0; still_set = 1;
  request(2, 0); assert(ram_marker == 0x55 && errors == 1);
  puts("SAM7 normal/custom/ROM boot selection and failed ROM selection OK");
  return 0;
}
