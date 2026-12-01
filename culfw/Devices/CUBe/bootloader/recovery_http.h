#ifndef CUBE_RECOVERY_HTTP_H
#define CUBE_RECOVERY_HTTP_H
#include <stdint.h>
typedef struct {
  char header[384];
  char failure[256];
  uint8_t sector[512];
  uint32_t length,received;
  uint32_t last_activity;
  uint16_t header_length,sector_length,status;
  uint8_t upload,complete;
} rec_http;
void rec_http_open(rec_http *s);
void rec_http_feed(rec_http *s,const uint8_t *data,unsigned length);
void rec_http_close(rec_http *s);
const char *rec_http_response(const rec_http *s);
#endif
