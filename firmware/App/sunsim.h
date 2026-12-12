#ifndef SUNSIM_H
#define SUNSIM_H

/* Модель об'єкта для форми B (Wokwi). У симуляторі освітленість фоторезисторів задається повзунками і не залежить
   від кута сервоприводів, тобто контур стеження фізично розімкнений. Модель рахує, що «бачив» би квадрантний датчик
   з перегородкою на панелі, повернутій на (az, el), від джерела в (sun_az, sun_el), і підставляє ці коди замість
   виміряних. Самі перетворення АЦП виконуються як завжди — час задачі керування не змінюється. На залізі — вимкнена. */

#include <stdbool.h>
#include <stdint.h>
#include "quadrant.h"

#define SUN_SHADOW_DDEG 300   /* похибка датчика насичується (±100 %) при відхиленні 30° */

typedef struct {
  bool on;
  int32_t az;            /* 0,1° */
  int32_t el;
  uint16_t intensity_pm; /* 1000 — повне світло, 0 — ніч */
} sunsim_t;

/* Положення джерела задає сценарій (команда sun): стрибок — для часу встановлення FR-03, кроки — рух сонця */
void sunsim_set(sunsim_t *s, int32_t az, int32_t el, uint16_t intensity_pm);
/* Коди АЦП, які дав би датчик при положенні панелі (pos_az, pos_el) */
void sunsim_raw(const sunsim_t *s, uint16_t pos_az, uint16_t pos_el, uint16_t full_scale, uint16_t raw[QUAD_COUNT]);

#endif /* SUNSIM_H */
