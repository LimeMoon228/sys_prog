/* SSD1306: послідовність ініціалізації (вектор із запису I2C), рендер у буфер кадру, вивантаження */

#include <string.h>
#include "fake_i2c.h"
#include "ssd1306.h"
#include "unity.h"

static ssd1306_t oled;

void setUp(void)
{
  fake_i2c_reset();
  fake_i2c_add_default_devices();
}

void tearDown(void) {}

/* Кадр, декодований sigrok-cli з docs/captures/i2c_oled_init.vcd: адреса 0x3C, control 0x00 і 21 команда */
static void test_init_frame_matches_capture(void)
{
  static const uint8_t captured[22] = { 0x00, 0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
                                        0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0x7F, 0xA4, 0xA6, 0xAF };
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_init(&oled, &fake_i2c_bus, SSD1306_ADDR));
  TEST_ASSERT_EQUAL_size_t(2, fake_i2c.count);
  TEST_ASSERT_EQUAL(FI2C_PROBE, fake_i2c.log[0].op);
  TEST_ASSERT_EQUAL(FI2C_WRITE, fake_i2c.log[1].op);
  TEST_ASSERT_EQUAL_HEX8(0x3C, fake_i2c.log[1].addr);
  TEST_ASSERT_EQUAL_size_t(sizeof(captured), fake_i2c.log[1].len);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(captured, fake_i2c.log[1].data, sizeof(captured));
  TEST_ASSERT_EQUAL_UINT8(21, ssd1306_init_cmds_len);
}

static void test_init_absent_display(void)
{
  fake_i2c.present[0x3C] = false;
  TEST_ASSERT_EQUAL(BUS_NACK, ssd1306_init(&oled, &fake_i2c_bus, SSD1306_ADDR));
  TEST_ASSERT_EQUAL_size_t(1, fake_i2c.count);  /* після NACK на probe команди не надсилаються */
}

static void test_text_renders_font(void)
{
  static const uint8_t glyph_h[5] = { 0x7F, 0x08, 0x08, 0x08, 0x7F };
  static const uint8_t glyph_q[5] = { 0x02, 0x01, 0x51, 0x09, 0x06 };
  ssd1306_clear(&oled);
  ssd1306_text(&oled, 0, 0, "Hh~");
  TEST_ASSERT_EQUAL_HEX8_ARRAY(glyph_h, &oled.fb[0], 5);
  TEST_ASSERT_EQUAL_HEX8(0x00, oled.fb[5]);                 /* міжсимвольний проміжок */
  TEST_ASSERT_EQUAL_HEX8_ARRAY(glyph_h, &oled.fb[6], 5);     /* мала літера -> велика */
  TEST_ASSERT_EQUAL_HEX8_ARRAY(glyph_q, &oled.fb[12], 5);    /* немає в шрифті -> '?' */
}

static void test_flush_frames(void)
{
  static const uint8_t window[7] = { 0x00, 0x21, 0x00, 0x7F, 0x22, 0x00, 0x07 };
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_init(&oled, &fake_i2c_bus, SSD1306_ADDR));
  ssd1306_text(&oled, 0, 0, "H");
  fake_i2c.count = 0;
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_flush(&oled));
  TEST_ASSERT_EQUAL_size_t(9, fake_i2c.count);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(window, fake_i2c.log[0].data, sizeof(window));
  for (size_t i = 1; i < 9; i++)
  {
    TEST_ASSERT_EQUAL_size_t(129, fake_i2c.log[i].len);
    TEST_ASSERT_EQUAL_HEX8(0x40, fake_i2c.log[i].data[0]);
  }
  TEST_ASSERT_EQUAL_HEX8(0x7F, fake_i2c.log[1].data[1]);
}

static void test_flush_stops_on_error(void)
{
  TEST_ASSERT_EQUAL(BUS_OK, ssd1306_init(&oled, &fake_i2c_bus, SSD1306_ADDR));
  fake_i2c.count = 0;
  fake_i2c.fail_at = 2;  /* друга сторінка */
  fake_i2c.fail_status = BUS_TIMEOUT;
  TEST_ASSERT_EQUAL(BUS_TIMEOUT, ssd1306_flush(&oled));
  TEST_ASSERT_EQUAL_size_t(3, fake_i2c.count);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_init_frame_matches_capture);
  RUN_TEST(test_init_absent_display);
  RUN_TEST(test_text_renders_font);
  RUN_TEST(test_flush_frames);
  RUN_TEST(test_flush_stops_on_error);
  return UNITY_END();
}
