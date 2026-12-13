#include "control.h"
#include <string.h>

static const char *const mode_names[] = { "AUTO", "HOLD", "PARK", "ERROR" };

const char *ctl_mode_name(ctl_mode_t m)
{
  return ((unsigned)m < sizeof(mode_names) / sizeof(mode_names[0])) ? mode_names[m] : "?";
}

void ctl_init(ctl_t *c, const cfg_t *cfg, uint16_t full_scale, uint16_t az_ddeg, uint16_t el_ddeg)
{
  memset(c, 0, sizeof(*c));
  c->cfg = cfg;
  c->full_scale = full_scale;
  c->pos[AX_AZ] = az_ddeg;
  c->pos[AX_EL] = el_ddeg;
  c->hold[AX_AZ] = az_ddeg;
  c->hold[AX_EL] = el_ddeg;
  c->mode = MODE_AUTO;
  c->sum_ref = 4u * full_scale;
}

bool ctl_filter(ctl_t *c, const uint16_t raw[QUAD_COUNT])
{
  if (c->fill < CTL_FILTER_LEN)
  {
    c->fill++;
  }
  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    c->acc[i] = c->acc[i] - c->hist[i][c->idx] + raw[i];
    c->hist[i][c->idx] = raw[i];
    c->filt[i] = (uint16_t)(c->acc[i] / c->fill);
  }
  c->idx = (uint8_t)((c->idx + 1u) % CTL_FILTER_LEN);
  return c->fill == CTL_FILTER_LEN;
}

void ctl_measure(ctl_t *c)
{
  const cfg_t *cfg = c->cfg;
  bool cal = cfg_cal_valid(cfg);

  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    uint32_t b = (c->filt[i] >= c->full_scale) ? 0u : (uint32_t)(c->full_scale - c->filt[i]);
    if (cal)
    {
      /* нормування: темрява -> 0, рівномірне світло -> 1000 (FR-07) */
      uint32_t bd = c->full_scale - cfg->ldr_dark[i];
      uint32_t bb = c->full_scale - cfg->ldr_bright[i];
      b = (b > bd) ? (b - bd) * 1000u / (bb - bd) : 0u;
      if (b > 2000u)
      {
        b = 2000u;
      }
    }
    c->b[i] = b;
  }
  c->sum_ref = cal ? 4000u : 4u * c->full_scale;
  quad_from_brightness(c->b, &c->err);
}

static uint16_t approach(uint16_t pos, uint16_t target, uint32_t max_step)
{
  if (target > pos)
  {
    return (uint16_t)(((uint32_t)(target - pos) > max_step) ? pos + max_step : target);
  }
  return (uint16_t)(((uint32_t)(pos - target) > max_step) ? pos - max_step : target);
}

static int32_t abs32(int32_t v)
{
  return (v < 0) ? -v : v;
}

/* Регулятор однієї осі; повертає true, якщо вісь упирається в межу за ненульової похибки */
static bool regulate(ctl_t *c, uint8_t ax, int32_t e_pm, uint32_t max_step, uint16_t limit)
{
  const cfg_t *cfg = c->cfg;
  int32_t step;
  int32_t next;

  if (abs32(e_pm) <= (int32_t)cfg->deadband_pm)
  {
    return false;
  }
  step = e_pm * (int32_t)cfg->gain;
  step = (step >= 0) ? (int32_t)((uint32_t)step / 1000u) : -(int32_t)((uint32_t)(-step) / 1000u);   /* без __divsi3 */
  if (step == 0)
  {
    step = (e_pm > 0) ? 1 : -1;
  }
  if (step > (int32_t)max_step)
  {
    step = (int32_t)max_step;
  }
  if (step < -(int32_t)max_step)
  {
    step = -(int32_t)max_step;
  }
  next = (int32_t)c->pos[ax] + step;
  if (next < 0 || next > (int32_t)limit)
  {
    c->pos[ax] = (next < 0) ? 0u : limit;
    return true;
  }
  c->pos[ax] = (uint16_t)next;
  return false;
}

static uint8_t night_fsm(ctl_t *c, uint32_t dt_ms)
{
  uint32_t thr = c->sum_ref * c->cfg->night_pm / 1000u;
  bool cond = c->night ? (c->err.sum > thr * 3u / 2u) : (c->err.sum < thr);

  if (!cond)
  {
    c->cond_ms = 0;
    return 0;
  }
  c->cond_ms += dt_ms;
  if (c->cond_ms < (uint32_t)c->cfg->confirm_s * 1000u)
  {
    return 0;
  }
  c->cond_ms = 0;
  c->night = !c->night;
  c->locked = false;
  return c->night ? CTL_EV_NIGHT : CTL_EV_DAY;
}

uint8_t ctl_step(ctl_t *c, uint32_t dt_ms, uint32_t now_ms)
{
  uint8_t ev = 0;
  uint32_t max_step;

  if (c->mode == MODE_ERROR)
  {
    return 0;
  }
  if (c->park_until_ms != 0u && (int32_t)(now_ms - c->park_until_ms) >= 0)
  {
    ctl_set_mode(c, MODE_AUTO);
    ev |= CTL_EV_RESUME;
  }
  /* FR-04: крок за фактичний час, але не більше ніж за 2 періоди — після довгого блокування вісь не стрибає */
  if (dt_ms > 2u * c->cfg->ctrl_ms)
  {
    dt_ms = 2u * c->cfg->ctrl_ms;
  }
  max_step = (uint32_t)c->cfg->rate_dps * 10u * dt_ms / 1000u;
  if (max_step == 0u)
  {
    max_step = 1u;
  }

  if (c->mode == MODE_AUTO)
  {
    ev |= night_fsm(c, dt_ms);
  }
  if (c->mode == MODE_AUTO && !c->night)
  {
    bool lim_az = regulate(c, AX_AZ, c->err.e_az_pm, max_step, CTL_AZ_MAX_DDEG);
    bool lim_el = regulate(c, AX_EL, c->err.e_el_pm, max_step, CTL_EL_MAX_DDEG);
    bool locked = abs32(c->err.e_az_pm) <= (int32_t)c->cfg->deadband_pm &&
                  abs32(c->err.e_el_pm) <= (int32_t)c->cfg->deadband_pm;
    if ((lim_az && !c->at_limit[AX_AZ]) || (lim_el && !c->at_limit[AX_EL]))
    {
      ev |= CTL_EV_LIMIT;
    }
    c->at_limit[AX_AZ] = lim_az;
    c->at_limit[AX_EL] = lim_el;
    if (locked != c->locked)
    {
      ev |= locked ? CTL_EV_LOCK : CTL_EV_UNLOCK;
      c->locked = locked;
    }
    return ev;
  }

  if (c->mode == MODE_HOLD)
  {
    c->pos[AX_AZ] = approach(c->pos[AX_AZ], c->hold[AX_AZ], max_step);
    c->pos[AX_EL] = approach(c->pos[AX_EL], c->hold[AX_EL], max_step);
  }
  else
  {
    /* PARK або NIGHT */
    c->pos[AX_AZ] = approach(c->pos[AX_AZ], CTL_PARK_AZ_DDEG, max_step);
    c->pos[AX_EL] = approach(c->pos[AX_EL], CTL_PARK_EL_DDEG, max_step);
  }
  return ev;
}

void ctl_set_mode(ctl_t *c, ctl_mode_t m)
{
  c->mode = m;
  c->park_until_ms = 0;
  c->night = false;
  c->cond_ms = 0;
  c->locked = false;
  c->at_limit[AX_AZ] = false;
  c->at_limit[AX_EL] = false;
  c->hold[AX_AZ] = c->pos[AX_AZ];
  c->hold[AX_EL] = c->pos[AX_EL];
}

void ctl_gust(ctl_t *c, uint32_t now_ms)
{
  if (c->mode == MODE_ERROR)
  {
    return;
  }
  ctl_set_mode(c, MODE_PARK);
  c->park_until_ms = now_ms + CTL_GUST_PARK_MS;
  if (c->park_until_ms == 0u)
  {
    c->park_until_ms = 1u;
  }
}

bool ctl_goto(ctl_t *c, uint16_t az_ddeg, uint16_t el_ddeg)
{
  if (c->mode != MODE_HOLD || az_ddeg > CTL_AZ_MAX_DDEG || el_ddeg > CTL_EL_MAX_DDEG)
  {
    return false;
  }
  c->hold[AX_AZ] = az_ddeg;
  c->hold[AX_EL] = el_ddeg;
  return true;
}
