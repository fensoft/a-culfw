#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/mqtt_settings.c"
#include "../../../clib/mqtt.c"

volatile uint32_t ticks;
struct uip_conn socket = { .mss=1000 }, *uip_conn = &socket;
struct test_ethaddr uip_ethaddr = { {0,1,2,3,4,5} };
uint16_t uip_hostaddr[2] = {1,1}, input_len;
void *uip_appdata;
unsigned int events;
static uint8_t sent[1600];
static uint16_t sent_len;
static int aborted, connects, messages, snapshot_messages;
static uint8_t last_retained;
static char last_topic[128], last_payload[96];
static uint8_t storage[2][MQTT_SETTINGS_BYTES];
uint8_t mqtt_settings_read(uint8_t b,uint8_t *data,uint16_t size) { memcpy(data,storage[b],size); return 1; }
uint8_t mqtt_settings_write(uint8_t b,const uint8_t *data,uint16_t size) { memcpy(storage[b],data,size); return 1; }
static int contains(const uint8_t *p, size_t n, const char *s)
{
  size_t i, len=strlen(s);
  for(i=0;i+len<=n;++i) if(!memcmp(p+i,s,len)) return 1;
  return 0;
}
struct uip_conn *uip_connect(uip_ipaddr_t *ip, uint16_t port)
{
  assert((*ip)[0] == 0xa8c0 && port == HTONS(1883));
  return &socket;
}
void uip_send(const void *p, uint16_t n) { assert(n <= socket.mss); memcpy(sent,p,n); sent_len=n; }
void uip_abort(void) { ++aborted; }
static unsigned int persisted;
static char persisted_topic[128], persisted_payload[1300];
void max_mqtt_persisted(const char *t, const char *p)
{ ++persisted; strcpy(persisted_topic,t); strcpy(persisted_payload,p); }
void max_mqtt_connected(void) { ++connects; }
void max_mqtt_message(const char *t, const char *p)
{
  ++messages; strcpy(last_topic,t); strcpy(last_payload,p);
}
void max_mqtt_snapshot(const char *t, const char *p, uint8_t retained)
{
  ++snapshot_messages; last_retained=retained; max_mqtt_message(t,p);
}
static void event(unsigned int flags, const void *p, uint16_t len)
{
  events=flags; input_len=len; uip_appdata=(void *)p; sent_len=0; mqtt_appcall();
}
static void start_subscription(uint8_t complete)
{
  uint8_t connack[]={0x20,2,0,0};
#ifdef HAS_MQTT_HA
  uint8_t suback[]={0x90,8,0,1,0,0,0,0,0,0};
#else
  uint8_t suback[]={0x90,7,0,1,0,0,0,0,0};
#endif
  mqtt_init(); mqtt_task(); assert(mqtt_owns_connection(&socket));
  event(CONNECTED,0,0);
  assert(sent[0]==0x10 && sent[9]==0xe6); /* username/password + clean session + retained will */
  assert(contains(sent,sent_len,"offline"));
  event(ACKED,0,0);
  event(NEWDATA,connack,1); assert(!sent_len);
  event(NEWDATA,connack+1,3); assert(sent[0]==0x82);
#ifdef HAS_MQTT_HA
  assert(contains(sent,sent_len,"homeassistant/status"));
#else
  assert(!contains(sent,sent_len,"homeassistant/status"));
#endif
  event(ACKED,0,0); assert(!sent_len); /* no duplicate SUBSCRIBE before SUBACK */
  if (complete) { event(NEWDATA,suback,sizeof(suback)); assert(mqtt_online()); }
}
static void start(void) { start_subscription(1); }
static uint16_t publication(uint8_t *p, uint8_t flags, const char *name, const char *value)
{
  size_t n=strlen(name), v=strlen(value), body=n+v+2;
  uint16_t pos=0;
  p[pos++]=0x30|flags;
  do { p[pos++]=(body%128)|(body>=128?128:0); body/=128; } while(body);
  p[pos++]=n>>8; p[pos++]=n;
  memcpy(p+pos,name,n); pos+=n; memcpy(p+pos,value,v); return pos+v;
}
static void startup_snapshots_test(void)
{
  uint8_t buffer[256]; uint16_t len, first;
  int before=messages, snapshots=snapshot_messages;
#ifdef HAS_MQTT_HA
  const uint8_t suback[]={0x90,8,0,1,0,0,0,0,0,0};
#else
  const uint8_t suback[]={0x90,7,0,1,0,0,0,0,0};
#endif
  start_subscription(0); assert(!mqtt_online());
  len=publication(buffer,1,"max/bridge/devices/ABCDEF","startup snapshot");
  event(NEWDATA,buffer,3); assert(messages==before);
  event(NEWDATA,buffer+3,len-3);
  assert(messages==before+1 && !strcmp(last_payload,"startup snapshot"));
  assert(snapshot_messages==snapshots+1 && last_retained);
  len=publication(buffer,1,"max/bridge/options","startup options");
  event(NEWDATA,buffer,len); assert(messages==before+2 && last_retained);
  len=publication(buffer,0,"max/ABCDEF/set","30"); event(NEWDATA,buffer,len);
  len=publication(buffer,1,"max/ABCDEF/set","30"); event(NEWDATA,buffer,len);
  len=publication(buffer,0,"max/bridge/devices/ABCDEF","early request"); event(NEWDATA,buffer,len);
  assert(messages==before+2); /* No commands/recovery before subscription acknowledgement. */
  memcpy(buffer,suback,sizeof(suback)); first=sizeof(suback);
  len=publication(buffer+first,0,"max/bridge/devices/ABCDEF","ready recovery");
  event(NEWDATA,buffer,first+len);
  assert(mqtt_online() && messages==before+3 && !last_retained);
  assert(snapshot_messages==snapshots+3 && !strcmp(last_payload,"ready recovery"));
}
int main(void)
{
  uint8_t buffer[2400], copy[1600]; uint16_t len, first;
  char payload[1300], large[1600];
  memset(storage,255,sizeof(storage));mqtt_settings_init();
  assert(mqtt_settings_stage("ip","192.168.1.10") && mqtt_settings_stage("user","test") && mqtt_settings_stage("pass","secret"));
  assert(mqtt_settings_save());
  start(); assert(connects==1);
  len=publication(buffer,0,"max/ABCDEF/set","21.5");
  event(NEWDATA,buffer,3); assert(!messages);
  event(NEWDATA,buffer+3,len-3); assert(messages==1 && !strcmp(last_payload,"21.5"));
  assert(!strcmp(last_topic,"max/ABCDEF/set"));
  first=publication(buffer,0,"max/ABCDEF/mode/set","auto");
  len=publication(buffer+first,0,"max/ABCDEF/preset/set","boost");
  event(NEWDATA,buffer,first+len); assert(messages==3);
  len=publication(buffer,1,"max/ABCDEF/set","30");
  event(NEWDATA,buffer,len); assert(messages==3); /* retained command is ignored */
  memset(large,'X',sizeof(large)-1); large[sizeof(large)-1]=0;
  first=publication(buffer,0,"max/ABCDEF/set",large);
  len=publication(buffer+first,0,"max/ABCDEF/set","20");
  event(NEWDATA,buffer,first+len); assert(messages==4); /* drain and realign */
  memset(payload,'x',sizeof(payload)-1); payload[sizeof(payload)-1]=0;
  assert(mqtt_publish("test/state",payload));
  assert(!mqtt_publish("test/state","busy"));
  event(0,0,0); assert(sent_len==1000); memcpy(copy,sent,sent_len);
  event(REXMIT,0,0); assert(sent_len==1000 && !memcmp(sent,copy,sent_len));
  event(ACKED,0,0); assert(sent_len>0 && sent_len<1000);
  event(ACKED,0,0); assert(!tx_len);
  {
    char group_attributes[4480]; unsigned int segments = 0;
    memset(group_attributes,'x',sizeof(group_attributes)-1); group_attributes[sizeof(group_attributes)-1] = 0;
    assert(mqtt_publish("max/ABCDEF/attributes",group_attributes));
    event(0,0,0);
    while (tx_len) {
      assert(sent_len && sent_len <= 1000); memcpy(copy,sent,sent_len); first = sent_len;
      event(REXMIT,0,0); assert(sent_len == first && !memcmp(sent,copy,first));
      ++segments; event(ACKED,0,0);
    }
    assert(segments >= 5); /* Full group metadata spans several TCP segments. */
  }
  assert(mqtt_publish_event("test/event","{\"event_type\":\"eco\"}"));
  event(0,0,0); assert(sent[0] == 0x30); event(ACKED,0,0);
  assert(mqtt_publish("test/clear","")); event(0,0,0); assert(sent[0] == 0x31); event(ACKED,0,0);
  {
    uint16_t id;
    uint8_t puback[4]={0x40,2,0,0};
    assert(mqtt_publish_persistent("max/bridge/devices/ABCDEF","snapshot"));
    id=publish_id; event(0,0,0); assert(sent[0]==0x33); event(ACKED,0,0);
    assert(tx_len && publish_waiting && !persisted && !mqtt_publish("test/state","blocked"));
    puback[2]=(id+1)>>8;puback[3]=id+1;event(NEWDATA,puback,4);assert(!persisted && publish_id==id);
    ticks+=125*10;event(0,0,0);assert(sent[0]==0x3b && publish_id==id && diagnostics.puback_timeouts==1);
    event(ACKED,0,0);puback[2]=id>>8;puback[3]=id;event(NEWDATA,puback,4);
    assert(persisted==1 && !tx_len && !publish_id);
    assert(!strcmp(persisted_topic,"max/bridge/devices/ABCDEF") && !strcmp(persisted_payload,"snapshot"));
    event(NEWDATA,puback,4); assert(persisted==1); /* Duplicate PUBACK is harmless. */
  }
  ticks+=125*21; event(0,0,0); assert(sent_len==2 && sent[0]==0xc0);
  event(ACKED,0,0);
  buffer[0]=0xd0; buffer[1]=0;
  event(NEWDATA,buffer,2); assert(!ping_pending);
  ticks+=125*21; event(0,0,0); event(ACKED,0,0);
  ticks+=125*11; event(0,0,0); assert(aborted==1 && !mqtt_online());
  ticks+=retry_delay; mqtt_task(); assert(connection);
  event(CONNECTED,0,0); event(ACKED,0,0);
  { uint8_t denied[]={0x20,2,0,5}; event(NEWDATA,denied,4); }
  assert(aborted==2 && !mqtt_online());
  /* Excessive remaining-length fields must abort rather than overflow. */
  start();
  { uint8_t invalid[]={0x30,0xff,0xff,0xff,0xff}; event(NEWDATA,invalid,5); }
  assert(aborted==3);
  start();
  len=publication(buffer,1,"max/bridge/devices/ABCDEF","snapshot");
  event(NEWDATA,buffer,len);
  assert(!strcmp(last_topic,"max/bridge/devices/ABCDEF") && !strcmp(last_payload,"snapshot"));
  len=publication(buffer,1,"max/bridge/options","{\"hide_week_profiles\":1,\"hide_advanced_settings\":0}");
  event(NEWDATA,buffer,len); assert(!strcmp(last_topic,"max/bridge/options"));
  len=publication(buffer,1,"max/bridge/hide_week_profiles/set","OFF");
  event(NEWDATA,buffer,len); assert(!strcmp(last_topic,"max/bridge/options"));
  mqtt_reconfigure();event(0,0,0);assert(aborted==4 && !connection);
  mqtt_task();assert(connection); /* reconnect without rebooting the Cube */
  /* Lost PUBACKs release transport via reconnect; snapshots can be resent. */
  start();
  assert(mqtt_publish_persistent("max/bridge/options","options"));event(0,0,0);event(ACKED,0,0);
  { unsigned int attempt;
    for(attempt=0;attempt<3;++attempt) { ticks+=125*10;event(0,0,0);if(attempt<2)event(ACKED,0,0); }
  }
  assert(!connection && !mqtt_online() && diagnostics.puback_timeouts==3);
  { uint32_t first_delay=retry_delay;
    ticks+=retry_delay-1;mqtt_task();assert(!connection);++ticks;mqtt_task();assert(connection);
    event(CONNECTED,0,0);
    { uint8_t denied[]={0x20,2,0,5};event(NEWDATA,denied,4); }
    assert(!connection && retry_delay>first_delay && diagnostics.authentication_failures==1);
    assert(diagnostics.connection_attempts==2 && diagnostics.disconnects==2);
  }
  startup_snapshots_test();
  mqtt_reconfigure(); event(0,0,0); /* Close the additional test connection. */
  assert(mqtt_settings_stage("ip","0.0.0.0") && mqtt_settings_save());
  mqtt_reconfigure();mqtt_task();assert(!connection); /* also handles a pending TCP SYN */
  puts("transport OK");
  return 0;
}
