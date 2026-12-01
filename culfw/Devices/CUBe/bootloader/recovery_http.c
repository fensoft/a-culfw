#include "recovery_http.h"
#include "recovery.h"
#include <string.h>
static rec_http *active;
static void finish(rec_http *s,unsigned status){s->status=status;s->complete=1;}
static int prefix(const char *text,const char *name){
  while(*name){char a=*text++,b=*name++;if(a>='A'&&a<='Z')a+=32;if(a!=b)return 0;}return 1;
}
static void headers(rec_http *s){
  char *p=strstr(s->header,"\r\n");unsigned seen=0;
  if(!p){finish(s,400);return;}
  *p=0;
  if(!strcmp(s->header,"GET / HTTP/1.0")||!strcmp(s->header,"GET / HTTP/1.1")){finish(s,200);return;}
  if(strcmp(s->header,"PUT /firmware HTTP/1.0")&&strcmp(s->header,"PUT /firmware HTTP/1.1")){finish(s,404);return;}
  p+=2;
  while(*p){
    char *end=strstr(p,"\r\n");if(!end){finish(s,400);return;}*end=0;
    if(prefix(p,"content-length:")){
      if(seen++){finish(s,400);return;}
      const char *q=p+15;while(*q==' '||*q=='\t')q++;
      if(*q<'0'||*q>'9'){finish(s,400);return;}
      while(*q>='0'&&*q<='9'){
        if(s->length>(REC_MAX_IMAGE*2u)/10u){finish(s,400);return;}
        s->length=s->length*10u+(unsigned)(*q++-'0');
      }
      while(*q==' '||*q=='\t')q++;
      if(*q){finish(s,400);return;}
    }else if(prefix(p,"transfer-encoding:")||prefix(p,"expect:")){finish(s,400);return;}
    p=end+2;
  }
  if(!seen||!s->length||s->length>REC_MAX_IMAGE*2u||s->length%512u){finish(s,400);return;}
  if(active&&active!=s){finish(s,409);return;}
  active=s;s->upload=1;
}
void rec_http_open(rec_http *s){memset(s,0,sizeof(*s));}
void rec_http_close(rec_http *s){if(active==s){rec_abort(REC_NET);active=0;}}
void rec_http_feed(rec_http *s,const uint8_t *data,unsigned length){
  while(length--&&!s->complete){
    uint8_t byte=*data++;
    if(!s->upload){
      if(s->header_length>=sizeof(s->header)-1){finish(s,400);break;}
      s->header[s->header_length++]=(char)byte;s->header[s->header_length]=0;
      if(s->header_length>=4&&!memcmp(s->header+s->header_length-4,"\r\n\r\n",4))headers(s);
    }else{
      s->sector[s->sector_length++]=byte;s->received++;
      if(s->sector_length==512){
        uint32_t count=(uint32_t)s->sector[24]|((uint32_t)s->sector[25]<<8)
          |((uint32_t)s->sector[26]<<16)|((uint32_t)s->sector[27]<<24);
        if(count!=s->length/512u){finish(s,400);break;}
        int result=rec_receive(REC_NET,s->sector);s->sector_length=0;
        if(result<=0){
          static const char prefix[]="HTTP/1.0 422 Unprocessable Entity\r\nConnection: close\r\nContent-Type: text/plain\r\n\r\n";
          const char *reason=result<0?rec_error():"invalid UF2 sector";
          size_t n=strlen(reason),offset=sizeof(prefix)-1;
          if(n>sizeof(s->failure)-offset-1)n=sizeof(s->failure)-offset-1;
          memcpy(s->failure,prefix,offset);memcpy(s->failure+offset,reason,n);s->failure[offset+n]=0;
          finish(s,422);break;
        }
        if(result==2){finish(s,s->received==s->length?200:400);break;}
      }
      if(s->received==s->length){finish(s,422);break;}
    }
  }
}
const char *rec_http_response(const rec_http *s){
  if(s->status==422&&s->failure[0])return s->failure;
  if(s->status==200&&s->upload)return "HTTP/1.0 200 OK\r\nConnection: close\r\nContent-Type: text/plain\r\n\r\nVerified. Installing firmware.\n";
  if(s->status==200)return "HTTP/1.0 200 OK\r\nConnection: close\r\nContent-Type: text/plain\r\n\r\nCube recovery v4. PUT a signed UF2 file to /firmware, or copy it to the USB drive.\n";
  if(s->status==409)return "HTTP/1.0 409 Conflict\r\nConnection: close\r\n\r\nAnother upload is active.\n";
  if(s->status==422)return "HTTP/1.0 422 Unprocessable Entity\r\nConnection: close\r\n\r\nFirmware rejected. Check key, format, layout and staging space.\n";
  if(s->status==404)return "HTTP/1.0 404 Not Found\r\nConnection: close\r\n\r\nUse GET / or PUT /firmware.\n";
  return "HTTP/1.0 400 Bad Request\r\nConnection: close\r\n\r\nInvalid request. Use a fixed Content-Length, without chunked encoding.\n";
}
