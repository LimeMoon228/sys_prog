#include "app_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

app_ctx_t g_app;

/* Шаблон для перевірки запису на microSD: ASCII, щоб його було видно в декодері SPI */
const uint8_t app_sd_pattern[APP_SD_PATTERN_LEN] = {
  'H', 'E', 'L', 'I', 'O', 'S', 'T', 'A', 'T', ' ', 'L', 'R', '2', ' ', '#', '1'
};

void app_printf(const char *fmt, ...)
{
  char buf[192];
  va_list args;
  int n;

  va_start(args, fmt);
  n = vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  if (n < 0)
  {
    return;
  }
  if ((size_t)n >= sizeof(buf))
  {
    n = (int)sizeof(buf) - 1;
  }
  g_app.hw->console->write(g_app.hw->console->ctx, buf, (size_t)n);
}

/* Чотири канали поспіль; службовий пін позначає момент і тривалість вимірювання для аналізатора */
bus_status_t app_sample_ldr(app_ctx_t *ctx)
{
  const adc_in_t *adc = ctx->hw->ldr_adc;
  bus_status_t st = BUS_OK;

  ctx->hw->dbg_adc->write(ctx->hw->dbg_adc->ctx, true);
  for (uint8_t i = 0; i < QUAD_COUNT && st == BUS_OK; i++)
  {
    st = adc->read(adc->ctx, i, &ctx->ldr_raw[i]);
  }
  ctx->hw->dbg_adc->write(ctx->hw->dbg_adc->ctx, false);

  if (st == BUS_OK)
  {
    quad_compute(ctx->ldr_raw, (uint16_t)ctx->ldr.full_scale, &ctx->qerr);
  }
  return st;
}

void app_sd_check(app_ctx_t *ctx, app_sd_result_t *r)
{
  const block_dev_t *sd = ctx->hw->sd;

  r->sectors = 0;
  r->lba = 0;
  r->match = false;
  r->step = "init";
  r->st = sd->init(sd->ctx);
  if (r->st == BUS_OK)
  {
    r->step = "size";
    r->sectors = sd->sector_count(sd->ctx);
    r->st = (r->sectors > 0u) ? BUS_OK : BUS_ERROR;
  }
  if (r->st == BUS_OK)
  {
    r->lba = r->sectors - 1u;  /* останній сектор: файлова система картки його не займає */
    for (uint32_t i = 0; i < BLOCK_DEV_SECTOR_SIZE; i++)
    {
      ctx->sector[i] = app_sd_pattern[i % APP_SD_PATTERN_LEN];
    }
    r->step = "write";
    r->st = sd->write(sd->ctx, r->lba, ctx->sector, 1);
  }
  if (r->st == BUS_OK)
  {
    memset(ctx->sector, 0, sizeof(ctx->sector));
    r->step = "read";
    r->st = sd->read(sd->ctx, r->lba, ctx->sector, 1);
  }
  if (r->st == BUS_OK)
  {
    r->match = true;
    for (uint32_t i = 0; i < BLOCK_DEV_SECTOR_SIZE; i++)
    {
      r->match = r->match && (ctx->sector[i] == app_sd_pattern[i % APP_SD_PATTERN_LEN]);
    }
    r->step = r->match ? "done" : "compare";
    r->st = r->match ? BUS_OK : BUS_ERROR;
  }
  ctx->sd_ok = (r->st == BUS_OK);
}

void app_draw_oled(app_ctx_t *ctx, const char *status_line)
{
  char text[24];

  if (!ctx->oled_ok)
  {
    return;
  }
  ssd1306_clear(&ctx->oled);
  ssd1306_text(&ctx->oled, 0, 0, "HELIOSTAT LR2");
  ssd1306_text(&ctx->oled, 0, 1, status_line);
  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    static const char *names[QUAD_COUNT] = { "TL", "TR", "BL", "BR" };
    uint32_t bright = ctx->ldr.full_scale - ctx->ldr_raw[i];
    snprintf(text, sizeof(text), "%s %4u", names[i], (unsigned)ctx->ldr_raw[i]);
    ssd1306_text(&ctx->oled, 0, (uint8_t)(2u + i), text);
    ssd1306_bar(&ctx->oled, 48, (uint8_t)(2u + i), (uint8_t)(bright * 80u / ctx->ldr.full_scale));
  }
  snprintf(text, sizeof(text), "AZ %+4ld EL %+4ld", (long)ctx->qerr.e_az_pm, (long)ctx->qerr.e_el_pm);
  ssd1306_text(&ctx->oled, 0, 7, text);
  (void)ssd1306_flush(&ctx->oled);
}

static void telemetry(app_ctx_t *ctx)
{
  if (ctx->mpu_ok)
  {
    mpu6050_raw_t raw;
    if (mpu6050_read(&ctx->mpu, &raw, &ctx->imu) != MPU6050_OK)
    {
      app_printf("E dev=mpu6050 op=read bus=%s\r\n", bus_status_str(ctx->mpu.last_bus));
    }
  }
  app_printf("T t_ms=%lu tl=%u tr=%u bl=%u br=%u e_az_pm=%ld e_el_pm=%ld "
             "az_ddeg=%lu el_ddeg=%lu ax_mg=%ld ay_mg=%ld az_mg=%ld\r\n",
             (unsigned long)ctx->hw->time->millis(ctx->hw->time->ctx),
             ctx->ldr_raw[QUAD_TL], ctx->ldr_raw[QUAD_TR], ctx->ldr_raw[QUAD_BL], ctx->ldr_raw[QUAD_BR],
             (long)ctx->qerr.e_az_pm, (long)ctx->qerr.e_el_pm,
             (unsigned long)servo_get_angle(&ctx->servo_az), (unsigned long)servo_get_angle(&ctx->servo_el),
             (long)ctx->imu.ax_mg, (long)ctx->imu.ay_mg, (long)ctx->imu.az_mg);
}

/* true, якщо настав черговий слот періодичної задачі. Невелике запізнення зберігає фазу (last += period),
   а пропущені через блокуючу команду слоти не наздоганяються пачкою: при запізненні >= 2 періоди —
   ресинхронізація на now (аномалію видно в docs/captures/adc_catchup_before_fix.vcd) */
static bool period_elapsed(uint32_t now, uint32_t *last, uint32_t period)
{
  uint32_t late = now - *last;
  if (late < period)
  {
    return false;
  }
  *last = (late >= 2u * period) ? now : *last + period;
  return true;
}

void app_init(const app_hw_t *hw)
{
  static const ldr_params_t gl5528 = LDR_GL5528_PARAMS;
  int fails;

  g_app.hw = hw;
  g_app.ldr = gl5528;
  g_app.ldr.vref_mv = hw->ldr_adc->vref_mv;
  g_app.ldr.full_scale = (1uL << hw->ldr_adc->resolution_bits) - 1u;
  g_app.telemetry = true;
  servo_init(&g_app.servo_az, hw->servo_az, SERVO_DEFAULT_MIN_US, SERVO_DEFAULT_MAX_US, SERVO_DEFAULT_RANGE_DDEG);
  servo_init(&g_app.servo_el, hw->servo_el, SERVO_DEFAULT_MIN_US, SERVO_DEFAULT_MAX_US, SERVO_DEFAULT_RANGE_DDEG);

  app_printf("\r\nhello from STM32 (heliostat LR2)\r\n");
  fails = selftest_run(&g_app);
  app_draw_oled(&g_app, (fails == 0) ? "SELFTEST PASS" : "SELFTEST FAIL");
  app_printf("Type 'help' for commands\r\n");

  g_app.last_sample_ms = hw->time->millis(hw->time->ctx);
  g_app.last_telemetry_ms = g_app.last_sample_ms;
}

void app_execute(const char *line)
{
  cli_execute(&g_app, line);
}

void app_loop(void)
{
  app_ctx_t *ctx = &g_app;
  const app_hw_t *hw = ctx->hw;
  uint32_t now;
  int c;

  while ((c = hw->console->read_char(hw->console->ctx)) >= 0)
  {
    cli_feed(ctx, (char)c);
  }

  if (hw->button->take(hw->button->ctx))
  {
    static const uint16_t angles_ddeg[] = { 450, 900, 1350, 900 };
    ctx->button_step = (uint8_t)((ctx->button_step + 1u) % (sizeof(angles_ddeg) / sizeof(angles_ddeg[0])));
    (void)servo_set_angle(&ctx->servo_az, angles_ddeg[ctx->button_step]);
    (void)servo_set_angle(&ctx->servo_el, angles_ddeg[ctx->button_step]);
    app_printf("EV button angle_ddeg=%u pulse_us=%lu\r\n", angles_ddeg[ctx->button_step],
               (unsigned long)hw->servo_az->get_pulse_us(hw->servo_az->ctx));
  }

  now = hw->time->millis(hw->time->ctx);
  if (period_elapsed(now, &ctx->last_sample_ms, APP_SAMPLE_PERIOD_MS))
  {
    if (app_sample_ldr(ctx) != BUS_OK)
    {
      app_printf("E dev=adc op=read\r\n");
    }
  }
  if (period_elapsed(now, &ctx->last_telemetry_ms, APP_TELEMETRY_PERIOD_MS))
  {
    ctx->led_state = !ctx->led_state;
    hw->led->write(hw->led->ctx, ctx->led_state);
    if (ctx->telemetry)
    {
      telemetry(ctx);
    }
  }
}
