uint8_t cube_resilience_step(cube_resilience_state *s,uint32_t now,
                             uint8_t mode,uint8_t state,uint8_t busy)
{
  if (!s->enabled) return 0;
  if (mode==3 && state==13 && !busy) {
    if (!s->armed) s->healthy_since=now;
    s->armed=1; s->candidate=0; s->attempts=0;
    if ((uint32_t)(now-s->healthy_since)>=7500) s->stable=1;
    return 0;
  }
  /* Do not compete with another selected protocol or TX/ACK. */
  if (mode && mode!=3) { s->armed=0; s->candidate=0; s->attempts=0; return 0; }
  if (busy) { s->candidate=0; return 0; }
  if (!s->armed) return 0;
  s->healthy_since=now;
  if (!s->candidate) {
    s->candidate=1; s->off_since=now; s->next_attempt=now+625; return 0;
  }
  if ((int32_t)(now-s->next_attempt)<0) return 0;
  if (s->attempts>=2) { s->enabled=0; return 2; }
  ++s->attempts; s->next_attempt=now+1250; return 1;
}
