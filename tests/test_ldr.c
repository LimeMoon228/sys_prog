/* Фоторезистор: дільник, модель GL5528, цілочисельні log2/exp2 */

#include <math.h>
#include "ldr.h"
#include "unity.h"

static const ldr_params_t gl5528 = LDR_GL5528_PARAMS;

void setUp(void) {}
void tearDown(void) {}

/* Еталон у double: той самий опір (цілі мВ і Ом, як у прошивці), але pow() замість log2/exp2 у Q16 */
static double ref_lux(uint16_t raw)
{
  uint32_t ohm = 0;
  (void)ldr_mv_to_ohm(&gl5528, ldr_raw_to_mv(&gl5528, raw), &ohm);
  return 10.0 * pow(15000.0 / (double)ohm, 1.0 / 0.6);
}

static void test_raw_to_mv_endpoints(void)
{
  TEST_ASSERT_EQUAL_UINT32(0, ldr_raw_to_mv(&gl5528, 0));
  TEST_ASSERT_EQUAL_UINT32(3300, ldr_raw_to_mv(&gl5528, 4095));
  TEST_ASSERT_EQUAL_UINT32(1650, ldr_raw_to_mv(&gl5528, 2048));
}

static void test_mv_to_ohm(void)
{
  uint32_t ohm = 0;
  TEST_ASSERT_TRUE(ldr_mv_to_ohm(&gl5528, 1650, &ohm));
  TEST_ASSERT_EQUAL_UINT32(10000, ohm);   /* середина дільника: R = Rfix */
  TEST_ASSERT_TRUE(ldr_mv_to_ohm(&gl5528, 0, &ohm));
  TEST_ASSERT_EQUAL_UINT32(0, ohm);
  TEST_ASSERT_FALSE(ldr_mv_to_ohm(&gl5528, 3300, &ohm));  /* обрив / темрява */
  TEST_ASSERT_FALSE(ldr_mv_to_ohm(&gl5528, 4000, &ohm));
}

/* Тестові вектори з симуляції: освітленість, задана в diagram.json -> код АЦП у self-test -> лк назад */
static void test_lux_vectors_from_simulation(void)
{
  TEST_ASSERT_EQUAL_UINT32(100, ldr_raw_to_lux(&gl5528, 1121));
  TEST_ASSERT_EQUAL_UINT32(301, ldr_raw_to_lux(&gl5528, 668));
  TEST_ASSERT_EQUAL_UINT32(1003, ldr_raw_to_lux(&gl5528, 354));
  TEST_ASSERT_EQUAL_UINT32(3006, ldr_raw_to_lux(&gl5528, 191));
}

static void test_lux_matches_float_reference(void)
{
  for (uint16_t raw = 8; raw < 4080; raw += 7)
  {
    double ref = ref_lux(raw);
    double got = (double)ldr_raw_to_lux(&gl5528, raw);
    TEST_ASSERT_TRUE_MESSAGE(fabs(got - ref) <= ref * 0.002 + 1.0, "fixed-point lux differs from powf");
  }
}

static void test_lux_degenerate(void)
{
  TEST_ASSERT_EQUAL_UINT32(0, ldr_raw_to_lux(&gl5528, 0));      /* R = 0 */
  TEST_ASSERT_EQUAL_UINT32(0, ldr_raw_to_lux(&gl5528, 4095));   /* вузол на VREF */
  /* raw = 1: 1 мВ, 3 Ом -> ~1.46e7 лк; перевіряємо, що великі значення не переповнюються */
  TEST_ASSERT_UINT32_WITHIN(15000, (uint32_t)ref_lux(1), ldr_raw_to_lux(&gl5528, 1));
}

static void test_lux_to_raw_inverse(void)
{
  TEST_ASSERT_INT_WITHIN(2, 1121, ldr_lux_to_raw(&gl5528, 100));
  TEST_ASSERT_INT_WITHIN(2, 668, ldr_lux_to_raw(&gl5528, 300));
  TEST_ASSERT_INT_WITHIN(2, 354, ldr_lux_to_raw(&gl5528, 1000));
  TEST_ASSERT_INT_WITHIN(2, 191, ldr_lux_to_raw(&gl5528, 3000));
  TEST_ASSERT_EQUAL_UINT16(4095, ldr_lux_to_raw(&gl5528, 0));
  TEST_ASSERT_INT_WITHIN(2, 3508, ldr_lux_to_raw(&gl5528, 1));   /* 1 лк: R = 15000 * 0.1^-0.6 = 59.7 кОм */
  TEST_ASSERT_EQUAL_UINT16(0, ldr_lux_to_raw(&gl5528, 4000000000u));
}

static void test_round_trip(void)
{
  for (uint32_t lux = 5; lux <= 20000; lux = lux * 3 / 2)
  {
    uint32_t back = ldr_raw_to_lux(&gl5528, ldr_lux_to_raw(&gl5528, lux));
    /* одна позиція коду АЦП — до кількох відсотків при малих кодах */
    TEST_ASSERT_UINT32_WITHIN(lux / 20u + 1u, lux, back);
  }
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_raw_to_mv_endpoints);
  RUN_TEST(test_mv_to_ohm);
  RUN_TEST(test_lux_vectors_from_simulation);
  RUN_TEST(test_lux_matches_float_reference);
  RUN_TEST(test_lux_degenerate);
  RUN_TEST(test_lux_to_raw_inverse);
  RUN_TEST(test_round_trip);
  return UNITY_END();
}
