#ifndef APP_H
#define APP_H

/* Прикладний шар. Не знає про HAL: отримує апаратуру лише через інтерфейси (Interfaces/). */

#include <stdbool.h>
#include <stdint.h>
#include "hw_io.h"
#include "i2c_bus.h"
#include "block_dev.h"

typedef struct {
  const console_t *console;
  const time_src_t *time;
  const i2c_bus_t *i2c;        /* I2C1: SSD1306 і MPU-6050 */
  const block_dev_t *sd;       /* SPI1 + /CS: microSD */
  const pwm_out_t *servo_az;
  const pwm_out_t *servo_el;
  const adc_in_t *ldr_adc;     /* 4 канали: TL, TR, BL, BR */
  const gpio_out_t *led;
  const gpio_out_t *dbg_adc;   /* службовий пін: високий рівень на час вимірювання АЦП */
  const event_src_t *button;
  uint32_t sysclk_hz;
  uint32_t hal_version;        /* 0xMMmmpp00 */
  bool adc_calibrated;
} app_hw_t;

void app_init(const app_hw_t *hw);
void app_loop(void);

/* Виконати команду CLI (те саме, що введення рядка в консоль) */
void app_execute(const char *line);

#endif /* APP_H */
