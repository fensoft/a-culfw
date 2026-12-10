/* Optional CUBe investigation hooks. No heap, persistence or recovery action. */
#ifndef CUBE_DIAG_H
#define CUBE_DIAG_H
#include "cube_diagnostics_config.h"
#define CUBE_DIAG_PATTERN 0xa55ac33c
#define CUBE_DIAG_SEAL 0x43524432
#define CUBE_DIAG_IRQ_OFFSET 272
#define CUBE_DIAG_TCP_SLOTS 10
#ifndef __ASSEMBLY__
#include <stdint.h>
#ifdef CUBE_RADIO_DIAGNOSTICS
enum { CUBE_SRC_INTERNAL=0, CUBE_SRC_TCP=1, CUBE_SRC_USB=2, CUBE_SRC_UART=3,
       CUBE_SRC_TTY_UNKNOWN=4 };
enum { CUBE_RF_SET=1, CUBE_RF_CHANGE=2, CUBE_RF_RESTORE=3, CUBE_RF_SAVE=4 };
enum {
  CUBE_CMD_NONE=0, CUBE_CMD_READ=1, CUBE_CMD_SETTINGS=2,
  CUBE_CMD_REPORT_OFF=3, CUBE_CMD_REPORT_SET=4,
  CUBE_CMD_MAX_ON=5, CUBE_CMD_MAX_OFF=6, CUBE_CMD_MAX_SEND=7,
  CUBE_CMD_MAX_CONFIG=8, CUBE_CMD_MAX_HEX=9, CUBE_CMD_MAX_OTHER=10,
  CUBE_CMD_REGISTER_WRITE=11, CUBE_CMD_OTHER=12
};
typedef struct {
  uint32_t tick, pc;
  uint8_t event, a;
  uint16_t b;
  uint8_t origin, source, cmd, conn;
} cube_diag_event_t;
typedef struct {
  cube_diag_event_t events[8];
  cube_diag_event_t frozen[8];
  uint32_t loops, loop_start, max_loop, phase_tick;
  uint32_t irq, usb_irq, reset;
  uint32_t command_context, off_since, freeze_tick;
  uint8_t tcp_sessions[CUBE_DIAG_TCP_SLOTS];
  uint8_t seq, count, phase, reserved;
  uint8_t frozen_seq, frozen_count, latch_state, generation;
  uint8_t tty_usb_seen, tty_uart_seen;
} cube_diag_t;
extern volatile cube_diag_t cube_diag;
extern volatile uint32_t cube_diag_crash[20];
void cube_diag_event(uint8_t event, uint8_t a, uint16_t b);
void cube_diag_mode_event(uint8_t event, uint8_t previous, uint8_t saved,
                          uint8_t mode, uint8_t origin, uint32_t pc);
void cube_diag_mode_poll(uint8_t mode, uint8_t busy);
uint8_t cube_diag_classify(const char *command);
uint32_t cube_diag_command_enter(uint8_t source, uint8_t connection, const char *command);
void cube_diag_command_leave(uint32_t token);
uint8_t cube_diag_tcp_open(uint8_t slot);
void cube_diag_tcp_close(uint8_t slot);
uint8_t cube_diag_tcp_id(uint8_t slot);
void cube_diag_tty_note(uint8_t source);
uint8_t cube_diag_tty_source(void);
void cube_diag_phase(uint8_t phase);
void cube_diag_init(uint32_t reset);
void cube_diag_board_init(uint32_t reset);
void cube_diag_loop_snapshot(void);
void cube_diag_event_snapshot(uint8_t index);
void cube_diag_frozen_snapshot(uint8_t index);
void cube_diag_latch_snapshot(void);
void cube_diag_crash_snapshot(void);
int cube_diag_read_event(uint8_t index, cube_diag_event_t *out);
int cube_diag_read_frozen(uint8_t index, cube_diag_event_t *out);
uint16_t cube_diag_unused(const volatile uint32_t *begin, const volatile uint32_t *end);
uint8_t cube_diag_guard(const volatile uint32_t *begin);
int cube_diag_crash_valid(void);
#define CUBE_EVENT(e,a,b) cube_diag_event((e),(a),(b))
#ifndef CUBE_DIAG_CALLSITE
#define CUBE_DIAG_CALLSITE() ((uint32_t)(uintptr_t)__builtin_extract_return_addr(__builtin_return_address(0)))
#endif
#define CUBE_COMMAND_ENTER(s,c,line) cube_diag_command_enter((s),(c),(line))
#define CUBE_COMMAND_LEAVE(token) cube_diag_command_leave(token)
#define CUBE_TCP_OPEN(slot) ((void)cube_diag_tcp_open(slot))
#define CUBE_TCP_CLOSE(slot) cube_diag_tcp_close(slot)
#define CUBE_TCP_COMMAND(slot,line) cube_diag_command_enter(CUBE_SRC_TCP,cube_diag_tcp_id(slot),(line))
#define CUBE_MODE_POLL(mode,busy) cube_diag_mode_poll((mode),(busy))
#define CUBE_TTY_NOTE(source) cube_diag_tty_note(source)
#define CUBE_PHASE(p) cube_diag_phase(p)
#define CUBE_USB_IRQ() (++cube_diag.usb_irq)
#define CUBE_TIMER_IRQ() (++cube_diag.irq)
#else
#define CUBE_EVENT(e,a,b) ((void)0)
#define CUBE_COMMAND_ENTER(s,c,line) (0u)
#define CUBE_COMMAND_LEAVE(token) ((void)sizeof(token))
#define CUBE_TCP_OPEN(slot) ((void)0)
#define CUBE_TCP_CLOSE(slot) ((void)0)
#define CUBE_TCP_COMMAND(slot,line) (0u)
#define CUBE_MODE_POLL(mode,busy) ((void)0)
#define CUBE_TTY_NOTE(source) ((void)0)
#define CUBE_PHASE(p) ((void)0)
#define CUBE_USB_IRQ() ((void)0)
#define CUBE_TIMER_IRQ() ((void)0)
#endif
#endif
#endif
