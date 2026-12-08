/* MPU-6050: послідовність ініціалізації, обробка помилок шини, розбір і перетворення даних */

#include <string.h>
#include "fake_i2c.h"
#include "mpu6050.h"
#include "unity.h"

static mpu6050_t dev;

void setUp(void)
{
  fake_i2c_reset();
  fake_i2c_add_default_devices();
  memset(&dev, 0, sizeof(dev));
}

void tearDown(void) {}

static void test_init_sequence(void)
{
  TEST_ASSERT_EQUAL(MPU6050_OK, mpu6050_init(&dev, &fake_i2c_bus, 0x68));
  TEST_ASSERT_EQUAL_size_t(4, fake_i2c.count);
  /* 1) читання WHO_AM_I */
  TEST_ASSERT_EQUAL(FI2C_WRITE_READ, fake_i2c.log[0].op);
  TEST_ASSERT_EQUAL_HEX8(0x75, fake_i2c.log[0].data[0]);
  TEST_ASSERT_EQUAL_size_t(1, fake_i2c.log[0].rd_len);
  /* 2–4) PWR_MGMT_1 = 0x01, ACCEL_CONFIG = 0, GYRO_CONFIG = 0 */
  const uint8_t expect[3][2] = { { 0x6B, 0x01 }, { 0x1C, 0x00 }, { 0x1B, 0x00 } };
  for (int i = 0; i < 3; i++)
  {
    TEST_ASSERT_EQUAL(FI2C_WRITE, fake_i2c.log[1 + i].op);
    TEST_ASSERT_EQUAL_size_t(2, fake_i2c.log[1 + i].len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expect[i], fake_i2c.log[1 + i].data, 2);
  }
  TEST_ASSERT_EQUAL_HEX8(0x01, fake_i2c.regs[0x68][0x6B]);
}

static void test_init_wrong_id_writes_nothing(void)
{
  fake_i2c.regs[0x68][0x75] = 0x72;  /* інший датчик (напр. MPU-9250 має 0x71/0x73) */
  TEST_ASSERT_EQUAL(MPU6050_ERR_ID, mpu6050_init(&dev, &fake_i2c_bus, 0x68));
  TEST_ASSERT_EQUAL_size_t(1, fake_i2c.count);
}

static void test_init_absent_device_reports_nack(void)
{
  TEST_ASSERT_EQUAL(MPU6050_ERR_BUS, mpu6050_init(&dev, &fake_i2c_bus, 0x69));
  TEST_ASSERT_EQUAL(BUS_NACK, dev.last_bus);
}

static void test_init_bus_timeout_on_config_write(void)
{
  fake_i2c.fail_at = 2;  /* ACCEL_CONFIG */
  fake_i2c.fail_status = BUS_TIMEOUT;
  TEST_ASSERT_EQUAL(MPU6050_ERR_BUS, mpu6050_init(&dev, &fake_i2c_bus, 0x68));
  TEST_ASSERT_EQUAL(BUS_TIMEOUT, dev.last_bus);
  TEST_ASSERT_EQUAL_size_t(3, fake_i2c.count);  /* GYRO_CONFIG уже не надсилається */
}

/* Вектор із запису аналізатора: 14 байтів читання з 0x3B у спокої (az = +1 g, 24 °C) */
static void test_burst_vector_from_capture(void)
{
  static const uint8_t burst[14] = { 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0xEF, 0x5C,
                                     0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
  mpu6050_raw_t raw;
  mpu6050_data_t d;

  mpu6050_parse_burst(burst, &raw);
  TEST_ASSERT_EQUAL_INT16(16384, raw.az);
  TEST_ASSERT_EQUAL_INT16(-4260, raw.temp);
  mpu6050_convert(&raw, &d);
  TEST_ASSERT_EQUAL_INT32(0, d.ax_mg);
  TEST_ASSERT_EQUAL_INT32(0, d.ay_mg);
  TEST_ASSERT_EQUAL_INT32(1000, d.az_mg);
  TEST_ASSERT_EQUAL_INT32(2400, d.temp_cdeg);
  TEST_ASSERT_EQUAL_UINT32(1000, d.accel_norm_mg);
}

static void test_read_uses_single_burst(void)
{
  mpu6050_raw_t raw;
  mpu6050_data_t d;
  TEST_ASSERT_EQUAL(MPU6050_OK, mpu6050_init(&dev, &fake_i2c_bus, 0x68));
  TEST_ASSERT_EQUAL(MPU6050_OK, mpu6050_read(&dev, &raw, &d));
  TEST_ASSERT_EQUAL(FI2C_WRITE_READ, fake_i2c.log[4].op);
  TEST_ASSERT_EQUAL_HEX8(0x3B, fake_i2c.log[4].data[0]);
  TEST_ASSERT_EQUAL_size_t(14, fake_i2c.log[4].rd_len);
  TEST_ASSERT_EQUAL_INT32(1000, d.az_mg);
}

static void test_read_error_propagates(void)
{
  mpu6050_raw_t raw;
  mpu6050_data_t d = { 0 };
  TEST_ASSERT_EQUAL(MPU6050_OK, mpu6050_init(&dev, &fake_i2c_bus, 0x68));
  fake_i2c.fail_at = 4;
  fake_i2c.fail_status = BUS_ERROR;
  TEST_ASSERT_EQUAL(MPU6050_ERR_BUS, mpu6050_read(&dev, &raw, &d));
  TEST_ASSERT_EQUAL(BUS_ERROR, dev.last_bus);
  TEST_ASSERT_EQUAL_INT32(0, d.az_mg);
}

static void test_conversions(void)
{
  TEST_ASSERT_EQUAL_INT32(1000, mpu6050_accel_mg(16384));
  TEST_ASSERT_EQUAL_INT32(-1000, mpu6050_accel_mg(-16384));
  TEST_ASSERT_EQUAL_INT32(500, mpu6050_accel_mg(8192));
  TEST_ASSERT_EQUAL_INT32(-2000, mpu6050_accel_mg(INT16_MIN));
  TEST_ASSERT_EQUAL_INT32(1000, mpu6050_gyro_mdps(131));
  TEST_ASSERT_EQUAL_INT32(-1000, mpu6050_gyro_mdps(-131));
  TEST_ASSERT_EQUAL_INT32(3653, mpu6050_temp_cdeg(0));     /* 36.53 °C */
  TEST_ASSERT_EQUAL_INT32(3500, mpu6050_temp_cdeg(-521));  /* 35.00 °C */
}

static void test_norm(void)
{
  TEST_ASSERT_EQUAL_UINT32(5, mpu6050_norm_mg(3, 4, 0));
  TEST_ASSERT_EQUAL_UINT32(1000, mpu6050_norm_mg(0, 0, -1000));
  TEST_ASSERT_EQUAL_UINT32(999, mpu6050_norm_mg(577, 577, 577));
  TEST_ASSERT_EQUAL_UINT32(3464, mpu6050_norm_mg(2000, -2000, 2000));
  TEST_ASSERT_EQUAL_UINT32(0, mpu6050_norm_mg(0, 0, 0));
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_init_sequence);
  RUN_TEST(test_init_wrong_id_writes_nothing);
  RUN_TEST(test_init_absent_device_reports_nack);
  RUN_TEST(test_init_bus_timeout_on_config_write);
  RUN_TEST(test_burst_vector_from_capture);
  RUN_TEST(test_read_uses_single_burst);
  RUN_TEST(test_read_error_propagates);
  RUN_TEST(test_conversions);
  RUN_TEST(test_norm);
  return UNITY_END();
}
