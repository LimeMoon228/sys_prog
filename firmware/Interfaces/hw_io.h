#ifndef HW_IO_H
#define HW_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "bus_status.h"

/* Канал ШІМ із періодом, заданим платформою (для серво — 20 мс) */
typedef struct {
  bus_status_t (*set_pulse_us)(void *ctx, uint32_t pulse_us);
  uint32_t (*get_pulse_us)(void *ctx);
  void *ctx;
} pwm_out_t;

/* Набір аналогових входів; index — логічний номер каналу (0..channels-1) */
typedef struct {
  bus_status_t (*read)(void *ctx, uint8_t index, uint16_t *raw);
  uint8_t channels;
  uint8_t resolution_bits;
  uint32_t vref_mv;
  void *ctx;
} adc_in_t;

/* Час. micros() — 32-бітний лічильник мікросекунд (на платі — TIM14 + розширення в перериванні), переповнюється
   кожні 2^32 мкс = 71,6 хв; різниця двох беззнакових значень коректна, якщо інтервал коротший за це */
typedef struct {
  uint32_t (*millis)(void *ctx);
  uint32_t (*micros)(void *ctx);
  void (*delay_ms)(void *ctx, uint32_t ms);
  void *ctx;
} time_src_t;

typedef struct {
  void (*write)(void *ctx, bool level);
  void *ctx;
} gpio_out_t;

/* Кнопка: фронти з антибрязкотом і мітками часу, зафіксованими в перериванні */
typedef struct {
  /* Наступний фронт з черги: момент (micros) і новий стан (true — натиснута); false — черга порожня */
  bool (*pop_edge)(void *ctx, uint32_t *t_us, bool *pressed);
  /* Поточний рівень входу (true — натиснута) */
  bool (*is_pressed)(void *ctx);
  void *ctx;
} button_src_t;

/* Текстова консоль: read_char() повертає -1, якщо прийнятих символів немає.
   lock/unlock (ЛР4) — виключний доступ до передавача на час одного рядка, щоб рядки різних задач не змішувались;
   NULL — без ОС (super loop, тести) */
typedef struct {
  void (*write)(void *ctx, const char *buf, size_t len);
  void (*lock)(void *ctx);
  void (*unlock)(void *ctx);
  int (*read_char)(void *ctx);
  /* Момент (micros) прийому чергового символу кінця рядка CR/LF — фіксується в перериванні прийому */
  bool (*pop_eol)(void *ctx, uint32_t *t_us);
  /* Скільки прийнятих байтів втрачено: кільцевий буфер повний або переповнення приймача (ORE) */
  uint32_t (*rx_dropped)(void *ctx);
  void *ctx;
} console_t;

/* Генератор тестових натискань кнопки на апаратному таймері (стенд форми B, ЛР3 п. 6.2.2):
   count натискань тривалістю press_ms з випадковими паузами gap_min_ms..gap_max_ms (xorshift32 від seed) */
typedef struct {
  void (*start)(void *ctx, uint16_t count, uint16_t press_ms, uint16_t gap_min_ms, uint16_t gap_max_ms,
                uint32_t seed);
  uint16_t (*remaining)(void *ctx);
  void *ctx;
} stim_t;

/* Черга повідомлень фіксованого розміру між задачами (ЛР4): на FreeRTOS — xQueue, у тестах — фейк.
   timeout_ms: 0 — не чекати, TIMEOUT_FOREVER — чекати без обмеження */
#define TIMEOUT_FOREVER 0xFFFFFFFFu
typedef struct {
  bool (*send)(void *ctx, const void *item, uint32_t timeout_ms);    /* false — черга повна */
  bool (*receive)(void *ctx, void *item, uint32_t timeout_ms);       /* false — порожня */
  void *ctx;
} msgq_t;

/* Системні сервіси: пам'ять і перезапуск */
typedef struct {
  uint32_t (*stack_used)(void *ctx);   /* виміряна глибина стека (stack painting), Б */
  uint32_t (*stack_size)(void *ctx);   /* розмір зафарбованої області (від кінця .bss/heap до вершини), Б */
  uint32_t (*heap_used)(void *ctx);    /* скільки байтів видав _sbrk (heap) */
  uint32_t (*timer_wraps)(void *ctx);  /* скільки разів переповнився 32-бітний micros() */
  void (*reset)(void *ctx);            /* програмний перезапуск МК */
  /* Коротка ділянка, яку інші задачі не можуть перервати (ЛР4: заборона перемикання задач, переривання
     працюють). Захищає стан, спільний для кількох задач. NULL — без ОС */
  void (*lock)(void *ctx);
  void (*unlock)(void *ctx);
  /* Ресурс, яким кілька задач користуються довше за мить (ЛР4: м'ютекс з успадкуванням пріоритету).
     SYS_RES_LOG — журнал на картці разом із робочим буфером сектора. NULL — без ОС */
  void (*res_lock)(void *ctx, uint8_t res);
  void (*res_unlock)(void *ctx, uint8_t res);
  void *ctx;
} sys_t;

enum { SYS_RES_LOG = 0, SYS_RES_COUNT };

#endif /* HW_IO_H */
