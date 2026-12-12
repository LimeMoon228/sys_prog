/* Вимірювальний модуль: статистика, джитер, завантаження CPU, трасування */

#include <stdarg.h>
#include <string.h>
#include "fmt.h"
#include "perf.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_stat_min_avg_max(void)
{
  perf_stat_t s;
  perf_stat_reset(&s);
  TEST_ASSERT_EQUAL_UINT32(0, perf_stat_avg(&s));
  perf_stat_add(&s, 200);
  perf_stat_add(&s, 100);
  perf_stat_add(&s, 600);
  TEST_ASSERT_EQUAL_UINT32(3, s.n);
  TEST_ASSERT_EQUAL_UINT32(100, s.min);
  TEST_ASSERT_EQUAL_UINT32(600, s.max);
  TEST_ASSERT_EQUAL_UINT32(300, perf_stat_avg(&s));
}

static void test_stat_sum_saturates(void)
{
  perf_stat_t s;
  perf_stat_reset(&s);
  perf_stat_add(&s, 0xF0000000u);
  perf_stat_add(&s, 0x20000000u);
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFFu, s.sum);
}

static void test_hist_bins(void)
{
  TEST_ASSERT_EQUAL_UINT8(0, perf_hist_bin(0));
  TEST_ASSERT_EQUAL_UINT8(0, perf_hist_bin(9));
  TEST_ASSERT_EQUAL_UINT8(1, perf_hist_bin(10));
  TEST_ASSERT_EQUAL_UINT8(3, perf_hist_bin(1999));
  TEST_ASSERT_EQUAL_UINT8(4, perf_hist_bin(2000));
  TEST_ASSERT_EQUAL_UINT8(8, perf_hist_bin(99999));
  TEST_ASSERT_EQUAL_UINT8(9, perf_hist_bin(100000));
  TEST_ASSERT_EQUAL_UINT8(9, perf_hist_bin(0xFFFFFFFFu));
}

/* Методичка, приклад 3: джитер = інтервал − період; пропуск — інтервал >= 2 періоди */
static void test_period_jitter_and_missed(void)
{
  perf_period_t p;
  perf_period_init(&p, 50000, 2000);
  perf_period_mark(&p, 1000000);
  TEST_ASSERT_EQUAL_UINT32(0, p.n);           /* перший запуск — лише точка відліку */
  perf_period_mark(&p, 1050500);              /* +500 мкс */
  perf_period_mark(&p, 1099000);              /* −1500 мкс */
  perf_period_mark(&p, 1252000);              /* інтервал 153 мс: пропущено 2 слоти, +103 мс */
  TEST_ASSERT_EQUAL_UINT32(3, p.n);
  TEST_ASSERT_EQUAL_INT32(-1500, p.jit_min);
  TEST_ASSERT_EQUAL_INT32(103000, p.jit_max);
  TEST_ASSERT_EQUAL_UINT32(1, p.out_of_tol);
  TEST_ASSERT_EQUAL_UINT32(2, p.missed);
  TEST_ASSERT_EQUAL_UINT32(1, p.hist[2]);     /* 500 мкс */
  TEST_ASSERT_EQUAL_UINT32(1, p.hist[3]);     /* 1500 мкс */
  TEST_ASSERT_EQUAL_UINT32(1, p.hist[9]);     /* 103 мс */
}

/* Різниця беззнакових 32-бітних значень коректна і після переповнення micros() */
static void test_period_across_counter_wrap(void)
{
  perf_period_t p;
  perf_period_init(&p, 50000, 2000);
  perf_period_mark(&p, 0xFFFFF000u);
  perf_period_mark(&p, 0xFFFFF000u + 50100u);
  TEST_ASSERT_EQUAL_INT32(100, p.jit_max);
  TEST_ASSERT_EQUAL_UINT32(0, p.missed);
}

/* Методичка, приклад 4: зайнятість у вікнах по 1 с */
static void test_load_windows(void)
{
  perf_load_t l;
  perf_load_init(&l, 0);
  perf_load_busy(&l, 250000);
  TEST_ASSERT_FALSE(perf_load_tick(&l, 999999));
  TEST_ASSERT_TRUE(perf_load_tick(&l, 1000000));
  TEST_ASSERT_EQUAL_UINT16(250, l.last_pm);
  perf_load_busy(&l, 2000000);               /* довга операція довша за вікно */
  TEST_ASSERT_TRUE(perf_load_tick(&l, 2000000));
  TEST_ASSERT_EQUAL_UINT16(1000, l.last_pm);
  TEST_ASSERT_EQUAL_UINT16(1000, l.max_pm);
  TEST_ASSERT_EQUAL_UINT16(250, l.min_pm);
  TEST_ASSERT_EQUAL_UINT32(2, l.windows);
  TEST_ASSERT_EQUAL_UINT16(1000, perf_load_avg_pm(&l));  /* (250 + 2000) мс / 2000 мс, обмежено 100 % */
  perf_load_init(&l, 5);
  TEST_ASSERT_EQUAL_UINT16(0, perf_load_avg_pm(&l));
}

static void test_trace_ring_keeps_newest(void)
{
  trace_t t;
  trace_reset(&t);
  TEST_ASSERT_NULL(trace_get(&t, 0));
  for (uint32_t i = 0; i < TRACE_LEN + 5u; i++)
  {
    trace_push(&t, (uint8_t)(i & 0x7Fu), 1000u * i, (uint16_t)i);
  }
  TEST_ASSERT_EQUAL_UINT16(TRACE_LEN, t.count);
  TEST_ASSERT_EQUAL_UINT32(5, t.lost);
  TEST_ASSERT_EQUAL_UINT16(5, trace_get(&t, 0)->arg);                  /* найстаріша, що лишилась */
  TEST_ASSERT_EQUAL_UINT16(TRACE_LEN + 4u, trace_get(&t, TRACE_LEN - 1u)->arg);
  TEST_ASSERT_NULL(trace_get(&t, TRACE_LEN));
}

/* Обгортка без атрибута format — щоб навмисно неправильні формати не ловив компілятор */
static size_t raw_fmt(char *b, size_t n, const char *f, ...)
{
  va_list ap;
  size_t r;
  va_start(ap, f);
  r = fmt_vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

/* Мінімальне форматування замість vsnprintf з newlib */
static void test_fmt_specifiers(void)
{
  char b[96];
  size_t n = fmt_snprintf(b, sizeof(b), "a=%u b=%lu c=%ld d=%d e=%+ld f=%02X g=%s h=%c %% i=%4u j=%X",
                          7u, 4000000000ul, -123456L, -5, 42L, 0x3Cu, "ok", 'Z', 31u, 0xBEEFu);
  TEST_ASSERT_EQUAL_STRING("a=7 b=4000000000 c=-123456 d=-5 e=+42 f=3C g=ok h=Z % i=  31 j=BEEF", b);
  TEST_ASSERT_EQUAL_size_t(strlen(b), n);
  fmt_snprintf(b, sizeof(b), "%ld %+ld %d", (long)INT32_MIN, 0L, 0);
  TEST_ASSERT_EQUAL_STRING("-2147483648 +0 0", b);
}

static void test_fmt_truncates_and_terminates(void)
{
  char b[8];
  size_t n = fmt_snprintf(b, sizeof(b), "%s", "0123456789");
  TEST_ASSERT_EQUAL_STRING("0123456", b);
  TEST_ASSERT_EQUAL_size_t(7, n);
  n = raw_fmt(b, sizeof(b), "x%");      /* «%» у кінці — без читання за межами рядка */
  TEST_ASSERT_EQUAL_STRING("x", b);
  n = raw_fmt(b, sizeof(b), "%q");      /* невідомий специфікатор друкується як є */
  TEST_ASSERT_EQUAL_STRING("q", b);
  TEST_ASSERT_EQUAL_size_t(0, fmt_snprintf(b, 0, "abc"));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_stat_min_avg_max);
  RUN_TEST(test_stat_sum_saturates);
  RUN_TEST(test_hist_bins);
  RUN_TEST(test_period_jitter_and_missed);
  RUN_TEST(test_period_across_counter_wrap);
  RUN_TEST(test_load_windows);
  RUN_TEST(test_trace_ring_keeps_newest);
  RUN_TEST(test_fmt_specifiers);
  RUN_TEST(test_fmt_truncates_and_terminates);
  return UNITY_END();
}
