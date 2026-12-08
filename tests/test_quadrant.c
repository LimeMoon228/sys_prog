/* Похибки наведення квадрантного датчика (PRD, FR-02) */

#include "quadrant.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static quad_error_t run(uint16_t tl, uint16_t tr, uint16_t bl, uint16_t br)
{
  const uint16_t raw[QUAD_COUNT] = { tl, tr, bl, br };
  quad_error_t e;
  quad_compute(raw, 4095, &e);
  return e;
}

static void test_equal_light_gives_zero(void)
{
  quad_error_t e = run(2000, 2000, 2000, 2000);
  TEST_ASSERT_EQUAL_INT32(0, e.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(0, e.e_el_pm);
  TEST_ASSERT_EQUAL_UINT32(4 * 2095, e.sum);
}

static void test_signs(void)
{
  /* Менший код = більше світла. Світло ліворуч (TL, BL) -> e_az > 0; угорі (TL, TR) -> e_el > 0 */
  quad_error_t left = run(500, 3000, 500, 3000);
  quad_error_t top = run(500, 500, 3000, 3000);
  TEST_ASSERT_GREATER_THAN_INT32(0, left.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(0, left.e_el_pm);
  TEST_ASSERT_GREATER_THAN_INT32(0, top.e_el_pm);
  TEST_ASSERT_EQUAL_INT32(0, top.e_az_pm);
  TEST_ASSERT_LESS_THAN_INT32(0, run(3000, 500, 3000, 500).e_az_pm);
}

static void test_full_scale_limits(void)
{
  quad_error_t only_tl = run(0, 4095, 4095, 4095);
  TEST_ASSERT_EQUAL_INT32(1000, only_tl.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(1000, only_tl.e_el_pm);
  quad_error_t only_br = run(4095, 4095, 4095, 0);
  TEST_ASSERT_EQUAL_INT32(-1000, only_br.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(-1000, only_br.e_el_pm);
}

static void test_darkness_and_overrange(void)
{
  quad_error_t dark = run(4095, 4095, 4095, 4095);
  TEST_ASSERT_EQUAL_UINT32(0, dark.sum);
  TEST_ASSERT_EQUAL_INT32(0, dark.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(0, dark.e_el_pm);
  quad_error_t over = run(5000, 4095, 4095, 4095);  /* код поза шкалою трактується як темрява */
  TEST_ASSERT_EQUAL_UINT32(0, over.sum);
}

/* Вектор із симуляції: 100/300/1000/3000 лк -> коди 1121/668/354/191 -> телеметрія e_az=-44, e_el=-89 */
static void test_vector_from_simulation(void)
{
  quad_error_t e = run(1121, 668, 354, 191);
  TEST_ASSERT_EQUAL_INT32(-44, e.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(-89, e.e_el_pm);
  TEST_ASSERT_EQUAL_UINT32(14046, e.sum);
}

static void test_rounding_symmetric(void)
{
  /* 1/3 = 333.3 -> 333 і -333, без зсуву в бік від'ємних */
  quad_error_t p = run(4095 - 2000, 4095 - 1000, 4095 - 0, 4095 - 0);
  quad_error_t n = run(4095 - 1000, 4095 - 2000, 4095 - 0, 4095 - 0);
  TEST_ASSERT_EQUAL_INT32(333, p.e_az_pm);
  TEST_ASSERT_EQUAL_INT32(-333, n.e_az_pm);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_equal_light_gives_zero);
  RUN_TEST(test_signs);
  RUN_TEST(test_full_scale_limits);
  RUN_TEST(test_darkness_and_overrange);
  RUN_TEST(test_vector_from_simulation);
  RUN_TEST(test_rounding_symmetric);
  return UNITY_END();
}
