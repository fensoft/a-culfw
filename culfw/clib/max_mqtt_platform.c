#include "board.h"
#ifdef HAS_MQTT
#include <stdint.h>
#include <string.h>
#include "ntp.h"
#include "clock.h"
#include "max_mqtt_platform.h"
#include "uip.h"
#include "uip_arp.h"
#include "tcplink.h"
#include "fncollection.h"
#include <avr/eeprom.h>
#include <avr/pgmspace.h>
#include "display.h"
#include "stringfunc.h"
#include "mqtt_config.h"
#include "led.h"
void max_mqtt_battery_led(uint8_t active)
{
  if (active) LED3_ON();
  else LED3_OFF();
}
#include "max_mqtt_identity.h"
static uint8_t read_identity_page(uint32_t offset, uint8_t *data)
{ return flash_read_only(offset, 0, data); }
void max_mqtt_identity(max_mqtt_identity_t *identity)
{
  static uint8_t loaded;
  static uint32_t scan_tick;
  static max_mqtt_identity_scan_t scan;
  uint8_t i;
  if (!loaded) {
    uint16_t size = 0, pages = 0;
    loaded = 1; scan_tick = ticks - 1;
    if (flash_geometry(&size, &pages)) max_mqtt_identity_scan_start(&scan, size, pages);
  }
  if (scan_tick != ticks) {
    scan_tick = ticks;
    for (i = 0; i < 4 && scan.identity.pending; ++i) max_mqtt_identity_scan_step(&scan, read_identity_page);
  }
  *identity = scan.identity;
  /* Do not expose a partial match before the conflict search has completed. */
  if (identity->pending) { identity->valid = 0; identity->radio_address = 0; identity->serial[0] = 0; }
}
uint8_t max_mqtt_device_identity(max_mqtt_device_identity_t *identity)
{
  static uint16_t page = 6; /* Skip current firmware settings banks. */
  uint8_t data[32];
  uint16_t size, pages;
  uint32_t offset;
  if (!flash_geometry(&size, &pages)) return 0;
  if (page >= pages) page = 6;
  offset = (uint32_t)page * size;
  if (++page == pages) page = 6;
  return flash_read_only(offset, 0, data) && max_mqtt_decode_device_identity(data, identity);
}
uint32_t max_mqtt_now(void)
{
  uint32_t seconds = ntp_sec;
  if (!ntp_synchronized) return 0;
  /* NTP era rollover in 2036, for dates between 2020 and 2099. */
  return seconds >= 2208988800UL ? seconds - 2208988800UL : seconds + 2085978496UL;
}
void max_mqtt_set_clock(uint32_t utc)
{
  ntp_sec = utc + 2208988800UL;
  ntp_hsec = 0;
  ntp_synchronized = 1;
  ntp_clock_source = 2; ntp_sync_tick = ticks;
}
const char *max_mqtt_clock_source(void)
{
  static const char *const sources[] = {"unset", "ntp", "mqtt", "console"};
  return sources[ntp_synchronized && ntp_clock_source <= 3 ? ntp_clock_source : 0];
}
uint32_t max_mqtt_clock_age(void)
{ return (uint32_t)(ticks - ntp_sync_tick) / 125; }
void max_mqtt_network(max_mqtt_network_t *network)
{
  memcpy(network->mac, uip_ethaddr.addr, 6);
  memcpy(network->ip, uip_hostaddr, 4);
  memcpy(network->netmask, uip_netmask, 4);
  memcpy(network->gateway, uip_draddr, 4);
  network->dhcp = erb(EE_USE_DHCP) != 0;
  network->tcp_port = HTONS(tcplink_port);
}
void max_mqtt_flash_read(char *command)
{
  uint8_t bytes[3], data[32], i;
  uint32_t offset;
  if (strlen(command) != 8 || (command[1] != 'f' && command[1] != 's') ||
      fromhex(command + 2, bytes, 3) != 3) {
    DS_P(PSTR("QERR\r\n")); return;
  }
  offset = ((uint32_t)bytes[0] << 16) | ((uint32_t)bytes[1] << 8) | bytes[2];
  if (!flash_read_only(offset, command[1] == 's', data)) {
    DS_P(PSTR("QERR\r\n")); return;
  }
  DC('Q'); DC(command[1] == 's' ? 'S' : 'F');
  for (i = 0; i < 3; ++i) DH2(bytes[i]);
  DC(':');
  for (i = 0; i < sizeof(data); ++i) DH2(data[i]);
  DNL();
}
#endif
