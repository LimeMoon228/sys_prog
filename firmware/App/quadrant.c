#include "quadrant.h"

static int32_t ratio_pm(int32_t num, uint32_t den)
{
  int32_t scaled = num * 1000;  /* |num| <= 4 * 65535, тож вміщується в int32 без 64-бітного ділення */
  int32_t half = (int32_t)(den / 2u);
  /* (scaled ± half) / den з округленням до нуля — через беззнакове ділення: без __divsi3 з libgcc (ЛР4, flash) */
  return (scaled >= 0) ? (int32_t)(((uint32_t)scaled + (uint32_t)half) / den)
                       : -(int32_t)(((uint32_t)(-scaled) + (uint32_t)half) / den);
}

void quad_from_brightness(const uint32_t b[QUAD_COUNT], quad_error_t *out)
{
  out->sum = b[QUAD_TL] + b[QUAD_TR] + b[QUAD_BL] + b[QUAD_BR];
  if (out->sum == 0u)
  {
    out->e_az_pm = 0;
    out->e_el_pm = 0;
    return;
  }
  out->e_az_pm = ratio_pm((int32_t)(b[QUAD_TL] + b[QUAD_BL]) - (int32_t)(b[QUAD_TR] + b[QUAD_BR]), out->sum);
  out->e_el_pm = ratio_pm((int32_t)(b[QUAD_TL] + b[QUAD_TR]) - (int32_t)(b[QUAD_BL] + b[QUAD_BR]), out->sum);
}

void quad_compute(const uint16_t raw[QUAD_COUNT], uint16_t full_scale, quad_error_t *out)
{
  uint32_t b[QUAD_COUNT];

  for (int i = 0; i < QUAD_COUNT; i++)
  {
    b[i] = (raw[i] >= full_scale) ? 0u : (uint32_t)(full_scale - raw[i]);
  }
  quad_from_brightness(b, out);
}
