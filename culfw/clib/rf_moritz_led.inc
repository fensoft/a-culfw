/* Front Ethernet LED (D2): a short MAX! RF activity pulse, not a network
 * heartbeat. Cooperative expiry also runs while waiting for radio credits. */
static uint32_t moritz_activity_since;
static uint8_t moritz_activity_on, moritz_activity_initial;

static void moritz_radio_activity(void)
{
  if (!moritz_activity_on) {
    moritz_activity_initial = LED2_IS_ON();
    if (moritz_activity_initial) LED2_OFF();
    else LED2_ON();
  }
  moritz_activity_since = ticks;
  moritz_activity_on = 1;
}

static void moritz_radio_activity_task(void)
{
  if (moritz_activity_on && (uint32_t)(ticks - moritz_activity_since) >= 3) {
    if (moritz_activity_initial) LED2_ON();
    else LED2_OFF();
    moritz_activity_on = 0;
  }
}
