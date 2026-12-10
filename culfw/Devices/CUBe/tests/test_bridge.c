#include <assert.h>
#include <stdint.h>
#ifdef TEST_RX_PIPELINE
#define CUBE_RX_PIPELINE 1
static uint8_t test_rx_pending;
uint8_t moritz_rx_pending(void) { return test_rx_pending; }
#endif
#include <stdio.h>
#include <string.h>
static char *checked_json_concat(char *destination, const char *source, const char *file, int line);
#define strcat(destination,source) checked_json_concat(destination,source,__FILE__,__LINE__)
#include "../../../clib/max_mqtt.c"
#undef strcat
static char *checked_json_concat(char *destination, const char *source, const char *file, int line)
{
  if (destination == json) {
    if (strlen(destination) + strlen(source) >= sizeof(json)) {
      fprintf(stderr,"JSON overflow %s:%d: %u + %u >= %u\n",file,line,(unsigned)strlen(destination),(unsigned)strlen(source),(unsigned)sizeof(json));
      assert(0);
    }
  }
  return strcat(destination,source);
}

volatile uint32_t ticks;
static uint32_t utc_clock;
static uint8_t battery_led;
void max_mqtt_battery_led(uint8_t active) { battery_led = active; }
uint32_t max_mqtt_now(void) { return utc_clock; }
void max_mqtt_set_clock(uint32_t utc) { utc_clock=utc; }
const char *max_mqtt_clock_source(void) { return utc_clock ? "mqtt" : "unset"; }
uint32_t max_mqtt_clock_age(void) { return 12; }
const mqtt_settings_t *mqtt_settings_active(void)
{
  static const mqtt_settings_t settings={ {10,68,69,5},1883,"","" };
  return &settings;
}
uint8_t mqtt_settings_persisted(void) { return 1; }
void max_mqtt_identity(max_mqtt_identity_t *identity)
{
  memset(identity,0,sizeof(*identity));
  identity->radio_address=0x123456; identity->valid=1;
  strcpy(identity->serial,"NKF0015744");
}
static max_mqtt_device_identity_t flash_device;
uint8_t max_mqtt_device_identity(max_mqtt_device_identity_t *identity)
{
  *identity = flash_device; return identity->address != 0;
}
void max_mqtt_network(max_mqtt_network_t *network)
{
  static const max_mqtt_network_t value={
    {0,17,34,51,68,85},{10,68,69,121},{255,255,255,0},{10,68,69,1},1,2323
  };
  *network=value;
}
uint16_t credit_10ms=3600;
static int enabled=1, busy, transmissions;
static char last_command[70], published_topic[128], published_payload[4608];
uint8_t mqtt_online(void) { return enabled; }
uint8_t mqtt_publish(const char *t, const char *p)
{
  if(busy) return 0;
  assert(strlen(p)<sizeof(json));
#ifndef HAS_MQTT_HA
  assert(strncmp(t,"homeassistant/",14));
#endif
  strcpy(published_topic,t); strcpy(published_payload,p);
  /* The runner validates every emitted discovery and state as JSON. */
  if(*p=='{') printf("%s\t%s\n",t,p);
  return 1;
}
uint8_t mqtt_publish_event(const char *t, const char *p) { return mqtt_publish(t,p); }
uint8_t mqtt_publish_persistent(const char *t, const char *p)
{
  uint8_t ok = mqtt_publish(t,p);
  if (ok) max_mqtt_persisted(t,p);
  return ok;
}
void mqtt_diagnostics(mqtt_diagnostics_t *out) { memset(out,0,sizeof(*out)); }
void moritz_func(char *s) { strcpy(last_command,s); if(s[1]=='s') ++transmissions; }
uint8_t moritz_async_busy(void) { return 0; }
void moritz_mqtt_cancel(void) {}
uint8_t moritz_mqtt_send(const uint8_t *p, uint8_t preamble)
{
  unsigned int i; const char *hex = "0123456789ABCDEF";
  assert(preamble); last_command[0]='Z'; last_command[1]='s';
  for (i=0;i<=p[0];++i) { last_command[2+i*2]=hex[p[i]>>4]; last_command[3+i*2]=hex[p[i]&15]; }
  last_command[2+i*2]=0; ++transmissions; max_mqtt_transmitted(1); return 1;
}
static uint8_t frame_number = 7;
static void frame(uint8_t type, uint32_t src, const uint8_t *data, uint8_t len)
{
  uint8_t p[30]={0};
  p[0]=10+len; p[1]=frame_number; p[3]=type;
  p[4]=src>>16; p[5]=src>>8; p[6]=src;
  p[7]=GATEWAY>>16; p[8]=(GATEWAY>>8)&255; p[9]=GATEWAY&255;
  p[10]=3; memcpy(p+11,data,len); max_mqtt_receive(p,180);
}
static void drain(void) { unsigned int i; for(i=0;i<200;++i) max_mqtt_task(); }
static void complete_head(uint8_t result)
{
  assert(radio_count);
  command_complete(&radio[radio_head],result);
  radio_head=(radio_head+1)%RADIO_QUEUE; --radio_count;
}
static void temperature_measurement_tests(void)
{
  uint8_t wall[] = {1,0,40,0,200};
  device_t *d;
  assert(sizeof(device_t) <= 428); /* pre-marker RAM footprint, no stack budget loss */
  memset(devices,0,sizeof(devices)); count=cursor=radio_count=radio_head=0;
  ticks=1250; frame_number=7;
  frame(0x70,0x112233,wall,5); d=find(0x112233);
  publish_state(d);
  assert(strstr(published_payload,"\"temperature_sequence\":1"));
  assert(strstr(published_payload,"\"temperature_sample_tick\":1250"));
  assert(strstr(published_payload,"\"temperature_age_seconds\":0"));
  ticks+=125; frame(0x70,0x112233,wall,5); /* same RF retry */
  publish_state(d);
  assert(strstr(published_payload,"\"temperature_sequence\":1"));
  assert(strstr(published_payload,"\"temperature_age_seconds\":1"));
  ticks=23750; ++frame_number; frame(0x70,0x112233,wall,5);
  publish_state(d); /* identical value, independent RF measurement */
  assert(strstr(published_payload,"\"current_temperature\":20.0"));
  assert(strstr(published_payload,"\"temperature_sequence\":2"));
  assert(strstr(published_payload,"\"temperature_sample_tick\":23750"));
  ticks+=625; frame(0x40,0x112233,(const uint8_t[]){40},1);
  frame(0x70,0x112233,wall,3); /* status without temperature */
  max_mqtt_connected(); publish_state(d);
  assert(strstr(published_payload,"\"temperature_sequence\":2"));
  assert(strstr(published_payload,"\"temperature_age_seconds\":5"));
  ++frame_number; frame(2,0x112233,(const uint8_t[]){0},1);
  publish_state(d); /* bare ACK is not a measurement */
  assert(strstr(published_payload,"\"temperature_sequence\":2"));
  ++frame_number; frame(2,0x112233,(const uint8_t[]){0,1,0,40,0,200},6);
  publish_state(d);
  assert(strstr(published_payload,"\"temperature_sequence\":3"));
  ++frame_number; frame(0x42,0x112233,(const uint8_t[]){40,200},2);
  publish_state(d);
  assert(strstr(published_payload,"\"temperature_sequence\":4"));
  ticks=0xffffff80UL; ++frame_number; frame(0x70,0x112233,wall,5);
  ticks+=250; publish_state(d); /* tick wrap preserves bounded age */
  assert(strstr(published_payload,"\"temperature_age_seconds\":2"));
  d->actual_known=0; publish_state(d);
  assert(strstr(published_payload,"\"temperature_sequence\":null"));
  frame_number=7;
}
static void advanced_tests(void)
{
  uint8_t radiator[]={1,42,43,0,215}, parsed[26], payload[5];
  char registry[REGISTRY_BYTES*2+1], corrupt[REGISTRY_BYTES*2+1], text[256], stamp[24];
  device_t *d;
  unsigned int i;
  memset(devices,0,sizeof(devices)); count=cursor=radio_count=radio_head=0;
  memset(radio,0,sizeof(radio)); pairing=0; utc_clock=0;
  frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  max_mqtt_message("max/ABCDEF/eco_temp/set","18");
  assert(d->command_state==8 && !radio_count); /* unknown values must not be guessed */
  max_mqtt_message("max/ABCDEF/config_temperatures/set","21,17,30.5,4.5,0,12,15");
  assert(radio_count==1 && !d->config_known && d->config_pending);
  assert(radio[radio_head].data[3]==0x11 && radio[radio_head].data[0]==17);
  radio_task(); assert(radio[radio_head].wake_sent && !radio[radio_head].attempts);
  ticks+=125; radio_task(); assert(!radio[radio_head].wake_sent && radio[radio_head].attempts==1);
  complete_head(3); assert(d->config_known && !d->config_pending && d->temps[0]==42 && d->temps[6]==3);
  max_mqtt_message("max/ABCDEF/window_open_temp/set","12.5");
  assert(d->temps[5]==24); complete_head(4); assert(d->temps[5]==24 && d->command_state==4);
  max_mqtt_message("max/ABCDEF/measurement_offset/set","-1.5");
  assert(radio[radio_head].data[15]==4);
  max_mqtt_message("max/ABCDEF/eco_temp/set","18"); assert(d->command_state==9);
  complete_head(3); assert(d->temps[4]==4);
  max_mqtt_message("max/ABCDEF/eco_temp/set","3"); assert(!radio_count && d->command_state==7);
  max_mqtt_message("max/ABCDEF/preset/set","eco");
  assert(radio[radio_head].data[11]==(0x40|34)); complete_head(3);
  max_mqtt_message("max/ABCDEF/name/set","Living \"north\" \\ 1");
  assert(!strcmp(d->name,"Living \"north\" \\ 1") && d->registry_dirty);
  attributes(d); printf("max/ABCDEF/attributes\t%s\n",json);
  {
    uint8_t observation[]={11,1,0,0x40,0xab,0xcd,0xef,0x11,0x22,0x33,0,43};
    max_mqtt_receive(observation,180);
    assert(d->group==3 && peer(d,0x112233,0)->observed && !peer(d,0x112233,0)->configured);
  }
  max_mqtt_message("max/ABCDEF/link/set","112233:3");
  assert(radio_count==1 && radio[radio_head].data[3]==0x20);
  assert(!peer(d,0x112233,0)->configured); complete_head(3);
  assert(peer(d,0x112233,0)->configured);
  max_mqtt_message("max/ABCDEF/unlink/set","112233:3"); complete_head(3);
  assert(!peer(d,0x112233,0)->configured && peer(d,0x112233,0)->observed);
  assert(parse_profile("17,06:00,21,22:00,17",parsed)==3);
  assert(valid_profile(parsed)); profile_string(parsed,text);
  assert(!strcmp(text,"17.0,06:00,21.0,22:00,17.0"));
  assert(!parse_profile("17,06:01,21",parsed));
  assert(!parse_profile("17,12:00,21,06:00,17",parsed));
  assert(!parse_profile("17,24:00,21",parsed));
  max_mqtt_message("max/ABCDEF/week_profile/monday/set","17,03:00,18,06:00,19,09:00,20,12:00,21,15:00,22,18:00,23,21:00,17");
  assert(radio_count==2 && d->week_pending && d->week_parts==2);
  assert(radio[radio_head].data[11]==2 && radio[radio_head].data[0]==25);
  complete_head(3); assert(!(d->week_known&(1<<2)));
  complete_head(3); assert((d->week_known&(1<<2)) && !d->week_pending);
  max_mqtt_message("max/ABCDEF/week_profile/tuesday/set","17,03:00,18,06:00,19,09:00,20,12:00,21,15:00,22,18:00,23,21:00,17");
  complete_head(5); radio_task(); /* never send part 2 if part 1 failed */
  assert(!radio_count && !d->week_pending && !(d->week_known&(1<<3)));
  max_mqtt_message("max/ABCDEF/group_id/set","5");
  assert(d->group==3);
  {
    uint8_t ack[]={14,0,0,2,0xab,0xcd,0xef,0x12,0x34,0x56,3,0,1,42,43};
    ack[1]=radio[radio_head].data[1]; radio[radio_head].attempts=1;
    max_mqtt_receive(ack,180);
    assert(!radio_count && d->group==5); /* old ACK header must not undo the new group */
  }
  registry_pack(d,registry); assert(strlen(registry)==REGISTRY_BYTES*2);
  strcpy(corrupt,registry); corrupt[20]=corrupt[20]=='0'?'1':'0';
  count=0; restore_registry("ABCDEF",corrupt); assert(!count);
  restore_registry("ABCDEF",registry); assert(count==1);
  d=find(0xabcdef);
  assert(!d->seen && !d->available && d->config_known && (d->week_known&(1<<2)));
  assert(!strcmp(d->name,"Living \"north\" \\ 1") && peer(d,0x112233,0)->observed);
  restore_registry("ABCDEF",registry); assert(count==1);
  /* Configuration also survives an RF frame arriving before the snapshot. */
  memset(devices,0,sizeof(devices)); count=0;
  frame(0x60,0xabcdef,radiator,5); restore_registry("ABCDEF",registry);
  d=find(0xabcdef); assert(count==1 && d->config_known && d->actual==215 && d->seen);
  ticks+=125UL*(MQTT_THERMOSTAT_TIMEOUT+1); extensions_task(); assert(!d->available);
  frame(0x60,0xabcdef,radiator,5); assert(d->available);
  iso_time(1767225600UL,stamp); assert(!strcmp(stamp,"2026-01-01T00:00:00Z"));
  time_payload(1767225600UL,payload); assert(payload[0]==26 && payload[1]==1 && payload[2]==1);
  time_payload(1782864000UL,payload); assert(payload[2]==2); /* Europe/Paris summer time */
  max_mqtt_message("max/bridge/time/set","1767225600"); assert(utc_clock==1767225600UL);
  extensions_task(); assert(radio_count==1 && radio[radio_head].data[3]==3 && !radio[radio_head].report);
  radio_task(); assert(!radio_count); /* time uses sent, never a fabricated ACK */
  max_mqtt_message("max/ABCDEF/time/set","PRESS"); extensions_task();
  assert(radio_count==1 && radio[radio_head].report); radio_task(); assert(d->command_state==2);
  attributes(d); printf("max/ABCDEF/attributes\t%s\n",json);
  utc_clock=0;
  {
    max_mqtt_network_t network;
    max_mqtt_network(&network); bridge_info(&network);
    assert(strstr(json,"\"mac_address\":\"00:11:22:33:44:55\""));
    assert(strstr(json,"\"ip_address\":\"10.68.69.121\""));
    assert(strstr(json,"\"max_radio_address\":\"123456\""));
    assert(strstr(json,"\"max_radio_address_source\":\"Cube DataFlash\""));
    assert(strstr(json,"\"serial_number\":\"NKF0015744\""));
    assert(strstr(json,"\"clock_synchronized\":false") && !strstr(json,"password"));
    assert(strstr(json,"\"firmware\":\"" VERSION "\""));
    assert(strstr(json,"\"firmware_protocol\":\"maxcube2ha-mqtt-14\""));
    printf("max/bridge/info\t%s\n",json);
    bridge_info_dirty=1; busy=1; bridge_step(); assert(bridge_info_dirty);
    busy=0; bridge_step(); assert(!bridge_info_dirty);
  }
  for(i=0;i<RADIO_QUEUE;++i) { max_mqtt_message("max/ABCDEF/set","20"); radio[(radio_head+radio_count-1)%RADIO_QUEUE].attempts=1; }
  max_mqtt_message("max/ABCDEF/set","21"); assert(radio_count==RADIO_QUEUE && d->command_state==6);
  radio_count=0; gateway_identity.valid=0; gateway_identity.radio_address=0;
  max_mqtt_message("max/ABCDEF/set","20"); assert(!radio_count && d->command_state==12);
  max_mqtt_identity(&gateway_identity);
  puts("advanced bridge OK");
}

#include "test_advanced.inc"
#include "test_visibility.inc"
#include "test_mqtt_persistence.inc"
#include "test_groups.inc"

static void time_sync_backpressure_tests(void)
{
  unsigned int i;
  memset(devices, 0, sizeof(devices));
  memset(radio, 0, sizeof(radio));
  count = RADIO_QUEUE; radio_head = radio_count = radio_transmitting = 0;
  ticks = 125UL * 100; utc_clock = 1767225600UL;
  max_mqtt_identity(&gateway_identity);
  for (i = 0; i < count; ++i) {
    device_t *d = &devices[i];
    d->address = 0x100000 + i; d->kind = 1;
    d->seen = d->available = 1; d->last_tick = ticks;
    d->command_state = 10; /* Preserve the previous user command result. */
  }
  extensions_task();
  assert(radio_count == RADIO_QUEUE - 2);
  for (i = 0; i < count; ++i) assert(devices[i].command_state == 10);
  for (i = RADIO_QUEUE - 2; i < count; ++i) assert(!devices[i].last_sync);
  while (radio_count) complete_head(2);
  extensions_task();
  assert(radio_count == 2);
  for (i = 0; i < count; ++i) {
    assert(devices[i].last_sync == utc_clock);
    assert(devices[i].command_state == 10);
  }
  puts("time synchronization backpressure OK");
}

static void roadmap_tests(void)
{
  uint8_t value[]={1,42,44,0,215};
  device_t *d;
  max_mqtt_network_t network;
  uint8_t i;
  memset(devices,0,sizeof(devices)); memset(radio,0,sizeof(radio));
  count=radio_count=radio_head=radio_transmitting=0; ticks=1250;
  frame(0x60,0xabcdef,value,5); d=find(0xabcdef);
  max_mqtt_message("max/ABCDEF/set","20");
  max_mqtt_message("max/ABCDEF/set","22");
  assert(radio_count==1 && radio[radio_head].data[11]==(0x40|44));
  frame(0x60,0xabcdef,value,5);
  assert(d->command_state==1); /* old matching state is not a confirmation */
  radio_task(); complete_head(3);
  attributes(d); assert(strstr(json,"\"command_confirmation\":\"none\""));
  value[2]=40; frame(0x60,0xabcdef,value,5); assert(d->command_state==3);
  value[2]=44; frame(0x60,0xabcdef,value,5);
  attributes(d); assert(strstr(json,"\"command_status\":\"confirmed\""));
  assert(strstr(json,"\"command_confirmation\":\"radio_value\""));
  max_mqtt_message("max/ABCDEF/set","22"); radio_task();
  frame(0x60,0xabcdef,value,5); assert(d->command_state==15);
  complete_head(3); assert(d->command_state==15); /* late ACK cannot erase readback */
  max_mqtt_message("max/ABCDEF/set","20"); radio_task();
  max_mqtt_message("max/ABCDEF/set","21");
  assert(radio_count==2); /* already-sent packet is immutable */
  max_mqtt_network(&network); bridge_info(&network);
  assert(strstr(json,"\"radio_queue_items\":[{\"address\":\"ABCDEF\""));
  assert(strstr(json,"\"clock_source\":"));
  assert(strstr(json,"\"clock_sync_age_seconds\":"));
  printf("max/bridge/info\t%s\n",json);
  value[2]=40; frame(0x60,0xabcdef,value,5);
  assert(d->command_state==1); /* old sent sequence cannot confirm newer request */
  radio_count=radio_head=radio_transmitting=0;
  radio_head=6;
  frame(0x60,0x112233,value,5);
  max_mqtt_message("max/ABCDEF/set","20");
  max_mqtt_message("max/112233/set","21");
  max_mqtt_message("max/ABCDEF/set","22");
  assert(radio_count==2 && radio[6].data[11]==(0x40|44));
  assert(address(radio[7].data+7)==0x112233);
  queue_command(0xabcdef,0,0x22,2);
  max_mqtt_message("max/ABCDEF/set","23");
  assert(radio_count==4 && radio[6].data[11]==(0x40|44));
  assert(radio[0].data[3]==0x22 && radio[1].data[11]==(0x40|46));
  radio_count=0; radio_head=0;
  max_mqtt_message("max/ABCDEF/set","20"); radio_transmitting=1;
  max_mqtt_message("max/ABCDEF/set","21");
  assert(radio_count==2 && radio[0].data[11]==(0x40|40));
  radio_count=radio_head=radio_transmitting=0;
  max_mqtt_message("max/ABCDEF/set","20");
  for (i=1;i<RADIO_QUEUE;++i) queue_command(0x200000+i,0,0x40,40);
  max_mqtt_message("max/ABCDEF/set","22");
  assert(radio_count==RADIO_QUEUE && radio[0].data[11]==(0x40|44) && d->command_state==1);
  radio[0].wake_sent=1;
  max_mqtt_message("max/ABCDEF/set","23");
  assert(radio_count==RADIO_QUEUE && radio[0].data[11]==(0x40|44) && d->command_state==6);
  radio_count=radio_head=radio_transmitting=0;
  begin_command(d,"vacation");
  queue_packet(d->address,0,0x40,(uint8_t[]){0x80|40,1,1,1},4);
  max_mqtt_message("max/ABCDEF/set","22");
  assert(radio_count==2 && radio[0].data[0]==14); /* vacation is not a setpoint */
  radio_count=radio_head=radio_transmitting=0;
}

int main(void)
{
  uint8_t radiator[]={0x81,42,43,0,215}, wall[]={0,0,40,1,12};
  uint8_t contact[]={0xc2}, empty[]={0}, vacation[]={2,10,40,1,255,0};
  device_t *d;
  assert(hide_week_profiles && hide_advanced_settings && hide_device_settings);
  /* Existing explicit preferences override fresh-install defaults, including OFF. */
  max_mqtt_message("max/bridge/options","{\"hide_week_profiles\":0,\"hide_advanced_settings\":0,\"hide_device_settings\":0}");
  assert(!hide_week_profiles && !hide_advanced_settings && !hide_device_settings && options_loaded);
  max_mqtt_init(); assert(!strcmp(last_command,"Za123456"));
  frame(0x60,0xabcdef,radiator,5);
  d=find(0xabcdef); assert(count==1 && d && d->actual==215 && d->target==43);
  assert(d->group==3 && d->group_source==1);
  assert(d->valve==42 && d->rssi==-112 && d->mode==1);
  frame(0x70,0x112233,wall,5); assert(find(0x112233)->actual==268);
  frame(0x30,0x445566,contact,1); assert(find(0x445566)->kind==3);
  frame(0x60,0x777777,empty,1); assert(count==3); /* short frame cannot create entities */
  frame(0x50,0x777777,empty,1); assert(count==3); /* pushbutton cannot become a thermostat */
  {
    max_mqtt_network_t network;
    max_mqtt_network(&network);
    d->available=0; /* Keep the last known battery warning for offline devices. */
    bridge_info(&network); assert(strstr(json,"\"low_battery_devices\":2,"));
    d->state_known=0; d->battery_known=0;
    bridge_info(&network); assert(strstr(json,"\"low_battery_devices\":1,"));
    d->state_known=1; d->battery_known=1;
    radiator[0]&=127; frame(0x60,0xabcdef,radiator,5);
    bridge_info(&network); assert(strstr(json,"\"low_battery_devices\":1,"));
    contact[0]&=127; frame(0x30,0x445566,contact,1);
    bridge_info(&network); assert(strstr(json,"\"low_battery_devices\":0,"));
    radiator[0]|=128; contact[0]|=128;
    frame(0x60,0xabcdef,radiator,5); frame(0x30,0x445566,contact,1);
  }
  max_mqtt_connected(); drain();
  assert(!d->dirty);
#ifdef HAS_MQTT_HA
  assert(d->discovery==DISCOVERY_COUNT);
#endif
  publish_state(d); assert(strstr(published_payload,"\"current_temperature\":21.5"));
  frame(0x60,0xabcdef,vacation,6); assert(d->actual==215 && d->mode==2);
  radiator[3]=radiator[4]=0; frame(0x60,0xabcdef,radiator,5); assert(d->actual==215);
  busy=1; d->dirty=1; drain(); assert(d->dirty); busy=0; drain(); assert(!d->dirty);
  max_mqtt_message("max/ABCDEF/set","21.5");
  assert(radio_count==1 && radio[0].data[11]==(0x40|43));
  assert(radio[0].data[10]==3 && radio[0].data[2]==4);
  assert(d->target==43); /* commands do not fabricate confirmed state */
  { const char *invalid[]={"nan","inf","21.25","31","-1","20x","99999999",""};
    unsigned int i; for(i=0;i<sizeof(invalid)/sizeof(*invalid);++i)
      max_mqtt_message("max/ABCDEF/set",invalid[i]);
  }
  max_mqtt_message("max/ABCDEFxyz/set","20");
  max_mqtt_message("max/445566/set","20");
  max_mqtt_message("max/000001/set","20");
  assert(radio_count==1);
#ifndef NO_CREDITS
  credit_10ms=0; radio_task(); assert(!transmissions);
#endif
  credit_10ms=3600; radio_task(); assert(transmissions==1);
  assert(!strncmp(last_command,"Zs0B010440123456ABCDEF03",24));
  ticks+=125*5; radio_task(); assert(transmissions==2);
  ticks+=125*5; radio_task(); assert(transmissions==3);
  ticks+=125*5; radio_task(); assert(radio_count==0 && transmissions==3);
  max_mqtt_message("max/ABCDEF/mode/set","off");
  assert(radio[radio_head].data[11]==0x49);
  max_mqtt_message("max/ABCDEF/preset/set","boost");
  assert(radio_count==1 && radio[radio_head].data[11]==0xc0);
  radio_task();
  { uint8_t ack[12]={11,0,0,2,0xab,0xcd,0xef,0x12,0x34,0x56,0,0};
    ack[1]=radio[radio_head].data[1]; max_mqtt_receive(ack,180);
    assert(radio_count==0); /* matching ACK removes exactly the outstanding command */
  }
  radio_count=0;
  max_mqtt_message("max/bridge/pair/set","PRESS");
  frame(0,0xabcdef,(const uint8_t[]){0x11,1,0,'K','E','Q','0','1','2','3','4','5','6'},13); assert(radio_count==1 && radio[radio_head].data[0]==14);
  assert(d->group==3 && d->group_source==1); /* PairPing carries frame() group 3 too. */
  radio_count=0; ticks+=125*61;
  frame(0,0x222222,empty,1); assert(!radio_count);
#ifdef HAS_MQTT_HA
  max_mqtt_message("homeassistant/status","online");
  assert(d->discovery==0 && online_pending);
#else
  online_pending=0;
  max_mqtt_message("homeassistant/status","online");
  assert(!online_pending);
#endif
  drain();
  publish_state(find(0x445566));
  assert(strstr(published_payload,"\"window\":\"open\"") && strstr(published_payload,"\"rf_error\":true"));
  advanced_tests();
  new_feature_tests();
  mqtt_persistence_tests();
  visibility_and_battery_tests();
  group_partner_tests();
  time_sync_backpressure_tests();
  roadmap_tests();
  temperature_measurement_tests();
  {
    uint8_t delayed[16]={15,1,0,0x60,0x0f,0xed,0xcb,0,0,0,0,0,42,43,0,215};
    filter_enabled=0;ticks=1000;utc_clock=100000;
    max_mqtt_receive_at(delayed,128,500);
    device_t *rx=find(0x0fedcb);assert(rx && rx->last_tick==500);
    assert(rx->last_seen==99996 && rx->temperature_sample_tick==500);
    ticks=1125;delayed[1]=2;max_mqtt_receive(delayed,128);
    assert(rx->last_tick==1125 && rx->temperature_sample_tick==1125);
    memset(radio,0,sizeof(radio));radio_head=0;radio_count=1;radio_transmitting=1;
    begin_command(rx,"setpoint");radio[0].report=radio[0].setpoint=1;
    radio[0].sequence=rx->sequence;radio[0].data[0]=11;radio[0].data[3]=0x40;
    radio[0].data[7]=0x0f;radio[0].data[8]=0xed;radio[0].data[9]=0xcb;radio[0].data[11]=43;
    ticks=2000;
#ifdef TEST_RX_PIPELINE
    radio[0].sent=100;radio[0].created=100;radio[0].attempts=3;
    radio_transmitting=0;test_rx_pending=1;max_mqtt_task();assert(radio_count==1);
    test_rx_pending=0;radio_transmitting=1;
#endif
    max_mqtt_transmitted(1);assert(rx->confirmation_pending);
    max_mqtt_receive_at(delayed,128,1999);
    assert(rx->confirmation_pending && rx->command_state!=15);
    max_mqtt_receive_at(delayed,128,2000);
    assert(!rx->confirmation_pending && rx->command_state==15);
  }
  puts("bridge OK");
  return 0;
}
