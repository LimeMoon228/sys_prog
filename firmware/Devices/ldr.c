#include "ldr.h"

/* Без libm і soft-float: степенева модель рахується через log2/exp2 у фіксованій комі Q16.
   powf() разом з емуляцією float займав ~6 КБ із 32 КБ флешу STM32C031. */

#define Q16_ONE      65536
#define LOG2_10_Q16  217706  /* round(log2(10) * 2^16) */

/* 2^(2^-k) у Q30, k = 1..16 */
static const uint32_t exp2_frac_q30[16] = {
  1518500250u, 1276901417u, 1170923762u, 1121280436u, 1097253708u, 1085434106u, 1079572136u, 1076653033u,
  1075196443u, 1074468888u, 1074105294u, 1073923544u, 1073832680u, 1073787251u, 1073764537u, 1073753181u,
};

static uint32_t msb_index(uint32_t x)
{
  uint32_t n = 0;
  while ((x >>= 1) != 0u)
  {
    n++;
  }
  return n;
}

/* log2(x) у Q16 для x > 0: ціла частина — номер старшого біта, дробова — послідовним піднесенням до квадрата */
static int32_t log2_q16(uint32_t x)
{
  uint32_t ip = msb_index(x);
  uint32_t m = (ip <= 30u) ? (x << (30u - ip)) : (x >> (ip - 30u));  /* m / 2^30 ∈ [1, 2) */
  int32_t frac = 0;

  for (int32_t bit = Q16_ONE >> 1; bit > 0; bit >>= 1)
  {
    m = (uint32_t)(((uint64_t)m * m) >> 30);
    if (m >= 0x80000000u)
    {
      m >>= 1;
      frac |= bit;
    }
  }
  return (int32_t)(ip << 16) | frac;
}

/* round(2^(y / 2^16)) з насиченням до UINT32_MAX */
static uint32_t exp2_q16(int32_t y)
{
  int32_t ip = (y >= 0) ? (y / Q16_ONE) : -((Q16_ONE - 1 - y) / Q16_ONE);  /* floor */
  uint32_t frac = (uint32_t)(y - ip * Q16_ONE);
  uint64_t r = 1uLL << 30;

  for (uint32_t k = 0; k < 16u; k++)
  {
    if ((frac & (0x8000u >> k)) != 0u)
    {
      r = (r * exp2_frac_q30[k]) >> 30;
    }
  }
  if (ip >= 32)
  {
    return UINT32_MAX;
  }
  if (ip < -1)
  {
    return 0;  /* < 0.5 */
  }
  if (ip >= 30)
  {
    return (uint32_t)(r << (ip - 30));
  }
  return (uint32_t)((r + (1uLL << (29 - ip))) >> (30 - ip));
}

/* x * mul / div без переповнення int32 (ділення окремо цілої і дробової частин) */
static int32_t mul_div_s32(int32_t x, int32_t mul, int32_t div)
{
  return (x / div) * mul + ((x % div) * mul) / div;
}

uint32_t ldr_raw_to_mv(const ldr_params_t *p, uint16_t raw)
{
  return ((uint32_t)raw * p->vref_mv + p->full_scale / 2u) / p->full_scale;
}

bool ldr_mv_to_ohm(const ldr_params_t *p, uint32_t mv, uint32_t *ohm)
{
  if (mv >= p->vref_mv)
  {
    return false;
  }
  /* U = VREF * R / (R + Rfix)  ->  R = Rfix * U / (VREF - U); Rfix * VREF < 2^32 */
  *ohm = (p->r_fixed_ohm * mv) / (p->vref_mv - mv);
  return true;
}

uint32_t ldr_raw_to_lux(const ldr_params_t *p, uint16_t raw)
{
  uint32_t ohm = 0;
  if (!ldr_mv_to_ohm(p, ldr_raw_to_mv(p, raw), &ohm) || ohm == 0u)
  {
    return 0;
  }
  /* E = 10 * (R10 / R)^(1/gamma)  ->  log2 E = log2 10 + (log2 R10 - log2 R) / gamma */
  int32_t diff = log2_q16(p->r10_ohm) - log2_q16(ohm);
  return exp2_q16(LOG2_10_Q16 + mul_div_s32(diff, 1000, (int32_t)p->gamma_milli));
}

uint16_t ldr_lux_to_raw(const ldr_params_t *p, uint32_t lux)
{
  uint32_t r;
  uint32_t rf = p->r_fixed_ohm;

  if (lux == 0u)
  {
    return (uint16_t)p->full_scale;  /* темрява: R -> нескінченність, вузол на VREF */
  }
  /* R = R10 * (E / 10)^(-gamma)  ->  log2 R = log2 R10 - gamma * (log2 E - log2 10) */
  r = exp2_q16(log2_q16(p->r10_ohm) - mul_div_s32(log2_q16(lux) - LOG2_10_Q16, (int32_t)p->gamma_milli, 1000));
  /* raw = FS * U / VREF = FS * R / (R + Rfix); масштабуємо, щоб FS * R вміщалось у 32 біти */
  while ((r + rf) >= (1uL << 19) || r >= (1uL << 19))
  {
    r >>= 1;
    rf >>= 1;
  }
  return (uint16_t)((p->full_scale * r + (r + rf) / 2u) / (r + rf));
}
