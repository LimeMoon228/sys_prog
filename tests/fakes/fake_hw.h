#ifndef FAKE_HW_H
#define FAKE_HW_H

/* Фейки решти інтерфейсів hw_io.h: час, ШІМ, АЦП, GPIO, кнопка, консоль, генератор натискань, системні сервіси */

#include <stdbool.h>
#include "block_dev.h"
#include "hw_io.h"

#define FAKE_CONSOLE_OUT_MAX 65536u
#define FAKE_SD_SLOTS        128u     /* сектори картки в пам'яті, адреса береться за модулем */
#define FAKE_FIFO_LEN        16u

/* Єдина шкала часу в мкс: millis() = now_us / 1000 */
typedef struct {
  uint32_t now_us;
  uint32_t step_ms;     /* на скільки просувається час при кожному millis() — щоб цикли очікування завершувались */
  uint32_t step_us;     /* те саме для micros() */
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
  uint32_t rises;
} fake_gpio_t;

typedef struct {
  char out[FAKE_CONSOLE_OUT_MAX];
  size_t out_len;
  const char *in;       /* рядок, який «введе» користувач */
  size_t in_pos;
  uint32_t eol_t[FAKE_FIFO_LEN];
  uint8_t eol_n;
  uint32_t dropped;
} fake_console_t;

typedef struct {
  uint32_t t[FAKE_FIFO_LEN];
  bool pressed[FAKE_FIFO_LEN];
  uint8_t n;
  uint8_t r;
  bool level;
} fake_button_t;

typedef struct {
  uint16_t count, press_ms, gap_min, gap_max;
  uint32_t seed;
  uint32_t starts;
} fake_stim_t;

typedef struct {
  uint32_t stack_used, stack_size, heap_used, wraps;
  uint32_t resets;
} fake_sys_t;

/* ЛР4: сервіси ОС для App без ОС — лічильники блокувань і черги повідомлень. Перевіряють два правила виконавчого
   шару: пари lock/unlock симетричні (несиметрична пара на ОС назавжди призупинила б планувальник — журнал проблем
   ЛР4) і під sys lock (vTaskSuspendAll) не береться консоль чи ресурс (блокувальний виклик) */
typedef struct {
  int32_t depth, max_depth;           /* sys lock: поточна і найбільша вкладеність */
  uint32_t locks, unlocks;
  int32_t res_depth[SYS_RES_COUNT];
  uint32_t res_locks, res_unlocks;
  int32_t con_depth;
  uint32_t con_locks, con_unlocks;
  bool blocking_under_lock;
} fake_os_t;

#define FAKE_MSGQ_LEN  8u
#define FAKE_MSGQ_ITEM 64u
typedef struct {
  uint8_t item[FAKE_MSGQ_LEN][FAKE_MSGQ_ITEM];
  size_t item_size;
  uint8_t cap, n, r, w;
  uint32_t sends, full;
} fake_msgq_t;

/* microSD як блоковий пристрій: FAKE_SD_SLOTS секторів пам'яті */
typedef enum { FSD_OK = 0, FSD_FAIL_INIT, FSD_NO_SIZE, FSD_FAIL_WRITE, FSD_FAIL_READ, FSD_CORRUPT } fake_sd_mode_t;

typedef struct {
  uint8_t mem[FAKE_SD_SLOTS][BLOCK_DEV_SECTOR_SIZE];
  uint32_t sectors;            /* ємність, яку «повертає» картка */
  fake_sd_mode_t mode;
  bus_status_t fail_status;
  uint32_t inits, reads, writes;
  uint32_t last_lba;
  int32_t fail_after_writes;   /* >= 0: стільки записів успішні, далі — помилка */
} fake_sd_t;

extern fake_sd_t fake_sd;
extern const block_dev_t fake_sd_dev;

extern fake_time_t fake_time;
extern fake_pwm_t fake_pwm_az, fake_pwm_el;
extern fake_adc_t fake_adc;
extern fake_gpio_t fake_led, fake_prb[3];
extern fake_button_t fake_button;
extern fake_console_t fake_console;
extern fake_stim_t fake_stim;
extern fake_sys_t fake_sys;
extern fake_os_t fake_os;
extern fake_msgq_t fake_logq, fake_longq;

extern const time_src_t fake_time_src;
extern const pwm_out_t fake_pwm_az_out, fake_pwm_el_out;
extern const adc_in_t fake_adc_in;
extern const gpio_out_t fake_led_out, fake_prb_out[3];
extern const button_src_t fake_button_src;
extern const console_t fake_console_io;
extern const stim_t fake_stim_src;
extern const sys_t fake_sys_src;
extern const sys_t fake_sys_os_src;          /* fake_sys_src + lock/unlock/res_lock/res_unlock */
extern const console_t fake_console_os_io;  /* fake_console_io + lock/unlock */
extern const msgq_t fake_logq_io, fake_longq_io;

void fake_hw_reset(void);
void fake_time_advance_ms(uint32_t ms);
/* Чи є в виводі консолі підрядок */
bool fake_console_contains(const char *s);
/* Знайти рядок виводу, що починається з prefix; копіює його (без \r\n) у buf */
bool fake_console_line(const char *prefix, char *buf, size_t size);
void fake_console_clear(void);
/* Черга: місткість cap (<= FAKE_MSGQ_LEN), розмір елемента */
void fake_msgq_setup(fake_msgq_t *q, uint8_t cap, size_t item_size);
bool fake_msgq_pop(fake_msgq_t *q, void *item);
/* Подати фронт кнопки (як переривання) */
void fake_button_edge(uint32_t t_us, bool pressed);
/* Мітка часу CR у «перериванні» прийому */
void fake_console_eol(uint32_t t_us);

#endif /* FAKE_HW_H */
