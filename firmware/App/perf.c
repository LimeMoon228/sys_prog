#include "perf.h"
#include <string.h>

const uint32_t perf_hist_edges_us[PERF_HIST_BINS - 1u] = {
  10u, 100u, 1000u, 2000u, 5000u, 10000u, 20000u, 50000u, 100000u
};

void perf_stat_reset(perf_stat_t *s)
{
  memset(s, 0, sizeof(*s));
}

void perf_stat_add(perf_stat_t *s, uint32_t us)
{
  if (s->n == 0u || us < s->min)
  {
    s->min = us;
  }
  if (us > s->max)
  {
    s->max = us;
  }
  s->sum = (s->sum > 0xFFFFFFFFu - us) ? 0xFFFFFFFFu : s->sum + us;
  s->n++;
}

uint32_t perf_stat_avg(const perf_stat_t *s)
{
  return (s->n == 0u) ? 0u : s->sum / s->n;
}

uint8_t perf_hist_bin(uint32_t us)
{
  uint8_t i = 0;
  while (i < PERF_HIST_BINS - 1u && us >= perf_hist_edges_us[i])
  {
    i++;
  }
  return i;
}

void perf_period_init(perf_period_t *p, uint32_t period_us, uint32_t tol_us)
{
  memset(p, 0, sizeof(*p));
  p->period_us = period_us;
  p->tol_us = tol_us;
}

void perf_period_mark(perf_period_t *p, uint32_t now_us)
{
  if (p->have_prev)
  {
    uint32_t dt = now_us - p->t_prev;
    int32_t jit = (int32_t)(dt - p->period_us);
    uint32_t ajit = (jit < 0) ? (uint32_t)(-jit) : (uint32_t)jit;

    if (p->n == 0u || jit < p->jit_min)
    {
      p->jit_min = jit;
    }
    if (p->n == 0u || jit > p->jit_max)
    {
      p->jit_max = jit;
    }
    p->n++;
    p->hist[perf_hist_bin(ajit)]++;
    if (ajit > p->tol_us)
    {
      p->out_of_tol++;
    }
    if (dt >= 2u * p->period_us)
    {
      p->missed += dt / p->period_us - 1u;   /* скільки слотів пропущено між двома запусками */
    }
  }
  p->t_prev = now_us;
  p->have_prev = true;
}

void perf_load_init(perf_load_t *l, uint32_t now_us)
{
  memset(l, 0, sizeof(*l));
  l->win_start = now_us;
  l->min_pm = 1000u;
}

void perf_load_busy(perf_load_t *l, uint32_t us)
{
  l->busy += us;
}

bool perf_load_tick(perf_load_t *l, uint32_t now_us)
{
  uint32_t win = now_us - l->win_start;
  uint32_t win_ms;
  uint32_t pm;

  if (win < 1000000u)
  {
    return false;
  }
  win_ms = win / 1000u;
  pm = l->busy / win_ms;                 /* мкс зайнятості на мс вікна = проміле */
  if (pm > 1000u)
  {
    pm = 1000u;
  }
  l->last_pm = (uint16_t)pm;
  if (pm > l->max_pm)
  {
    l->max_pm = (uint16_t)pm;
  }
  if (pm < l->min_pm)
  {
    l->min_pm = (uint16_t)pm;
  }
  l->windows++;
  l->win_total_ms += win_ms;
  l->busy_total_ms += l->busy / 1000u;
  l->busy = 0;
  l->win_start = now_us;
  return true;
}

uint16_t perf_load_avg_pm(const perf_load_t *l)
{
  uint32_t pm = (l->win_total_ms == 0u) ? 0u : l->busy_total_ms * 1000u / l->win_total_ms;
  return (uint16_t)((pm > 1000u) ? 1000u : pm);
}

void trace_reset(trace_t *t)
{
  memset(t, 0, sizeof(*t));
}

void trace_push(trace_t *t, uint8_t id, uint32_t t_us, uint16_t arg)
{
  trace_ev_t *e = &t->ev[t->head];
  e->t_us = t_us;
  e->id = id;
  e->arg = arg;
  e->rsv = 0;
  t->head = (uint16_t)((t->head + 1u) % TRACE_LEN);
  if (t->count < TRACE_LEN)
  {
    t->count++;
  }
  else
  {
    t->lost++;
  }
}

const trace_ev_t *trace_get(const trace_t *t, uint16_t i)
{
  uint16_t oldest = (uint16_t)((t->head + TRACE_LEN - t->count) % TRACE_LEN);
  if (i >= t->count)
  {
    return NULL;
  }
  return &t->ev[(oldest + i) % TRACE_LEN];
}
