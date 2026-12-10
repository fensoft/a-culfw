#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/mqtt_settings.c"
#include "../../../clib/mqtt_commands.c"
#include "../../../clib/cul_input.h"
static uint8_t storage[2][MQTT_SETTINGS_BYTES];
static int writes, fail_write, reconnects, delegated;
#ifdef CUBE_RADIO_DIAGNOSTICS
static int diagnostic_calls;
void moritz_radio_diagnostics(void) { ++diagnostic_calls; }
void cube_diag_loop_snapshot(void) { ++diagnostic_calls; }
void cube_diag_crash_snapshot(void) { ++diagnostic_calls; }
void cube_diag_event_snapshot(uint8_t index) { assert(index<8); ++diagnostic_calls; }
void cube_diag_frozen_snapshot(uint8_t index) { assert(index<8); ++diagnostic_calls; }
void cube_diag_latch_snapshot(void) { ++diagnostic_calls; }
#endif
static char output[512];
uint8_t mqtt_settings_read(uint8_t b,uint8_t *data,uint16_t size)
{ assert(b<2 && size==MQTT_SETTINGS_BYTES); memcpy(data,storage[b],size); return 1; }
uint8_t mqtt_settings_write(uint8_t b,const uint8_t *data,uint16_t size)
{
  assert(b<2 && size==MQTT_SETTINGS_BYTES); ++writes;
  memcpy(storage[b],data,fail_write?17:size); return !fail_write;
}
void display_string(char *s) { assert(strlen(s)<sizeof(output)); strcpy(output,s); }
void mqtt_reconfigure(void) { ++reconnects; }
void max_mqtt_flash_read(char *s) { (void)s; ++delegated; }
static void command(char *s) { output[0]=0; mqtt_config_command(s); }
int main(void)
{
  char long_value[98];
  cul_input_t a={0},b={0}; unsigned int i;
  memset(storage,255,sizeof(storage)); mqtt_settings_init();
  assert(!mqtt_settings_persisted() && !mqtt_settings_active()->broker[0] && mqtt_settings_active()->port==1883);
  command("qmip10.68.69.5"); assert(strstr(output,"staged") && !mqtt_settings_active()->broker[0]);
  command("qmport1883"); command("qmuseralice"); command("qmpasstop secret!\\value");
  assert(!strstr(output,"secret"));
  command("qmshow"); assert(strstr(output,"user=set") && strstr(output,"pass=set") && !strstr(output,"alice") && !strstr(output,"secret"));
  command("qmsave"); assert(!strcmp(output,"MQTT saved\r\n") && writes==1 && reconnects==1);
  mqtt_settings_init(); assert(mqtt_settings_active()->broker[3]==5 && !strcmp(mqtt_settings_active()->password,"top secret!\\value"));
  command("qmsave"); assert(writes==1 && reconnects==1); /* no wear for an unchanged save */
  command("qmip256.68.69.5"); assert(strstr(output,"ERROR") && pending.broker[0]==10);
  command("qmip10.68.69"); assert(strstr(output,"ERROR"));
  command("qmip224.0.0.1"); assert(strstr(output,"ERROR"));
  command("qmport0"); assert(strstr(output,"ERROR"));
  command("qmport65536"); assert(strstr(output,"ERROR"));
  assert(!mqtt_settings_stage("pass","bad\nvalue"));
  memset(long_value,'a',97);long_value[97]=0;assert(!mqtt_settings_stage("pass",long_value));
  command("qmip10.68.69.6"); fail_write=1;command("qmsave");
  assert(strstr(output,"ERROR") && active.broker[3]==5);
  mqtt_settings_init(); assert(active.broker[3]==5); /* interrupted new bank cannot replace old record */
  fail_write=0;command("qmip10.68.69.6");command("qmsave");
  mqtt_settings_init();assert(active.broker[3]==6 && generation==2);
  storage[bank][210]^=1;mqtt_settings_init();assert(active.broker[3]==5 && generation==1);
  command("qmuser");command("qmsave");assert(strstr(output,"ERROR")); /* password cannot silently be ignored */
  command("qmpass");command("qmsave");assert(!active.username[0] && !active.password[0]);
  command("qmip0.0.0.0");command("qmsave");assert(!active.broker[0]);
  command("qf007EE0");assert(delegated==1);
  command("qmunknown");assert(strstr(output,"MQTT commands:"));
#ifdef CUBE_RADIO_DIAGNOSTICS
  { int old_writes=writes, old_reconnects=reconnects;
    command("qd");assert(diagnostic_calls==1 && delegated==1);
    command("qdgarbage");assert(diagnostic_calls==1 && delegated==2);
    assert(writes==old_writes && reconnects==old_reconnects);
    command("ql");command("qx");command("qe0");command("qe7");assert(diagnostic_calls==5);
    command("qe8");command("qe00");command("qxgarbage");assert(diagnostic_calls==5 && delegated==5);
    command("qg");command("qj0");command("qj7");assert(diagnostic_calls==8);
    command("qj8");command("qj00");command("qggarbage");assert(diagnostic_calls==8 && delegated==8);
  }
#endif
  /* Interleaved clients keep fragmented credentials and other commands separate. */
  for(i=0;i<8;++i) assert(!cul_input_feed(&a,(uint8_t)"qmpassse"[i]));
  for(i=0;i<14;++i) assert(!cul_input_feed(&b,(uint8_t)"qmip10.68.69.5"[i]));
  assert(cul_input_feed(&b,'\n')==1 && !strcmp(b.line,"qmip10.68.69.5"));
  assert(!cul_input_feed(&a,'c') && !cul_input_feed(&a,'r') && !cul_input_feed(&a,'e') && !cul_input_feed(&a,'t'));
  assert(cul_input_feed(&a,'\r')==1 && !strcmp(a.line,"qmpasssecret"));
  assert(cul_input_feed(&a,'\n')==0);
  memset(&a,0,sizeof(a));for(i=0;i<140;++i)cul_input_feed(&a,'a');
  assert(cul_input_feed(&a,'\n')==-1 && !a.length && !a.dropping);
  assert(!cul_input_feed(&a,'q') && !cul_input_feed(&a,0) && cul_input_feed(&a,'\n')==-1);
  puts("persistent settings and isolated command input OK");return 0;
}
