/* Exercise the SAM7 task with a host that stops reading its USB endpoint. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ARM
#define SAM7
#define TTY_BUFSIZE 128
#define DATABUFFERSIZEOUT 64
#define _CDC_H_
#define USBD_STATUS_SUCCESS 0
#define USB_IsConnected connected
#include "../../../clib/ringbuffer.h"

typedef void (*TransferCallback)(void *, unsigned char, unsigned int, unsigned int);
static int connected = 1, locked, writes, inputs;
static TransferCallback completion;
static void *transfer_data;
static unsigned int transfer_length;
rb_t TTY_Tx_Buffer;
void (*output_flush_func)(void);
void CDC_Task(void);
static void input_handle_func(uint8_t channel) { (void)channel; ++inputs; }
static unsigned char CDCDSerialDriver_Write(void *data, unsigned int length,
                                            TransferCallback callback, void *arg)
{
  (void)arg;
  ++writes;
  if (locked) return 1;
  assert(!completion);
  transfer_data = data; transfer_length = length; completion = callback;
  return USBD_STATUS_SUCCESS;
}
#include "../../../clib/cdc.c"

uint8_t rb_get(rb_t *rb)
{
  uint8_t value;
  assert(rb->nbytes);
  value = rb->buf[rb->getoff];
  rb->getoff = (rb->getoff + 1) % TTY_BUFSIZE;
  --rb->nbytes;
  return value;
}
static void enqueue(const char *text)
{
  while (*text) {
    assert(TTY_Tx_Buffer.nbytes < TTY_BUFSIZE);
    TTY_Tx_Buffer.buf[TTY_Tx_Buffer.putoff] = *text++;
    TTY_Tx_Buffer.putoff = (TTY_Tx_Buffer.putoff + 1) % TTY_BUFSIZE;
    ++TTY_Tx_Buffer.nbytes;
  }
}
static void complete(unsigned char status)
{
  TransferCallback callback = completion;
  assert(callback); completion = 0;
  callback(0, status, transfer_length, 0);
}
int main(void)
{
  unsigned int i;
  enqueue("first"); CDC_Task();
  assert(writes == 1 && transfer_length == 5 && !TTY_Tx_Buffer.nbytes);
  enqueue("second");
  for (i = 0; i < 1000; ++i) CDC_Task();
  assert(writes == 1 && inputs == 1001 && TTY_Tx_Buffer.nbytes == 6);
  assert(!memcmp(transfer_data, "first", 5)); /* Pending USB data stays intact. */
  complete(0);
  locked = 1; CDC_Task();
  assert(writes == 2 && !completion && usb_tx_pending == 6);
  enqueue("third");
  locked = 0; CDC_Task();
  assert(writes == 3 && transfer_length == 6);
  assert(!memcmp(transfer_data, "second", 6)); /* Locked transfers are retried. */
  assert(TTY_Tx_Buffer.nbytes == 5);
  connected = 0; CDC_Task();
  assert(writes == 3 && TTY_Tx_Buffer.nbytes == 5);
  complete(3); /* A USB bus reset releases the in-flight buffer. */
  connected = 1; CDC_Task();
  assert(writes == 4 && transfer_length == 5);
  assert(!memcmp(transfer_data, "third", 5));
  complete(0); CDC_Task(); assert(writes == 4);
  puts("nonblocking USB CDC OK");
  return 0;
}
