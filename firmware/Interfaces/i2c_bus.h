#ifndef I2C_BUS_H
#define I2C_BUS_H

#include <stddef.h>
#include <stdint.h>
#include "bus_status.h"

/* Контракт шини I2C для драйверів. Адреси 7-бітні. */
typedef struct {
  /* START, адреса+W, STOP: чи відповідає пристрій ACK */
  bus_status_t (*probe)(void *ctx, uint8_t addr7);
  /* START, адреса+W, data[0..len-1], STOP */
  bus_status_t (*write)(void *ctx, uint8_t addr7, const uint8_t *data, size_t len);
  /* START, адреса+W, wr[], повторний START (або STOP + START — на розсуд платформи), адреса+R, rd[], STOP.
     Покажчик регістру пристрою має зберігатися між фазами — для MPU-6050 і SSD1306 це так */
  bus_status_t (*write_read)(void *ctx, uint8_t addr7, const uint8_t *wr, size_t wr_len,
                             uint8_t *rd, size_t rd_len);
  /* ЛР4: утримати шину на кілька транзакцій (кадр OLED). Кожна транзакція й так неподільна; вкладені виклики
     дозволені. NULL — шина не спільна для задач (без ОС, тести) */
  void (*lock)(void *ctx);
  void (*unlock)(void *ctx);
  void *ctx;
} i2c_bus_t;

#endif /* I2C_BUS_H */
