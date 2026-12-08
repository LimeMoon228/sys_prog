/* Консоль: кожна команда відтворює конкретну транзакцію для запису логічним аналізатором (ЛР2, п. 4.3). */

#include "app_internal.h"
#include <string.h>

/* Ціле число зі знаком «-» або без; уся решта рядка — цифри. Без strtol/strtok: ті тягнуть malloc */
static bool parse_long(const char *s, long *out)
{
  long v = 0;
  bool neg = false;

  if (s == NULL)
  {
    return false;
  }
  if (*s == '-')
  {
    neg = true;
    s++;
  }
  if (*s < '0' || *s > '9')
  {
    return false;
  }
  while (*s >= '0' && *s <= '9')
  {
    v = v * 10 + (*s - '0');
    if (v > 1000000L)
    {
      return false;
    }
    s++;
  }
  if (*s != '\0')
  {
    return false;
  }
  *out = neg ? -v : v;
  return true;
}

static bool is_space(char c)
{
  return c == ' ' || c == '\t';
}

/* Наступне слово рядка (рядок модифікується); NULL — слів більше немає */
static char *next_token(char **cursor)
{
  char *s = *cursor;
  char *start;

  while (is_space(*s))
  {
    s++;
  }
  if (*s == '\0')
  {
    *cursor = s;
    return NULL;
  }
  start = s;
  while (*s != '\0' && !is_space(*s))
  {
    s++;
  }
  if (*s != '\0')
  {
    *s++ = '\0';
  }
  *cursor = s;
  return start;
}

static void print_hex(const char *label, const uint8_t *data, size_t len)
{
  app_printf("%s=", label);
  for (size_t i = 0; i < len; i++)
  {
    app_printf("%02X", data[i]);
  }
}

static void cmd_help(void)
{
  app_printf("commands: help | selftest | i2c | nack | sd | pwm <us> | angle <deg> | adc [n] | "
             "oled | tlm on|off | status\r\n");
}

/* I2C: звернення до кожного пристрою, читання ID, багатобайтове читання */
static void cmd_i2c(app_ctx_t *ctx)
{
  const i2c_bus_t *bus = ctx->hw->i2c;
  uint8_t id = 0;
  uint8_t burst[MPU6050_BURST_LEN];
  bus_status_t oled = bus->probe(bus->ctx, SSD1306_ADDR);
  mpu6050_status_t st = mpu6050_read_id(&ctx->mpu, &id);

  app_printf("CAP i2c oled_addr=0x%02X oled=%s mpu_addr=0x%02X who_am_i=0x%02X mpu=%s",
             SSD1306_ADDR, bus_status_str(oled), MPU6050_ADDR_AD0_LOW, id, bus_status_str(ctx->mpu.last_bus));
  if (st == MPU6050_OK && mpu6050_read_burst(&ctx->mpu, burst) == MPU6050_OK)
  {
    mpu6050_raw_t raw;
    mpu6050_data_t data;
    mpu6050_parse_burst(burst, &raw);
    mpu6050_convert(&raw, &data);
    app_printf(" ");
    print_hex("burst", burst, sizeof(burst));
    app_printf(" ax_mg=%ld ay_mg=%ld az_mg=%ld temp_cdeg=%ld", (long)data.ax_mg, (long)data.ay_mg,
               (long)data.az_mg, (long)data.temp_cdeg);
  }
  app_printf("\r\n");
}

/* Аномалія для аналізу: звернення за адресою, якої немає на шині */
static void cmd_nack(app_ctx_t *ctx)
{
  const i2c_bus_t *bus = ctx->hw->i2c;
  bus_status_t oled_alt = bus->probe(bus->ctx, 0x3Du);
  bus_status_t mpu_alt = bus->probe(bus->ctx, MPU6050_ADDR_AD0_HIGH);
  app_printf("CAP nack addr=0x3D result=%s addr=0x%02X result=%s\r\n", bus_status_str(oled_alt),
             MPU6050_ADDR_AD0_HIGH, bus_status_str(mpu_alt));
}

/* SPI: повна сесія microSD — CMD0, CMD8, ACMD41, CMD58, CMD9 (ємність), CMD24 (запис), CMD17 (читання) */
static void cmd_sd(app_ctx_t *ctx)
{
  app_sd_result_t r;
  app_sd_check(ctx, &r);
  app_printf("CAP sd step=%s bus=%s sectors=%lu lba=%lu ", r.step, bus_status_str(r.st), (unsigned long)r.sectors,
             (unsigned long)r.lba);
  print_hex("head", ctx->sector, APP_SD_PATTERN_LEN);
  app_printf(" match=%s\r\n", r.match ? "yes" : "no");
}

static void cmd_pwm(app_ctx_t *ctx, const char *arg)
{
  long us = 0;
  if (!parse_long(arg, &us) || us < 500 || us > 2500)
  {
    app_printf("ERR pwm range 500..2500 us\r\n");
    return;
  }
  (void)ctx->hw->servo_az->set_pulse_us(ctx->hw->servo_az->ctx, (uint32_t)us);
  (void)ctx->hw->servo_el->set_pulse_us(ctx->hw->servo_el->ctx, (uint32_t)us);
  app_printf("CAP pwm pulse_us=%ld period_ms=20 angle_ddeg=%lu\r\n", us,
             (unsigned long)servo_get_angle(&ctx->servo_az));
}

static void cmd_angle(app_ctx_t *ctx, const char *arg)
{
  long deg = -1;
  if (!parse_long(arg, &deg) || deg < 0 || deg > 180)
  {
    app_printf("ERR angle range 0..180\r\n");
    return;
  }
  (void)servo_set_angle(&ctx->servo_az, (uint32_t)deg * 10u);
  (void)servo_set_angle(&ctx->servo_el, (uint32_t)deg * 10u);
  app_printf("CAP angle deg=%ld pulse_us=%lu\r\n", deg,
             (unsigned long)ctx->hw->servo_az->get_pulse_us(ctx->hw->servo_az->ctx));
}

/* ADC: n вимірювань із періодом 50 мс; момент кожного видно на службовому піні DBG_ADC */
static void cmd_adc(app_ctx_t *ctx, const char *arg)
{
  long n = 5;
  const time_src_t *t = ctx->hw->time;
  if ((arg != NULL && !parse_long(arg, &n)) || n < 1 || n > 100)
  {
    app_printf("ERR adc n 1..100\r\n");
    return;
  }
  for (long i = 0; i < n; i++)
  {
    uint32_t start = t->millis(t->ctx);
    bus_status_t st = app_sample_ldr(ctx);
    app_printf("CAP adc i=%ld t_ms=%lu tl=%u tr=%u bl=%u br=%u st=%s\r\n", i, (unsigned long)start,
               ctx->ldr_raw[QUAD_TL], ctx->ldr_raw[QUAD_TR], ctx->ldr_raw[QUAD_BL], ctx->ldr_raw[QUAD_BR],
               bus_status_str(st));
    while ((t->millis(t->ctx) - start) < APP_SAMPLE_PERIOD_MS)
    {
    }
  }
}

static void cmd_status(app_ctx_t *ctx)
{
  app_printf("STATUS oled=%s mpu6050=%s sd=%s tlm=%s az_ddeg=%lu el_ddeg=%lu e_az_pm=%ld e_el_pm=%ld\r\n",
             ctx->oled_ok ? "OK" : "FAIL", ctx->mpu_ok ? "OK" : "FAIL", ctx->sd_ok ? "OK" : "FAIL",
             ctx->telemetry ? "on" : "off", (unsigned long)servo_get_angle(&ctx->servo_az),
             (unsigned long)servo_get_angle(&ctx->servo_el), (long)ctx->qerr.e_az_pm, (long)ctx->qerr.e_el_pm);
}

void cli_execute(app_ctx_t *ctx, const char *line)
{
  char buf[APP_LINE_MAX];
  char *cursor = buf;
  char *cmd;
  char *arg;

  strncpy(buf, line, sizeof(buf) - 1u);
  buf[sizeof(buf) - 1u] = '\0';
  cmd = next_token(&cursor);
  arg = next_token(&cursor);
  if (cmd == NULL)
  {
    return;
  }

  if (strcmp(cmd, "help") == 0)          { cmd_help(); }
  else if (strcmp(cmd, "selftest") == 0) { (void)selftest_run(ctx); }
  else if (strcmp(cmd, "i2c") == 0)      { cmd_i2c(ctx); }
  else if (strcmp(cmd, "nack") == 0)     { cmd_nack(ctx); }
  else if (strcmp(cmd, "sd") == 0)       { cmd_sd(ctx); }
  else if (strcmp(cmd, "pwm") == 0)      { cmd_pwm(ctx, arg); }
  else if (strcmp(cmd, "angle") == 0)    { cmd_angle(ctx, arg); }
  else if (strcmp(cmd, "adc") == 0)      { cmd_adc(ctx, arg); }
  else if (strcmp(cmd, "oled") == 0)     { app_draw_oled(ctx, "CLI REFRESH"); app_printf("CAP oled flushed=%s\r\n", ctx->oled_ok ? "yes" : "no"); }
  else if (strcmp(cmd, "tlm") == 0 && arg != NULL)
  {
    ctx->telemetry = (strcmp(arg, "on") == 0);
    app_printf("OK tlm=%s\r\n", ctx->telemetry ? "on" : "off");
  }
  else if (strcmp(cmd, "status") == 0)   { cmd_status(ctx); }
  else
  {
    app_printf("ERR unknown command '%s'\r\n", cmd);
  }
}

void cli_feed(app_ctx_t *ctx, char c)
{
  if (c == '\r' || c == '\n')
  {
    if (ctx->line_len > 0u)
    {
      ctx->line[ctx->line_len] = '\0';
      app_printf("\r\n");
      cli_execute(ctx, ctx->line);
      ctx->line_len = 0;
    }
    return;
  }
  if ((c == '\b' || c == 0x7F) && ctx->line_len > 0u)
  {
    ctx->line_len--;
    return;
  }
  if (c >= ' ' && ctx->line_len < (APP_LINE_MAX - 1u))
  {
    ctx->line[ctx->line_len++] = c;
    ctx->hw->console->write(ctx->hw->console->ctx, &c, 1);  /* луна для інтерактивної консолі */
  }
}
