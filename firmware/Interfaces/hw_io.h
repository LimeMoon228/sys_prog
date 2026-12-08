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

typedef struct {
  uint32_t (*millis)(void *ctx);
  void (*delay_ms)(void *ctx, uint32_t ms);
  void *ctx;
} time_src_t;

typedef struct {
  void (*write)(void *ctx, bool level);
  void *ctx;
} gpio_out_t;

/* Подія з переривання (кнопка): take() повертає true один раз на кожну подію */
typedef struct {
  bool (*take)(void *ctx);
  void *ctx;
} event_src_t;

/* Текстова консоль: read_char() повертає -1, якщо прийнятих символів немає */
typedef struct {
  void (*write)(void *ctx, const char *buf, size_t len);
  int (*read_char)(void *ctx);
  void *ctx;
} console_t;

#endif /* HW_IO_H */
