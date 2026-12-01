#ifndef CUBE_RECOVERY_H
#define CUBE_RECOVERY_H
#include <stdint.h>
#define REC_APP_START 0x00110000u
#define REC_APP_META  0x0013ff00u
#define REC_MAX_IMAGE (REC_APP_META-REC_APP_START)
#define REC_STAGE_IMAGE 512u
#define REC_STAGE_BYTES (REC_STAGE_IMAGE+REC_MAX_IMAGE)
#define REC_UF2_FAMILY 0x43554245u /* Private family ID, not an assigned UF2 ID. */
#define REC_USB 1u
#define REC_NET 2u
typedef struct {
  uint8_t magic[8];
  uint32_t version, target, size, crc, reserved[2];
  uint8_t signature[64];
} rec_manifest;
/* Platform adapters: return 1 for success, 0 for failure. Storage offsets
 * address 256 useful bytes per physical AT45 page; spare bytes are preserved. */
int rec_store_read(uint32_t offset,void *data,uint32_t length);
int rec_store_write(uint32_t offset,const void *data,uint32_t length);
int rec_flash_read(uint32_t address,void *data,uint32_t length);
int rec_flash_write(uint32_t address,const void *data,uint32_t length);
const uint8_t *rec_public_key(void);

void rec_init(void);
void rec_abort(uint8_t source);
/* 0 ignored (not UF2), 1 accepted, 2 complete, negative rejected. */
int rec_receive(uint8_t source,const uint8_t sector[512]);
int rec_pending(void);
int rec_app_valid(void);
int rec_install(void);
uint8_t rec_owner(void);
uint32_t rec_received(void);
const char *rec_error(void);
uint32_t rec_crc32(uint32_t crc,const void *data,uint32_t length);
int rec_frame_valid(const uint8_t *frame,unsigned length);
#endif
