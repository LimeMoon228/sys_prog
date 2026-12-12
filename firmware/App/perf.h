#ifndef PERF_H
#define PERF_H

/* Вимірювання швидкодії (ЛР3, методичка п. 5.1). На Cortex-M0+ (ARMv6-M) немає DWT CYCCNT, тому джерело часу —
   time_src_t.micros(): TIM14 з частотою 1 МГц, розширений до 32 біт у перериванні. Усі величини — у мікросекундах,
   різниці беззнакові (коректні і після переповнення лічильника). Чиста логіка, без апаратури — покрита тестами. */

#include <stdbool.h>
#include <stdint.h>

/* Межі кошиків гістограми, мкс: [0,10) [10,100) [100,1000) [1,2) [2,5) [5,10) [10,20) [20,50) [50,100) мс, >= 100 мс */
#define PERF_HIST_BINS 10u

typedef struct {
  uint32_t n;
  uint32_t min;
  uint32_t max;
  uint32_t sum;          /* насичується на 0xFFFFFFFF (71,6 хв сумарного часу) */
} perf_stat_t;

/* Періодична задача: інтервал між фактичними запусками порівнюється з періодом (методичка, приклад 3) */
typedef struct {
  uint32_t period_us;
  uint32_t tol_us;       /* допуск з вимоги (FR-01: ±2 мс) */
  uint32_t t_prev;
  bool have_prev;
  uint32_t n;            /* скільки інтервалів виміряно */
  int32_t jit_min;       /* (інтервал − період), мкс */
  int32_t jit_max;
  uint32_t out_of_tol;   /* |джитер| > tol_us */
  uint32_t missed;       /* пропущені запуски: інтервал >= 2 періоди */
  uint32_t hist[PERF_HIST_BINS];   /* |джитер| */
} perf_period_t;

/* Завантаження CPU: частка часу, коли задачі виконували роботу, у вікнах по 1 с (приклад 4) */
typedef struct {
  uint32_t win_start;
  uint32_t busy;
  uint16_t last_pm;      /* проміле останнього вікна */
  uint16_t max_pm;
  uint16_t min_pm;
  uint32_t windows;
  uint32_t busy_total;   /* для середнього: сума busy і сума тривалостей вікон, мс */
  uint32_t win_total_ms;
  uint32_t busy_total_ms;
} perf_load_t;

/* Журнал подій у RAM із мітками часу МК; друкується командою trace після прогону (методичка п. 5.2) */
#define TRACE_LEN 128u

typedef struct {
  uint32_t t_us;
  uint16_t arg;
  uint8_t id;
  uint8_t rsv;
} trace_ev_t;

typedef struct {
  trace_ev_t ev[TRACE_LEN];
  uint16_t head;         /* куди писати наступну */
  uint16_t count;
  uint32_t lost;         /* перезаписані найстаріші */
} trace_t;

void perf_stat_reset(perf_stat_t *s);
void perf_stat_add(perf_stat_t *s, uint32_t us);
uint32_t perf_stat_avg(const perf_stat_t *s);

uint8_t perf_hist_bin(uint32_t us);
extern const uint32_t perf_hist_edges_us[PERF_HIST_BINS - 1u];

void perf_period_init(perf_period_t *p, uint32_t period_us, uint32_t tol_us);
/* Позначити фактичний запуск у момент now_us */
void perf_period_mark(perf_period_t *p, uint32_t now_us);

void perf_load_init(perf_load_t *l, uint32_t now_us);
void perf_load_busy(perf_load_t *l, uint32_t us);
/* Закрити вікно, якщо минула 1 с; true — вікно закрито (last_pm оновлено) */
bool perf_load_tick(perf_load_t *l, uint32_t now_us);
uint16_t perf_load_avg_pm(const perf_load_t *l);

void trace_reset(trace_t *t);
void trace_push(trace_t *t, uint8_t id, uint32_t t_us, uint16_t arg);
/* i-та подія від найстарішої (0 .. count-1) */
const trace_ev_t *trace_get(const trace_t *t, uint16_t i);

#endif /* PERF_H */
