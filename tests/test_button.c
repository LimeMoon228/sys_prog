/* Класифікація натискань B1 (FR-06) і параметри/калібрування з CRC (FR-07) */

#include <string.h>
#include "button.h"
#include "config.h"
#include "unity.h"

static btn_t b;
static uint32_t ref;

void setUp(void)
{
  memset(&b, 0, sizeof(b));
  ref = 0;
}

void tearDown(void) {}

static void test_short_press_reacts_on_release(void)
{
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_edge(&b, 1000000, true, &ref));
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_poll(&b, 1500000, &ref));
  TEST_ASSERT_EQUAL_INT(BTN_SHORT, btn_edge(&b, 1150000, false, &ref));
  TEST_ASSERT_EQUAL_UINT32(1150000, ref);      /* затримка реакції рахується від фронту відпускання */
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_poll(&b, 9000000, &ref));
}

/* Мітки часу — з переривання: навіть якщо цикл обробив обидва фронти через 3 с, натискання коротке */
static void test_classification_uses_isr_timestamps(void)
{
  (void)btn_edge(&b, 0xFFFFFF00u, true, &ref);          /* і через переповнення лічильника */
  TEST_ASSERT_EQUAL_INT(BTN_SHORT, btn_edge(&b, 0xFFFFFF00u + 300000u, false, &ref));
}

static void test_bounce_and_undefined_durations_ignored(void)
{
  (void)btn_edge(&b, 0, true, &ref);
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_edge(&b, 49999, false, &ref));    /* брязкіт < 50 мс */
  (void)btn_edge(&b, 100000, true, &ref);
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_edge(&b, 1600000, false, &ref));  /* 1,5 с — ні коротке, ні довге */
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_edge(&b, 1700000, false, &ref));  /* відпускання без натискання */
}

static void test_long_press_fires_while_held_once(void)
{
  (void)btn_edge(&b, 5000000, true, &ref);
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_poll(&b, 6999999, &ref));
  TEST_ASSERT_EQUAL_INT(BTN_LONG, btn_poll(&b, 7100000, &ref));
  TEST_ASSERT_EQUAL_UINT32(7000000, ref);      /* дедлайн рахується від моменту «2 с утримання» */
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_poll(&b, 8000000, &ref));
  TEST_ASSERT_EQUAL_INT(BTN_NONE, btn_edge(&b, 9000000, false, &ref));  /* відпускання після довгого */
}

static void test_cfg_defaults_match_prd(void)
{
  cfg_t c;
  cfg_defaults(&c);
  TEST_ASSERT_EQUAL_UINT16(30, c.deadband_pm);
  TEST_ASSERT_EQUAL_UINT16(60, c.rate_dps);
  TEST_ASSERT_EQUAL_UINT16(60, c.log_period_s);
  TEST_ASSERT_EQUAL_UINT16(100, c.night_pm);
  TEST_ASSERT_EQUAL_UINT16(50, c.ctrl_ms);
  TEST_ASSERT_EQUAL_UINT16(500, c.oled_ms);
  TEST_ASSERT_FALSE(cfg_cal_valid(&c));
}

static void test_cfg_pack_unpack_roundtrip(void)
{
  cfg_t c;
  cfg_t d;
  uint8_t img[CFG_IMAGE_SIZE];
  static const uint16_t dark[4] = { 4000, 3990, 4010, 3980 };
  static const uint16_t bright[4] = { 900, 514, 600, 450 };

  cfg_defaults(&c);
  memcpy(c.ldr_dark, dark, sizeof(dark));
  memcpy(c.ldr_bright, bright, sizeof(bright));
  c.cal_flags = CFG_CAL_DARK | CFG_CAL_BRIGHT;
  c.servo_min_us[1] = 600;
  c.servo_max_us[1] = 2300;
  c.oled_chunked = 1;
  c.log_period_s = 10;
  cfg_pack(&c, img);
  TEST_ASSERT_EQUAL_HEX8(0x47, img[0]);
  TEST_ASSERT_EQUAL_HEX8(CFG_VERSION, img[2]);
  memset(&d, 0, sizeof(d));
  TEST_ASSERT_TRUE(cfg_unpack(&d, img));
  TEST_ASSERT_EQUAL_MEMORY(&c, &d, sizeof(c));
  TEST_ASSERT_TRUE(cfg_cal_valid(&d));
}

/* FR-07: некоректна CRC, версія або значення поза межами — образ відкидається, параметри не змінюються */
static void test_cfg_rejects_corruption(void)
{
  cfg_t c;
  cfg_t d;
  uint8_t img[CFG_IMAGE_SIZE];
  uint8_t bad[CFG_IMAGE_SIZE];

  cfg_defaults(&c);
  cfg_pack(&c, img);
  for (uint32_t i = 0; i < CFG_IMAGE_SIZE; i++)
  {
    memcpy(bad, img, sizeof(img));
    bad[i] ^= 0x10u;
    memset(&d, 0xA5, sizeof(d));
    TEST_ASSERT_FALSE_MESSAGE(cfg_unpack(&d, bad), "single bit error must be detected");
    TEST_ASSERT_EQUAL_HEX8(0xA5, ((uint8_t *)&d)[0]);
  }
  c.ctrl_ms = 2;                 /* поза межами, але з правильною CRC */
  cfg_pack(&c, img);
  TEST_ASSERT_FALSE(cfg_unpack(&d, img));
  cfg_defaults(&c);
  c.servo_min_us[0] = 2400;      /* min >= max */
  cfg_pack(&c, img);
  TEST_ASSERT_FALSE(cfg_unpack(&d, img));
  memset(img, 0, sizeof(img));   /* чиста картка */
  TEST_ASSERT_FALSE(cfg_unpack(&d, img));
}

static void test_cfg_cal_needs_both_and_contrast(void)
{
  cfg_t c;
  cfg_defaults(&c);
  c.cal_flags = CFG_CAL_BRIGHT;
  TEST_ASSERT_FALSE(cfg_cal_valid(&c));
  c.cal_flags |= CFG_CAL_DARK;
  for (int i = 0; i < 4; i++)
  {
    c.ldr_dark[i] = 4000;
    c.ldr_bright[i] = 900;
  }
  TEST_ASSERT_TRUE(cfg_cal_valid(&c));
  c.ldr_dark[2] = 910;           /* «темрява» майже як світло — калібрування недійсне */
  TEST_ASSERT_FALSE(cfg_cal_valid(&c));
}

/* CRC-16/CCITT-FALSE: стандартний контрольний вектор "123456789" -> 0x29B1 */
static void test_crc16_check_value(void)
{
  TEST_ASSERT_EQUAL_HEX16(0x29B1, crc16_ccitt((const uint8_t *)"123456789", 9));
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, crc16_ccitt(NULL, 0));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_short_press_reacts_on_release);
  RUN_TEST(test_classification_uses_isr_timestamps);
  RUN_TEST(test_bounce_and_undefined_durations_ignored);
  RUN_TEST(test_long_press_fires_while_held_once);
  RUN_TEST(test_cfg_defaults_match_prd);
  RUN_TEST(test_cfg_pack_unpack_roundtrip);
  RUN_TEST(test_cfg_rejects_corruption);
  RUN_TEST(test_cfg_cal_needs_both_and_contrast);
  RUN_TEST(test_crc16_check_value);
  return UNITY_END();
}
