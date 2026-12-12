/* Головний цикл (super loop) і задачі продукту. Порядок задач і їхні періоди — docs/tasks.md.

   while (1) app_loop():
     cli  — прийом символів, виконання команди (подія: рядок з UART)        дедлайн 100 мс (FR-09)
     btn  — фронти кнопки з переривання, класифікація, зміна режиму        дедлайн 100 мс
     ctrl — АЦП 4 канали, ковзне середнє, похибки, регулятор, ніч/день     період 50 мс ± 2 мс (FR-01)
     imu  — MPU-6050: порив (0,5 с), нахил (1 с), відновлення               період 100 мс
     oled — кадр 1 КБ по I2C (≈ 100 мс) або по сторінці за прохід          період 500 мс (FR-10)
     led  — шаблон LD4 за режимом                                           FR-11
     log  — подієві записи з черги, періодичний запис на microSD            FR-08
     tlm  — телеметрія 0…10 Гц                                              FR-09
   Кожна задача повертає true, якщо виконала роботу; тоді її час іде в статистику і завантаження CPU. */

#include "app_internal.h"
#include <stdarg.h>
#include <string.h>
#include "fmt.h"

app_ctx_t g_app;

const uint8_t app_sd_pattern[APP_SD_PATTERN_LEN] = {
  'H', 'E', 'L', 'I', 'O', 'S', 'T', 'A', 'T', ' ', 'L', 'R', '3', ' ', '#', '1'
};

const char *const app_task_names[T_COUNT] = { "cli", "btn", "ctrl", "imu", "oled", "led", "log", "tlm" };
const char *const app_blk_names[B_COUNT] = {
  "adc4", "mpu_read", "oled_frame", "oled_page", "sd_write", "sd_read", "uart_line"
};
/* Короткі імена подій трасування (tools/analyze.py знає їх) */
const char *const app_ev_names[EV_COUNT] = {
  "?", "boot", "wrap", "adc1", "imu1", "oled1", "sd1",
  "bdown", "bup", "breact", "mode",
  "rx", "cstart", "cdone",
  "lock", "unlock", "limit", "night", "day", "tilt", "gust", "resume", "sun",
  "dump0", "dump1", "i2cerr", "sderr", "recov", "loglost"
};

/* ---------- службове ---------- */

uint32_t app_us(void)
{
  return g_app.hw->time->micros(g_app.hw->time->ctx);
}

uint32_t app_ms(void)
{
  return g_app.hw->time->millis(g_app.hw->time->ctx);
}

void app_probe(uint8_t probe, bool level)
{
  const gpio_out_t *p = g_app.hw->probe[probe];
  p->write(p->ctx, level);
}

void app_trace(uint8_t id, uint32_t t_us, uint16_t arg)
{
  trace_push(&g_app.trace, id, t_us, arg);
}

void app_blk_add(uint8_t blk, uint32_t t0_us)
{
  perf_stat_add(&g_app.blk[blk], app_us() - t0_us);
}

void app_printf(const char *fmt, ...)
{
  char buf[160];
  va_list args;
  size_t n;
  uint32_t t0;

  va_start(args, fmt);
  n = fmt_vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  t0 = app_us();
  g_app.hw->console->write(g_app.hw->console->ctx, buf, n);  /* блокувальна передача, 87 мкс/байт */
  app_blk_add(B_UART_LINE, t0);
}

bus_status_t app_read_ldr(app_ctx_t *ctx, uint16_t raw[QUAD_COUNT])
{
  const adc_in_t *adc = ctx->hw->ldr_adc;
  bus_status_t st = BUS_OK;
  uint32_t t0 = app_us();

  for (uint8_t i = 0; i < QUAD_COUNT && st == BUS_OK; i++)
  {
    st = adc->read(adc->ctx, i, &raw[i]);
  }
  app_blk_add(B_ADC, t0);
  return st;
}

void app_stats_reset(app_ctx_t *c)
{
  uint32_t now = app_us();

  memset(c->task, 0, sizeof(c->task));
  memset(c->blk, 0, sizeof(c->blk));
  perf_stat_reset(&c->loop_period);
  perf_stat_reset(&c->loop_exec);
  perf_stat_reset(&c->lat_btn);
  perf_stat_reset(&c->lat_cli);
  memset(c->lat_btn_hist, 0, sizeof(c->lat_btn_hist));
  memset(c->lat_cli_hist, 0, sizeof(c->lat_cli_hist));
  c->lat_btn_over = 0;
  c->lat_cli_over = 0;
  perf_period_init(&c->per_ctrl, (uint32_t)c->cfg.ctrl_ms * 1000u, APP_CTRL_TOL_US);
  perf_period_init(&c->per_imu, APP_IMU_PERIOD_MS * 1000u, APP_CTRL_TOL_US);
  perf_load_init(&c->load, now);
  c->loop_have_prev = false;
  c->rx_drop_base = c->hw->console->rx_dropped(c->hw->console->ctx);
  c->evq_lost = 0;
  c->log_errors = 0;
}

/* true, якщо настав черговий слот періодичної задачі. Невелике запізнення зберігає фазу (last += period),
   а пропущені через блокування слоти не наздоганяються пачкою: при запізненні >= 2 періоди — ресинхронізація */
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

void app_sd_check(app_ctx_t *ctx, app_sd_result_t *r)
{
  const block_dev_t *sd = ctx->hw->sd;
  uint32_t t0;

  r->sectors = 0;
  r->lba = 0;
  r->match = false;
  r->step = "init";
  r->st = sd->init(sd->ctx);
  if (r->st == BUS_OK)
  {
    r->step = "size";
    r->sectors = sd->sector_count(sd->ctx);
    r->st = (r->sectors > LOG_SECTORS + 2u) ? BUS_OK : BUS_ERROR;
  }
  if (r->st == BUS_OK)
  {
    r->lba = r->sectors - 1u;  /* останній сектор: файлова система картки його не займає */
    for (uint32_t i = 0; i < BLOCK_DEV_SECTOR_SIZE; i++)
    {
      ctx->sector[i] = app_sd_pattern[i % APP_SD_PATTERN_LEN];
    }
    r->step = "write";
    t0 = app_us();
    r->st = sd->write(sd->ctx, r->lba, ctx->sector, 1);
    app_blk_add(B_SD_WRITE, t0);
  }
  if (r->st == BUS_OK)
  {
    memset(ctx->sector, 0, sizeof(ctx->sector));
    r->step = "read";
    t0 = app_us();
    r->st = sd->read(sd->ctx, r->lba, ctx->sector, 1);
    app_blk_add(B_SD_READ, t0);
  }
  if (r->st == BUS_OK)
  {
    r->match = true;
    for (uint32_t i = 0; i < BLOCK_DEV_SECTOR_SIZE && r->match; i++)
    {
      r->match = (ctx->sector[i] == app_sd_pattern[i % APP_SD_PATTERN_LEN]);
    }
    r->step = r->match ? "done" : "compare";
    r->st = r->match ? BUS_OK : BUS_ERROR;
  }
  ctx->sd_ok = (r->st == BUS_OK);
}

/* ---------- калібрування на картці ---------- */

uint32_t app_cfg_lba(const app_ctx_t *ctx)
{
  return ctx->sd_sectors - 2u;   /* останній сектор — службовий для self-test, перед ним — калібрування */
}

void app_apply_servo_limits(app_ctx_t *ctx)
{
  servo_init(&ctx->servo_az, ctx->hw->servo_az, ctx->cfg.servo_min_us[0], ctx->cfg.servo_max_us[0],
             SERVO_DEFAULT_RANGE_DDEG);
  servo_init(&ctx->servo_el, ctx->hw->servo_el, ctx->cfg.servo_min_us[1], ctx->cfg.servo_max_us[1],
             SERVO_DEFAULT_RANGE_DDEG);
}

bus_status_t app_cfg_load(app_ctx_t *ctx)
{
  bus_status_t st;
  uint32_t t0 = app_us();

  ctx->cfg_loaded = false;
  if (!ctx->sd_ok)
  {
    return BUS_ERROR;
  }
  st = ctx->hw->sd->read(ctx->hw->sd->ctx, app_cfg_lba(ctx), ctx->sector, 1);
  app_blk_add(B_SD_READ, t0);
  if (st == BUS_OK)
  {
    ctx->cfg_loaded = cfg_unpack(&ctx->cfg, ctx->sector);
  }
  return st;
}

bus_status_t app_cfg_save(app_ctx_t *ctx)
{
  bus_status_t st;
  uint32_t t0;

  if (!ctx->sd_ok)
  {
    return BUS_ERROR;
  }
  memset(ctx->sector, 0, sizeof(ctx->sector));
  cfg_pack(&ctx->cfg, ctx->sector);
  t0 = app_us();
  app_probe(PROBE_LONG, true);
  st = ctx->hw->sd->write(ctx->hw->sd->ctx, app_cfg_lba(ctx), ctx->sector, 1);
  app_probe(PROBE_LONG, false);
  app_blk_add(B_SD_WRITE, t0);
  return st;
}

/* ---------- журнал ---------- */

static void fill_rec(app_ctx_t *c, log_rec_t *r, uint8_t type, uint16_t arg)
{
  memset(r, 0, sizeof(*r));
  r->t_s = app_ms() / 1000u;
  r->type = type;
  r->mode = (uint8_t)c->ctl.mode;
  r->az_ddeg = c->ctl.pos[AX_AZ];
  r->el_ddeg = c->ctl.pos[AX_EL];
  memcpy(r->raw, c->raw, sizeof(r->raw));
  r->arg = arg;
}

/* Подія фіксується зараз (стан на момент події), а пишеться на картку задачею log */
void app_log_event(app_ctx_t *c, uint8_t type, uint16_t arg)
{
  if (c->evq_count >= APP_EVQ_LEN)
  {
    c->evq_lost++;
    app_trace(EV_LOG_LOST, app_us(), type);
    return;
  }
  fill_rec(c, &c->evq[(c->evq_head + c->evq_count) % APP_EVQ_LEN], type, arg);
  c->evq_count++;
}

static bus_status_t log_write_rec(app_ctx_t *c, log_rec_t *r)
{
  bus_status_t st;
  uint32_t t0;

  if (!c->sd_ok || !c->log.ready)
  {
    return BUS_ERROR;
  }
  t0 = app_us();
  app_probe(PROBE_LONG, true);
  st = logbook_append(&c->log, r);
  app_probe(PROBE_LONG, false);
  app_blk_add(B_SD_WRITE, t0);
  if (st != BUS_OK)
  {
    c->log_errors++;
    app_trace(EV_SD_ERR, app_us(), (uint16_t)st);
  }
  return st;
}

bus_status_t app_log_write(app_ctx_t *c, uint8_t type, uint16_t arg)
{
  log_rec_t r;
  fill_rec(c, &r, type, arg);
  return log_write_rec(c, &r);
}

/* ---------- режими ---------- */

enum { CAUSE_BTN = 1, CAUSE_CLI, CAUSE_GUST, CAUSE_RESUME, CAUSE_BOOT };
static const char *const cause_names[] = { "?", "btn", "cli", "gust", "resume", "boot" };

void app_set_mode(app_ctx_t *c, ctl_mode_t m, uint8_t cause)
{
  if (c->ctl.mode == MODE_ERROR)
  {
    return;   /* критична відмова self-test: серво не керуються, режим не змінюється */
  }
  ctl_set_mode(&c->ctl, m);
  app_trace(EV_MODE, app_us(), (uint16_t)m);
  app_log_event(c, LOG_MODE, cause);
  app_printf("EV mode=%s cause=%s\r\n", ctl_mode_name(m), cause_names[cause]);
}

/* ---------- OLED і LED ---------- */

bool app_led_level(ctl_mode_t mode, bool night, uint32_t now_ms)
{
  if (mode == MODE_ERROR)
  {
    return (now_ms % 200u) < 100u;          /* 5 Гц */
  }
  if (mode == MODE_PARK || night)
  {
    return (now_ms % 3000u) < 50u;          /* спалах 50 мс раз на 3 с */
  }
  if (mode == MODE_HOLD)
  {
    return true;
  }
  return (now_ms % 1000u) < 500u;           /* AUTO: 1 Гц */
}

void app_draw_oled(app_ctx_t *c)
{
  static const char *const names[QUAD_COUNT] = { "TL", "TR", "BL", "BR" };
  const ctl_t *k = &c->ctl;
  char text[24];

  ssd1306_clear(&c->oled);
  fmt_snprintf(text, sizeof(text), "%s %s %s", ctl_mode_name(k->mode), k->night ? "NIGHT" : "DAY",
           c->tilt ? "TILT" : (k->locked ? "LOCK" : ""));
  ssd1306_text(&c->oled, 0, 0, text);
  fmt_snprintf(text, sizeof(text), "AZ %u.%u EL %u.%u", k->pos[AX_AZ] / 10u, k->pos[AX_AZ] % 10u,
           k->pos[AX_EL] / 10u, k->pos[AX_EL] % 10u);
  ssd1306_text(&c->oled, 0, 1, text);
  fmt_snprintf(text, sizeof(text), "E %+ld %+ld", (long)k->err.e_az_pm, (long)k->err.e_el_pm);
  ssd1306_text(&c->oled, 0, 2, text);
  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    uint32_t b = k->b[i];
    uint32_t scale = (k->sum_ref / 4u == 0u) ? 1u : k->sum_ref / 4u;
    ssd1306_text(&c->oled, 0, (uint8_t)(3u + i), names[i]);
    ssd1306_bar(&c->oled, 16, (uint8_t)(3u + i), (uint8_t)((b > scale ? scale : b) * 100u / scale));
  }
  fmt_snprintf(text, sizeof(text), "LOG %lu SD %s", (unsigned long)c->log.head, c->sd_ok ? "OK" : "FAIL");
  ssd1306_text(&c->oled, 0, 7, text);
}

/* ---------- задачі ---------- */

static bool task_cli(app_ctx_t *c)
{
  const console_t *con = c->hw->console;
  bool any = false;
  int ch;

  while ((ch = con->read_char(con->ctx)) >= 0)
  {
    any = true;
    cli_feed(c, (char)ch);
  }
  return any;
}

static void btn_react(app_ctx_t *c, btn_action_t a, uint32_t t_ref)
{
  uint32_t now = app_us();
  uint32_t lat = now - t_ref;

  app_probe(PROBE_REACT, true);
  perf_stat_add(&c->lat_btn, lat);
  c->lat_btn_hist[perf_hist_bin(lat)]++;
  if (lat > APP_REACT_DEADLINE_US)
  {
    c->lat_btn_over++;
  }
  app_trace(EV_BTN_REACT, now, (uint16_t)a);
  if (a == BTN_LONG)
  {
    app_set_mode(c, MODE_PARK, CAUSE_BTN);
  }
  else if (c->ctl.mode == MODE_PARK)
  {
    app_set_mode(c, MODE_AUTO, CAUSE_BTN);
  }
  else
  {
    app_set_mode(c, (c->ctl.mode == MODE_AUTO) ? MODE_HOLD : MODE_AUTO, CAUSE_BTN);
  }
  app_probe(PROBE_REACT, false);
}

static bool task_btn(app_ctx_t *c)
{
  const button_src_t *b = c->hw->button;
  bool work = false;
  uint32_t t;
  uint32_t t_ref = 0;
  bool pressed;
  btn_action_t a;

  while (b->pop_edge(b->ctx, &t, &pressed))
  {
    work = true;
    app_trace(pressed ? EV_BTN_DOWN : EV_BTN_UP, t, 0);
    a = btn_edge(&c->btn, t, pressed, &t_ref);
    if (a != BTN_NONE)
    {
      btn_react(c, a, t_ref);
    }
  }
  a = btn_poll(&c->btn, app_us(), &t_ref);
  if (a != BTN_NONE)
  {
    btn_react(c, a, t_ref);
    work = true;
  }
  return work;
}

static void ctrl_events(app_ctx_t *c, uint8_t ev)
{
  uint32_t now = app_us();

  if (ev & CTL_EV_RESUME)
  {
    app_trace(EV_RESUME, now, 0);
    app_log_event(c, LOG_MODE, CAUSE_RESUME);
    app_printf("EV mode=%s cause=%s\r\n", "AUTO", "resume");
  }
  if (ev & CTL_EV_LOCK)
  {
    app_trace(EV_LOCK, now, 0);
    app_printf("EV %s az=%u el=%u\r\n", "lock", c->ctl.pos[AX_AZ], c->ctl.pos[AX_EL]);
  }
  if (ev & CTL_EV_UNLOCK)
  {
    app_trace(EV_UNLOCK, now, 0);
  }
  if (ev & CTL_EV_LIMIT)
  {
    app_trace(EV_LIMIT, now, 0);
    app_log_event(c, LOG_LIMIT, 0);
    app_printf("EV %s az=%u el=%u\r\n", "limit", c->ctl.pos[AX_AZ], c->ctl.pos[AX_EL]);
  }
  if (ev & (CTL_EV_NIGHT | CTL_EV_DAY))
  {
    bool night = (ev & CTL_EV_NIGHT) != 0u;
    app_trace(night ? EV_NIGHT : EV_DAY, now, (uint16_t)c->ctl.err.sum);
    app_log_event(c, night ? LOG_NIGHT : LOG_DAY, (uint16_t)c->ctl.err.sum);
    app_printf("EV %s sum=%lu\r\n", night ? "night" : "day", (unsigned long)c->ctl.err.sum);
  }
}

static bool task_ctrl(app_ctx_t *c)
{
  uint32_t now = app_ms();
  uint32_t dt;
  uint16_t src[QUAD_COUNT];

  if (!period_elapsed(now, &c->t_ctrl, c->cfg.ctrl_ms))
  {
    return false;
  }
  app_probe(PROBE_CTRL, true);
  perf_period_mark(&c->per_ctrl, app_us());
  dt = now - c->t_ctrl_prev;
  c->t_ctrl_prev = now;
  c->adc_ok = (app_read_ldr(c, c->raw) == BUS_OK);
  if (c->adc_ok)
  {
    if (!c->first_adc)
    {
      c->first_adc = true;
      app_trace(EV_FIRST_ADC, app_us(), 0);
    }
    if (c->sun.on)
    {
      sunsim_raw(&c->sun, c->ctl.pos[AX_AZ], c->ctl.pos[AX_EL], (uint16_t)c->ldr.full_scale, src);
    }
    else
    {
      memcpy(src, c->raw, sizeof(src));
    }
    (void)ctl_filter(&c->ctl, src);
    ctl_measure(&c->ctl);
    uint8_t ev = ctl_step(&c->ctl, dt, now);
    if (c->ctl.mode != MODE_ERROR)
    {
      (void)servo_set_angle(&c->servo_az, c->ctl.pos[AX_AZ]);
      (void)servo_set_angle(&c->servo_el, c->ctl.pos[AX_EL]);
    }
    if (ev != 0u)
    {
      ctrl_events(c, ev);
    }
  }
  app_probe(PROBE_CTRL, false);
  return true;
}

static void imu_gust_tilt(app_ctx_t *c, uint32_t now_ms)
{
  int32_t g = c->imu.gx_mdps;
  if (g < 0) g = -g;
  int32_t gy = (c->imu.gy_mdps < 0) ? -c->imu.gy_mdps : c->imu.gy_mdps;
  int32_t gz = (c->imu.gz_mdps < 0) ? -c->imu.gz_mdps : c->imu.gz_mdps;
  if (gy > g) g = gy;
  if (gz > g) g = gz;

  if (g > APP_GUST_MDPS)
  {
    c->gust_ms += APP_IMU_PERIOD_MS;
    if (!c->gust && c->gust_ms >= APP_GUST_MS)
    {
      c->gust = true;
      app_trace(EV_GUST, app_us(), (uint16_t)(g / 1000));
      app_log_event(c, LOG_GUST, (uint16_t)(g / 1000));
      app_set_mode(c, MODE_PARK, CAUSE_GUST);
      ctl_gust(&c->ctl, now_ms);
    }
  }
  else
  {
    c->gust_ms = 0;
    c->gust = false;
  }

  if (++c->imu_count >= APP_TILT_EVERY)
  {
    /* нахил > 5°: проєкція g на вісь Z менша за |a|·cos 5° */
    bool tilt = c->imu.az_mg * 10000 < (int32_t)c->imu.accel_norm_mg * (int32_t)APP_TILT_COS_X10000;
    c->imu_count = 0;
    if (tilt != c->tilt)
    {
      c->tilt = tilt;
      if (tilt)
      {
        app_trace(EV_TILT, app_us(), 0);
        app_log_event(c, LOG_TILT, 0);
        app_printf("EV tilt ax_mg=%ld ay_mg=%ld az_mg=%ld\r\n", (long)c->imu.ax_mg, (long)c->imu.ay_mg,
                   (long)c->imu.az_mg);
      }
    }
  }
}

static bool task_imu(app_ctx_t *c)
{
  uint32_t now = app_ms();
  mpu6050_raw_t raw;
  mpu6050_status_t st;
  uint32_t t0;

  if (!period_elapsed(now, &c->t_imu, APP_IMU_PERIOD_MS))
  {
    return false;
  }
  if (!c->mpu_ok)
  {
    if (now - c->t_retry_mpu < APP_RETRY_MS)
    {
      return false;
    }
    c->t_retry_mpu = now;
    c->mpu_ok = (mpu6050_init(&c->mpu, c->hw->i2c, MPU6050_ADDR_AD0_LOW) == MPU6050_OK);
    if (c->mpu_ok)
    {
      app_trace(EV_RECOVER, app_us(), 1);
      app_printf("EV recover dev=%s\r\n", "mpu6050");
    }
    return true;
  }
  perf_period_mark(&c->per_imu, app_us());
  t0 = app_us();
  st = mpu6050_read(&c->mpu, &raw, &c->imu);
  app_blk_add(B_MPU, t0);
  if (st != MPU6050_OK)
  {
    c->mpu_ok = false;
    c->t_retry_mpu = now;
    app_trace(EV_I2C_ERR, app_us(), 1);
    app_log_event(c, LOG_ERROR, 1);
    app_printf("E dev=%s bus=%s\r\n", "mpu6050", bus_status_str(c->mpu.last_bus));
    return true;
  }
  if (!c->first_imu)
  {
    c->first_imu = true;
    app_trace(EV_FIRST_IMU, app_us(), 0);
  }
  imu_gust_tilt(c, now);
  return true;
}

static void oled_failed(app_ctx_t *c, bus_status_t st)
{
  c->oled_ok = false;
  c->oled_page = SSD1306_PAGES;
  c->t_retry_oled = app_ms();
  app_trace(EV_I2C_ERR, app_us(), 2);
  app_log_event(c, LOG_ERROR, 2);
  app_printf("E dev=%s bus=%s\r\n", "oled", bus_status_str(st));
}

static bool task_oled(app_ctx_t *c)
{
  uint32_t now = app_ms();
  bus_status_t st;
  uint32_t t0;

  if (c->oled_page < SSD1306_PAGES)
  {
    /* порційне оновлення: одна сторінка (128 Б, ≈ 13 мс) за прохід циклу */
    t0 = app_us();
    app_probe(PROBE_LONG, true);
    st = ssd1306_flush_page(&c->oled, c->oled_page);
    app_probe(PROBE_LONG, false);
    app_blk_add(B_OLED_PAGE, t0);
    if (st != BUS_OK)
    {
      oled_failed(c, st);
    }
    else if (++c->oled_page == SSD1306_PAGES && !c->first_oled)
    {
      c->first_oled = true;
      app_trace(EV_FIRST_OLED, app_us(), 0);
    }
    return true;
  }
  if (!period_elapsed(now, &c->t_oled, c->cfg.oled_ms))
  {
    return false;
  }
  if (!c->oled_ok)
  {
    if (now - c->t_retry_oled < APP_RETRY_MS)
    {
      return false;
    }
    c->t_retry_oled = now;
    c->oled_ok = (ssd1306_init(&c->oled, c->hw->i2c, SSD1306_ADDR) == BUS_OK);
    if (c->oled_ok)
    {
      app_trace(EV_RECOVER, app_us(), 2);
      app_printf("EV recover dev=%s\r\n", "oled");
    }
    return true;
  }
  app_draw_oled(c);
  if (c->cfg.oled_chunked)
  {
    c->oled_page = 0;
    return true;
  }
  t0 = app_us();
  app_probe(PROBE_LONG, true);
  st = ssd1306_flush(&c->oled);
  app_probe(PROBE_LONG, false);
  app_blk_add(B_OLED_FRAME, t0);
  if (st != BUS_OK)
  {
    oled_failed(c, st);
  }
  else if (!c->first_oled)
  {
    c->first_oled = true;
    app_trace(EV_FIRST_OLED, app_us(), 0);
  }
  return true;
}

static bool task_led(app_ctx_t *c)
{
  bool level = app_led_level(c->ctl.mode, c->ctl.night, app_ms());
  if (level == c->led_level)
  {
    return false;
  }
  c->led_level = level;
  c->hw->led->write(c->hw->led->ctx, level);
  return true;
}

static bool task_log(app_ctx_t *c)
{
  if (c->evq_count > 0u)
  {
    (void)log_write_rec(c, &c->evq[c->evq_head]);
    c->evq_head = (uint8_t)((c->evq_head + 1u) % APP_EVQ_LEN);
    c->evq_count--;
    return true;
  }
  if (!period_elapsed(app_ms(), &c->t_log, (uint32_t)c->cfg.log_period_s * 1000u))
  {
    return false;
  }
  (void)app_log_write(c, LOG_PERIODIC, 0);
  return true;
}

static bool task_tlm(app_ctx_t *c)
{
  const ctl_t *k = &c->ctl;

  if (c->tlm_hz == 0u || !period_elapsed(app_ms(), &c->t_tlm, 1000u / c->tlm_hz))
  {
    return false;
  }
  app_printf("T t_ms=%lu mode=%s night=%u lock=%u az=%u el=%u e_az=%ld e_el=%ld sum=%lu raw=%u,%u,%u,%u "
             "load_pm=%u\r\n",
             (unsigned long)app_ms(), ctl_mode_name(k->mode), k->night, k->locked, k->pos[AX_AZ], k->pos[AX_EL],
             (long)k->err.e_az_pm, (long)k->err.e_el_pm, (unsigned long)k->err.sum, c->raw[0], c->raw[1],
             c->raw[2], c->raw[3], c->load.last_pm);
  return true;
}

typedef bool (*task_fn_t)(app_ctx_t *c);
static const task_fn_t tasks[T_COUNT] = {
  task_cli, task_btn, task_ctrl, task_imu, task_oled, task_led, task_log, task_tlm
};

/* ---------- ініціалізація і цикл ---------- */

void app_init(const app_hw_t *hw)
{
  static const ldr_params_t gl5528 = LDR_GL5528_PARAMS;
  app_ctx_t *c = &g_app;
  uint32_t now;
  int fails;

  c->hw = hw;
  cfg_defaults(&c->cfg);
  c->ldr = gl5528;
  c->ldr.vref_mv = hw->ldr_adc->vref_mv;
  c->ldr.full_scale = (1uL << hw->ldr_adc->resolution_bits) - 1u;
  c->oled_page = SSD1306_PAGES;
  c->tlm_hz = 0;
  app_apply_servo_limits(c);
  trace_reset(&c->trace);
  c->boot_us = app_us();
  c->wraps_seen = hw->sys->timer_wraps(hw->sys->ctx);
  app_trace(EV_BOOT, c->boot_us, (uint16_t)app_ms());

  app_printf("\r\nhello from STM32 (heliostat LR3, super loop)\r\n");
  app_printf("BOOT fw=lr3 build=%s git=%s sysclk_hz=%lu boot_ms=%lu\r\n", hw->build_id, hw->git_id,
             (unsigned long)hw->sysclk_hz, (unsigned long)app_ms());
  fails = selftest_run(c);   /* також читає калібрування і відкриває журнал */
  app_apply_servo_limits(c);
  ctl_init(&c->ctl, &c->cfg, (uint16_t)c->ldr.full_scale, (uint16_t)servo_get_angle(&c->servo_az),
           (uint16_t)servo_get_angle(&c->servo_el));
  if (c->ctl.pos[AX_EL] > CTL_EL_MAX_DDEG)
  {
    c->ctl.pos[AX_EL] = CTL_EL_MAX_DDEG;
  }
  if (c->st_critical)
  {
    ctl_set_mode(&c->ctl, MODE_ERROR);
  }
  app_log_event(c, LOG_BOOT, (uint16_t)fails);
  app_printf("Type 'help' for commands\r\n");

  now = app_ms();
  c->t_ctrl = now;
  c->t_ctrl_prev = now;
  c->t_imu = now;
  c->t_oled = now - c->cfg.oled_ms;   /* перший кадр — одразу */
  c->t_tlm = now;
  c->t_log = now;
  c->t_retry_mpu = now;
  c->t_retry_oled = now;
  app_stats_reset(c);
}

void app_execute(const char *line)
{
  cli_execute(&g_app, line);
}

void app_loop(void)
{
  app_ctx_t *c = &g_app;
  uint32_t t0 = app_us();
  uint32_t wraps;

  if (c->loop_have_prev)
  {
    perf_stat_add(&c->loop_period, t0 - c->loop_prev_us);
  }
  c->loop_prev_us = t0;
  c->loop_have_prev = true;

  for (uint8_t i = 0; i < T_COUNT; i++)
  {
    uint32_t ts = app_us();
    if (tasks[i](c))
    {
      uint32_t d = app_us() - ts;
      perf_stat_add(&c->task[i], d);
      perf_load_busy(&c->load, d);
    }
  }

  wraps = c->hw->sys->timer_wraps(c->hw->sys->ctx);
  if (wraps != c->wraps_seen)
  {
    c->wraps_seen = wraps;
    app_trace(EV_WRAP, app_us(), (uint16_t)wraps);
  }
  perf_stat_add(&c->loop_exec, app_us() - t0);
  (void)perf_load_tick(&c->load, app_us());
}
