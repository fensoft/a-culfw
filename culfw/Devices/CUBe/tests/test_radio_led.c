#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint32_t ticks;
static uint8_t ethernet_led, power_led = 1, battery_led = 1;
#define LED2_ON() (ethernet_led = 1)
#define LED2_OFF() (ethernet_led = 0)
#define LED2_IS_ON() (ethernet_led != 0)
#include "../../../clib/rf_moritz_led.inc"

int main(void)
{
  moritz_radio_activity_task(); assert(!ethernet_led);
  moritz_radio_activity(); assert(ethernet_led);
  ticks = 2; moritz_radio_activity_task(); assert(ethernet_led);
  ticks = 3; moritz_radio_activity_task(); assert(!ethernet_led);
  /* Bursts extend the pulse from the most recent frame, without a delay loop. */
  ticks = 10; moritz_radio_activity();
  ticks = 12; moritz_radio_activity();
  ticks = 14; moritz_radio_activity_task(); assert(ethernet_led);
  ticks = 15; moritz_radio_activity_task(); assert(!ethernet_led);
  ticks = 0xfffffffeU; moritz_radio_activity();
  ticks = 0; moritz_radio_activity_task(); assert(ethernet_led);
  ticks = 1; moritz_radio_activity_task(); assert(!ethernet_led);
  /* A normally lit Ethernet LED is restored after the activity notch. */
  ethernet_led = 1; ticks = 20; moritz_radio_activity();
  ticks = 23; moritz_radio_activity_task(); assert(ethernet_led);
  ticks = 30; moritz_radio_activity(); assert(!ethernet_led);
  ticks = 32; moritz_radio_activity(); assert(!ethernet_led);
  ticks = 34; moritz_radio_activity_task(); assert(!ethernet_led);
  ticks = 35; moritz_radio_activity_task(); assert(ethernet_led);
  assert(power_led == 1 && battery_led == 1);
  puts("RF Ethernet LED: 24ms pulse, bursts, wrap and independent status LEDs OK");
  return 0;
}
