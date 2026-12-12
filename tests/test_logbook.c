/* Журнал у сирих секторах (FR-08): формат запису, CRC, кільце, пошук голови після перезавантаження */

#include <string.h>
#include "fake_hw.h"
#include "logbook.h"
#include "unity.h"

#define BASE 16318u   /* як на картці 8 МБ: 16384 − 2 − 64 */

static logbook_t lb;
static uint8_t tmp[BLOCK_DEV_SECTOR_SIZE];

void setUp(void)
{
  fake_hw_reset();
  memset(&lb, 0, sizeof(lb));
}

void tearDown(void) {}

static log_rec_t rec(uint8_t type, uint16_t arg)
{
  log_rec_t r;
  memset(&r, 0, sizeof(r));
  r.t_s = 60;
  r.type = type;
  r.mode = 1;
  r.az_ddeg = 1234;
  r.el_ddeg = 456;
  r.raw[0] = 1121;
  r.raw[3] = 191;
  r.arg = arg;
  return r;
}

static void append_n(uint32_t n)
{
  for (uint32_t i = 0; i < n; i++)
  {
    log_rec_t r = rec(LOG_TEST, (uint16_t)i);
    TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_append(&lb, &r));
  }
}

static void test_record_layout_and_crc(void)
{
  log_rec_t r = rec(LOG_PERIODIC, 7);
  log_rec_t q;
  uint8_t img[LOG_REC_SIZE];

  r.seq = 0x01020304u;
  logrec_pack(&r, img);
  TEST_ASSERT_EQUAL_HEX8(0x04, img[0]);           /* little-endian */
  TEST_ASSERT_EQUAL_HEX8(LOG_PERIODIC, img[8]);
  TEST_ASSERT_TRUE(logrec_unpack(&q, img));
  TEST_ASSERT_EQUAL_UINT32(r.seq, q.seq);
  TEST_ASSERT_EQUAL_UINT16(1234, q.az_ddeg);
  TEST_ASSERT_EQUAL_UINT16(191, q.raw[3]);
  TEST_ASSERT_EQUAL_UINT16(7, q.arg);
  img[12] ^= 0x01u;                                /* один біт — CRC не збігається */
  TEST_ASSERT_FALSE(logrec_unpack(&q, img));
  memset(img, 0, sizeof(img));                     /* порожній слот */
  TEST_ASSERT_FALSE(logrec_unpack(&q, img));
  TEST_ASSERT_EQUAL_STRING("PERIODIC", logrec_type_name(LOG_PERIODIC));
  TEST_ASSERT_EQUAL_STRING("?", logrec_type_name(200));
}

static void test_open_empty_card(void)
{
  TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_open(&lb, &fake_sd_dev, BASE, tmp));
  TEST_ASSERT_TRUE(lb.ready);
  TEST_ASSERT_EQUAL_UINT32(0, lb.head);
  TEST_ASSERT_EQUAL_UINT32(0, logbook_oldest(&lb));
}

/* Після «перезавантаження» голова знаходиться для будь-якої кількості записів, зокрема після кількох обертів кільця */
static void test_reopen_finds_head(void)
{
  static const uint32_t counts[] = { 1, 15, 16, 17, 100, 1007, 1008, 1024, 1025, 1500, 3000 };
  for (size_t k = 0; k < sizeof(counts) / sizeof(counts[0]); k++)
  {
    setUp();
    TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_open(&lb, &fake_sd_dev, BASE, tmp));
    append_n(counts[k]);
    uint32_t reads_before = fake_sd.reads;
    TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_open(&lb, &fake_sd_dev, BASE, tmp));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(counts[k], lb.head, "head after reopen");
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(8, fake_sd.reads - reads_before);   /* двійковий пошук, не 64 читання */
    uint32_t oldest = logbook_oldest(&lb);
    uint32_t expect_oldest = (counts[k] > 1008u) ? ((counts[k] - 1u) / 16u) * 16u - 1008u : 0u;
    TEST_ASSERT_EQUAL_UINT32(expect_oldest, oldest);
    /* найстаріший і найновіший записи читаються і мають правильні номери */
    uint32_t cache = UINT32_MAX;
    log_rec_t r;
    TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_read(&lb, oldest, &r, tmp, &cache));
    TEST_ASSERT_EQUAL_UINT8(LOG_TEST, r.type);
    TEST_ASSERT_EQUAL_UINT32(oldest, r.seq);
    TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_read(&lb, lb.head - 1u, &r, tmp, &cache));
    TEST_ASSERT_EQUAL_UINT32(lb.head - 1u, r.seq);
  }
}

/* Дописування після перезавантаження в частково заповнений сектор не губить попередні записи */
static void test_append_after_reopen_keeps_sector(void)
{
  log_rec_t r;
  uint32_t cache = UINT32_MAX;
  (void)logbook_open(&lb, &fake_sd_dev, BASE, tmp);
  append_n(20);
  (void)logbook_open(&lb, &fake_sd_dev, BASE, tmp);
  append_n(1);
  TEST_ASSERT_EQUAL_UINT32(21, lb.head);
  for (uint32_t s = 0; s < 21; s++)
  {
    TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_read(&lb, s, &r, tmp, &cache));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(LOG_TEST, r.type, "record lost");
  }
}

/* Пошкоджений запис (обрив живлення під час запису) — голова зупиняється перед ним, читання дає type = 0 */
static void test_corrupted_record_detected(void)
{
  log_rec_t r;
  uint32_t cache = UINT32_MAX;
  (void)logbook_open(&lb, &fake_sd_dev, BASE, tmp);
  append_n(40);
  fake_sd.mem[(BASE + 2u) % FAKE_SD_SLOTS][5u * LOG_REC_SIZE + 3u] ^= 0x40u;   /* запис 37 */
  TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_open(&lb, &fake_sd_dev, BASE, tmp));
  TEST_ASSERT_EQUAL_UINT32(37, lb.head);
  TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_read(&lb, 37, &r, tmp, &cache));
  TEST_ASSERT_EQUAL_UINT8(0, r.type);
  TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_read(&lb, 3, &r, tmp, &cache));
  TEST_ASSERT_EQUAL_UINT8(LOG_TEST, r.type);
}

static void test_clear_and_errors(void)
{
  log_rec_t r = rec(LOG_MODE, 1);
  uint32_t cache = 5;
  TEST_ASSERT_EQUAL_INT(BUS_ERROR, logbook_append(&lb, &r));   /* журнал не відкрито */
  (void)logbook_open(&lb, &fake_sd_dev, BASE, tmp);
  append_n(30);
  TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_clear(&lb, tmp));
  TEST_ASSERT_EQUAL_UINT32(0, lb.head);
  TEST_ASSERT_EQUAL_INT(BUS_OK, logbook_open(&lb, &fake_sd_dev, BASE, tmp));
  TEST_ASSERT_EQUAL_UINT32(0, lb.head);

  fake_sd.mode = FSD_FAIL_WRITE;
  fake_sd.fail_status = BUS_TIMEOUT;
  TEST_ASSERT_EQUAL_INT(BUS_TIMEOUT, logbook_append(&lb, &r));
  TEST_ASSERT_EQUAL_UINT32(0, lb.head);
  TEST_ASSERT_FALSE(lb.buf_valid);
  fake_sd.mode = FSD_OK;
  append_n(18);
  fake_sd.mode = FSD_FAIL_READ;
  fake_sd.fail_status = BUS_ERROR;
  TEST_ASSERT_EQUAL_INT(BUS_ERROR, logbook_read(&lb, 0, &r, tmp, &cache));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, cache);
  TEST_ASSERT_EQUAL_INT(BUS_ERROR, logbook_open(&lb, &fake_sd_dev, BASE, tmp));
  fake_sd.mode = FSD_OK;
  (void)logbook_open(&lb, &fake_sd_dev, BASE, tmp);
  lb.buf_valid = false;                                         /* дописування в середину сектора: читання */
  fake_sd.mode = FSD_FAIL_READ;
  TEST_ASSERT_EQUAL_INT(BUS_ERROR, logbook_append(&lb, &r));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_record_layout_and_crc);
  RUN_TEST(test_open_empty_card);
  RUN_TEST(test_reopen_finds_head);
  RUN_TEST(test_append_after_reopen_keeps_sector);
  RUN_TEST(test_corrupted_record_detected);
  RUN_TEST(test_clear_and_errors);
  return UNITY_END();
}
