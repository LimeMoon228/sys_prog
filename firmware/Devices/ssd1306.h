#ifndef SSD1306_H
#define SSD1306_H

/* Драйвер OLED 128x64 на SSD1306 (I2C). Залежить лише від i2c_bus_t. */

#include <stdint.h>
#include "i2c_bus.h"

#define SSD1306_ADDR       0x3Cu   /* SA0 = 0 (datasheet Rev 1.1, с. 19) */
#define SSD1306_WIDTH      128u
#define SSD1306_HEIGHT     64u
#define SSD1306_PAGES      (SSD1306_HEIGHT / 8u)
#define SSD1306_FB_SIZE    (SSD1306_WIDTH * SSD1306_PAGES)

#define SSD1306_CTRL_CMD   0x00u   /* control byte: далі команди */
#define SSD1306_CTRL_DATA  0x40u   /* control byte: далі дані GDDRAM */

typedef struct {
  const i2c_bus_t *bus;
  uint8_t addr;
  uint8_t fb[SSD1306_FB_SIZE];     /* буфер кадру: сторінка = 8 рядків, байт = стовпчик */
} ssd1306_t;

bus_status_t ssd1306_init(ssd1306_t *dev, const i2c_bus_t *bus, uint8_t addr);
void ssd1306_clear(ssd1306_t *dev);
/* Текст шрифтом 5x7 (A-Z, 0-9, пробіл і . , : = - + % / _ #); col — піксель, page — 0..7 */
void ssd1306_text(ssd1306_t *dev, uint8_t col, uint8_t page, const char *s);
/* Горизонтальна смуга довжиною len пікселів у сторінці page */
void ssd1306_bar(ssd1306_t *dev, uint8_t col, uint8_t page, uint8_t len);
bus_status_t ssd1306_flush(ssd1306_t *dev);
/* Передати одну сторінку (128 Б) — для порційного оновлення кадру за кілька проходів головного циклу */
bus_status_t ssd1306_flush_page(ssd1306_t *dev, uint8_t page);

/* Таблиця команд ініціалізації (для тестів послідовності) */
extern const uint8_t ssd1306_init_cmds[];
extern const uint8_t ssd1306_init_cmds_len;

#endif /* SSD1306_H */
