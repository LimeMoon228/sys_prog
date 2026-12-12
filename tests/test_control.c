/* Контур стеження: фільтр, калібровані яскравості, регулятор, обмеження швидкості, ніч/день, режими.
   Замкнений контур перевіряється разом із моделлю сонця (sunsim) — так само, як у симуляторі. */

#include <stdlib.h>
#include <string.h>
#include "control.h"
#include "sunsim.h"
#include "unity.h"

static cfg_t cfg;
static ctl_t ctl;

void setUp(void)
{
  cfg_defaults(&cfg);
  ctl_init(&ctl, &cfg, 4095, 900, 450);
}

void tearDown(void) {}

static void feed(const uint16_t raw[4], int n)
{
  for (int i = 0; i < n; i++)
  {
    (void)ctl_filter(&ctl, raw);
  }
  ctl_measure(&ctl);
}

/* FR-01: ковзне середнє за 8 вибірками; поки вікно не заповнене — середнє наявних */
static void test_moving_average(void)
{
  uint16_t a[4] = { 1000, 1000, 1000, 1000 };
  uint16_t b[4] = { 2000, 2000, 2000, 2000 };
  for (int i = 0; i < 7; i++)
  {
    TEST_ASSERT_FALSE(ctl_filter(&ctl, a));
  }
  TEST_ASSERT_TRUE(ctl_filter(&ctl, a));
  TEST_ASSERT_EQUAL_UINT16(1000, ctl.filt[0]);
  for (int i = 0; i < 4; i++)
  {
    (void)ctl_filter(&ctl, b);
  }
  TEST_ASSERT_EQUAL_UINT16(1500, ctl.filt[3]);     /* 4 нові + 4 старі */
  for (int i = 0; i < 4; i++)
  {
    (void)ctl_filter(&ctl, b);
  }
  TEST_ASSERT_EQUAL_UINT16(2000, ctl.filt[3]);     /* за 8 циклів (FR-01: ≤ 400 мс) */
}

/* FR-02 без калібрування: як quad_compute з ЛР2 (коди Wokwi 100/300/1000/3000 лк) */
static void test_errors_uncalibrated(void)
{
  uint16_t raw[4] = { 1121, 668, 354, 191 };
  feed(raw, 8);
  TEST_ASSERT_EQUAL_INT32(-44, ctl.err.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(-89, ctl.err.e_el_pm);
  TEST_ASSERT_EQUAL_UINT32(4 * 4095u, ctl.sum_ref);
}

/* FR-07: після калібрування за рівномірного світла канали з розкидом стають однаковими (≤ 2 %) */
static void test_calibration_equalizes_channels(void)
{
  uint16_t bright[4] = { 900, 514, 600, 450 };   /* розкид фоторезисторів при однаковому освітленні */
  uint16_t dark[4] = { 4000, 3990, 4010, 3980 };
  memcpy(cfg.ldr_bright, bright, sizeof(bright));
  memcpy(cfg.ldr_dark, dark, sizeof(dark));
  feed(bright, 8);
  TEST_ASSERT_TRUE(abs(ctl.err.e_az_pm) > 20);   /* до калібрування — помітна похибка */
  cfg.cal_flags = CFG_CAL_DARK | CFG_CAL_BRIGHT;
  ctl_measure(&ctl);
  for (int i = 0; i < 4; i++)
  {
    TEST_ASSERT_INT_WITHIN(20, 1000, (int)ctl.b[i]);
  }
  TEST_ASSERT_INT_WITHIN(5, 0, ctl.err.e_az_pm);
  TEST_ASSERT_INT_WITHIN(5, 0, ctl.err.e_el_pm);
  TEST_ASSERT_EQUAL_UINT32(4000, ctl.sum_ref);
  feed(dark, 8);
  TEST_ASSERT_UINT32_WITHIN(20, 0, ctl.err.sum);
}

static void test_calibration_clamps_overexposure(void)
{
  uint16_t bright[4] = { 2000, 2000, 2000, 2000 };
  uint16_t dark[4] = { 4000, 4000, 4000, 4000 };
  uint16_t sun[4] = { 0, 0, 0, 0 };
  memcpy(cfg.ldr_bright, bright, sizeof(bright));
  memcpy(cfg.ldr_dark, dark, sizeof(dark));
  cfg.cal_flags = CFG_CAL_DARK | CFG_CAL_BRIGHT;
  feed(sun, 8);
  TEST_ASSERT_EQUAL_UINT32(2000, ctl.b[0]);
}

static uint8_t step_with_errors(int32_t e_az, int32_t e_el, uint32_t dt)
{
  ctl.err.e_az_pm = e_az;
  ctl.err.e_el_pm = e_el;
  ctl.err.sum = 16000;
  return ctl_step(&ctl, dt, 1000);
}

/* FR-03/FR-04: мертва зона 3 %, крок пропорційний похибці, але не більше 60 °/с за фактичний час */
static void test_regulator_deadband_gain_rate(void)
{
  TEST_ASSERT_EQUAL_UINT8(CTL_EV_LOCK, step_with_errors(30, -30, 50));
  TEST_ASSERT_EQUAL_UINT16(900, ctl.pos[AX_AZ]);
  TEST_ASSERT_TRUE(ctl.locked);
  TEST_ASSERT_EQUAL_UINT8(CTL_EV_UNLOCK, step_with_errors(250, 0, 50));
  TEST_ASSERT_EQUAL_UINT16(910, ctl.pos[AX_AZ]);   /* 250 ‰ · 40 = 10 (1,0°) */
  cfg.gain = 1000;                                 /* далі крок обмежує лише швидкість */
  (void)step_with_errors(1000, -1000, 50);
  TEST_ASSERT_EQUAL_UINT16(940, ctl.pos[AX_AZ]);   /* обмеження: 60 °/с · 50 мс = 3,0° */
  TEST_ASSERT_EQUAL_UINT16(420, ctl.pos[AX_EL]);
  (void)step_with_errors(1000, 0, 20);
  TEST_ASSERT_EQUAL_UINT16(952, ctl.pos[AX_AZ]);   /* за 20 мс — 1,2° */
  (void)step_with_errors(1000, 0, 5000);
  TEST_ASSERT_EQUAL_UINT16(1012, ctl.pos[AX_AZ]);  /* після блокування — не більше 2 періодів (6°) */
  cfg.gain = 1;
  (void)step_with_errors(31, 0, 50);
  TEST_ASSERT_EQUAL_UINT16(1013, ctl.pos[AX_AZ]);  /* мала похибка поза мертвою зоною — мінімальний крок */
  cfg.rate_dps = 1;
  (void)step_with_errors(-1000, 0, 10);
  TEST_ASSERT_EQUAL_UINT16(1012, ctl.pos[AX_AZ]);  /* крок завжди >= 0,1° */
}

/* FR-04: межа осі за ненульової похибки — подія LIMIT один раз, імпульс не виходить за межі */
static void test_limit_event_once(void)
{
  ctl.pos[AX_EL] = 895;
  TEST_ASSERT_EQUAL_UINT8(CTL_EV_LIMIT, step_with_errors(0, 1000, 50) & CTL_EV_LIMIT);
  TEST_ASSERT_EQUAL_UINT16(CTL_EL_MAX_DDEG, ctl.pos[AX_EL]);
  TEST_ASSERT_EQUAL_UINT8(0, step_with_errors(0, 1000, 50) & CTL_EV_LIMIT);
  ctl.pos[AX_AZ] = 5;
  TEST_ASSERT_EQUAL_UINT8(CTL_EV_LIMIT, step_with_errors(-1000, 1000, 50) & CTL_EV_LIMIT);
  TEST_ASSERT_EQUAL_UINT16(0, ctl.pos[AX_AZ]);
}

/* FR-05: ніч — Σb < 10 % протягом часу підтвердження; день — > 15 %; короткочасне затемнення не діє */
static void test_night_day_with_confirmation(void)
{
  uint32_t t = 0;
  ctl.err.e_az_pm = 0;
  ctl.err.e_el_pm = 0;
  ctl.err.sum = 1000;                       /* < 1638 = 10 % від 4·4095 */
  for (int i = 0; i < 100; i++)             /* 5 с, потім хмара минула */
  {
    TEST_ASSERT_EQUAL_UINT8(0, ctl_step(&ctl, 50, t += 50) & CTL_EV_NIGHT);
  }
  ctl.err.sum = 8000;
  (void)ctl_step(&ctl, 50, t += 50);
  ctl.err.sum = 1000;
  uint8_t ev = 0;
  int steps = 0;
  while (!(ev & CTL_EV_NIGHT) && steps < 1000)
  {
    ev = ctl_step(&ctl, 50, t += 50);
    steps++;
  }
  TEST_ASSERT_EQUAL_INT(200, steps);        /* рівно 10 с */
  TEST_ASSERT_TRUE(ctl.night);
  for (int i = 0; i < 100; i++)
  {
    (void)ctl_step(&ctl, 50, t += 50);
  }
  TEST_ASSERT_EQUAL_UINT16(CTL_PARK_AZ_DDEG, ctl.pos[AX_AZ]);   /* паркування з обмеженням швидкості */
  TEST_ASSERT_EQUAL_UINT16(CTL_PARK_EL_DDEG, ctl.pos[AX_EL]);
  ctl.err.sum = 2000;                       /* > 10 %, але < 15 % — гістерезис */
  for (int i = 0; i < 300; i++)
  {
    TEST_ASSERT_EQUAL_UINT8(0, ctl_step(&ctl, 50, t += 50) & CTL_EV_DAY);
  }
  ctl.err.sum = 3000;
  steps = 0;
  ev = 0;
  while (!(ev & CTL_EV_DAY) && steps < 1000)
  {
    ev = ctl_step(&ctl, 50, t += 50);
    steps++;
  }
  TEST_ASSERT_EQUAL_INT(200, steps);
  TEST_ASSERT_FALSE(ctl.night);
}

/* FR-06: HOLD — утримання і goto з обмеженням швидкості; PARK; ERROR — серво не рухаються */
static void test_modes_hold_goto_park_error(void)
{
  TEST_ASSERT_FALSE(ctl_goto(&ctl, 100, 100));          /* не в HOLD */
  ctl_set_mode(&ctl, MODE_HOLD);
  TEST_ASSERT_FALSE(ctl_goto(&ctl, 1801, 0));
  TEST_ASSERT_FALSE(ctl_goto(&ctl, 0, 901));
  TEST_ASSERT_TRUE(ctl_goto(&ctl, 960, 400));
  (void)step_with_errors(1000, 1000, 50);                /* похибка в HOLD ігнорується */
  TEST_ASSERT_EQUAL_UINT16(930, ctl.pos[AX_AZ]);
  TEST_ASSERT_EQUAL_UINT16(420, ctl.pos[AX_EL]);
  (void)step_with_errors(0, 0, 50);
  (void)step_with_errors(0, 0, 50);
  TEST_ASSERT_EQUAL_UINT16(960, ctl.pos[AX_AZ]);
  TEST_ASSERT_EQUAL_UINT16(400, ctl.pos[AX_EL]);
  ctl_set_mode(&ctl, MODE_PARK);
  (void)step_with_errors(0, 0, 50);
  TEST_ASSERT_EQUAL_UINT16(930, ctl.pos[AX_AZ]);
  TEST_ASSERT_EQUAL_UINT16(430, ctl.pos[AX_EL]);
  ctl_set_mode(&ctl, MODE_ERROR);
  TEST_ASSERT_EQUAL_UINT8(0, step_with_errors(1000, 1000, 50));
  TEST_ASSERT_EQUAL_UINT16(930, ctl.pos[AX_AZ]);
  ctl_gust(&ctl, 0);
  TEST_ASSERT_EQUAL_INT(MODE_ERROR, ctl.mode);           /* з ERROR порив не виводить */
  TEST_ASSERT_EQUAL_STRING("ERROR", ctl_mode_name(MODE_ERROR));
  TEST_ASSERT_EQUAL_STRING("?", ctl_mode_name((ctl_mode_t)9));
}

/* FR-13: порив -> PARK на 60 с, потім повернення в AUTO (подія RESUME) */
static void test_gust_park_and_resume(void)
{
  ctl_gust(&ctl, 1000);
  TEST_ASSERT_EQUAL_INT(MODE_PARK, ctl.mode);
  TEST_ASSERT_EQUAL_UINT8(0, ctl_step(&ctl, 50, 60999) & CTL_EV_RESUME);
  TEST_ASSERT_EQUAL_UINT8(CTL_EV_RESUME, ctl_step(&ctl, 50, 61000) & CTL_EV_RESUME);
  TEST_ASSERT_EQUAL_INT(MODE_AUTO, ctl.mode);
  ctl_gust(&ctl, 0xFFFFFFFFu - CTL_GUST_PARK_MS + 1u);   /* момент повернення = 0 — не плутати з «без повернення» */
  TEST_ASSERT_NOT_EQUAL(0, ctl.park_until_ms);
}

/* FR-03 у замкненому контурі з моделлю: стрибок на 180° по азимуту і 90° по елевації — встановлення ≤ 5 с,
   навіть коли кожен 10-й період керування затримується на 100 мс (кадр OLED) */
static void test_closed_loop_settles_within_5s(void)
{
  sunsim_t sun;
  uint16_t raw[4];
  uint32_t t = 0;
  uint32_t lock_t = 0;
  int k = 0;

  ctl_init(&ctl, &cfg, 4095, 0, 0);
  sunsim_set(&sun, 1800, 900, 1000);
  while (t < 10000)
  {
    uint32_t dt = (k++ % 10 == 0) ? 150u : 50u;
    t += dt;
    sunsim_raw(&sun, ctl.pos[AX_AZ], ctl.pos[AX_EL], 4095, raw);
    (void)ctl_filter(&ctl, raw);
    ctl_measure(&ctl);
    uint8_t ev = ctl_step(&ctl, dt, t);
    if (ev & CTL_EV_LOCK)
    {
      lock_t = t;
    }
    if (ev & CTL_EV_UNLOCK)
    {
      lock_t = 0;
    }
  }
  TEST_ASSERT_TRUE(ctl.locked);
  TEST_ASSERT_NOT_EQUAL(0, lock_t);
  TEST_ASSERT_LESS_OR_EQUAL_UINT32(5000, lock_t);
  TEST_ASSERT_INT_WITHIN(15, 1800, ctl.pos[AX_AZ]);
  TEST_ASSERT_INT_WITHIN(15, 900, ctl.pos[AX_EL]);
}

/* Модель: похибки датчика дорівнюють заданим a, e; насичення на 30°; ніч — нульова яскравість */
static void test_sunsim_model(void)
{
  sunsim_t sun;
  uint16_t raw[4];
  quad_error_t q;

  sunsim_set(&sun, 1000, 450, 1000);
  sunsim_raw(&sun, 850, 450, 4095, raw);     /* сонце на 15° лівіше: a = +500 ‰ */
  quad_compute(raw, 4095, &q);
  TEST_ASSERT_INT_WITHIN(2, 500, q.e_az_pm);
  TEST_ASSERT_INT_WITHIN(2, 0, q.e_el_pm);
  sunsim_raw(&sun, 1000, 0, 4095, raw);      /* 45° нижче: насичення */
  quad_compute(raw, 4095, &q);
  TEST_ASSERT_INT_WITHIN(2, 1000, q.e_el_pm);
  sunsim_set(&sun, 1000, 450, 5000);
  TEST_ASSERT_EQUAL_UINT16(1000, sun.intensity_pm);
  sunsim_set(&sun, 1000, 450, 0);
  sunsim_raw(&sun, 1000, 450, 4095, raw);
  TEST_ASSERT_EQUAL_UINT16(4095, raw[0]);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_moving_average);
  RUN_TEST(test_errors_uncalibrated);
  RUN_TEST(test_calibration_equalizes_channels);
  RUN_TEST(test_calibration_clamps_overexposure);
  RUN_TEST(test_regulator_deadband_gain_rate);
  RUN_TEST(test_limit_event_once);
  RUN_TEST(test_night_day_with_confirmation);
  RUN_TEST(test_modes_hold_goto_park_error);
  RUN_TEST(test_gust_park_and_resume);
  RUN_TEST(test_closed_loop_settles_within_5s);
  RUN_TEST(test_sunsim_model);
  return UNITY_END();
}
