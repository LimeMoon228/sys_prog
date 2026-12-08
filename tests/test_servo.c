/* Сервопривід: кут <-> ширина імпульсу */

#include "fake_hw.h"
#include "servo.h"
#include "unity.h"

static servo_t s;

void setUp(void)
{
  fake_hw_reset();
  servo_init(&s, &fake_pwm_az_out, SERVO_DEFAULT_MIN_US, SERVO_DEFAULT_MAX_US, SERVO_DEFAULT_RANGE_DDEG);
}

void tearDown(void) {}

static void test_angle_to_pulse(void)
{
  TEST_ASSERT_EQUAL_UINT32(544, servo_angle_to_pulse(&s, 0));
  TEST_ASSERT_EQUAL_UINT32(1472, servo_angle_to_pulse(&s, 900));  /* self-test: expected_us=1472 */
  TEST_ASSERT_EQUAL_UINT32(2400, servo_angle_to_pulse(&s, 1800));
  TEST_ASSERT_EQUAL_UINT32(2400, servo_angle_to_pulse(&s, 2500));  /* обмеження діапазону */
}

static void test_pulse_to_angle(void)
{
  /* Значення з CLI в симуляції: pwm 1000 -> 442, pwm 2000 -> 1412 (docs/captures/pwm_*.vcd) */
  TEST_ASSERT_EQUAL_UINT32(442, servo_pulse_to_angle(&s, 1000));
  TEST_ASSERT_EQUAL_UINT32(1412, servo_pulse_to_angle(&s, 2000));
  TEST_ASSERT_EQUAL_UINT32(0, servo_pulse_to_angle(&s, 500));
  TEST_ASSERT_EQUAL_UINT32(0, servo_pulse_to_angle(&s, 544));
  TEST_ASSERT_EQUAL_UINT32(1800, servo_pulse_to_angle(&s, 2400));
  TEST_ASSERT_EQUAL_UINT32(1800, servo_pulse_to_angle(&s, 3000));
}

static void test_set_get_through_pwm(void)
{
  TEST_ASSERT_EQUAL(BUS_OK, servo_set_angle(&s, 450));
  TEST_ASSERT_EQUAL_UINT32(1008, fake_pwm_az.pulse_us);
  TEST_ASSERT_EQUAL_UINT32(450, servo_get_angle(&s));
}

static void test_round_trip_every_degree(void)
{
  for (uint32_t a = 0; a <= 1800; a += 10)
  {
    TEST_ASSERT_UINT32_WITHIN(1, a, servo_pulse_to_angle(&s, servo_angle_to_pulse(&s, a)));
  }
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_angle_to_pulse);
  RUN_TEST(test_pulse_to_angle);
  RUN_TEST(test_set_get_through_pwm);
  RUN_TEST(test_round_trip_every_degree);
  return UNITY_END();
}
