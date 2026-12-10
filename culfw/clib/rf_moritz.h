#ifndef _RF_MORITZ_H
#define _RF_MORITZ_H

#include <stdint.h>                     // for uint8_t

#define MAX_MORITZ_MSG 30
#ifdef CUBE_RX_PIPELINE
void moritz_rx_service(void);
void moritz_rx_process(void);
void moritz_rx_reset(void);
uint8_t moritz_rx_pending(void);
void moritz_rx_diagnostics(void);
#endif

extern uint8_t moritz_on;

void rf_moritz_init(void);
void rf_moritz_task(void);
void moritz_func(char *in);
#ifdef HAS_MQTT
#ifdef CUBE_RADIO_DIAGNOSTICS
void moritz_radio_diagnostics(void);
#endif
uint8_t moritz_async_busy(void);
void moritz_async_task(void);
void moritz_async_abort(void);
uint8_t moritz_mqtt_send(const uint8_t *data, uint8_t preamble);
void moritz_mqtt_cancel(void);
#endif

#endif
