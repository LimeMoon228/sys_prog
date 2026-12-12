/* Прикладний шар цілком на фейках: self-test, CLI, задачі головного циклу, вимірювання */

#include <stdio.h>
#include <string.h>
#include "app_internal.h"
#include "fake_hw.h"
#include "fake_i2c.h"
#include "unity.h"

static app_hw_t hw;
static char line[512];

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
  for (int i = 0; i < PROBE_COUNT; i++)
  {
    hw.probe[i] = &fake_prb_out[i];
  }
  hw.button = &fake_button_src;
  hw.stim = &fake_stim_src;
  hw.sys = &fake_sys_src;
  hw.sysclk_hz = 48000000u;
  hw.hal_version = 0x01040100u;
  hw.adc_calibrated = true;
  hw.build_id = "test";
  hw.git_id = "local";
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

/* Розбір формату «ST <пристрій> [OK|WARN|FAIL] ключ=значення ...»: кожне поле — key=value, лічильники збігаються */
static void parse_selftest(int *fails, int *warns, int *end_fail, int *end_warn)
{
  static char copy[FAKE_CONSOLE_OUT_MAX];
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

static void init_quiet(void)
{
  fake_time.step_ms = 0;   /* час рухає лише тест */
  fake_time.step_us = 0;
  app_init(&hw);
  fake_console_clear();
}

static void loop_for_ms(uint32_t ms, uint32_t step_ms)
{
  for (uint32_t t = 0; t < ms; t += step_ms)
  {
    fake_time_advance_ms(step_ms);
    app_loop();
  }
}

/* ---------- self-test ---------- */

static void test_selftest_all_pass_matches_simulation_log(void)
{
  run_selftest_and_check_counts(0, 1);   /* WARN — калібрування на чистій картці (CRC не збігається) */
  TEST_ASSERT_TRUE(fake_console_contains("BOOT fw=lr3 build=test git=local sysclk_hz=48000000"));
  TEST_ASSERT_TRUE(fake_console_contains("ST begin fw=lr3 board=NUCLEO-C031C6 sysclk_hz=48000000 hal=1.4.1\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST ldr_tl OK raw=1121 mv=903\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST servo_az OK angle_ddeg=900 pulse_us=1472 expected_us=1472 period_ms=20\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST oled OK addr=0x3C bus=OK init_cmds=21\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains(
      "ST mpu6050 OK addr=0x68 who_am_i=0x68 ax_mg=0 ay_mg=0 az_mg=1000 norm_mg=1000 temp_cdeg=2400\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST sd OK sectors=16384 size_kb=8192 lba=16383 rw=PASS bytes=512\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST cal WARN lba=16382 loaded=no crc=BAD calibrated=no\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST log OK base_lba=16318 sectors=64 head=0 count=0 bus=OK\r\n"));
  TEST_ASSERT_TRUE(fake_console_contains("ST end result=PASS fail=0 warn=1\r\n"));
  TEST_ASSERT_TRUE(g_app.oled_ok && g_app.mpu_ok && g_app.sd_ok && g_app.adc_ok);
  TEST_ASSERT_EQUAL_INT(MODE_AUTO, g_app.ctl.mode);
  TEST_ASSERT_EQUAL_UINT8(1, g_app.evq_count);           /* запис BOOT чекає задачі log */
}

/* FR-07: калібрування з правильною CRC завантажується при старті */
static void test_selftest_loads_calibration(void)
{
  cfg_t c;
  cfg_defaults(&c);
  for (int i = 0; i < 4; i++)
  {
    c.ldr_dark[i] = 4000;
    c.ldr_bright[i] = 500;
  }
  c.cal_flags = CFG_CAL_DARK | CFG_CAL_BRIGHT;
  c.servo_max_us[0] = 2300;
  cfg_pack(&c, fake_sd.mem[16382u % FAKE_SD_SLOTS]);
  run_selftest_and_check_counts(0, 0);
  TEST_ASSERT_TRUE(fake_console_contains("ST cal OK lba=16382 loaded=yes crc=OK calibrated=yes"));
  TEST_ASSERT_EQUAL_UINT16(2300, g_app.servo_az.max_us);
}

static void test_selftest_mpu_absent_and_wrong_id(void)
{
  fake_i2c.present[0x68] = false;
  run_selftest_and_check_counts(1, 1);
  TEST_ASSERT_TRUE(fake_console_contains("ST mpu6050 FAIL addr=0x68 bus=NACK who_am_i=0x00 expected=0x68"));
  TEST_ASSERT_FALSE(g_app.mpu_ok);
  TEST_ASSERT_EQUAL_INT(MODE_AUTO, g_app.ctl.mode);      /* некритична відмова: стеження працює */

  setUp();
  fake_i2c.regs[0x68][0x75] = 0x72;
  run_selftest_and_check_counts(1, 1);
  TEST_ASSERT_TRUE(fake_console_contains("who_am_i=0x72 expected=0x68"));
}

static void test_selftest_mpu_not_at_rest_is_warning(void)
{
  fake_i2c.regs[0x68][0x3F] = 0x7F;  /* AZ ~ +2 g: |a| поза 1 g ± 10 % */
  fake_i2c.regs[0x68][0x40] = 0xFF;
  run_selftest_and_check_counts(0, 2);
  TEST_ASSERT_TRUE(fake_console_line("ST mpu6050 WARN", line, sizeof(line)));
}

static void test_selftest_oled_bus_timeout(void)
{
  fake_i2c.fail_at = 0;  /* перша транзакція I2C у self-test — probe дисплея */
  fake_i2c.fail_status = BUS_TIMEOUT;
  run_selftest_and_check_counts(1, 1);
  TEST_ASSERT_TRUE(fake_console_contains("ST oled FAIL addr=0x3C bus=TIMEOUT init_cmds=21"));
  TEST_ASSERT_FALSE(g_app.oled_ok);
}

static void test_selftest_sd_absent(void)
{
  fake_sd.mode = FSD_FAIL_INIT;
  fake_sd.fail_status = BUS_TIMEOUT;  /* картка не відповіла на CMD0/ACMD41 */
  run_selftest_and_check_counts(1, 2);
  TEST_ASSERT_TRUE(fake_console_contains("ST sd FAIL step=init bus=TIMEOUT sectors=0 lba=0"));
  TEST_ASSERT_TRUE(fake_console_contains("ST cal WARN lba=0 loaded=no crc=NOCARD"));
  TEST_ASSERT_TRUE(fake_console_contains("ST log WARN"));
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
    run_selftest_and_check_counts(1, 2);
    TEST_ASSERT_TRUE_MESSAGE(fake_console_contains(cases[i].expect), cases[i].expect);
  }
}

/* FR-12: відмова ADC — критична: режим ERROR, серво не керуються, LED блимає 5 Гц */
static void test_selftest_adc_failure_is_critical(void)
{
  fake_adc.fail_index = 2;
  fake_adc.fail_status = BUS_TIMEOUT;
  run_selftest_and_check_counts(1, 1);
  TEST_ASSERT_TRUE(fake_console_contains("ST adc FAIL channels=4 resolution_bits=12 calibrated=yes"));
  TEST_ASSERT_FALSE(fake_console_contains("ST ldr_tl"));
  TEST_ASSERT_EQUAL_INT(MODE_ERROR, g_app.ctl.mode);
  fake_console_clear();
  app_execute("mode auto");
  TEST_ASSERT_TRUE(fake_console_contains("ERR mode args"));
  TEST_ASSERT_TRUE(app_led_level(MODE_ERROR, false, 50));
  TEST_ASSERT_FALSE(app_led_level(MODE_ERROR, false, 150));

  setUp();
  hw.adc_calibrated = false;
  run_selftest_and_check_counts(1, 1);
  TEST_ASSERT_TRUE(fake_console_contains("calibrated=no"));
}

/* ---------- CLI (FR-09) ---------- */

static void test_cli_help_unknown_status(void)
{
  init_quiet();
  app_execute("help");
  TEST_ASSERT_TRUE(fake_console_contains("cmds: status mode goto"));
  app_execute("foo bar");
  TEST_ASSERT_TRUE(fake_console_contains("ERR unknown foo"));
  app_execute("   ");
  app_execute("status");
  TEST_ASSERT_TRUE(fake_console_line("STATUS ", line, sizeof(line)));
  TEST_ASSERT_NOT_NULL(strstr(line, "mode=AUTO night=0"));
  TEST_ASSERT_NOT_NULL(strstr(line, "sd=OK log=0 sun=off tlm=0"));
}

static void test_cli_modes_and_goto(void)
{
  init_quiet();
  app_execute("goto 10 10");
  TEST_ASSERT_TRUE(fake_console_contains("ERR goto args"));          /* лише в HOLD */
  app_execute("mode hold");
  TEST_ASSERT_TRUE(fake_console_contains("EV mode=HOLD cause=cli"));
  app_execute("goto 181 10");
  app_execute("goto 10 91");
  app_execute("goto x 1");
  app_execute("goto 30 45");
  TEST_ASSERT_TRUE(fake_console_contains("OK goto az=30 el=45"));
  TEST_ASSERT_EQUAL_UINT16(300, g_app.ctl.hold[AX_AZ]);
  app_execute("mode park");
  TEST_ASSERT_EQUAL_INT(MODE_PARK, g_app.ctl.mode);
  app_execute("mode fly");
  TEST_ASSERT_TRUE(fake_console_contains("ERR mode args"));
  app_execute("mode auto");
  TEST_ASSERT_EQUAL_INT(MODE_AUTO, g_app.ctl.mode);
}

static void test_cli_tlm_and_telemetry_rate(void)
{
  init_quiet();
  app_execute("tlm 11");
  TEST_ASSERT_TRUE(fake_console_contains("ERR tlm args"));
  app_execute("tlm 2");
  TEST_ASSERT_TRUE(fake_console_contains("OK tlm=2"));
  fake_console_clear();
  loop_for_ms(1000, 50);
  int n = 0;
  for (const char *p = fake_console.out; (p = strstr(p, "\nT t_ms=")) != NULL || (n == 0 && strncmp(fake_console.out, "T t_ms=", 7) == 0); )
  {
    if (p == NULL)
    {
      n++;
      break;
    }
    n++;
    p++;
  }
  TEST_ASSERT_TRUE(n >= 1);
  TEST_ASSERT_TRUE(fake_console_line("T t_ms=", line, sizeof(line)));
  TEST_ASSERT_NOT_NULL(strstr(line, "mode=AUTO"));
  TEST_ASSERT_NOT_NULL(strstr(line, "raw=1121,668,354,191 load_pm="));
}

/* FR-07: cal dark/bright (32 вибірки), save з CRC, cal servo */
static void test_cli_calibration_and_save(void)
{
  cfg_t loaded;
  init_quiet();
  fake_adc.raw[0] = fake_adc.raw[1] = fake_adc.raw[2] = fake_adc.raw[3] = 4000;
  uint32_t reads = fake_adc.reads;
  app_execute("cal dark");
  TEST_ASSERT_EQUAL_UINT32(reads + 128u, fake_adc.reads);           /* 32 вибірки × 4 канали */
  TEST_ASSERT_TRUE(fake_console_contains("OK cal dark raw=4000,4000,4000,4000 valid=no"));
  fake_adc.raw[0] = 900;
  fake_adc.raw[1] = 514;
  fake_adc.raw[2] = 600;
  fake_adc.raw[3] = 450;
  app_execute("cal bright");
  TEST_ASSERT_TRUE(fake_console_contains("OK cal bright raw=900,514,600,450 valid=yes"));
  app_execute("cal servo az 600 2300");
  TEST_ASSERT_TRUE(fake_console_contains("OK cal servo az min_us=600 max_us=2300"));
  app_execute("cal servo el 2300 600");
  app_execute("cal servo xx 600 2300");
  app_execute("cal");
  TEST_ASSERT_TRUE(fake_console_contains("ERR cal args"));
  app_execute("cal save");
  TEST_ASSERT_TRUE(fake_console_contains("OK cal save lba=16382 version=3"));
  TEST_ASSERT_TRUE(cfg_unpack(&loaded, fake_sd.mem[16382u % FAKE_SD_SLOTS]));
  TEST_ASSERT_EQUAL_UINT16(514, loaded.ldr_bright[1]);
  TEST_ASSERT_EQUAL_UINT16(600, loaded.servo_min_us[0]);
  fake_adc.fail_index = 0;
  fake_adc.fail_status = BUS_TIMEOUT;
  app_execute("cal dark");
  fake_sd.mode = FSD_FAIL_WRITE;
  fake_sd.fail_status = BUS_ERROR;
  fake_console_clear();
  app_execute("cal save");
  TEST_ASSERT_TRUE(fake_console_contains("ERR cal args"));
}

static void test_cli_cfg(void)
{
  init_quiet();
  app_execute("cfg");
  TEST_ASSERT_TRUE(fake_console_contains("CFG deadband=30 rate=60 gain=40 logp=60 night=100 confirm=10 ctrl=50 oled=500 "
                                         "oledmode=0 cal=no loaded=no"));
  app_execute("cfg ctrl 20");
  TEST_ASSERT_TRUE(fake_console_contains("OK cfg ctrl=20"));
  TEST_ASSERT_EQUAL_UINT32(20000, g_app.per_ctrl.period_us);
  app_execute("cfg oledmode 1");
  TEST_ASSERT_EQUAL_UINT8(1, g_app.cfg.oled_chunked);
  app_execute("cfg ctrl 2");
  app_execute("cfg nope 1");
  TEST_ASSERT_TRUE(fake_console_contains("ERR cfg args"));
  TEST_ASSERT_EQUAL_UINT16(20, g_app.cfg.ctrl_ms);
}

/* FR-08: журнал — test, stat, dump (з перевіркою цілісності), clear */
static void test_cli_log(void)
{
  init_quiet();
  app_execute("log test 20");
  TEST_ASSERT_TRUE(fake_console_contains("OK log test n=20 written=20 head=20"));
  app_execute("log stat");
  TEST_ASSERT_TRUE(fake_console_contains("LOGSTAT head=20 oldest=0 count=20 sectors=64 base_lba=16318 period_s=60"));
  fake_console_clear();
  app_execute("log dump 3");
  TEST_ASSERT_TRUE(fake_console_contains("LOG seq=17 t_s="));
  TEST_ASSERT_TRUE(fake_console_contains("type=TEST mode=AUTO az=900 el=900 raw=1121,668,354,191 arg=17"));
  TEST_ASSERT_FALSE(fake_console_contains("LOG seq=16 "));
  TEST_ASSERT_TRUE(fake_console_contains("OK dump n=3"));
  TEST_ASSERT_EQUAL_UINT32(1, g_app.blk[B_SD_READ].n);                /* 1 читання сектора на 3 записи */
  fake_sd.mem[16318u % FAKE_SD_SLOTS][32u * 2u + 5u] ^= 1u;           /* пошкодити запис 2 */
  fake_console_clear();
  app_execute("log dump");
  TEST_ASSERT_TRUE(fake_console_contains("LOG seq=2 bad=crc"));
  TEST_ASSERT_TRUE(fake_console_contains("OK dump n=20"));
  app_execute("log clear");
  TEST_ASSERT_TRUE(fake_console_contains("OK log clear sectors=64"));
  TEST_ASSERT_EQUAL_UINT32(0, g_app.log.head);
  app_execute("log test 0");
  app_execute("log what");
  TEST_ASSERT_TRUE(fake_console_contains("ERR log args"));
  fake_sd.mode = FSD_FAIL_READ;
  fake_sd.fail_status = BUS_ERROR;
  app_execute("log test 2");
  fake_console_clear();
  app_execute("log dump");
  TEST_ASSERT_TRUE(fake_console_contains("ERR log args"));
  g_app.sd_ok = false;
  fake_console_clear();
  app_execute("log stat");
  TEST_ASSERT_TRUE(fake_console_contains("ERR log args"));
}

static void test_cli_stats_trace_mem(void)
{
  init_quiet();
  loop_for_ms(200, 50);
  app_execute("stats");
  TEST_ASSERT_TRUE(fake_console_contains("STATS build=test git=local ctrl_ms=50 oled_ms=500 oledmode=0"));
  TEST_ASSERT_TRUE(fake_console_line("STAT name=ctrl n=", line, sizeof(line)));
  TEST_ASSERT_TRUE(fake_console_line("JIT name=ctrl period_us=50000", line, sizeof(line)));
  TEST_ASSERT_TRUE(fake_console_contains("HIST name=lat_btn over=0 n=0,0,0,0,0,0,0,0,0,0"));
  TEST_ASSERT_TRUE(fake_console_contains("UART rx_drop=0 evq_lost=0 log_errors=0"));
  TEST_ASSERT_TRUE(fake_console_contains("MEM stack_used=824 stack_region=6936 heap_used=0 us_wraps=0"));
  app_execute("stats reset");
  TEST_ASSERT_EQUAL_UINT32(0, g_app.task[T_CTRL].n);
  fake_console_clear();
  app_execute("trace");
  TEST_ASSERT_TRUE(fake_console_contains("TRACE n="));
  TEST_ASSERT_TRUE(fake_console_contains("EVT t_us=0 name=boot arg="));
  TEST_ASSERT_TRUE(fake_console_contains("name=adc1"));
  app_execute("trace clear");
  TEST_ASSERT_EQUAL_UINT16(0, g_app.trace.count);
  fake_console_clear();
  app_execute("mem");
  TEST_ASSERT_TRUE(fake_console_contains("MEM stack_used=824"));
}

static void test_cli_stim_sun_reboot(void)
{
  init_quiet();
  app_execute("stim 40 150 7");
  TEST_ASSERT_TRUE(fake_console_contains("OK stim n=40 press_ms=150 seed=7"));
  TEST_ASSERT_EQUAL_UINT16(40, fake_stim.count);
  TEST_ASSERT_EQUAL_UINT16(400, fake_stim.gap_min);
  TEST_ASSERT_EQUAL_UINT16(1400, fake_stim.gap_max);
  app_execute("stim");
  TEST_ASSERT_TRUE(fake_console_contains("STIM remaining=40"));
  app_execute("stim 5 10");
  TEST_ASSERT_TRUE(fake_console_contains("ERR stim args"));
  app_execute("sun 120 45 800");
  TEST_ASSERT_TRUE(fake_console_contains("OK sun az=120 el=45 pm=800"));
  TEST_ASSERT_TRUE(g_app.sun.on);
  app_execute("sun 200 45");
  TEST_ASSERT_TRUE(fake_console_contains("ERR sun args"));
  app_execute("sun off");
  TEST_ASSERT_FALSE(g_app.sun.on);
  app_execute("reboot");
  TEST_ASSERT_EQUAL_UINT32(1, fake_sys.resets);
  app_execute("selftest");
  TEST_ASSERT_TRUE(fake_console_contains("ST end result=PASS"));
}

/* ---------- головний цикл ---------- */

/* FR-01: керування кожні 50 мс; службовий пін CTRL позначає задачу; джитер і статистика ведуться */
static void test_ctrl_period_probe_and_stats(void)
{
  init_quiet();
  uint32_t reads = fake_adc.reads;
  fake_time_advance_ms(49);
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(reads, fake_adc.reads);
  fake_time_advance_ms(1);
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(reads + 4u, fake_adc.reads);
  TEST_ASSERT_EQUAL_UINT32(1, fake_prb[PROBE_CTRL].rises);
  TEST_ASSERT_FALSE(fake_prb[PROBE_CTRL].level);
  loop_for_ms(500, 50);
  TEST_ASSERT_EQUAL_UINT32(11, g_app.task[T_CTRL].n);
  TEST_ASSERT_EQUAL_UINT32(10, g_app.per_ctrl.n);
  TEST_ASSERT_EQUAL_INT32(0, g_app.per_ctrl.jit_max);
}

/* Регресія ЛР2 (adc_catchup_before_fix.vcd): після блокування на 250 мс — один запуск, без пачки */
static void test_no_catch_up_burst_after_blocking(void)
{
  init_quiet();
  loop_for_ms(50, 50);                           /* перший запуск — точка відліку джитера */
  uint32_t n = g_app.task[T_CTRL].n;
  fake_time_advance_ms(250);
  for (int i = 0; i < 5; i++)
  {
    app_loop();
  }
  TEST_ASSERT_EQUAL_UINT32(n + 1u, g_app.task[T_CTRL].n);
  TEST_ASSERT_EQUAL_UINT32(4, g_app.per_ctrl.missed);   /* 250 мс = 5 слотів: 4 пропущено */
}

/* У режимі моделі контур замикається: стрибок сонця -> LOCK, кути змінюються, події в трасуванні */
static void test_sun_model_tracking_in_loop(void)
{
  init_quiet();
  app_execute("sun 120 40");
  fake_console_clear();
  loop_for_ms(5000, 10);
  TEST_ASSERT_TRUE(g_app.ctl.locked);
  TEST_ASSERT_INT_WITHIN(15, 1200, g_app.ctl.pos[AX_AZ]);
  TEST_ASSERT_INT_WITHIN(15, 400, g_app.ctl.pos[AX_EL]);
  TEST_ASSERT_TRUE(fake_console_contains("EV lock az="));
  TEST_ASSERT_EQUAL_UINT32(servo_angle_to_pulse(&g_app.servo_az, g_app.ctl.pos[AX_AZ]), fake_pwm_az.pulse_us);
  app_execute("sun 120 40 0");                  /* ніч: Σb = 0 */
  loop_for_ms(11000, 50);
  TEST_ASSERT_TRUE(g_app.ctl.night);
  TEST_ASSERT_TRUE(fake_console_contains("EV night sum=0"));
  app_execute("sun 120 40 1000");
  loop_for_ms(11000, 50);
  TEST_ASSERT_FALSE(g_app.ctl.night);
  TEST_ASSERT_TRUE(fake_console_contains("EV day sum="));
  app_execute("sun 0 40");                       /* за межу 0°: подія LIMIT */
  app_execute("mode hold");
  app_execute("mode auto");
  g_app.ctl.pos[AX_AZ] = 20;
  loop_for_ms(2000, 50);
  TEST_ASSERT_TRUE(fake_console_contains("EV limit az=0"));
}

/* FR-10: кадр OLED цілком (≈ 100 мс у Wokwi) або по сторінці за прохід (cfg oledmode 1) */
static void test_oled_full_and_chunked(void)
{
  init_quiet();
  size_t writes = fake_i2c_count(FI2C_WRITE, 0x3C);
  app_loop();                                    /* перший кадр — одразу */
  TEST_ASSERT_EQUAL_size_t(writes + 9u, fake_i2c_count(FI2C_WRITE, 0x3C));   /* вікно + 8 сторінок */
  TEST_ASSERT_EQUAL_UINT32(1, g_app.blk[B_OLED_FRAME].n);
  TEST_ASSERT_TRUE(fake_prb[PROBE_LONG].rises >= 1u);  /* кадр OLED (і запис BOOT у журнал) */
  app_execute("cfg oledmode 1");
  fake_time_advance_ms(500);
  app_loop();
  TEST_ASSERT_EQUAL_UINT8(0, g_app.oled_page);  /* кадр намальовано, передача почнеться з наступного проходу */
  for (int i = 0; i < 8; i++)
  {
    app_loop();
  }
  TEST_ASSERT_EQUAL_UINT8(SSD1306_PAGES, g_app.oled_page);
  TEST_ASSERT_EQUAL_UINT32(8, g_app.blk[B_OLED_PAGE].n);
}

/* FR-10/FR-12: відмова дисплея і MPU не зупиняє стеження; відновлення через 5 с */
static void test_device_failure_and_recovery(void)
{
  init_quiet();
  fake_i2c.present[0x3C] = false;
  fake_i2c.present[0x68] = false;
  loop_for_ms(600, 50);
  TEST_ASSERT_FALSE(g_app.oled_ok);
  TEST_ASSERT_FALSE(g_app.mpu_ok);
  TEST_ASSERT_TRUE(fake_console_contains("E dev=mpu6050 bus=NACK"));
  TEST_ASSERT_TRUE(fake_console_contains("E dev=oled bus=NACK"));
  uint32_t ctrl_n = g_app.task[T_CTRL].n;
  loop_for_ms(1000, 50);
  TEST_ASSERT_EQUAL_UINT32(ctrl_n + 20u, g_app.task[T_CTRL].n);   /* керування не зупинилось */
  fake_i2c.present[0x3C] = true;
  fake_i2c.present[0x68] = true;
  loop_for_ms(6000, 50);
  TEST_ASSERT_TRUE(g_app.oled_ok);
  TEST_ASSERT_TRUE(g_app.mpu_ok);
  TEST_ASSERT_TRUE(fake_console_contains("EV recover dev=mpu6050"));
  TEST_ASSERT_TRUE(fake_console_contains("EV recover dev=oled"));
  fake_i2c.fail_at = (int)fake_i2c.count;          /* чергова транзакція — помилка під час порційного кадру */
  fake_i2c.fail_status = BUS_TIMEOUT;
  app_execute("cfg oledmode 1");
  g_app.oled_page = 0;
  app_loop();
  TEST_ASSERT_FALSE(g_app.oled_ok);
}

/* FR-13: порив > 100 °/с протягом 0,5 с — PARK на 60 с; нахил > 5° — подія TILT */
static void test_imu_gust_and_tilt(void)
{
  init_quiet();
  fake_i2c.regs[0x68][0x43] = 0x4C;              /* gx = 19650 LSB = 150 °/с */
  fake_i2c.regs[0x68][0x44] = 0xC2;
  fake_i2c.regs[0x68][0x3B] = 0x06;              /* ax = 0,1 g -> нахил 5,7° */
  fake_i2c.regs[0x68][0x3C] = 0x66;
  loop_for_ms(1200, 50);
  TEST_ASSERT_EQUAL_INT(MODE_PARK, g_app.ctl.mode);
  TEST_ASSERT_TRUE(fake_console_contains("EV mode=PARK cause=gust"));
  TEST_ASSERT_TRUE(g_app.tilt);
  TEST_ASSERT_TRUE(fake_console_contains("EV tilt ax_mg=100"));
  fake_i2c.regs[0x68][0x43] = 0;
  fake_i2c.regs[0x68][0x44] = 0;
  loop_for_ms(61000, 100);
  TEST_ASSERT_EQUAL_INT(MODE_AUTO, g_app.ctl.mode);
  TEST_ASSERT_TRUE(fake_console_contains("EV mode=AUTO cause=resume"));
}

/* FR-11: шаблони LD4 */
static void test_led_patterns(void)
{
  TEST_ASSERT_TRUE(app_led_level(MODE_AUTO, false, 100));
  TEST_ASSERT_FALSE(app_led_level(MODE_AUTO, false, 600));
  TEST_ASSERT_TRUE(app_led_level(MODE_HOLD, false, 600));
  TEST_ASSERT_TRUE(app_led_level(MODE_PARK, false, 3020));
  TEST_ASSERT_FALSE(app_led_level(MODE_PARK, false, 3060));
  TEST_ASSERT_TRUE(app_led_level(MODE_AUTO, true, 10));
  TEST_ASSERT_FALSE(app_led_level(MODE_AUTO, true, 500));
  init_quiet();
  loop_for_ms(1000, 10);
  TEST_ASSERT_TRUE(fake_led.writes >= 2u && fake_led.writes <= 3u);   /* AUTO: 1 Гц — 2 перемикання за секунду */
}

/* FR-08: подієві записи — з черги по одному за прохід; періодичний — раз на logp секунд */
static void test_log_event_queue_and_periodic(void)
{
  init_quiet();
  app_execute("cfg logp 10");
  for (int i = 0; i < 10; i++)
  {
    app_log_event(&g_app, LOG_MODE, (uint16_t)i);   /* 1 BOOT + 10 = 11 > 8: 3 втрачено */
  }
  TEST_ASSERT_EQUAL_UINT32(3, g_app.evq_lost);
  for (int i = 0; i < 8; i++)
  {
    app_loop();
  }
  TEST_ASSERT_EQUAL_UINT32(8, g_app.log.head);
  TEST_ASSERT_EQUAL_UINT32(8, g_app.blk[B_SD_WRITE].n);
  loop_for_ms(10000, 100);
  TEST_ASSERT_EQUAL_UINT32(9, g_app.log.head);                 /* періодичний */
  fake_sd.mode = FSD_FAIL_WRITE;
  fake_sd.fail_status = BUS_TIMEOUT;
  loop_for_ms(10000, 100);
  TEST_ASSERT_EQUAL_UINT32(1, g_app.log_errors);
}

/* FR-06: коротке натискання — AUTO <-> HOLD, довге — PARK, з PARK коротке — AUTO; затримка від фронту */
static void test_button_reactions_and_latency(void)
{
  init_quiet();
  uint32_t t = fake_time.now_us;
  fake_button_edge(t + 1000, true);
  fake_button_edge(t + 151000, false);
  fake_time.now_us = t + 160000;
  app_loop();
  TEST_ASSERT_EQUAL_INT(MODE_HOLD, g_app.ctl.mode);
  TEST_ASSERT_EQUAL_UINT32(1, g_app.lat_btn.n);
  TEST_ASSERT_EQUAL_UINT32(9000, g_app.lat_btn.max);          /* 160 − 151 мс */
  TEST_ASSERT_EQUAL_UINT32(1, fake_prb[PROBE_REACT].rises);
  fake_button_edge(t + 200000, true);
  fake_time.now_us = t + 2350000;
  app_loop();
  TEST_ASSERT_EQUAL_INT(MODE_PARK, g_app.ctl.mode);
  TEST_ASSERT_EQUAL_UINT32(1, g_app.lat_btn_over);             /* 2,35 − (0,2 + 2) с = 150 мс > 100 мс */
  TEST_ASSERT_EQUAL_UINT32(150000, g_app.lat_btn.max);
  fake_button_edge(t + 2400000, false);
  fake_button_edge(t + 2500000, true);
  fake_button_edge(t + 2600000, false);
  app_loop();
  TEST_ASSERT_EQUAL_INT(MODE_AUTO, g_app.ctl.mode);
  TEST_ASSERT_TRUE(fake_console_contains("EV mode=PARK cause=btn"));
}

/* FR-09: затримка відповіді — від моменту прийому CR у перериванні до початку виконання команди */
static void test_cli_latency_from_isr_timestamp(void)
{
  init_quiet();
  fake_console_eol(fake_time.now_us - 42000u);
  fake_console.in = "stats\r";
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(1, g_app.lat_cli.n);
  TEST_ASSERT_EQUAL_UINT32(42000, g_app.lat_cli.max);
  TEST_ASSERT_TRUE(fake_console_contains("stats\r\n"));        /* луна */
  fake_console_eol(fake_time.now_us - 150000u);
  fake_console.in = "status\r";
  fake_console.in_pos = 0;
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(1, g_app.lat_cli_over);
  fake_console.in = "x\b\x7f\r";                                 /* редагування: рядок порожній — нічого */
  fake_console.in_pos = 0;
  app_loop();
  TEST_ASSERT_EQUAL_UINT32(2, g_app.lat_cli.n);
}

/* Переповнення 32-бітного micros() — подія в трасуванні; завантаження CPU рахується вікнами */
static void test_wrap_trace_and_load(void)
{
  init_quiet();
  fake_sys.wraps = 1;
  fake_time.now_us = 0xFFFFFF00u;
  app_loop();
  TEST_ASSERT_TRUE(g_app.trace.count > 0u);
  TEST_ASSERT_EQUAL_UINT8(EV_WRAP, trace_get(&g_app.trace, (uint16_t)(g_app.trace.count - 1u))->id);
  loop_for_ms(2500, 50);
  TEST_ASSERT_TRUE(g_app.load.windows >= 2u);
}

int main(void)
{
  UNITY_BEGIN();
  RUN_TEST(test_selftest_all_pass_matches_simulation_log);
  RUN_TEST(test_selftest_loads_calibration);
  RUN_TEST(test_selftest_mpu_absent_and_wrong_id);
  RUN_TEST(test_selftest_mpu_not_at_rest_is_warning);
  RUN_TEST(test_selftest_oled_bus_timeout);
  RUN_TEST(test_selftest_sd_absent);
  RUN_TEST(test_selftest_sd_errors_by_step);
  RUN_TEST(test_selftest_adc_failure_is_critical);
  RUN_TEST(test_cli_help_unknown_status);
  RUN_TEST(test_cli_modes_and_goto);
  RUN_TEST(test_cli_tlm_and_telemetry_rate);
  RUN_TEST(test_cli_calibration_and_save);
  RUN_TEST(test_cli_cfg);
  RUN_TEST(test_cli_log);
  RUN_TEST(test_cli_stats_trace_mem);
  RUN_TEST(test_cli_stim_sun_reboot);
  RUN_TEST(test_ctrl_period_probe_and_stats);
  RUN_TEST(test_no_catch_up_burst_after_blocking);
  RUN_TEST(test_sun_model_tracking_in_loop);
  RUN_TEST(test_oled_full_and_chunked);
  RUN_TEST(test_device_failure_and_recovery);
  RUN_TEST(test_imu_gust_and_tilt);
  RUN_TEST(test_led_patterns);
  RUN_TEST(test_log_event_queue_and_periodic);
  RUN_TEST(test_button_reactions_and_latency);
  RUN_TEST(test_cli_latency_from_isr_timestamp);
  RUN_TEST(test_wrap_trace_and_load);
  return UNITY_END();
}
