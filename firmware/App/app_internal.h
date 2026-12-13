#ifndef APP_INTERNAL_H
#define APP_INTERNAL_H

/* Спільний стан прикладного шару (не для використання поза App/) */

#include "app.h"
#include "button.h"
#include "config.h"
#include "control.h"
#include "ldr.h"
#include "logbook.h"
#include "mpu6050.h"
#include "perf.h"
#include "quadrant.h"
#include "servo.h"
#include "ssd1306.h"
#include "sunsim.h"

#define APP_LINE_MAX             64u
#define APP_IMU_PERIOD_MS        100u    /* FR-13: порив > 100 °/с протягом 0,5 с — 5 вибірок поспіль */
#define APP_TILT_EVERY           10u     /* нахил — раз на секунду (кожна 10-та вибірка IMU) */
#define APP_TILT_COS_X10000      9962u   /* cos 5° */
#define APP_GUST_MDPS            100000  /* 100 °/с */
#define APP_GUST_MS              500u
#define APP_RETRY_MS             5000u   /* повторна ініціалізація пристрою, що відмовив */
#define APP_EVQ_LEN              8u      /* черга подієвих записів журналу (на ОС — довжина xQueue у Rtos/) */
#define APP_REACT_DEADLINE_US    100000u /* реакція на кнопку і на команду CLI — 100 мс (FR-09; для кнопки — так само) */
#define APP_CTRL_TOL_US          2000u   /* FR-01: період 50 ± 2 мс */

#define APP_SD_PATTERN_LEN       16u
#define APP_LDR_RAW_MIN          16u
#define APP_LDR_RAW_MAX          4079u
#define APP_MPU_NORM_MIN_MG      900u
#define APP_MPU_NORM_MAX_MG      1100u

/* Задачі — app_task_t (app.h) */
/* Окремі блокувальні виклики */
enum { B_ADC = 0, B_MPU, B_OLED_FRAME, B_OLED_PAGE, B_SD_WRITE, B_SD_READ, B_UART_LINE, B_COUNT };

/* Ідентифікатори подій трасування */
enum {
  EV_BOOT = 1, EV_WRAP, EV_FIRST_ADC, EV_FIRST_IMU, EV_FIRST_OLED, EV_SD_READY,
  EV_BTN_DOWN, EV_BTN_UP, EV_BTN_REACT, EV_MODE,
  EV_CLI_RX, EV_CLI_START, EV_CLI_DONE,
  EV_LOCK, EV_UNLOCK, EV_LIMIT, EV_NIGHT, EV_DAY, EV_TILT, EV_GUST, EV_RESUME, EV_SUN,
  EV_DUMP_START, EV_DUMP_END, EV_I2C_ERR, EV_SD_ERR, EV_RECOVER, EV_LOG_LOST,
  EV_OS_SWITCH, EV_OS_HOG0, EV_OS_HOG1, EV_OS_START,   /* = APP_EV_OS_* (app.h), пише виконавчий шар ОС */
  EV_COUNT
};

typedef struct {
  const app_hw_t *hw;
  cfg_t cfg;
  bool cfg_loaded;           /* калібрування прочитано з картки з правильною CRC */
  ldr_params_t ldr;
  servo_t servo_az;
  servo_t servo_el;
  ssd1306_t oled;
  mpu6050_t mpu;
  bool adc_ok;
  bool oled_ok;
  bool mpu_ok;
  bool sd_ok;
  bool st_critical;          /* ADC або TIM3 не пройшли self-test: режим ERROR */
  uint32_t sd_sectors;

  ctl_t ctl;
  sunsim_t sun;
  logbook_t log;
  btn_t btn;
  uint16_t raw[QUAD_COUNT];  /* останні виміряні коди АЦП */
  mpu6050_data_t imu;
  bool tilt;
  bool gust;
  uint32_t gust_ms;
  uint8_t imu_count;
  uint8_t tlm_hz;
  uint8_t oled_page;         /* порційне оновлення: наступна сторінка; SSD1306_PAGES — кадр передано */

  /* розклад, мс */
  uint32_t t_ctrl;
  uint32_t t_ctrl_prev;
  uint32_t t_imu;
  uint32_t t_oled;
  uint32_t t_tlm;
  uint32_t t_log;
  uint32_t t_retry_mpu;      /* окремо для кожного пристрою: спільна мітка відкладала відновлення OLED, */
  uint32_t t_retry_oled;     /* поки MPU відмовляв (знайдено тестом, журнал проблем ЛР3) */
  bool led_level;
  bool first_imu;
  bool first_oled;
  bool first_adc;

  /* подієві записи журналу чекають у черзі hw->logq і пишуться задачею log */
  uint32_t evq_lost;
  uint32_t log_errors;

  /* вимірювання */
  uint32_t boot_us;
  uint32_t loop_prev_us;
  bool loop_have_prev;
  uint32_t wraps_seen;
  perf_stat_t task[APP_T_COUNT];
  perf_stat_t blk[B_COUNT];
  perf_stat_t loop_period;
  perf_stat_t loop_exec;
  perf_stat_t lat_btn;
  perf_stat_t lat_cli;
  uint32_t lat_btn_hist[PERF_HIST_BINS];
  uint32_t lat_cli_hist[PERF_HIST_BINS];
  uint32_t lat_btn_over;
  uint32_t lat_cli_over;
  perf_period_t per_ctrl;
  perf_period_t per_imu;
  perf_load_t load;
  trace_t trace;
  volatile bool trace_frozen;   /* друк trace: нові події не пишуться */
  uint32_t rx_drop_base;

  char line[APP_LINE_MAX];
  uint8_t line_len;
  uint32_t line_eol_us;
  bool line_eol_valid;

  uint8_t sector[BLOCK_DEV_SECTOR_SIZE];   /* робочий буфер: self-test, калібрування, читання журналу */
  uint8_t sector_owner;      /* 1 — у буфері сектор журналу, прочитаний log dump (кеш дійсний); 0 — інше */
} app_ctx_t;

/* Перевірка microSD: ініціалізація, ємність, запис шаблону в останній сектор, читання, порівняння */
typedef struct {
  bus_status_t st;
  const char *step;
  uint32_t sectors;
  uint32_t lba;
  bool match;
} app_sd_result_t;

extern app_ctx_t g_app;
extern const uint8_t app_sd_pattern[APP_SD_PATTERN_LEN];
extern const char *const app_task_names[APP_T_COUNT];
extern const char *const app_blk_names[B_COUNT];
extern const char *const app_ev_names[EV_COUNT];

uint32_t app_us(void);
uint32_t app_ms(void);
void app_probe(uint8_t probe, bool level);
/* Ділянка, яку інші задачі не перервуть (на ОС — заборона перемикання; без ОС — нічого) */
void app_lock(void);
void app_unlock(void);
/* Журнал і робочий буфер сектора (log, longop, cli): на ОС — м'ютекс */
void app_log_lock(void);
void app_log_unlock(void);
/* Луна символу в консоль (без статистики рядків) */
void app_echo(char ch);
void app_trace(uint8_t id, uint32_t t_us, uint16_t arg);
const char *app_ev_name(uint8_t id);
void app_blk_add(uint8_t blk, uint32_t t0_us);
bus_status_t app_read_ldr(app_ctx_t *ctx, uint16_t raw[QUAD_COUNT]);
void app_sd_check(app_ctx_t *ctx, app_sd_result_t *r);
uint32_t app_cfg_lba(const app_ctx_t *ctx);
bus_status_t app_cfg_load(app_ctx_t *ctx);
bus_status_t app_cfg_save(app_ctx_t *ctx);
void app_apply_servo_limits(app_ctx_t *ctx);
void app_set_mode(app_ctx_t *ctx, ctl_mode_t m, uint8_t cause);
void app_log_event(app_ctx_t *ctx, uint8_t type, uint16_t arg);
bus_status_t app_log_write(app_ctx_t *ctx, uint8_t type, uint16_t arg);
void app_stats_reset(app_ctx_t *ctx);
void app_draw_oled(app_ctx_t *ctx);
bool app_led_level(ctl_mode_t mode, bool night, uint32_t now_ms);

/* selftest.c: повертає кількість FAIL; вивід — рядки «ST <пристрій> <OK|WARN|FAIL> ключ=значення ...» */
int selftest_run(app_ctx_t *ctx);

/* cli.c */
void cli_feed(app_ctx_t *ctx, char c);
void cli_execute(app_ctx_t *ctx, const char *line);
/* Команда довга (> 100 мс): на ОС її виконує задача longop, а CLI лишається вільним */
bool cli_is_long(const char *line);

#endif /* APP_INTERNAL_H */
