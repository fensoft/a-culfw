#include "board.h"
#ifdef HAS_MQTT
#include <stdio.h>
#include <string.h>
#include "mqtt_settings.h"
#include "mqtt.h"
#include "display.h"
#include "max_mqtt_platform.h"
#include "rf_moritz.h"
#include "cube_diag.h"
#include "cube_resilience.h"

void mqtt_config_command(char *command)
{
  const char *key = 0, *value = 0;
#if defined(CUBE_AUTO_RECOVERY) && defined(CUBE_RADIO_DIAGNOSTICS)
  if (!strcmp(command,"qs")) { cube_resilience_journal_status(); return; }
  if (command[0]=='q' && command[1]=='h') { cube_resilience_journal_chunk(command); return; }
#endif
#if defined(CUBE_RADIO_DIAGNOSTICS) && defined(HAS_MORITZ)
#ifdef CUBE_RX_PIPELINE
  if (!strcmp(command,"qr")) { moritz_rx_diagnostics();return; }
#endif
  if (!strcmp(command, "qd")) { moritz_radio_diagnostics(); return; }
  if (!strcmp(command, "ql")) { cube_diag_loop_snapshot(); return; }
  if (!strcmp(command, "qx")) { cube_diag_crash_snapshot(); return; }
  if (!strcmp(command, "qg")) { cube_diag_latch_snapshot(); return; }
  if (command[0]=='q' && command[1]=='j' && command[2]>='0' && command[2]<='7' && !command[3]) {
    cube_diag_frozen_snapshot((uint8_t)(command[2]-'0')); return;
  }
  if (command[0]=='q' && command[1]=='e' && command[2]>='0' && command[2]<='7' && !command[3]) {
    cube_diag_event_snapshot((uint8_t)(command[2]-'0')); return;
  }
#endif
  if (command[1] != 'm') { max_mqtt_flash_read(command); return; }
  if (!strcmp(command, "qm") || !strcmp(command, "qmshow")) {
    const mqtt_settings_t *s = mqtt_settings_pending();
    char reply[144];
    snprintf(reply, sizeof(reply), "MQTT pending ip=%u.%u.%u.%u port=%u user=%s pass=%s stored=%s; qmsave to apply\r\n",
        s->broker[0], s->broker[1], s->broker[2], s->broker[3], s->port,
        s->username[0] ? "set" : "empty", s->password[0] ? "set" : "empty",
        mqtt_settings_persisted() ? "yes" : "no");
    DS(reply); return;
  }
  if (!strcmp(command, "qmsave")) {
    uint8_t result = mqtt_settings_save();
    if (!result) { DS("MQTT ERROR: not saved; check values or storage\r\n"); return; }
    if (result == 1) mqtt_reconfigure();
    DS("MQTT saved\r\n"); return;
  }
  if (!strncmp(command, "qmip", 4)) { key = "ip"; value = command + 4; }
  else if (!strncmp(command, "qmport", 6)) { key = "port"; value = command + 6; }
  else if (!strncmp(command, "qmuser", 6)) { key = "user"; value = command + 6; }
  else if (!strncmp(command, "qmpass", 6)) { key = "pass"; value = command + 6; }
  if (key) {
    DS(mqtt_settings_stage(key, value) ? "MQTT staged\r\n" : "MQTT ERROR: invalid value\r\n");
    return;
  }
  DS("MQTT commands: qmshow qmip<IPv4> qmport<port> qmuser<user> qmpass<pass> qmsave\r\n");
}
#endif
