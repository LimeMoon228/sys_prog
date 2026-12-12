#include "fake_hw.h"
#include <string.h>

fake_sd_t fake_sd;
fake_time_t fake_time;
fake_pwm_t fake_pwm_az, fake_pwm_el;
fake_adc_t fake_adc;
fake_gpio_t fake_led, fake_prb[3];
fake_button_t fake_button;
fake_console_t fake_console;
fake_stim_t fake_stim;
fake_sys_t fake_sys;

/* ---------- microSD ---------- */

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
  if (sd->fail_after_writes >= 0)
  {
    if (sd->fail_after_writes == 0)
    {
      return BUS_TIMEOUT;
    }
    sd->fail_after_writes--;
  }
  for (uint32_t i = 0; i < count; i++)
  {
    memcpy(sd->mem[(lba + i) % FAKE_SD_SLOTS], &buf[i * BLOCK_DEV_SECTOR_SIZE], BLOCK_DEV_SECTOR_SIZE);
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
    memcpy(&buf[i * BLOCK_DEV_SECTOR_SIZE], sd->mem[(lba + i) % FAKE_SD_SLOTS], BLOCK_DEV_SECTOR_SIZE);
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

/* ---------- час ---------- */

static uint32_t time_millis(void *ctx)
{
  fake_time_t *t = ctx;
  uint32_t ms = t->now_us / 1000u;
  t->now_us += t->step_ms * 1000u;
  return ms;
}

static uint32_t time_micros(void *ctx)
{
  fake_time_t *t = ctx;
  uint32_t us = t->now_us;
  t->now_us += t->step_us;
  return us;
}

static void time_delay(void *ctx, uint32_t ms)
{
  ((fake_time_t *)ctx)->now_us += ms * 1000u;
}

const time_src_t fake_time_src = { .millis = time_millis, .micros = time_micros, .delay_ms = time_delay,
                                   .ctx = &fake_time };

void fake_time_advance_ms(uint32_t ms)
{
  fake_time.now_us += ms * 1000u;
}

/* ---------- ШІМ, АЦП, GPIO ---------- */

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
  if (level && !g->level)
  {
    g->rises++;
  }
  g->level = level;
  g->writes++;
}

const gpio_out_t fake_led_out = { .write = gpio_write, .ctx = &fake_led };
const gpio_out_t fake_prb_out[3] = {
  { .write = gpio_write, .ctx = &fake_prb[0] },
  { .write = gpio_write, .ctx = &fake_prb[1] },
  { .write = gpio_write, .ctx = &fake_prb[2] },
};

/* ---------- кнопка ---------- */

void fake_button_edge(uint32_t t_us, bool pressed)
{
  if (fake_button.n < FAKE_FIFO_LEN)
  {
    fake_button.t[fake_button.n] = t_us;
    fake_button.pressed[fake_button.n] = pressed;
    fake_button.n++;
  }
  fake_button.level = pressed;
}

static bool button_pop(void *ctx, uint32_t *t_us, bool *pressed)
{
  fake_button_t *b = ctx;
  if (b->r >= b->n)
  {
    return false;
  }
  *t_us = b->t[b->r];
  *pressed = b->pressed[b->r];
  b->r++;
  return true;
}

static bool button_level(void *ctx)
{
  return ((fake_button_t *)ctx)->level;
}

const button_src_t fake_button_src = { .pop_edge = button_pop, .is_pressed = button_level, .ctx = &fake_button };

/* ---------- консоль ---------- */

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

void fake_console_eol(uint32_t t_us)
{
  if (fake_console.eol_n < FAKE_FIFO_LEN)
  {
    fake_console.eol_t[fake_console.eol_n++] = t_us;
  }
}

static bool console_pop_eol(void *ctx, uint32_t *t_us)
{
  fake_console_t *c = ctx;
  if (c->eol_n == 0u)
  {
    return false;
  }
  *t_us = c->eol_t[0];
  memmove(&c->eol_t[0], &c->eol_t[1], (size_t)(c->eol_n - 1u) * sizeof(c->eol_t[0]));
  c->eol_n--;
  return true;
}

static uint32_t console_rx_dropped(void *ctx)
{
  return ((fake_console_t *)ctx)->dropped;
}

const console_t fake_console_io = { .write = console_write, .read_char = console_read_char,
                                    .pop_eol = console_pop_eol, .rx_dropped = console_rx_dropped,
                                    .ctx = &fake_console };

/* ---------- генератор натискань і системні сервіси ---------- */

static void stim_start(void *ctx, uint16_t count, uint16_t press_ms, uint16_t gap_min_ms, uint16_t gap_max_ms,
                       uint32_t seed)
{
  fake_stim_t *s = ctx;
  s->count = count;
  s->press_ms = press_ms;
  s->gap_min = gap_min_ms;
  s->gap_max = gap_max_ms;
  s->seed = seed;
  s->starts++;
}

static uint16_t stim_remaining(void *ctx)
{
  return ((fake_stim_t *)ctx)->count;
}

const stim_t fake_stim_src = { .start = stim_start, .remaining = stim_remaining, .ctx = &fake_stim };

static uint32_t sys_stack_used(void *ctx)
{
  return ((fake_sys_t *)ctx)->stack_used;
}

static uint32_t sys_stack_size(void *ctx)
{
  return ((fake_sys_t *)ctx)->stack_size;
}

static uint32_t sys_heap_used(void *ctx)
{
  return ((fake_sys_t *)ctx)->heap_used;
}

static uint32_t sys_wraps(void *ctx)
{
  return ((fake_sys_t *)ctx)->wraps;
}

static void sys_reset(void *ctx)
{
  ((fake_sys_t *)ctx)->resets++;
}

const sys_t fake_sys_src = { .stack_used = sys_stack_used, .stack_size = sys_stack_size,
                             .heap_used = sys_heap_used, .timer_wraps = sys_wraps, .reset = sys_reset,
                             .ctx = &fake_sys };

/* ---------- скидання ---------- */

void fake_hw_reset(void)
{
  memset(&fake_sd, 0, sizeof(fake_sd));
  fake_sd.sectors = 16384;  /* картка 8 МБ, як у Wokwi (uart_selftest.log) */
  fake_sd.fail_after_writes = -1;
  memset(&fake_time, 0, sizeof(fake_time));
  fake_time.now_us = 1000000u;
  fake_time.step_ms = 1;
  fake_time.step_us = 1;
  memset(&fake_pwm_az, 0, sizeof(fake_pwm_az));
  memset(&fake_pwm_el, 0, sizeof(fake_pwm_el));
  memset(&fake_adc, 0, sizeof(fake_adc));
  fake_adc.fail_index = -1;
  /* Коди АЦП із симуляції Wokwi при 100 / 300 / 1000 / 3000 лк (docs/captures/adc_dbg.vcd, лог self-test ЛР2) */
  fake_adc.raw[0] = 1121;
  fake_adc.raw[1] = 668;
  fake_adc.raw[2] = 354;
  fake_adc.raw[3] = 191;
  memset(&fake_led, 0, sizeof(fake_led));
  memset(fake_prb, 0, sizeof(fake_prb));
  memset(&fake_button, 0, sizeof(fake_button));
  memset(&fake_stim, 0, sizeof(fake_stim));
  memset(&fake_sys, 0, sizeof(fake_sys));
  fake_sys.stack_used = 824;
  fake_sys.stack_size = 6936;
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
