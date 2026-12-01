#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../recovery.h"
#include "../recovery_http.h"
static unsigned sectors,aborts;static int result=2;
const char *rec_error(void){return "staging region is not erased or owned";}
int rec_receive(uint8_t source,const uint8_t sector[512]){assert(source==REC_NET);assert(sector[0]==0x55);++sectors;return result;}
void rec_abort(uint8_t source){assert(source==REC_NET);++aborts;}
static void feed(rec_http *s,const char *text){rec_http_feed(s,(const uint8_t *)text,strlen(text));}
int main(void){
  rec_http s,t;uint8_t block[512];memset(block,0x55,512);
  block[24]=1;block[25]=block[26]=block[27]=0;
  const char *put="PUT /firmware HTTP/1.1\r\nHost: cube\r\nContent-Length: 512\r\n\r\n";
  rec_http_open(&s);for(unsigned i=0;i<strlen(put);i++)rec_http_feed(&s,(const uint8_t *)put+i,1);
  assert(s.upload&&!s.complete);rec_http_feed(&s,block,12);rec_http_feed(&s,block+12,500);
  assert(s.complete&&s.status==200&&sectors==1);rec_http_close(&s);
  rec_http_open(&s);feed(&s,"GET / HTTP/1.0\r\n\r\n");assert(s.status==200&&s.complete);assert(strstr(rec_http_response(&s),"Cube"));rec_http_close(&s);
  rec_http_open(&s);feed(&s,put);rec_http_open(&t);feed(&t,put);assert(t.status==409);rec_http_close(&t);assert(aborts==1);
  rec_http_close(&s);assert(aborts==2);
  const char *bad[]={"PUT /firmware HTTP/1.1\r\n\r\n",
    "PUT /firmware HTTP/1.1\r\nContent-Length: 4294967808\r\n\r\n",
    "PUT /firmware HTTP/1.1\r\nContent-Length: 512\r\nContent-Length: 512\r\n\r\n",
    "PUT /firmware HTTP/1.1\r\nContent-Length: 512\r\nTransfer-Encoding: chunked\r\n\r\n",
    "PUT /firmware HTTP/1.1\r\nContent-Length: 513\r\n\r\n"};
  for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++){rec_http_open(&s);feed(&s,bad[i]);assert(s.complete&&s.status==400);rec_http_close(&s);}
  rec_http_open(&s);feed(&s,put);result=-1;rec_http_feed(&s,block,512);assert(s.status==422);rec_http_close(&s);
  assert(strstr(rec_http_response(&s),"staging region is not erased or owned"));
  rec_http_open(&s);for(unsigned i=0;i<400;i++)feed(&s,"x");assert(s.status==400);rec_http_close(&s);
  rec_http_open(&s);feed(&s,"PUT /firmware HTTP/1.1\r\nContent-Length: 1024\r\n\r\n");
  result=2;rec_http_feed(&s,block,512);assert(s.status==400);rec_http_close(&s);
  rec_http_open(&s);feed(&s,"PUT /firmware HTTP/1.1\r\nContent-Length: 1024\r\n\r\n");
  result=1;rec_http_feed(&s,block,512);assert(s.status==400);rec_http_close(&s);
  puts("HTTP segmented requests, framing bounds, competing clients and invalid firmware OK");
}
