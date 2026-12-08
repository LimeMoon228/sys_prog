/* Прикладний шар цілком на фейках: формат self-test, шляхи помилок, CLI, основний цикл */

#include <stdio.h>
#include <string.h>
#include "app_internal.h"
#include "fake_hw.h"
#include "fake_i2c.h"
#include "unity.h"

static app_hw_t hw;
static char line[256];

static void bind_hw(void)
{
  memset(&hw, 0, sizeof(hw));
  hw.console = &fake_console_io;
  hw.time = &fake_time_src;
  hw.i2c = &fake_i2c_bus;
  hw.sd = &fake_sd_dev;
  hw.servo_az = &fake_pwm_az_out;
  hw.servo_el = &fake_pwm_el_out;
  hw.ldr_adc = &fake_adc_in;
  hw.led = &fake_led_out;
  hw.dbg_adc = &fake_dbg_out;
  hw.button = &fake_button_src;
  hw.sysclk_hz = 48000000u;
  hw.hal_version = 0x01040100u;
  hw.adc_calibrated = true;
}

void setUp(void)
{
  fake_hw_reset();
  fake_i2c_reset();
  fake_i2c_add_default_devices();
  memset(&g_app, 0, sizeof(g_app));
  bind_hw();
}

void tearDown(void) {}

/* Розбір формату «ST <пристрій> [OK|WARN|FAIL] ключ=значення ...»; повертає кількість FAIL і WARN */
static void parse_selftest(int *fails, int *warns, int *end_fail, int *end_warn)
{
  char copy[FAKE_CONSOLE_OUT_MAX];
  int lines = 0;
  bool begin = false;
  bool end = false;

  *fails = *warns = 0;
  *end_fail = *end_warn = -1;
  strcpy(copy, fake_console.out);
  for (char *l = strtok(copy, "\r\n"); l != NULL; l = strtok(NULL, "\r\n"))
  {
    char *save = NULL;
    if (strncmp(l, "ST ", 3) != 0)
    {
      continue;
    }
    lines++;
    (void)strtok_r(l, " ", &save);
    char *dev = strtok_r(NULL, " ", &save);
    TEST_ASSERT_NOT_NULL(dev);
    char *tok = strtok_r(NULL, " ", &save);
    if (strcmp(dev, "begin") == 0 || strcmp(dev, "end") == 0)
    {
      begin = begin || strcmp(dev, "begin") == 0;
      end = end || strcmp(dev, "end") == 0;
    }
    else
    {
      TEST_ASSERT_NOT_NULL(tok);
      TEST_ASSERT_TRUE_MESSAGE(strcmp(tok, "OK") == 0 || strcmp(tok, "WARN") == 0 || strcmp(tok, "FAIL") == 0,
                               "verdict must be OK|WARN|FAIL");
      *fails += strcmp(tok, "FAIL") == 0;
      *warns += strcmp(tok, "WARN") == 0;
      tok = strtok_r(NULL, " ", &save);
    }
    for (; tok != NULL; tok = strtok_r(NULL, " ", &save))
    {
      TEST_ASSERT_NOT_NULL_MESSAGE(strchr(tok, '='), "every field must be key=value");
      (void)sscanf(tok, "fail=%d", end_fail);
      (void)sscanf(tok, "warn=%d", end_warn);
    }
  }
  TEST_ASSERT_TRUE(begin);
  TEST_ASSERT_TRUE(end);
  TEST_ASSERT_GREATER_OR_EQUAL_INT(8, lines);  /* begin, adc, 2 серво, oled, mpu6050, sd, end */
}

static void run_selftest_and_check_counts(int expect_fail, int expect_warn)
{
  int fails, warns, end_fail, end_warn;
  app_init(&hw);
  parse_selftest(&fails, &warns, &end_fail, &end_warn);
  TEST_ASSERT_EQUAL_INT(expect_fail, fails);
  TEST_ASSERT_EQUAL_INT(expect_warn, warns);
  TEST_ASSERT_EQUAL_INT(fails, end_fail);
  TEST_ASSERT_EQUAL_INT(warns, end_warn);
}

/* ---------- self-test ---------- */

static void test_selftest_all_pass_matches_simulation_log(void)
{
  run_selftest_and_check_counts(0, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST begin fw=lr2 board=NUCLEO-C031C6 sysclk_hz=48000000 hal=1.4.1\r\n"));
  /* рядки дослівно з логу UART у Wokwi (docs/captures/uart_selftest.log) */
  TEST_ASSERT_TRUE(fake_console_contains("ST ldr_tl OK raw=1121 mv=903 lux=100\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST ldr_br OK raw=191 mv=154 lux=3006\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST servo_az OK angle_ddeg=900 pulse_us=1472 expected_us=1472 period_ms=20\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST oled OK addr=0x3C bus=OK init_cmds=21\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains(
      "ST mpu6050 OK addr=0x68 who_am_i=0x68 ax_mg=0 ay_mg=0 az_mg=1000 norm_mg=1000 temp_cdeg=2400\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains(
      "ST sd OK sectors=16384 size_kb=8192 lba=16383 rw=PASS bytes=512\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST end result=PASS fail=0 warn=0\r\n"));
  TEST_ASSERT_TRUE(g_app.oled_ok && g_app.mpu_ok && g_app.sd_ok);
}

static void test_selftest_mpu_absent(void)
{
  fake_i2c.present[0x68] = false;
  run_selftest_and_check_counts(1, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST mpu6050 FAIL addr=0x68 bus=NACK\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST end result=FAIL fail=1 warn=0"));
  TEST_ASSERT_FALSE(g_app.mpu_ok);
}

static void test_selftest_mpu_wrong_id(void)
{
  fake_i2c.regs[0x68][0x75] = 0x72;
  run_selftest_and_check_counts(1, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST mpu6050 FAIL addr=0x68 who_am_i=0x72 expected=0x68"));
}

static void test_selftest_mpu_not_at_rest_is_warning(void)
{
  fake_i2c.regs[0x68][0x3F] = 0x7F;  /* AZ ~ +2 g: |a| поза 1 g ± 10 % */
  fake_i2c.regs[0x68][0x40] = 0xFF;
  run_selftest_and_check_counts(0, 1);
  TEST_ASSERT_TRUE(fake_console_line("ST mpu6050 WARN", line, sizeof(line)));
  TEST_ASSERT_TRUE(fake_console_contains("ST end result=PASS fail=0 warn=1"));
}

static void test_selftest_oled_bus_timeout(void)
{
  fake_i2c.fail_at = 0;  /* перша транзакція I2C у self-test — probe дисплея */
  fake_i2c.fail_status = BUS_TIMEOUT;
  run_selftest_and_check_counts(1, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST oled FAIL addr=0x3C bus=TIMEOUT init_cmds=21"));
  TEST_ASSERT_FALSE(g_app.oled_ok);
}

static void test_selftest_sd_absent(void)
{
  fake_sd.mode = FSD_FAIL_INIT;
  fake_sd.fail_status = BUS_TIMEOUT;  /* картка не відповіла на CMD0/ACMD41 */
  run_selftest_and_check_counts(1, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST sd FAIL step=init bus=TIMEOUT sectors=0 lba=0"));
  TEST_ASSERT_FALSE(g_app.sd_ok);
  TEST_ASSERT_EQUAL_UINT32(0, fake_sd.writes);
}

static void test_selftest_sd_errors_by_step(void)
{
  static const struct { fake_sd_mode_t mode; const char *expect; } cases[] = {
    { FSD_NO_SIZE, "ST sd FAIL step=size bus=ERROR sectors=0" },
    { FSD_FAIL_WRITE, "ST sd FAIL step=write bus=ERROR sectors=16384 lba=16383" },
    { FSD_FAIL_READ, "ST sd FAIL step=read bus=ERROR" },
    { FSD_CORRUPT, "ST sd FAIL step=compare bus=ERROR" },
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    setUp();
    fake_sd.mode = cases[i].mode;
    fake_sd.fail_status = BUS_ERROR;
    run_selftest_and_check_counts(1, 0);
    TEST_ASSERT_TRUE_MESSAGE(fake_console_contains(cases[i].expect), cases[i].expect);
  }
}

static void test_selftest_sd_uses_last_sector(void)
{
  fake_sd.sectors = 1000;
  run_selftest_and_check_counts(0, 0);
  TEST_ASSERT_EQUAL_UINT32(999, fake_sd.last_lba);  /* службовий сектор поза файловою системою картки */
  TEST_ASSERT_EQUAL_UINT32(1, fake_sd.writes);
}

static void test_selftest_adc_error_and_calibration(void)
{
  fake_adc.fail_index = 2;
  fake_adc.fail_status = BUS_TIMEOUT;
  run_selftest_and_check_counts(1, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST adc FAIL channels=4 resolution_bits=12 calibrated=yes"));
  TEST_ASSERT_FALSE(fake_console_contains("ST ldr_tl"));  /* без валідних кодів датчики не оцінюються */

  setUp();
  hw.adc_calibrated = false;
  run_selftest_and_check_counts(1, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST adc FAIL channels=4 resolution_bits=12 calibrated=no"));
}

/* ---------- CLI ---------- */

static void init_quiet(void)
{
  app_init(&hw);
  fake_console_clear();
}

static void test_cli_pwm(void)
{
  init_quiet();
  app_execute("pwm 1000");
  TEST_ASSERT_TRUE(fake_console_contains("CAP pwm pulse_us=1000 period_ms=20 angle_ddeg=442\r\n"));
  TEST_ASSERT_EQUAL_UINT32(1000, fake_pwm_az.pulse_us);
  TEST_ASSERT_EQUAL_UINT32(1000, fake_pwm_el.pulse_us);
}

static void test_cli_pwm_rejects_bad_values(void)
{
  static const char *bad[] = { "pwm", "pwm abc", "pwm 3000", "pwm 499", "pwm 10x", "pwm -1000", "pwm 99999999" };
  init_quiet();
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
  {
    fake_console_clear();
    app_execute(bad[i]);
    TEST_ASSERT_TRUE_MESSAGE(fake_console_contains("ERR pwm range 500..2500 us"), bad[i]);
  }
  TEST_ASSERT_EQUAL_UINT32(1472, fake_pwm_az.pulse_us);  /* лишився з self-test */
}

static void test_cli_angle(void)
{
  init_quiet();
  app_execute("  angle   45  ");
  TEST_ASSERT_TRUE(fake_console_contains("CAP angle deg=45 pulse_us=1008"));
  app_execute("angle 181");
  app_execute("angle -5");
  app_execute("angle");
  TEST_ASSERT_EQUAL_UINT32(1008, fake_pwm_el.pulse_us);
}

static void test_cli_adc(void)
{
  init_quiet();
  app_execute("adc 2");
  TEST_ASSERT_TRUE(fake_console_line("CAP adc i=1", line, sizeof(line)));
  TEST_ASSERT_NOT_NULL(strstr(line, "tl=1121 tr=668 bl=354 br=191 st=OK"));
  TEST_ASSERT_FALSE(fake_console_contains("CAP adc i=2"));
  app_execute("adc");
  TEST_ASSERT_TRUE(fake_console_contains("CAP adc i=4"));
  fake_console_clear();
  app_execute("adc 0");
  app_execute("adc 101");
  app_execute("adc x");
  TEST_ASSERT_FALSE(fake_console_contains("CAP adc"));
  TEST_ASSERT_TRUE(fake_console_contains("ERR adc n 1..100"));
}

static void test_cli_adc_reports_bus_error(void)
{
  init_quiet();
  fake_adc.fail_index = 0;
  fake_adc.fail_status = BUS_TIMEOUT;
  app_execute("adc 1");
  TEST_ASSERT_TRUE(fake_console_line("CAP adc i=0", line, sizeof(line)));
  TEST_ASSERT_NOT_NULL(strstr(line, "st=TIMEOUT"));
}

static void test_cli_i2c_and_nack(void)
{
  init_quiet();
  app_execute("i2c");
  TEST_ASSERT_TRUE(fake_console_contains("CAP i2c oled_addr=0x3C oled=OK mpu_addr=0x68 who_am_i=0x68 mpu=OK "
                                         "burst=000000004000EF5C000000000000 ax_mg=0 ay_mg=0 az_mg=1000 temp_cdeg=2400"));
  app_execute("nack");
  TEST_ASSERT_TRUE(fake_console_contains("CAP nack addr=0x3D result=NACK addr=0x69 result=NACK"));
}

/* Вектор із запису docs/captures/spi_sd_init_write_read.vcd: CMD24/CMD17 у сектор 0x3FFF, дані «HELIOSTAT LR2 #1» */
static void test_cli_sd(void)
{
  init_quiet();
  app_execute("sd");
  TEST_ASSERT_TRUE(fake_console_contains(
      "CAP sd step=done bus=OK sectors=16384 lba=16383 head=48454C494F53544154204C5232202331 match=yes"));
  fake_sd.mode = FSD_FAIL_INIT;
  fake_sd.fail_status = BUS_TIMEOUT;
  app_execute("sd");
  TEST_ASSERT_TRUE(fake_console_contains("CAP sd step=init bus=TIMEOUT sectors=0 lba=0"));
  TEST_ASSERT_TRUE(fake_console_contains("match=no"));
  TEST_ASSERT_FALSE(g_app.sd_ok);
}

/* ---------- консоль і основний цикл ---------- */

static void test_console_line_editing(void)
{
  init_quiet();
  fake_console.in = "hex\blp\r\n";
  app_loop();
  TEST_ASSERT_TRUE(fake_console_contains("hexlp"));  /* луна введених символів */
  TEST_ASSERT_TRUE(fake_console_contains("commands: help"));
  TEST_ASSERT_EQUAL_UINT8(0, g_app.line_len);
}

static void test_periodic_sampling_and_telemetry(void)
{
  init_quiet();
  fake_time.step_ms = 0;
  uint32_t reads = fake_adc.reads;
  uint32_t dbg_writes = fake_dbg.writes;

  fake_time.now_ms += 50;
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(reads + 4u, fake_adc.reads);
  TEST_ASSERT_EQUAL_UINT32(dbg_writes + 2u, fake_dbg.writes);  /* маркер DBG_ADC: 1, потім 0 */
  TEST_ASSERT_FALSE(fake_dbg.level);
  TEST_ASSERT_FALSE(fake_console_contains("T t_ms="));

  fake_time.now_ms += 1000;
  app_loop();
  TEST_ASSERT_TRUE(fake_console_line("T t_ms=", line, sizeof(line)));
  TEST_ASSERT_NOT_NULL(strstr(line, "tl=1121 tr=668 bl=354 br=191 e_az_pm=-44 e_el_pm=-89 az_ddeg=900"));
  TEST_ASSERT_NOT_NULL(strstr(line, "az_mg=1000"));
  TEST_ASSERT_TRUE(fake_led.level);
}

/* Регресія аномалії з docs/captures/adc_catchup_before_fix.vcd: після блокуючої команди на 250 мс
   було 5 вимірювань поспіль через 0.65 мс; тепер — одне, далі знову через 50 мс */
static void test_no_catch_up_burst_after_blocking_command(void)
{
  init_quiet();
  fake_time.step_ms = 0;
  uint32_t reads = fake_adc.reads;

  fake_time.now_ms += 250;  /* «adc 5» тримала цикл 250 мс */
  for (int i = 0; i < 5; i++)
  {
    app_loop();
  }
  TEST_ASSERT_EQUAL_UINT32(reads + 4u, fake_adc.reads);

  fake_time.now_ms += 49;
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(reads + 4u, fake_adc.reads);
  fake_time.now_ms += 1;
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(reads + 8u, fake_adc.reads);
}

static void test_small_lateness_keeps_phase(void)
{
  init_quiet();
  fake_time.step_ms = 0;
  uint32_t t0 = g_app.last_sample_ms;

  fake_time.now_ms = t0 + 53;  /* запізнення 3 мс */
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(t0 + 50u, g_app.last_sample_ms);  /* фаза збережена */
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_selftest_all_pass_matches_simulation_log);
  RUN_TEST(test_selftest_mpu_absent);
  RUN_TEST(test_selftest_mpu_wrong_id);
  RUN_TEST(test_selftest_mpu_not_at_rest_is_warning);
  RUN_TEST(test_selftest_oled_bus_timeout);
  RUN_TEST(test_selftest_sd_absent);
  RUN_TEST(test_selftest_sd_errors_by_step);
  RUN_TEST(test_selftest_sd_uses_last_sector);
  RUN_TEST(test_selftest_adc_error_and_calibration);
  RUN_TEST(test_cli_pwm);
  RUN_TEST(test_cli_pwm_rejects_bad_values);
  RUN_TEST(test_cli_angle);
  RUN_TEST(test_cli_adc);
  RUN_TEST(test_cli_adc_reports_bus_error);
  RUN_TEST(test_cli_i2c_and_nack);
  RUN_TEST(test_cli_sd);
  RUN_TEST(test_console_line_editing);
  RUN_TEST(test_periodic_sampling_and_telemetry);
  RUN_TEST(test_no_catch_up_burst_after_blocking_command);
  RUN_TEST(test_small_lateness_keeps_phase);
  return UNITY_END();
}
