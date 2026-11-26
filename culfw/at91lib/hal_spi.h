#ifndef __hal_spi_H
#define __hal_spi_H

void spi_init(void);
uint8_t spi_send(uint8_t data);
uint8_t spi_wait_SO_low(void);

#endif /*__ spi_H */
