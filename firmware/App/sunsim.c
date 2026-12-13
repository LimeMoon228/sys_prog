#include "sunsim.h"

void sunsim_set(sunsim_t *s, int32_t az, int32_t el, uint16_t intensity_pm)
{
  s->on = true;
  s->az = az;
  s->el = el;
  s->intensity_pm = (intensity_pm > 1000u) ? 1000u : intensity_pm;
}

/* Ділення зі знаком через беззнакове (округлення до нуля, як у C, b > 0): так у прошивку не потрапляє __divsi3 з
   libgcc (≈ 0,46 КБ flash, ЛР4 — місце для ядра ОС) */
static int32_t sdiv(int32_t a, uint32_t b)
{
  return (a >= 0) ? (int32_t)((uint32_t)a / b) : -(int32_t)((uint32_t)(-a) / b);
}

static int32_t sat_pm(int32_t d_ddeg)
{
  int32_t e = sdiv(d_ddeg * 1000, SUN_SHADOW_DDEG);
  return (e > 1000) ? 1000 : (e < -1000) ? -1000 : e;
}

void sunsim_raw(const sunsim_t *s, uint16_t pos_az, uint16_t pos_el, uint16_t full_scale, uint16_t raw[QUAD_COUNT])
{
  /* Яскравість квадранта b = S/4 · (1 ± a)(1 ± e): тоді похибки датчика дорівнюють a і e, а Σb = S */
  int32_t a = sat_pm(s->az - (int32_t)pos_az);
  int32_t e = sat_pm(s->el - (int32_t)pos_el);
  int32_t sum = (int32_t)(4000u * s->intensity_pm / 1000u);
  static const int8_t sa[QUAD_COUNT] = { 1, -1, 1, -1 };   /* TL, TR, BL, BR: ліві — +a */
  static const int8_t se[QUAD_COUNT] = { 1, 1, -1, -1 };   /* верхні — +e */

  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    int32_t t = sdiv(sum * (1000 + sa[i] * a), 1000u);
    int32_t b = sdiv(t * (1000 + se[i] * e), 4000u);
    raw[i] = (uint16_t)((b >= (int32_t)full_scale) ? 0 : (int32_t)full_scale - b);
  }
}
