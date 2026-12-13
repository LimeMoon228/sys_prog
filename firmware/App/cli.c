/* Консоль (PRD FR-09) і команди вимірювань ЛР3. Короткий рядок виконується в задачі cli; довгий (log dump/test/
   clear, selftest, stats, trace — сотні мілісекунд виводу) на ОС передається задачі longop через чергу hw->longq,
   щоб CLI відповідав на наступні команди одразу (ЛР4). Без ОС (longq = NULL) — усе в cli, як у ЛР3. */

#include "app_internal.h"
#include <string.h>
#include "fmt.h"

#define CLI_MAX_TOKENS 5u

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

static bool arg_in(const char *s, long lo, long hi, long *out)
{
  return parse_long(s, out) && *out >= lo && *out <= hi;
}

static bool is_space(char c)
{
  return c == ' ' || c == '\t';
}

static uint8_t tokenize(char *s, char *tok[CLI_MAX_TOKENS])
{
  uint8_t n = 0;
  memset(tok, 0, CLI_MAX_TOKENS * sizeof(tok[0]));
  while (*s != '\0' && n < CLI_MAX_TOKENS)
  {
    while (is_space(*s))
    {
      s++;
    }
    if (*s == '\0')
    {
      break;
    }
    tok[n++] = s;
    while (*s != '\0' && !is_space(*s))
    {
      s++;
    }
    if (*s != '\0')
    {
      *s++ = '\0';
    }
  }
  return n;
}

static bool eq(const char *a, const char *b)
{
  return a != NULL && strcmp(a, b) == 0;
}

/* FR-09: неправильна команда або аргумент -> «ERR <команда> ...», стан не змінюється */
static void err(const char *cmd)
{
  app_printf("ERR %s args\r\n", cmd);
}

static void cmd_help(app_ctx_t *c)
{
  app_printf("cmds: status mode goto tlm cal cfg log reboot selftest stats trace mem stim sun%s\r\n",
             (c->hw->cli_ext != NULL) ? " tasks hog evflood ctxtest swtrace" : "");
}

static void cmd_status(app_ctx_t *c)
{
  const ctl_t *k = &c->ctl;
  app_printf("STATUS mode=%s night=%u lock=%u tilt=%u az=%u el=%u e_az=%ld e_el=%ld sum=%lu cal=%s "
             "oled=%s mpu=%s sd=%s log=%lu sun=%s tlm=%u\r\n",
             ctl_mode_name(k->mode), k->night, k->locked, c->tilt, k->pos[AX_AZ], k->pos[AX_EL],
             (long)k->err.e_az_pm, (long)k->err.e_el_pm, (unsigned long)k->err.sum,
             cfg_cal_valid(&c->cfg) ? "yes" : "no", c->oled_ok ? "OK" : "FAIL", c->mpu_ok ? "OK" : "FAIL",
             c->sd_ok ? "OK" : "FAIL", (unsigned long)c->log.head, c->sun.on ? "on" : "off", c->tlm_hz);
}

static void cmd_mode(app_ctx_t *c, const char *arg)
{
  static const char *const names[] = { "auto", "hold", "park" };
  for (uint8_t i = 0; i < 3u; i++)
  {
    if (eq(arg, names[i]))
    {
      if (c->ctl.mode == MODE_ERROR)
      {
        err("mode");
        return;
      }
      app_set_mode(c, (ctl_mode_t)i, 2u);
      return;
    }
  }
  err("mode");
}

static void cmd_goto(app_ctx_t *c, char *tok[])
{
  long az;
  long el;
  if (!arg_in(tok[1], 0, 180, &az) || !arg_in(tok[2], 0, 90, &el))
  {
    err("goto");
    return;
  }
  app_lock();
  bool ok = ctl_goto(&c->ctl, (uint16_t)(az * 10), (uint16_t)(el * 10));
  app_unlock();
  if (!ok)
  {
    err("goto");   /* лише в HOLD */
    return;
  }
  app_printf("OK goto az=%ld el=%ld\r\n", az, el);
}

/* FR-07: середнє з 32 вибірок кожного каналу (з тим самим джерелом, що й регулятор) */
static bool sample32(app_ctx_t *c, uint16_t avg[QUAD_COUNT])
{
  uint32_t acc[QUAD_COUNT] = { 0 };
  uint16_t raw[QUAD_COUNT];

  for (uint8_t n = 0; n < 32u; n++)
  {
    if (app_read_ldr(c, c->raw) != BUS_OK)
    {
      return false;
    }
    if (c->sun.on)
    {
      sunsim_raw(&c->sun, c->ctl.pos[AX_AZ], c->ctl.pos[AX_EL], (uint16_t)c->ldr.full_scale, raw);
    }
    else
    {
      memcpy(raw, c->raw, sizeof(raw));
    }
    for (uint8_t i = 0; i < QUAD_COUNT; i++)
    {
      acc[i] += raw[i];
    }
  }
  for (uint8_t i = 0; i < QUAD_COUNT; i++)
  {
    avg[i] = (uint16_t)(acc[i] / 32u);
  }
  return true;
}

__attribute__((noinline)) static void cmd_cal(app_ctx_t *c, char *tok[])
{
  uint16_t avg[QUAD_COUNT];
  long ax;
  long mn;
  long mx;

  if (eq(tok[1], "dark") || eq(tok[1], "bright"))
  {
    bool dark = eq(tok[1], "dark");
    if (!sample32(c, avg))
    {
      err("cal");
      return;
    }
    app_lock();   /* калібрування читає регулятор */
    memcpy(dark ? c->cfg.ldr_dark : c->cfg.ldr_bright, avg, sizeof(avg));
    c->cfg.cal_flags |= dark ? CFG_CAL_DARK : CFG_CAL_BRIGHT;
    app_unlock();
    app_log_event(c, LOG_CAL, dark ? 1u : 2u);
    app_printf("OK cal %s raw=%u,%u,%u,%u valid=%s\r\n", tok[1], avg[0], avg[1], avg[2], avg[3],
               cfg_cal_valid(&c->cfg) ? "yes" : "no");
    return;
  }
  if (eq(tok[1], "save"))
  {
    bus_status_t st = app_cfg_save(c);
    app_log_event(c, LOG_CAL, 3u);
    if (st != BUS_OK)
    {
      err("cal");
      return;
    }
    app_printf("OK cal save lba=%lu version=%u\r\n", (unsigned long)app_cfg_lba(c), CFG_VERSION);
    return;
  }
  if (eq(tok[1], "servo") && (eq(tok[2], "az") || eq(tok[2], "el")) && arg_in(tok[3], 400, 2600, &mn) &&
      arg_in(tok[4], 400, 2600, &mx) && mn < mx)
  {
    ax = eq(tok[2], "az") ? 0 : 1;
    app_lock();
    c->cfg.servo_min_us[ax] = (uint16_t)mn;
    c->cfg.servo_max_us[ax] = (uint16_t)mx;
    app_apply_servo_limits(c);
    app_unlock();
    app_log_event(c, LOG_CAL, (uint16_t)(4 + ax));
    app_printf("OK cal servo %s min_us=%ld max_us=%ld\r\n", tok[2], mn, mx);
    return;
  }
  err("cal");
}

typedef struct {
  const char *name;
  uint16_t lo;
  uint16_t hi;
  size_t off;
  bool u8;
} cfg_param_t;

static const cfg_param_t params[] = {
  { "deadband", 1, 500, offsetof(cfg_t, deadband_pm), false },
  { "rate", 1, 360, offsetof(cfg_t, rate_dps), false },
  { "gain", 1, 2000, offsetof(cfg_t, gain), false },
  { "logp", 10, 3600, offsetof(cfg_t, log_period_s), false },
  { "night", 1, 900, offsetof(cfg_t, night_pm), false },
  { "confirm", 1, 3600, offsetof(cfg_t, confirm_s), false },
  { "ctrl", 5, 1000, offsetof(cfg_t, ctrl_ms), false },
  { "oled", 100, 10000, offsetof(cfg_t, oled_ms), false },
  { "oledmode", 0, 1, offsetof(cfg_t, oled_chunked), true },
};

static uint16_t param_get(const cfg_t *cfg, const cfg_param_t *p)
{
  const uint8_t *base = (const uint8_t *)cfg + p->off;
  return p->u8 ? *base : *(const uint16_t *)(const void *)base;
}

/* noinline (ЛР4, також cmd_cal і cmd_log): інакше LTO вбудовує обробник у cli_execute разом із буфером line[160], і цей буфер займає стек
   задач cli і longop на кожній команді (статичний аналіз, tools/stack_report.py) */
__attribute__((noinline)) static void cmd_cfg(app_ctx_t *c, char *tok[])
{
  long v;

  if (tok[1] == NULL)
  {
    char line[160];   /* рядок збирається повністю і виводиться одним викликом: на ОС рядки задач не змішуються */
    size_t n = fmt_snprintf(line, sizeof(line), "CFG");
    for (uint8_t i = 0; i < sizeof(params) / sizeof(params[0]); i++)
    {
      n += fmt_snprintf(line + n, sizeof(line) - n, " %s=%u", params[i].name, param_get(&c->cfg, &params[i]));
    }
    app_printf("%s cal=%s loaded=%s\r\n", line, cfg_cal_valid(&c->cfg) ? "yes" : "no", c->cfg_loaded ? "yes" : "no");
    return;
  }
  for (uint8_t i = 0; i < sizeof(params) / sizeof(params[0]); i++)
  {
    const cfg_param_t *p = &params[i];
    if (!eq(tok[1], p->name))
    {
      continue;
    }
    if (!arg_in(tok[2], p->lo, p->hi, &v))
    {
      err("cfg");
      return;
    }
    uint8_t *base = (uint8_t *)&c->cfg + p->off;
    app_lock();   /* параметри читає задача ctrl */
    if (p->u8)
    {
      *base = (uint8_t)v;
    }
    else
    {
      *(uint16_t *)(void *)base = (uint16_t)v;
    }
    c->per_ctrl.period_us = (uint32_t)c->cfg.ctrl_ms * 1000u;
    app_unlock();
    app_printf("OK cfg %s=%ld\r\n", p->name, v);
    return;
  }
  err("cfg");
}

static void print_rec(const log_rec_t *r)
{
  app_printf("LOG seq=%lu t_s=%lu type=%s mode=%s az=%u el=%u raw=%u,%u,%u,%u arg=%u\r\n", (unsigned long)r->seq,
             (unsigned long)r->t_s, logrec_type_name(r->type), ctl_mode_name((ctl_mode_t)r->mode), r->az_ddeg,
             r->el_ddeg, r->raw[0], r->raw[1], r->raw[2], r->raw[3], r->arg);
}

/* Прочитати запис із журналу, засікаючи час читання сектора картки */
static bus_status_t read_rec(app_ctx_t *c, uint32_t seq, log_rec_t *r, uint32_t *cache)
{
  uint32_t before = *cache;
  uint32_t t0;
  bus_status_t st;

  /* м'ютекс на кожен запис, а не на весь дамп: задача log дописує журнал між читаннями (інакше її черга
     переповнилась би за секунди дампа); після чужого запису в буфер сектора кеш недійсний */
  app_log_lock();
  if (c->sector_owner != 1u)
  {
    *cache = UINT32_MAX;
    c->sector_owner = 1u;
  }
  t0 = app_us();
  st = logbook_read(&c->log, seq, r, c->sector, cache);
  if (*cache != before)
  {
    app_blk_add(B_SD_READ, t0);
  }
  app_log_unlock();
  return st;
}

__attribute__((noinline)) static void cmd_log(app_ctx_t *c, char *tok[])
{
  logbook_t *lb = &c->log;
  uint32_t oldest = logbook_oldest(lb);
  uint32_t cache = UINT32_MAX;
  log_rec_t r;
  long n = 0;

  if (!c->sd_ok || !lb->ready)
  {
    err("log");
    return;
  }
  if (eq(tok[1], "stat"))
  {
    app_printf("LOGSTAT head=%lu oldest=%lu count=%lu sectors=%u base_lba=%lu period_s=%u errors=%lu lost=%lu\r\n",
               (unsigned long)lb->head, (unsigned long)oldest, (unsigned long)(lb->head - oldest), LOG_SECTORS,
               (unsigned long)lb->base_lba, c->cfg.log_period_s, (unsigned long)c->log_errors,
               (unsigned long)c->evq_lost);
    return;
  }
  /* dump — також перевірка цілісності: пошкоджений запис друкується як «bad=crc» (аналіз — tools/) */
  if (eq(tok[1], "dump") && (tok[2] == NULL || arg_in(tok[2], 1, 1024, &n)))
  {
    /* межа — голова на початку дампа (ЛР4): задача log дописує журнал під час дампа, а сектор голови вже може бути
       в кеші дампа без нових записів — їх покаже наступний дамп */
    uint32_t to = lb->head;
    uint32_t from = (n == 0 || (uint32_t)n > to - oldest) ? oldest : to - (uint32_t)n;
    app_probe(PROBE_LONG, true);
    app_trace(EV_DUMP_START, app_us(), (uint16_t)(to - from));
    for (uint32_t s = from; s < to; s++)
    {
      if (read_rec(c, s, &r, &cache) != BUS_OK)
      {
        err("log");
        break;
      }
      if (r.type == 0u)
      {
        app_printf("LOG seq=%lu bad=crc\r\n", (unsigned long)s);
        continue;
      }
      print_rec(&r);
    }
    app_trace(EV_DUMP_END, app_us(), 0);
    app_probe(PROBE_LONG, false);
    app_printf("OK dump n=%lu\r\n", (unsigned long)(to - from));
    return;
  }
  if (eq(tok[1], "clear"))
  {
    app_log_lock();
    c->sector_owner = 0u;
    app_probe(PROBE_LONG, true);
    bus_status_t st = logbook_clear(lb, c->sector);
    app_probe(PROBE_LONG, false);
    app_log_unlock();
    app_printf("%s log clear sectors=%u\r\n", (st == BUS_OK) ? "OK" : "ERR", LOG_SECTORS);
    return;
  }
  if (eq(tok[1], "test") && arg_in(tok[2], 1, 1000, &n))
  {
    long ok = 0;
    for (long i = 0; i < n; i++)
    {
      ok += (app_log_write(c, LOG_TEST, (uint16_t)i) == BUS_OK) ? 1 : 0;
    }
    app_printf("OK log test n=%ld written=%ld head=%lu\r\n", n, ok, (unsigned long)lb->head);
    return;
  }
  err("log");
}

/* Також для виконавчого шару ОС (Rtos/rtos_app.c: тік, перемикання, очікування шини) — один формат рядка STAT */
void app_print_stat(const char *name, const perf_stat_t *s)
{
  app_printf("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu\r\n", name, (unsigned long)s->n,
             (unsigned long)s->min, (unsigned long)perf_stat_avg(s), (unsigned long)s->max);
}

/* Кошики, мкс: 0,10,100,1000,2000,5000,10000,20000,50000,100000 (perf_hist_edges_us); over — понад 100 мс */
static void print_hist(const char *name, const uint32_t hist[PERF_HIST_BINS], uint32_t over)
{
  char line[128];
  size_t n = 0;
  for (uint8_t i = 0; i < PERF_HIST_BINS; i++)
  {
    n += fmt_snprintf(line + n, sizeof(line) - n, i == 0u ? "%lu" : ",%lu", (unsigned long)hist[i]);
  }
  app_printf("HIST name=%s over=%lu n=%s\r\n", name, (unsigned long)over, line);
}

static void print_period(const char *name, const perf_period_t *p)
{
  app_printf("JIT name=%s period_us=%lu n=%lu min_us=%ld max_us=%ld out_of_tol=%lu tol_us=%lu missed=%lu\r\n",
             name, (unsigned long)p->period_us, (unsigned long)p->n, (long)p->jit_min, (long)p->jit_max,
             (unsigned long)p->out_of_tol, (unsigned long)p->tol_us, (unsigned long)p->missed);
  print_hist(name, p->hist, p->missed);
}

static void cmd_mem(app_ctx_t *c)
{
  const sys_t *s = c->hw->sys;
  app_printf("MEM stack_used=%lu stack_region=%lu heap_used=%lu us_wraps=%lu\r\n",
             (unsigned long)s->stack_used(s->ctx), (unsigned long)s->stack_size(s->ctx),
             (unsigned long)s->heap_used(s->ctx), (unsigned long)s->timer_wraps(s->ctx));
}

static void cmd_stats(app_ctx_t *c, const char *arg)
{
  if (eq(arg, "reset"))
  {
    app_stats_reset(c);
    app_printf("OK stats reset\r\n");
    return;
  }
  app_printf("STATS build=%s git=%s ctrl_ms=%u oled_ms=%u oledmode=%u tlm=%u sun=%s mode=%s\r\n",
             c->hw->build_id, c->hw->git_id, c->cfg.ctrl_ms, c->cfg.oled_ms, c->cfg.oled_chunked, c->tlm_hz,
             c->sun.on ? "on" : "off", ctl_mode_name(c->ctl.mode));
  for (uint8_t i = 0; i < APP_T_COUNT; i++)
  {
    app_print_stat(app_task_names[i], &c->task[i]);
  }
  if (c->hw->longq == NULL)   /* період і тривалість проходу — лише в super loop (ЛР3) */
  {
    app_print_stat("loop_period", &c->loop_period);
    app_print_stat("loop_exec", &c->loop_exec);
  }
  for (uint8_t i = 0; i < B_COUNT; i++)
  {
    app_print_stat(app_blk_names[i], &c->blk[i]);
  }
  print_period("ctrl", &c->per_ctrl);
  print_period("imu", &c->per_imu);
  app_print_stat("lat_btn", &c->lat_btn);
  print_hist("lat_btn", c->lat_btn_hist, c->lat_btn_over);
  app_print_stat("lat_cli", &c->lat_cli);
  print_hist("lat_cli", c->lat_cli_hist, c->lat_cli_over);
  app_printf("LOAD last_pm=%u avg_pm=%u min_pm=%u max_pm=%u windows=%lu\r\n", c->load.last_pm,
             perf_load_avg_pm(&c->load), (c->load.windows == 0u) ? 0u : c->load.min_pm, c->load.max_pm,
             (unsigned long)c->load.windows);
  app_printf("UART rx_drop=%lu evq_lost=%lu log_errors=%lu\r\n",
             (unsigned long)(c->hw->console->rx_dropped(c->hw->console->ctx) - c->rx_drop_base),
             (unsigned long)c->evq_lost, (unsigned long)c->log_errors);
  cmd_mem(c);
  if (c->hw->os_report != NULL)
  {
    c->hw->os_report();
  }
}

static void cmd_trace(app_ctx_t *c, const char *arg)
{
  if (eq(arg, "clear"))
  {
    trace_reset(&c->trace);
    app_printf("OK trace clear\r\n");
    return;
  }
  /* Друк сотні рядків триває ~1 с, а інші задачі тим часом фіксують нові події: на час друку буфер заморожено
     (нові події лише рахуються в lost), друкується знімок на момент команди */
  c->trace_frozen = true;
  app_printf("TRACE n=%u lost=%lu boot_us=%lu\r\n", c->trace.count, (unsigned long)c->trace.lost,
             (unsigned long)c->boot_us);
  for (uint16_t i = 0; i < c->trace.count; i++)
  {
    const trace_ev_t *e = trace_get(&c->trace, i);
    app_printf("EVT t_us=%lu name=%s arg=%u\r\n", (unsigned long)(e->t_us - c->boot_us), app_ev_name(e->id), e->arg);
  }
  c->trace_frozen = false;
}

static void cmd_stim(app_ctx_t *c, char *tok[])
{
  const stim_t *s = c->hw->stim;
  long n;
  long press = 150;
  long seed = 1;

  if (tok[1] == NULL)
  {
    app_printf("STIM remaining=%u\r\n", s->remaining(s->ctx));
    return;
  }
  if (!arg_in(tok[1], 0, 1000, &n) || (tok[2] != NULL && !arg_in(tok[2], 60, 5000, &press)) ||
      (tok[3] != NULL && !arg_in(tok[3], 1, 1000000, &seed)))
  {
    err("stim");
    return;
  }
  s->start(s->ctx, (uint16_t)n, (uint16_t)press, 400u, 1400u, (uint32_t)seed);
  app_printf("OK stim n=%ld press_ms=%ld seed=%ld\r\n", n, press, seed);
}

static void cmd_sun(app_ctx_t *c, char *tok[])
{
  long az;
  long el;
  long pm = 1000;

  if (eq(tok[1], "off"))
  {
    c->sun.on = false;   /* одне слово: запис неподільний */
    app_printf("OK sun off\r\n");
    return;
  }
  if (!arg_in(tok[1], 0, 180, &az) || !arg_in(tok[2], 0, 90, &el) || (tok[3] != NULL && !arg_in(tok[3], 0, 1000, &pm)))
  {
    err("sun");
    return;
  }
  app_lock();   /* модель читає задача ctrl */
  sunsim_set(&c->sun, az * 10, el * 10, (uint16_t)pm);
  app_unlock();
  app_trace(EV_SUN, app_us(), (uint16_t)(az * 10));
  app_printf("OK sun az=%ld el=%ld pm=%ld\r\n", az, el, pm);
}

void cli_execute(app_ctx_t *c, const char *line)
{
  char buf[APP_LINE_MAX];
  char *tok[CLI_MAX_TOKENS];
  uint8_t ntok;
  long n;

  for (uint8_t i = 0; i < sizeof(buf); i++)
  {
    buf[i] = line[i];
    if (line[i] == '\0')
    {
      break;
    }
  }
  buf[sizeof(buf) - 1u] = '\0';
  ntok = tokenize(buf, tok);
  if (ntok == 0u)
  {
    return;
  }

  if (eq(tok[0], "help"))          { cmd_help(c); }
  else if (eq(tok[0], "status"))   { cmd_status(c); }
  else if (eq(tok[0], "mode"))     { cmd_mode(c, tok[1]); }
  else if (eq(tok[0], "goto"))     { cmd_goto(c, tok); }
  else if (eq(tok[0], "tlm"))
  {
    if (!arg_in(tok[1], 0, 10, &n))
    {
      err("tlm");
      return;
    }
    c->tlm_hz = (uint8_t)n;
    app_printf("OK tlm=%ld\r\n", n);
  }
  else if (eq(tok[0], "cal"))      { cmd_cal(c, tok); }
  else if (eq(tok[0], "cfg"))      { cmd_cfg(c, tok); }
  else if (eq(tok[0], "log"))      { cmd_log(c, tok); }
  else if (eq(tok[0], "reboot"))
  {
    app_printf("OK reboot\r\n");
    c->hw->sys->reset(c->hw->sys->ctx);
  }
  else if (eq(tok[0], "selftest")) { (void)selftest_run(c); }
  else if (eq(tok[0], "stats"))    { cmd_stats(c, tok[1]); }
  else if (eq(tok[0], "trace"))    { cmd_trace(c, tok[1]); }
  else if (eq(tok[0], "mem"))      { cmd_mem(c); }
  else if (eq(tok[0], "stim"))     { cmd_stim(c, tok); }
  else if (eq(tok[0], "sun"))      { cmd_sun(c, tok); }
  else if (c->hw->cli_ext == NULL || !c->hw->cli_ext(tok, ntok))
  {
    app_printf("ERR unknown %s\r\n", tok[0]);
  }
}

/* Довгі команди (виводять сотні рядків або десятки мілісекунд працюють з карткою): log dump|test|clear, selftest,
   а також stats і trace без аргументів. Перевірка за початком рядка — без розбору на слова */
static bool starts(const char *s, const char *p)
{
  while (*p != '\0' && *s == *p)
  {
    s++;
    p++;
  }
  return *p == '\0';
}

bool cli_is_long(const char *line)
{
  return starts(line, "log d") || starts(line, "log t") || starts(line, "log c") || starts(line, "selftest") ||
         eq(line, "stats") || eq(line, "trace");
}

void cli_feed(app_ctx_t *c, char ch)
{
  if (ch == '\r' || ch == '\n')
  {
    uint32_t t_eol = 0;
    bool have = c->hw->console->pop_eol(c->hw->console->ctx, &t_eol);
    if (c->line_len > 0u)
    {
      uint32_t now = app_us();
      c->line[c->line_len] = '\0';
      c->line_len = 0;
      app_probe(PROBE_REACT, true);
      if (have)
      {
        uint32_t lat = now - t_eol;
        perf_stat_add(&c->lat_cli, lat);
        c->lat_cli_hist[perf_hist_bin(lat)]++;
        if (lat > APP_REACT_DEADLINE_US)
        {
          c->lat_cli_over++;
        }
        app_trace(EV_CLI_RX, t_eol, 0);
      }
      app_trace(EV_CLI_START, now, 0);
      app_probe(PROBE_REACT, false);
      app_printf("\r\n");
      if (c->hw->longq != NULL && cli_is_long(c->line))
      {
        /* ЛР4: довгу команду виконує задача longop; CLI лишається вільним для наступних рядків */
        if (!c->hw->longq->send(c->hw->longq->ctx, c->line, 0))
        {
          app_printf("ERR busy %s\r\n", c->line);
        }
      }
      else
      {
        cli_execute(c, c->line);
      }
      app_trace(EV_CLI_DONE, app_us(), 0);
    }
    return;
  }
  if ((ch == '\b' || ch == 0x7F) && c->line_len > 0u)
  {
    c->line_len--;
    return;
  }
  if (ch >= ' ' && c->line_len < (APP_LINE_MAX - 1u))
  {
    c->line[c->line_len++] = ch;
    app_echo(ch);   /* луна для інтерактивної консолі */
  }
}
