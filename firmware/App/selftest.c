/* Самоперевірка (bring-up). Формат кожного рядка придатний для автоматичного розбору:
     ST <пристрій> <OK|WARN|FAIL> ключ=значення ...
   Перший рядок — «ST begin ...», останній — «ST end result=<PASS|FAIL> fail=<n> warn=<n>». */

#include "app_internal.h"

typedef struct {
  int fail;
  int warn;
} st_count_t;

static const char *verdict(st_count_t *cnt, int level)  /* 0 = OK, 1 = WARN, 2 = FAIL */
{
  if (level == 2)
  {
    cnt->fail++;
    return "FAIL";
  }
  if (level == 1)
  {
    cnt->warn++;
    return "WARN";
  }
  return "OK";
}

static void check_adc(app_ctx_t *ctx, st_count_t *cnt)
{
  bus_status_t st = app_sample_ldr(ctx);
  app_printf("ST adc %s channels=%u resolution_bits=%u calibrated=%s\r\n",
             verdict(cnt, (st == BUS_OK && ctx->hw->adc_calibrated) ? 0 : 2),
             ctx->hw->ldr_adc->channels, ctx->hw->ldr_adc->resolution_bits,
             ctx->hw->adc_calibrated ? "yes" : "no");
  if (st != BUS_OK)
  {
    return;
  }

  static const char *names[QUAD_COUNT] = { "ldr_tl", "ldr_tr", "ldr_bl", "ldr_br" };
  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    uint16_t raw = ctx->ldr_raw[i];
    bool plausible = (raw >= APP_LDR_RAW_MIN) && (raw <= APP_LDR_RAW_MAX);
    app_printf("ST %s %s raw=%u mv=%lu lux=%lu\r\n", names[i], verdict(cnt, plausible ? 0 : 2), raw,
               (unsigned long)ldr_raw_to_mv(&ctx->ldr, raw), (unsigned long)ldr_raw_to_lux(&ctx->ldr, raw));
  }
}

static void check_servo(st_count_t *cnt, const char *name, servo_t *servo)
{
  const uint32_t angle = 900u;  /* 90.0° */
  uint32_t expected = servo_angle_to_pulse(servo, angle);
  bus_status_t st = servo_set_angle(servo, angle);
  uint32_t actual = servo->pwm->get_pulse_us(servo->pwm->ctx);

  app_printf("ST %s %s angle_ddeg=%lu pulse_us=%lu expected_us=%lu period_ms=20\r\n", name,
             verdict(cnt, (st == BUS_OK && actual == expected) ? 0 : 2),
             (unsigned long)angle, (unsigned long)actual, (unsigned long)expected);
}

static void check_oled(app_ctx_t *ctx, st_count_t *cnt)
{
  bus_status_t st = ssd1306_init(&ctx->oled, ctx->hw->i2c, SSD1306_ADDR);
  ctx->oled_ok = (st == BUS_OK);
  app_printf("ST oled %s addr=0x%02X bus=%s init_cmds=%u\r\n", verdict(cnt, ctx->oled_ok ? 0 : 2),
             SSD1306_ADDR, bus_status_str(st), ssd1306_init_cmds_len);
}

static void check_mpu(app_ctx_t *ctx, st_count_t *cnt)
{
  uint8_t id = 0;
  mpu6050_status_t st = mpu6050_init(&ctx->mpu, ctx->hw->i2c, MPU6050_ADDR_AD0_LOW);
  mpu6050_raw_t raw;

  if (st == MPU6050_ERR_ID)
  {
    (void)mpu6050_read_id(&ctx->mpu, &id);
    app_printf("ST mpu6050 FAIL addr=0x%02X who_am_i=0x%02X expected=0x%02X\r\n",
               MPU6050_ADDR_AD0_LOW, id, MPU6050_WHO_AM_I_VALUE);
    cnt->fail++;
    ctx->mpu_ok = false;
    return;
  }
  if (st == MPU6050_OK)
  {
    st = mpu6050_read(&ctx->mpu, &raw, &ctx->imu);
  }
  if (st != MPU6050_OK)
  {
    app_printf("ST mpu6050 FAIL addr=0x%02X bus=%s\r\n", MPU6050_ADDR_AD0_LOW, bus_status_str(ctx->mpu.last_bus));
    cnt->fail++;
    ctx->mpu_ok = false;
    return;
  }
  ctx->mpu_ok = true;
  bool at_rest = ctx->imu.accel_norm_mg >= APP_MPU_NORM_MIN_MG && ctx->imu.accel_norm_mg <= APP_MPU_NORM_MAX_MG;
  app_printf("ST mpu6050 %s addr=0x%02X who_am_i=0x%02X ax_mg=%ld ay_mg=%ld az_mg=%ld norm_mg=%lu temp_cdeg=%ld\r\n",
             verdict(cnt, at_rest ? 0 : 1), MPU6050_ADDR_AD0_LOW, MPU6050_WHO_AM_I_VALUE,
             (long)ctx->imu.ax_mg, (long)ctx->imu.ay_mg, (long)ctx->imu.az_mg,
             (unsigned long)ctx->imu.accel_norm_mg, (long)ctx->imu.temp_cdeg);
}

static void check_sd(app_ctx_t *ctx, st_count_t *cnt)
{
  app_sd_result_t r;
  app_sd_check(ctx, &r);

  if (r.st != BUS_OK)
  {
    app_printf("ST sd FAIL step=%s bus=%s sectors=%lu lba=%lu\r\n", r.step, bus_status_str(r.st),
               (unsigned long)r.sectors, (unsigned long)r.lba);
    cnt->fail++;
    return;
  }
  app_printf("ST sd %s sectors=%lu size_kb=%lu lba=%lu rw=PASS bytes=%u\r\n", verdict(cnt, 0),
             (unsigned long)r.sectors, (unsigned long)(r.sectors / 2u), (unsigned long)r.lba,
             BLOCK_DEV_SECTOR_SIZE);
}

int selftest_run(app_ctx_t *ctx)
{
  st_count_t cnt = { 0, 0 };
  uint32_t hal = ctx->hw->hal_version;

  app_printf("ST begin fw=lr2 board=NUCLEO-C031C6 sysclk_hz=%lu hal=%lu.%lu.%lu\r\n",
             (unsigned long)ctx->hw->sysclk_hz, (unsigned long)((hal >> 24) & 0xFFu),
             (unsigned long)((hal >> 16) & 0xFFu), (unsigned long)((hal >> 8) & 0xFFu));
  check_adc(ctx, &cnt);
  check_servo(&cnt, "servo_az", &ctx->servo_az);
  check_servo(&cnt, "servo_el", &ctx->servo_el);
  check_oled(ctx, &cnt);
  check_mpu(ctx, &cnt);
  check_sd(ctx, &cnt);
  app_printf("ST end result=%s fail=%d warn=%d\r\n", (cnt.fail == 0) ? "PASS" : "FAIL", cnt.fail, cnt.warn);
  return cnt.fail;
}
