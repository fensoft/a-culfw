static void cube_diag_hex32(uint32_t value)
{
  DH(value >> 16, 4); DH(value & 65535, 4);
}
#define CD32(key, value) do { DS_P(PSTR(" " key "=")); cube_diag_hex32(value); } while (0)
#define CD8(key, value) do { DS_P(PSTR(" " key "=")); DH2(value); } while (0)

void cube_diag_loop_snapshot(void)
{
  uint16_t svc_free = cube_diag_unused(CUBE_DIAG_STACK_LOW, CUBE_DIAG_IRQ_LOW);
  uint16_t irq_free = cube_diag_unused(CUBE_DIAG_IRQ_LOW, CUBE_DIAG_STACK_TOP);
  uint8_t guard = cube_diag_guard(CUBE_DIAG_STACK_LOW) | (cube_diag_guard(CUBE_DIAG_IRQ_LOW) << 1);
  DS_P(PSTR("QL2")); CD32("t", ticks); CD32("loops", cube_diag.loops);
  CD8("phase", cube_diag.phase); CD32("phase_t", cube_diag.phase_tick);
  CD32("max", cube_diag.max_loop); CD32("irq", cube_diag.irq);
  CD32("usb", cube_diag.usb_irq); CD32("reset", cube_diag.reset);
  DS_P(PSTR(" svc_free=")); DH(svc_free, 4);
  DS_P(PSTR(" irq_free=")); DH(irq_free, 4); CD8("guard", guard);
  CD8("seq", cube_diag.seq); CD8("count", cube_diag.count); DNL();
}

static void cube_diag_event_line(const char *prefix, uint8_t index,
                                 uint8_t seq, uint8_t valid, const cube_diag_event_t *e)
{
  DS_P(prefix); CD8("i", index); CD8("seq", seq); CD8("valid", valid);
  if (valid) {
    CD32("t", e->tick); CD8("event", e->event); CD8("a", e->a);
    DS_P(PSTR(" b=")); DH(e->b, 4);
    CD32("pc", e->pc); CD8("origin", e->origin); CD8("source", e->source);
    CD8("cmd", e->cmd); CD8("conn", e->conn);
  }
  DNL();
}
void cube_diag_event_snapshot(uint8_t index)
{
  cube_diag_event_t e;
  uint8_t seq=cube_diag.seq,valid=cube_diag_read_event(index,&e);
  cube_diag_event_line(PSTR("QE3"),index,seq,valid,&e);
}
void cube_diag_frozen_snapshot(uint8_t index)
{
  cube_diag_event_t e;
  uint8_t seq=cube_diag.frozen_seq,valid=cube_diag_read_frozen(index,&e);
  cube_diag_event_line(PSTR("QJ3"),index,seq,valid,&e);
}
void cube_diag_latch_snapshot(void)
{
  DS_P(PSTR("QG3")); CD8("state",cube_diag.latch_state);
  CD32("off_t",cube_diag.off_since); CD32("frozen_t",cube_diag.freeze_tick);
  CD8("seq",cube_diag.frozen_seq); CD8("count",cube_diag.frozen_count);
  CD8("observer_source",cube_diag_source(cube_diag.command_context));
  CD8("observer_conn",cube_diag.command_context>>8); DNL();
}

void cube_diag_crash_snapshot(void)
{
  uint8_t i, valid = cube_diag_crash_valid();
  DS_P(PSTR("QX2")); CD8("valid", valid);
  if (valid) {
    CD32("kind", cube_diag_crash[18]); CD32("fault_lr", cube_diag_crash[13]);
    CD32("spsr", cube_diag_crash[14]); CD32("cpsr", cube_diag_crash[15]);
    CD32("sp", cube_diag_crash[16]); CD32("bank_lr", cube_diag_crash[17]);
    /* Registers are positionally ordered r0..r12; never follow pointer values. */
    DS_P(PSTR(" regs="));
    for (i = 0; i < 13; ++i) { if (i) DC(','); cube_diag_hex32(cube_diag_crash[i]); }
    CD32("seal", cube_diag_crash[19]);
  }
  DNL();
}
#undef CD32
#undef CD8
