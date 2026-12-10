volatile cube_diag_t cube_diag;
volatile uint32_t cube_diag_crash[20] __attribute__((section(".diag_crash"), aligned(4)));
#ifdef CUBE_AUTO_RECOVERY
volatile uint32_t cube_boot_guard[3] __attribute__((section(".diag_guard"), aligned(4)));
#endif
typedef char cube_diag_size_check[(sizeof(cube_diag_t)==316) ? 1 : -1];

static uint8_t cube_diag_source(uint32_t context)
{
  uint8_t depth = context >> 24;
  return ((depth > 15 ? 15 : depth) << 4) | (context & 15);
}
static void cube_diag_record(uint8_t event, uint8_t a, uint16_t b,
                             uint8_t origin, uint32_t pc, uint32_t context)
{
  uint8_t slot = cube_diag.seq & 7;
  cube_diag.events[slot].tick = ticks;
  cube_diag.events[slot].event = event;
  cube_diag.events[slot].a = a;
  cube_diag.events[slot].b = b;
  cube_diag.events[slot].pc = pc;
  cube_diag.events[slot].origin = (origin & 15) | ((cube_diag.phase & 15) << 4);
  cube_diag.events[slot].source = cube_diag_source(context);
  cube_diag.events[slot].cmd = context >> 16;
  cube_diag.events[slot].conn = context >> 8;
  ++cube_diag.seq;
  if (cube_diag.count < 8) ++cube_diag.count;
}
void cube_diag_event(uint8_t event, uint8_t a, uint16_t b)
{
  cube_diag_record(event,a,b,0,0,cube_diag.command_context);
}
static void cube_diag_off_candidate(void)
{
  uint8_t i;
  for (i=0;i<8;++i) cube_diag.frozen[i] = cube_diag.events[i];
  cube_diag.frozen_seq = cube_diag.seq; cube_diag.frozen_count = cube_diag.count;
  cube_diag.off_since = ticks; cube_diag.freeze_tick = 0;
  cube_diag.latch_state = 1;
}
void cube_diag_mode_event(uint8_t event, uint8_t previous, uint8_t saved,
                          uint8_t mode, uint8_t origin, uint32_t pc)
{
  cube_diag_record(event,previous,((uint16_t)saved<<8)|mode,origin,pc,cube_diag.command_context);
  if (event != 2 || cube_diag.latch_state == 2) return;
  if (mode && cube_diag.latch_state == 1) {
    cube_diag.latch_state = cube_diag.frozen_count = 0;
    cube_diag.off_since = cube_diag.freeze_tick = 0;
  } else if (!mode && !cube_diag.latch_state) cube_diag_off_candidate();
}
void cube_diag_mode_poll(uint8_t mode, uint8_t busy)
{
  if (cube_diag.latch_state == 2) return;
  if (mode) {
    if (cube_diag.latch_state == 1) {
      cube_diag.latch_state = cube_diag.frozen_count = 0;
      cube_diag.off_since = cube_diag.freeze_tick = 0;
    }
    return;
  }
  if (!cube_diag.latch_state) {
    cube_diag_record(13,0,0,0,0,0); /* OFF observed without a traced setter. */
    cube_diag_off_candidate();
  }
  if (!busy && (uint32_t)(ticks-cube_diag.off_since) >= 250) {
    cube_diag.freeze_tick = ticks; cube_diag.latch_state = 2;
  }
}
uint8_t cube_diag_classify(const char *command)
{
  if (!command || !*command) return CUBE_CMD_NONE;
  if (!strncmp(command,"qm",2)) return CUBE_CMD_SETTINGS;
  if (command[0]=='q' || command[0]=='V' || command[0]=='R' ||
      command[0]=='t' || command[0]=='m') return CUBE_CMD_READ;
  if (command[0]=='C') return command[1]=='w' ? CUBE_CMD_REGISTER_WRITE : CUBE_CMD_READ;
  if (command[0]=='X') {
    if (!command[1]) return CUBE_CMD_READ;
    return !strcmp(command,"X00") ? CUBE_CMD_REPORT_OFF : CUBE_CMD_REPORT_SET;
  }
  if (command[0]=='Z') {
    char sub=command[1];
    if (sub=='r') return CUBE_CMD_MAX_ON;
    if (!sub || sub=='x') return CUBE_CMD_MAX_OFF;
    if (sub=='s' || sub=='f') return CUBE_CMD_MAX_SEND;
    if (sub=='a' || sub=='w') return CUBE_CMD_MAX_CONFIG;
    if ((sub>='0' && sub<='9') || (sub>='A' && sub<='F') ||
        (sub>='a' && sub<='f')) return CUBE_CMD_MAX_HEX;
    return CUBE_CMD_MAX_OTHER;
  }
  /* Whitelisted public protocol family only, never its parameters. */
  if (strchr("ANEzbLiYfFTKMUGh",command[0])) return (uint8_t)command[0];
  return CUBE_CMD_OTHER;
}
uint32_t cube_diag_command_enter(uint8_t source, uint8_t connection, const char *command)
{
  uint32_t previous=cube_diag.command_context;
  uint8_t depth=previous>>24, kind=cube_diag_classify(command);
  if (depth < 255) ++depth;
  cube_diag.command_context = source | ((uint32_t)connection<<8) |
      ((uint32_t)kind<<16) | ((uint32_t)depth<<24);
  /* Do not fill the ring with polling; keep its context if it triggers a mode change. */
  if (kind != CUBE_CMD_READ && kind != CUBE_CMD_NONE) cube_diag_event(10,kind,0);
  return previous;
}
void cube_diag_command_leave(uint32_t token) { cube_diag.command_context=token; }
uint8_t cube_diag_tcp_open(uint8_t slot)
{
  uint8_t id;
  if (slot >= CUBE_DIAG_TCP_SLOTS) return 0;
  id=++cube_diag.generation;
  if (!id) id=++cube_diag.generation;
  cube_diag.tcp_sessions[slot]=id;
  cube_diag_record(11,slot,id,0,0,CUBE_SRC_TCP|((uint32_t)id<<8));
  return id;
}
void cube_diag_tcp_close(uint8_t slot)
{
  uint8_t id=cube_diag_tcp_id(slot);
  if (!id) return;
  cube_diag_record(12,slot,0,0,0,CUBE_SRC_TCP|((uint32_t)id<<8));
  cube_diag.tcp_sessions[slot]=0;
}
uint8_t cube_diag_tcp_id(uint8_t slot)
{
  return slot < CUBE_DIAG_TCP_SLOTS ? cube_diag.tcp_sessions[slot] : 0;
}
void cube_diag_tty_note(uint8_t source)
{
  /* Each producer writes its own byte, idempotently; no IRQ RMW race or log IO. */
  if (source==CUBE_SRC_USB) cube_diag.tty_usb_seen=1;
  if (source==CUBE_SRC_UART) cube_diag.tty_uart_seen=1;
}
uint8_t cube_diag_tty_source(void)
{
  /* Shared TTY FIFO has no per-byte tags. Never guess from current USB state. */
  if (cube_diag.tty_usb_seen && !cube_diag.tty_uart_seen) return CUBE_SRC_USB;
  if (cube_diag.tty_uart_seen && !cube_diag.tty_usb_seen) return CUBE_SRC_UART;
  return CUBE_SRC_TTY_UNKNOWN;
}
void cube_diag_phase(uint8_t phase)
{
  uint32_t now = ticks;
  if (phase == 1) {
    uint32_t elapsed = now - cube_diag.loop_start;
    if (cube_diag.phase && elapsed > cube_diag.max_loop) cube_diag.max_loop = elapsed;
    cube_diag.loop_start = now; ++cube_diag.loops;
  }
  cube_diag.phase_tick = now; cube_diag.phase = phase;
#ifdef CUBE_AUTO_RECOVERY
  cube_resilience_phase(phase);
#endif
}
int cube_diag_read_event(uint8_t index, cube_diag_event_t *out)
{
  uint8_t slot;
  if (index >= cube_diag.count || index >= 8) return 0;
  slot = (cube_diag.seq - cube_diag.count + index) & 7;
  *out = cube_diag.events[slot];
  return 1;
}
int cube_diag_read_frozen(uint8_t index, cube_diag_event_t *out)
{
  uint8_t slot;
  if (cube_diag.latch_state != 2 || index >= cube_diag.frozen_count || index >= 8) return 0;
  slot=(cube_diag.frozen_seq-cube_diag.frozen_count+index)&7;
  *out=cube_diag.frozen[slot]; return 1;
}
uint16_t cube_diag_unused(const volatile uint32_t *begin, const volatile uint32_t *end)
{
  const volatile uint32_t *cursor = begin;
  while (cursor < end && *cursor == CUBE_DIAG_PATTERN) ++cursor;
  return (uint16_t)((uintptr_t)cursor - (uintptr_t)begin);
}
uint8_t cube_diag_guard(const volatile uint32_t *begin)
{
  return begin[0] != CUBE_DIAG_PATTERN || begin[1] != CUBE_DIAG_PATTERN ||
         begin[2] != CUBE_DIAG_PATTERN || begin[3] != CUBE_DIAG_PATTERN;
}
int cube_diag_crash_valid(void)
{
  uint32_t seal = CUBE_DIAG_SEAL, i, kind = cube_diag_crash[18];
  if (kind < 1 || kind > 3 || (cube_diag_crash[15] & 31) != (kind == 1 ? 27 : 23)) return 0;
  for (i = 0; i < 19; ++i) seal ^= cube_diag_crash[i];
  return seal == cube_diag_crash[19];
}

void cube_diag_init(uint32_t reset)
{
  cube_diag.reset = reset;
  /* General/power and wake reset cannot establish retained evidence. Recovery
   * may also overwrite the record on warm reset; only a valid candidate exports. */
  if (((reset >> 8) & 7) < 2) cube_diag_crash[19] = 0;
}
