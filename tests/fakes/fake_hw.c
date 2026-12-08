#include "fake_hw.h"
#include <string.h>

fake_sd_t fake_sd;
fake_time_t fake_time;

static bus_status_t sd_init(void *ctx)
{
  fake_sd_t *sd = ctx;
  sd->inits++;
  return (sd->mode == FSD_FAIL_INIT) ? sd->fail_status : BUS_OK;
}

static uint32_t sd_sector_count(void *ctx)
{
  fake_sd_t *sd = ctx;
  return (sd->mode == FSD_NO_SIZE) ? 0u : sd->sectors;
}

static bus_status_t sd_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t count)
{
  fake_sd_t *sd = ctx;
  sd->writes++;
  sd->last_lba = lba;
  if (sd->mode == FSD_FAIL_WRITE)
  {
    return sd->fail_status;
  }
  for (uint32_t i = 0; i < count; i++)
  {
    memcpy(sd->mem[(lba + i) % 4u], &buf[i * BLOCK_DEV_SECTOR_SIZE], BLOCK_DEV_SECTOR_SIZE);
  }
  return BUS_OK;
}

static bus_status_t sd_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t count)
{
  fake_sd_t *sd = ctx;
  sd->reads++;
  sd->last_lba = lba;
  if (sd->mode == FSD_FAIL_READ)
  {
    return sd->fail_status;
  }
  for (uint32_t i = 0; i < count; i++)
  {
    memcpy(&buf[i * BLOCK_DEV_SECTOR_SIZE], sd->mem[(lba + i) % 4u], BLOCK_DEV_SECTOR_SIZE);
  }
  if (sd->mode == FSD_CORRUPT)
  {
    buf[100] ^= 0x01u;  /* один біт зіпсовано при читанні */
  }
  return BUS_OK;
}

const block_dev_t fake_sd_dev = {
  .init = sd_init, .read = sd_read, .write = sd_write, .sector_count = sd_sector_count, .ctx = &fake_sd,
};
fake_pwm_t fake_pwm_az, fake_pwm_el;
fake_adc_t fake_adc;
fake_gpio_t fake_led, fake_dbg;
int fake_button_events;
fake_console_t fake_console;

static uint32_t time_millis(void *ctx)
{
  fake_time_t *t = ctx;
  uint32_t now = t->now_ms;
  t->now_ms += t->step_ms;
  return now;
}

static void time_delay(void *ctx, uint32_t ms)
{
  ((fake_time_t *)ctx)->now_ms += ms;
}

const time_src_t fake_time_src = { .millis = time_millis, .delay_ms = time_delay, .ctx = &fake_time };

static bus_status_t pwm_set(void *ctx, uint32_t pulse_us)
{
  fake_pwm_t *p = ctx;
  p->pulse_us = pulse_us;
  p->sets++;
  return BUS_OK;
}

static uint32_t pwm_get(void *ctx)
{
  return ((fake_pwm_t *)ctx)->pulse_us;
}

const pwm_out_t fake_pwm_az_out = { .set_pulse_us = pwm_set, .get_pulse_us = pwm_get, .ctx = &fake_pwm_az };
const pwm_out_t fake_pwm_el_out = { .set_pulse_us = pwm_set, .get_pulse_us = pwm_get, .ctx = &fake_pwm_el };

static bus_status_t adc_read(void *ctx, uint8_t index, uint16_t *raw)
{
  fake_adc_t *a = ctx;
  a->reads++;
  if (a->fail_index == (int)index)
  {
    return a->fail_status;
  }
  if (index >= 4u)
  {
    return BUS_ERROR;
  }
  *raw = a->raw[index];
  return BUS_OK;
}

const adc_in_t fake_adc_in = {
  .read = adc_read, .channels = 4, .resolution_bits = 12, .vref_mv = 3300, .ctx = &fake_adc,
};

static void gpio_write(void *ctx, bool level)
{
  fake_gpio_t *g = ctx;
  g->level = level;
  g->writes++;
}

const gpio_out_t fake_led_out = { .write = gpio_write, .ctx = &fake_led };
const gpio_out_t fake_dbg_out = { .write = gpio_write, .ctx = &fake_dbg };

static bool button_take(void *ctx)
{
  int *n = ctx;
  if (*n <= 0)
  {
    return false;
  }
  (*n)--;
  return true;
}

const event_src_t fake_button_src = { .take = button_take, .ctx = &fake_button_events };

static void console_write(void *ctx, const char *buf, size_t len)
{
  fake_console_t *c = ctx;
  size_t room = FAKE_CONSOLE_OUT_MAX - 1u - c->out_len;
  if (len > room)
  {
    len = room;
  }
  memcpy(&c->out[c->out_len], buf, len);
  c->out_len += len;
  c->out[c->out_len] = '\0';
}

static int console_read_char(void *ctx)
{
  fake_console_t *c = ctx;
  if (c->in == NULL || c->in[c->in_pos] == '\0')
  {
    return -1;
  }
  return (unsigned char)c->in[c->in_pos++];
}

const console_t fake_console_io = { .write = console_write, .read_char = console_read_char, .ctx = &fake_console };

void fake_hw_reset(void)
{
  memset(&fake_sd, 0, sizeof(fake_sd));
  fake_sd.sectors = 16384;  /* картка 8 МБ, як у Wokwi (uart_selftest.log) */
  memset(&fake_time, 0, sizeof(fake_time));
  fake_time.step_ms = 1;
  memset(&fake_pwm_az, 0, sizeof(fake_pwm_az));
  memset(&fake_pwm_el, 0, sizeof(fake_pwm_el));
  memset(&fake_adc, 0, sizeof(fake_adc));
  fake_adc.fail_index = -1;
  /* Коди АЦП із симуляції Wokwi при 100 / 300 / 1000 / 3000 лк (docs/captures/adc_dbg.vcd, лог self-test) */
  fake_adc.raw[0] = 1121;
  fake_adc.raw[1] = 668;
  fake_adc.raw[2] = 354;
  fake_adc.raw[3] = 191;
  memset(&fake_led, 0, sizeof(fake_led));
  memset(&fake_dbg, 0, sizeof(fake_dbg));
  fake_button_events = 0;
  fake_console_clear();
}

void fake_console_clear(void)
{
  memset(&fake_console, 0, sizeof(fake_console));
}

bool fake_console_contains(const char *s)
{
  return strstr(fake_console.out, s) != NULL;
}

bool fake_console_line(const char *prefix, char *buf, size_t size)
{
  const char *p = fake_console.out;
  size_t plen = strlen(prefix);

  while (p != NULL && *p != '\0')
  {
    if (strncmp(p, prefix, plen) == 0)
    {
      size_t n = strcspn(p, "\r\n");
      if (n >= size)
      {
        n = size - 1u;
      }
      memcpy(buf, p, n);
      buf[n] = '\0';
      return true;
    }
    p = strchr(p, '\n');
    if (p != NULL)
    {
      p++;
    }
  }
  return false;
}
