#ifndef FAKE_HW_H
#define FAKE_HW_H

/* Фейки решти інтерфейсів hw_io.h: час, ШІМ, АЦП, GPIO, подія кнопки, консоль */

#include <stdbool.h>
#include "block_dev.h"
#include "hw_io.h"

#define FAKE_CONSOLE_OUT_MAX 16384u

typedef struct {
  uint32_t now_ms;
  uint32_t step_ms;     /* на скільки просувається час при кожному millis() — щоб цикли очікування завершувались */
} fake_time_t;

typedef struct {
  uint32_t pulse_us;
  uint32_t sets;
} fake_pwm_t;

typedef struct {
  uint16_t raw[4];
  int fail_index;       /* -1 — без помилок */
  bus_status_t fail_status;
  uint32_t reads;
} fake_adc_t;

typedef struct {
  bool level;
  uint32_t writes;
} fake_gpio_t;

typedef struct {
  char out[FAKE_CONSOLE_OUT_MAX];
  size_t out_len;
  const char *in;       /* рядок, який «введе» користувач */
  size_t in_pos;
} fake_console_t;

/* microSD як блоковий пристрій: 4 сектори пам'яті, адреса береться за модулем 4 */
typedef enum { FSD_OK = 0, FSD_FAIL_INIT, FSD_NO_SIZE, FSD_FAIL_WRITE, FSD_FAIL_READ, FSD_CORRUPT } fake_sd_mode_t;

typedef struct {
  uint8_t mem[4][BLOCK_DEV_SECTOR_SIZE];
  uint32_t sectors;            /* ємність, яку «повертає» картка */
  fake_sd_mode_t mode;
  bus_status_t fail_status;
  uint32_t inits, reads, writes;
  uint32_t last_lba;
} fake_sd_t;

extern fake_sd_t fake_sd;
extern const block_dev_t fake_sd_dev;

extern fake_time_t fake_time;
extern fake_pwm_t fake_pwm_az, fake_pwm_el;
extern fake_adc_t fake_adc;
extern fake_gpio_t fake_led, fake_dbg;
extern int fake_button_events;
extern fake_console_t fake_console;

extern const time_src_t fake_time_src;
extern const pwm_out_t fake_pwm_az_out, fake_pwm_el_out;
extern const adc_in_t fake_adc_in;
extern const gpio_out_t fake_led_out, fake_dbg_out;
extern const event_src_t fake_button_src;
extern const console_t fake_console_io;

void fake_hw_reset(void);
/* Чи є в виводі консолі підрядок */
bool fake_console_contains(const char *s);
/* Знайти рядок виводу, що починається з prefix; копіює його (без \r\n) у buf */
bool fake_console_line(const char *prefix, char *buf, size_t size);
void fake_console_clear(void);

#endif /* FAKE_HW_H */
