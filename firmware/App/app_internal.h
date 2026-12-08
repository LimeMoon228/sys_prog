#ifndef APP_INTERNAL_H
#define APP_INTERNAL_H

/* Спільний стан прикладного шару (не для використання поза App/) */

#include "app.h"
#include "ldr.h"
#include "mpu6050.h"
#include "quadrant.h"
#include "servo.h"
#include "ssd1306.h"

#define APP_SAMPLE_PERIOD_MS     50u     /* PRD, FR-01 */
#define APP_TELEMETRY_PERIOD_MS  1000u
#define APP_LINE_MAX             64u

#define APP_SD_PATTERN_LEN       16u     /* шаблон повторюється 32 рази на сектор 512 Б */

#define APP_LDR_RAW_MIN          16u     /* нижче — замикання вузла на GND */
#define APP_LDR_RAW_MAX          4079u   /* вище — обрив LDR або повна темрява */
#define APP_MPU_NORM_MIN_MG      900u    /* у спокої |a| = 1 g ± 10 % */
#define APP_MPU_NORM_MAX_MG      1100u

typedef struct {
  const app_hw_t *hw;

  ldr_params_t ldr;
  servo_t servo_az;
  servo_t servo_el;
  ssd1306_t oled;
  mpu6050_t mpu;
  bool oled_ok;
  bool mpu_ok;
  bool sd_ok;

  uint16_t ldr_raw[QUAD_COUNT];
  quad_error_t qerr;
  mpu6050_data_t imu;

  bool telemetry;
  uint32_t last_sample_ms;
  uint32_t last_telemetry_ms;
  bool led_state;
  uint8_t button_step;

  uint8_t sector[BLOCK_DEV_SECTOR_SIZE];   /* буфер перевірки microSD */

  char line[APP_LINE_MAX];
  uint8_t line_len;
} app_ctx_t;

/* Перевірка microSD: ініціалізація, ємність, запис шаблону в останній сектор, читання, порівняння */
typedef struct {
  bus_status_t st;     /* перша помилка або BUS_OK */
  const char *step;    /* init | size | write | read | compare | done */
  uint32_t sectors;
  uint32_t lba;
  bool match;
} app_sd_result_t;

extern app_ctx_t g_app;
extern const uint8_t app_sd_pattern[APP_SD_PATTERN_LEN];

void app_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
bus_status_t app_sample_ldr(app_ctx_t *ctx);
void app_draw_oled(app_ctx_t *ctx, const char *status_line);
void app_sd_check(app_ctx_t *ctx, app_sd_result_t *r);

/* selftest.c: повертає кількість FAIL; вивід — рядки «ST <пристрій> <OK|WARN|FAIL> ключ=значення ...» */
int selftest_run(app_ctx_t *ctx);

/* cli.c */
void cli_feed(app_ctx_t *ctx, char c);
void cli_execute(app_ctx_t *ctx, const char *line);

#endif /* APP_INTERNAL_H */
