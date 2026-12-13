/* Задачі FreeRTOS продукту «Геліостат» (ЛР4). Обґрунтування — docs/rtos-design.md.

   Пріоритет  Задача  Запуск                                   Що робить (App)
   6          ctrl    vTaskDelayUntil, cfg.ctrl_ms (50 мс)     АЦП, регулятор, серво; шаблон LD4; LOAD
   5          btn     сповіщення з EXTI; 20 мс, поки тримають   класифікація натискань, режим
   4          imu     vTaskDelayUntil, 100 мс                  MPU-6050: порив, нахил
   3          cli     сповіщення з USART2 (кожен байт)         розбір рядка, короткі команди
   2          log     черга записів / період журналу           запис на microSD
   1          oled    vTaskDelayUntil, cfg.oled_ms (500 мс)    кадр OLED (цілком або по сторінці)
   1          tlm     vTaskDelayUntil, 1000 / tlm мс           рядок телеметрії
   1          longop  черга рядків від cli                     log dump/test/clear, selftest, stats, trace;
                                                               при старті — app_init()
   0          IDLE    (ядро)                                   простій — з нього рахується завантаження CPU

   Правило: чим жорсткіший дедлайн, тим вищий пріоритет; довгі операції (кадр OLED 100 мс, дамп журналу —
   секунди) — на найнижчому, їх витісняють усі. */

#include "rtos_app.h"
#include "logbook.h"
#include "platform.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

/* Стеки задач, слів (4 Б). Розмір = статична верхня межа (tools/stack_report.py: найглибший ланцюжок викликів після
   LTO + 64 Б кадру контексту) із запасом ~10 %; фактичний мінімальний запас після всіх сценаріїв — команда tasks
   (free_min_words), docs/rtos-design.md. Перші розміри «на око» переповнювались: oled (104), cli (152) */
#define STK_CTRL    112u    /* статично 100 */
#define STK_BTN     112u    /* 94 */
#define STK_IMU     112u    /* 94 */
#define STK_CLI     208u    /* 186: cli_execute + cfg (рядок 160 Б) + printf */
#define STK_LOG     128u    /* 104: запис сектора SD */
#define STK_OLED    160u    /* 144: кадр SSD1306 (129 Б) на стеку + драйвер I2C + м'ютекс */
#ifdef RTOS_STK_TEST
#define STK_TLM     40u     /* сценарій «переповнення стека»: менше за виміряний high water mark */
#else
#define STK_TLM     104u    /* 90 */
#endif
#define STK_LONGOP  216u    /* 196: app_init + self-test, довгі команди (stats: гістограми, log dump) */

#define STR2(x) #x
#define STR(x)  STR2(x)   /* числові параметри збірки — у рядок формату (менше аргументів, flash) */

#define LOGQ_LEN    8u      /* подієві записи журналу (як черга ЛР3) */
#define LONGQ_LEN   2u      /* довгі команди: одна виконується, одна чекає */
#define LINE_LEN    64u     /* = APP_LINE_MAX */

#ifdef RTOS_I2C_SEM
#define I2C_LOCK_NAME "sem"     /* шина I2C — двійковий семафор (сценарій інверсії пріоритетів) */
#else
#define I2C_LOCK_NAME "mutex"
#endif

enum { R_CTRL = 0, R_BTN, R_IMU, R_CLI, R_LOG, R_OLED, R_TLM, R_LONGOP, R_COUNT, R_IDLE = R_COUNT };

typedef struct {
  const char *name;
  uint8_t prio;
  uint8_t stack_words;
  TaskFunction_t fn;
} task_def_t;

static void t_ctrl(void *arg);
static void t_btn(void *arg);
static void t_imu(void *arg);
static void t_cli(void *arg);
static void t_log(void *arg);
static void t_oled(void *arg);
static void t_tlm(void *arg);
static void t_longop(void *arg);

static const task_def_t defs[R_COUNT] = {
  { "ctrl", 6, STK_CTRL, t_ctrl },
  { "btn", 5, STK_BTN, t_btn },
  { "imu", 4, STK_IMU, t_imu },
  { "cli", 3, STK_CLI, t_cli },
  { "log", 2, STK_LOG, t_log },
  { "oled", 1, STK_OLED, t_oled },
  { "tlm", 1, STK_TLM, t_tlm },
  { "longop", 1, STK_LONGOP, t_longop },
};

static TaskHandle_t th[R_COUNT + 1u];   /* [R_IDLE] — задача IDLE ядра */
static QueueHandle_t logq_h;
static QueueHandle_t longq_h;
static app_hw_t *hw_ref;

/* ---------- метрики ОС ---------- */

static perf_stat_t tick_stat;         /* обробка тіку: HAL_IncTick + xPortSysTickHandler */
static perf_stat_t ctx_stat;          /* xTaskNotifyGive у нижчій задачі -> перша інструкція вищої */
static volatile uint32_t run_us[R_COUNT + 1u];   /* час CPU кожної задачі від stats reset, мкс */
static volatile uint8_t cur_task = R_IDLE;
static volatile uint32_t t_switch;
static volatile uint32_t switches;
static volatile bool swtrace_on;
static volatile bool ctx_pending;
static volatile uint32_t ctx_t0;
static uint32_t reset_us;
static uint32_t reset_ticks;
static uint32_t load_prev_us;
static uint32_t load_prev_idle;

void rtos_tick_done(uint32_t us)
{
  perf_stat_add(&tick_stat, us);
}

/* Хук ядра (traceTASK_SWITCHED_IN, FreeRTOSConfig.h): кожне перемикання контексту, з PendSV при заборонених
   перериваннях. Час від попереднього перемикання додається задачі, яка втратила процесор */
void rtos_switched_in(void *tcb)
{
  uint32_t now = rtos_run_time_us();
  uint8_t i = 0;

  run_us[cur_task] += now - t_switch;
  t_switch = now;
  while (i < R_IDLE && th[i] != (TaskHandle_t)tcb)
  {
    i++;
  }
  cur_task = i;   /* не знайдено серед задач продукту -> IDLE */
  switches++;
  if (swtrace_on)
  {
    app_trace_isr(APP_EV_OS_SWITCH, now, i);
  }
}

/* ---------- фатальні помилки: друк напряму в UART без м'ютексів і зупинка (LD4 світиться) ---------- */

static void raw(const char *s)
{
  size_t n = 0;
  while (s[n] != '\0')
  {
    n++;
  }
  plat_console.write(plat_console.ctx, s, n);
}

static void fatal(const char *msg, const char *name)
{
  taskDISABLE_INTERRUPTS();
  raw(msg);
  raw(name);
  raw("\r\n");
  for (;;)
  {
    plat_led.write(plat_led.ctx, true);
  }
}

#ifdef RTOS_ASSERT
void rtos_assert_failed(uint32_t line)
{
  (void)line;
  fatal("\r\nFATAL assert", "");
}
#endif

void vApplicationStackOverflowHook(TaskHandle_t t, char *name)
{
  (void)t;
  fatal("\r\nFATAL stack ", name);
}

void vApplicationMallocFailedHook(void)
{
  fatal("\r\nFATAL heap", "");
}

/* ---------- черги для App ---------- */

static TickType_t ms_to_ticks(uint32_t ms)
{
  if (ms == TIMEOUT_FOREVER)
  {
    return portMAX_DELAY;
  }
  return (TickType_t)((ms + (1000u / configTICK_RATE_HZ) - 1u) / (1000u / configTICK_RATE_HZ));
}

static bool q_send(void *ctx, const void *item, uint32_t timeout_ms)
{
  return xQueueSend(*(QueueHandle_t *)ctx, item, ms_to_ticks(timeout_ms)) == pdTRUE;
}

static bool q_receive(void *ctx, void *item, uint32_t timeout_ms)
{
  return xQueueReceive(*(QueueHandle_t *)ctx, item, ms_to_ticks(timeout_ms)) == pdTRUE;
}

static const msgq_t logq = { .send = q_send, .receive = q_receive, .ctx = &logq_h };
static const msgq_t longq = { .send = q_send, .receive = q_receive, .ctx = &longq_h };

/* ---------- задачі ---------- */

static bool run(app_task_t t)
{
  uint32_t t0 = app_now_us();
  if (app_step(t))
  {
    app_task_time(t, app_now_us() - t0);
    return true;
  }
  return false;
}

/* vTaskDelayUntil з тією самою політикою, що в super loop ЛР3: невелике запізнення зберігає фазу, а пропущені
   слоти (запізнення >= 2 періоди, напр. після «голодування») не наздоганяються пачкою — ресинхронізація */
static void delay_until(TickType_t *last, uint32_t period_ms)
{
  TickType_t period = ms_to_ticks(period_ms);
  TickType_t now = xTaskGetTickCount();
  if (period == 0u)
  {
    period = 1u;
  }
  if ((TickType_t)(now - *last) >= 2u * period)
  {
    *last = now;
  }
  vTaskDelayUntil(last, period);
}

/* Спільний початок усіх задач, крім longop: чекати, доки longop виконає app_init() */
static TickType_t wait_start(void)
{
  (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  return xTaskGetTickCount();
}

static void t_ctrl(void *arg)
{
  TickType_t last = wait_start();
  (void)arg;
  for (;;)
  {
    delay_until(&last, app_period_ms(APP_T_CTRL));
    (void)run(APP_T_CTRL);
    (void)run(APP_T_LED);   /* шаблони FR-11 кратні 50 мс — крок задачі керування */
    /* LOAD: зайнятий час = усе, крім IDLE; вікна по 1 с — як у ЛР3 */
    uint32_t now = app_now_us();
    uint32_t idle = run_us[R_IDLE];
    uint32_t span = now - load_prev_us;
    uint32_t idle_d = idle - load_prev_idle;
    app_load_add((idle_d < span) ? span - idle_d : 0u, now);
    load_prev_us = now;
    load_prev_idle = idle;
  }
}

static void t_btn(void *arg)
{
  (void)arg;
  (void)wait_start();
  for (;;)
  {
    /* поки кнопку тримають (довге натискання — за часом) або є «з'їдений» антибрязкотом фронт — прокидатися кожні
       20 мс; інакше — лише за сповіщенням із переривання */
    (void)ulTaskNotifyTake(pdTRUE, app_btn_held() ? ms_to_ticks(20u) : portMAX_DELAY);
    if (ctx_pending)
    {
      perf_stat_add(&ctx_stat, rtos_run_time_us() - ctx_t0);
      ctx_pending = false;
      continue;
    }
    (void)run(APP_T_BTN);
  }
}

static void t_imu(void *arg)
{
  TickType_t last = wait_start();
  (void)arg;
  for (;;)
  {
    delay_until(&last, app_period_ms(APP_T_IMU));
    (void)run(APP_T_IMU);
  }
}

static void t_cli(void *arg)
{
  (void)arg;
  (void)wait_start();
  for (;;)
  {
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    (void)run(APP_T_CLI);
  }
}

static void t_log(void *arg)
{
  log_rec_t r;
  (void)arg;
  (void)wait_start();
  for (;;)
  {
    /* запис із черги — або тайм-аут до наступного періодичного запису; роботу робить App */
    if (xQueueReceive(logq_h, &r, ms_to_ticks(app_log_wait_ms())) == pdTRUE)
    {
      uint32_t t0 = app_now_us();
      app_log_put(&r);
      app_task_time(APP_T_LOG, app_now_us() - t0);
    }
    else
    {
      (void)run(APP_T_LOG);
    }
  }
}

static void t_oled(void *arg)
{
  TickType_t last = wait_start();
  (void)arg;
  for (;;)
  {
    do
    {
      (void)run(APP_T_OLED);   /* кадр або по сторінці (oledmode 1) — до кінця кадру */
    } while (app_oled_pending());
    delay_until(&last, app_period_ms(APP_T_OLED));
  }
}

static void t_tlm(void *arg)
{
  TickType_t last = wait_start();
  (void)arg;
  for (;;)
  {
    uint32_t p = app_period_ms(APP_T_TLM);
    if (p == 0u)
    {
      (void)ulTaskNotifyTake(pdTRUE, ms_to_ticks(100u));   /* телеметрію вимкнено: перевіряти раз на 100 мс */
      last = xTaskGetTickCount();
      continue;
    }
    delay_until(&last, p);
    (void)run(APP_T_TLM);
  }
}

static void os_reset(void);

static void t_longop(void *arg)
{
  char line[LINE_LEN];
  (void)arg;

  /* Ініціалізація продукту — уже під ОС: банер, self-test, калібрування, журнал. Інші задачі чекають сповіщення */
  th[R_IDLE] = xTaskGetIdleTaskHandle();
  app_init(hw_ref);
  app_trace_ev(APP_EV_OS_START, app_now_us(), R_COUNT);
  for (uint8_t i = 0; i < R_LONGOP; i++)
  {
    xTaskNotifyGive(th[i]);
  }
  for (;;)
  {
    if (xQueueReceive(longq_h, line, portMAX_DELAY) == pdTRUE)
    {
      uint32_t t0 = app_now_us();
      app_execute(line);
      app_task_time(APP_T_LONGOP, app_now_us() - t0);
    }
  }
}

/* ---------- звіт і команди ОС ---------- */

static void os_reset(void)
{
  taskENTER_CRITICAL();
  tick_stat = (perf_stat_t){ 0, 0, 0, 0 };
  ctx_stat = (perf_stat_t){ 0, 0, 0, 0 };
  for (uint8_t i = 0; i <= R_IDLE; i++)
  {
    run_us[i] = 0;
  }
  switches = 0;
  reset_us = rtos_run_time_us();
  reset_ticks = (uint32_t)xTaskGetTickCount();
  load_prev_us = reset_us;
  load_prev_idle = 0;
  taskEXIT_CRITICAL();
  platform_bus_wait_reset();
}

/* TASK — кожна задача: пріоритет, чистий час CPU від stats reset (хук перемикання; частку вікна window_us з рядка OS
   рахує хост — tools/analyze_log.py), розмір стека і мінімальний запас за весь час роботи (high water mark, слова).
   Далі — heap ОС і стек переривань (MSP), тік, перемикання, шина I2C */
static void os_report(void)
{
  uint32_t win = rtos_run_time_us() - reset_us;
  perf_stat_t w = { 0, 0, 0, 0 };

  for (uint8_t i = 0; i <= R_IDLE; i++)
  {
    bool idle = (i == R_IDLE);
    app_printf("TASK name=%s prio=%u run_us=%lu stack_words=%u free_min_words=%lu\r\n", idle ? "IDLE" : defs[i].name,
               idle ? 0u : defs[i].prio, (unsigned long)run_us[i],
               idle ? (unsigned)configMINIMAL_STACK_SIZE : defs[i].stack_words,
               (unsigned long)uxTaskGetStackHighWaterMark(th[i]));
  }
  /* heap_1 нічого не звільняє, тож мінімальний вільний залишок за весь час = поточний; MSP — стек переривань */
  uint32_t free_b = (uint32_t)xPortGetFreeHeapSize();
  app_printf("HEAP free=%lu min_ever_free=%lu total=" STR(RTOS_HEAP) " msp_size_bytes=%lu msp_used_bytes=%lu\r\n",
             (unsigned long)free_b, (unsigned long)free_b, (unsigned long)platform_msp_size(),
             (unsigned long)platform_msp_used());
  app_printf("OS kernel=" tskKERNEL_VERSION_NUMBER " tick_hz=" STR(RTOS_TICK_HZ) " ticks=%lu switches=%lu window_us=%lu lock="
             I2C_LOCK_NAME "\r\n", (unsigned long)((uint32_t)xTaskGetTickCount() - reset_ticks), (unsigned long)switches,
             (unsigned long)win);
  app_print_stat("tick", &tick_stat);
  app_print_stat("ctx", &ctx_stat);
  platform_bus_wait_stats(&w.n, &w.sum, &w.max);
  app_print_stat("i2c_wait", &w);   /* min не рахується (0) */
}

static uint32_t arg_num(const char *s)
{
  uint32_t v = 0;
  while (s != NULL && *s >= '0' && *s <= '9' && v < 100000u)
  {
    v = v * 10u + (uint32_t)(*s++ - '0');
  }
  return (s == NULL || *s != '\0') ? 0u : v;
}

static bool eq(const char *a, const char *b)
{
  if (a == NULL)
  {
    return false;
  }
  while (*a != '\0' && *a == *b)
  {
    a++;
    b++;
  }
  return *a == *b;
}

/* Команди ОС (ЛР4):
   tasks               — рядки TASK/STACK/HEAP/OS (те саме додається до stats)
   hog <мс> [sync]     — зайнятий процесор у задачі cli (пріоритет 3): «голодування» нижчих задач; sync — почати,
                         лише коли шину I2C тримає oled (пріоритет 1) — тоді imu (4) чекатиме на неї (інверсія)
   evflood <n>         — n подієвих записів журналу поспіль без очікування (вичерпання черги)
   ctxtest <n>         — вартість перемикання: cli (3) -> btn (5) через xTaskNotifyGive (результат — STAT ctx у tasks)
   swtrace on|off      — хронологія перемикань у буфер trace */
static bool cli_ext(char *tok[], uint8_t ntok)
{
  uint32_t v = arg_num(tok[1]);
  const char *a = tok[0];

  if (eq(a, "tasks"))
  {
    os_report();
  }
  else if (eq(a, "hog") && v > 0u)
  {
    uint32_t waited = 0;
    uint32_t t0;
    if (eq(tok[2], "sync"))
    {
      while (platform_i2c_holder() != th[R_OLED] && waited < 3000u)
      {
        (void)ulTaskNotifyTake(pdTRUE, 1);
        waited++;
      }
    }
    app_trace_ev(APP_EV_OS_HOG0, app_now_us(), (uint16_t)v);
    t0 = app_now_us();
    while ((app_now_us() - t0) < v * 1000u)
    {
      /* зайнятий процесор без блокування: задачі з нижчим пріоритетом і IDLE не виконуються */
    }
    app_trace_ev(APP_EV_OS_HOG1, app_now_us(), 0);
    app_printf("OK hog ms=%lu waited_ms=%lu\r\n", (unsigned long)v, (unsigned long)waited);
  }
  else if (eq(a, "evflood") && v > 0u)
  {
    app_printf("OK evflood n=%lu lost=%lu\r\n", (unsigned long)v, (unsigned long)app_flood_log((uint16_t)v));
  }
  else if (eq(a, "ctxtest") && v > 0u)
  {
    for (uint32_t i = 0; i < v; i++)
    {
      ctx_pending = true;
      ctx_t0 = rtos_run_time_us();
      xTaskNotifyGive(th[R_BTN]);   /* btn вища за cli: отримує процесор усередині виклику */
      (void)ulTaskNotifyTake(pdTRUE, ms_to_ticks(2u));   /* пауза (сповіщення від UART лише скоротить її) */
    }
    app_printf("OK\r\n");   /* результат — рядок STAT name=ctx команди tasks */
  }
  else if (eq(a, "swtrace") && (eq(tok[1], "on") || eq(tok[1], "off")))
  {
    swtrace_on = eq(tok[1], "on");
    app_printf("OK\r\n");
  }
  else
  {
    return false;
  }
  (void)ntok;
  return true;
}

/* ---------- старт ---------- */

void rtos_start(app_hw_t *hw)
{
  /* Результати створення об'єктів не перевіряються: нестача heap на будь-який з них зупиняє систему ще всередині
     pvPortMalloc (heap_1 викликає vApplicationMallocFailedHook — «FATAL heap», сценарій ЛР4 п. 7.2.5) */
  hw_ref = hw;
  logq_h = xQueueCreate(LOGQ_LEN, sizeof(log_rec_t));
  longq_h = xQueueCreate(LONGQ_LEN, LINE_LEN);
  (void)platform_rtos_init();
  hw->logq = &logq;
  hw->longq = &longq;
  hw->cli_ext = cli_ext;
  hw->os_report = os_report;
  hw->os_reset = os_reset;
  for (uint8_t i = 0; i < R_COUNT; i++)
  {
    (void)xTaskCreate(defs[i].fn, defs[i].name, defs[i].stack_words, NULL, defs[i].prio, &th[i]);
  }
  platform_set_notify(th[R_BTN], th[R_CLI]);
  reset_us = rtos_run_time_us();
  vTaskStartScheduler();   /* сюди повертається лише якщо не вистачило heap на задачу IDLE */
  vApplicationMallocFailedHook();
}
