#ifndef QUADRANT_H
#define QUADRANT_H

/* Похибки наведення квадрантного датчика (PRD, «Система координат і позначення").
   Порядок каналів: TL, TR, BL, BR. Більше світла -> менший код АЦП, тому яскравість b = full_scale - raw. */

#include <stdint.h>

enum { QUAD_TL = 0, QUAD_TR, QUAD_BL, QUAD_BR, QUAD_COUNT };

typedef struct {
  int32_t e_az_pm;   /* ((TL+BL) - (TR+BR)) / sum, проміле: >0 — світло ліворуч */
  int32_t e_el_pm;   /* ((TL+TR) - (BL+BR)) / sum, проміле: >0 — світло вгорі */
  uint32_t sum;      /* сума яскравостей */
} quad_error_t;

void quad_compute(const uint16_t raw[QUAD_COUNT], uint16_t full_scale, quad_error_t *out);
/* Те саме з уже обчислених (або каліброваних) яскравостей каналів */
void quad_from_brightness(const uint32_t b[QUAD_COUNT], quad_error_t *out);

#endif /* QUADRANT_H */
