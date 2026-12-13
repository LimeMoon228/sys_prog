/* Сервіси ОС для платформи (ЛР4): виключний доступ до спільної шини I2C і консолі, ресурси App, пробудження задач
   з переривань. App про ОС не знає — він отримує ці сервіси через інтерфейси (console_t.lock, sys_t.lock/res_lock,
   i2c_bus_t.lock), а драйвер I2C (platform_bus.c) бере м'ютекс шини сам на кожну транзакцію.

   До запуску планувальника блокування не потрібні й не виконуються.

   Шина I2C за замовчуванням — м'ютекс (успадкування пріоритету). Збірка make RTOS_I2C_SEM=1 — двійковий семафор без
   успадкування: сценарій «інверсія пріоритетів» (ЛР4 п. 7.2.1) порівнює обидва варіанти. Перемикання під час роботи
   не зроблено свідомо — дві реалізації одночасно не вміщалися у flash. */

#include "board.h"
#include "platform.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

static SemaphoreHandle_t con_mutex;              /* консоль: один рядок — один власник */
static SemaphoreHandle_t i2c_lock_h;             /* шина I2C1: OLED і MPU-6050 */
static SemaphoreHandle_t res_mutex[SYS_RES_COUNT];
static volatile TaskHandle_t i2c_holder;
static uint8_t i2c_depth;                        /* вкладені захоплення однією задачею: кадр OLED -> транзакції */
static TaskHandle_t notify_btn;
static TaskHandle_t notify_con;
static uint32_t i2c_wait_n;                      /* очікування на шину: скільки разів, сума, максимум (мкс) */
static uint32_t i2c_wait_sum;
static uint32_t i2c_wait_max;

/* Планувальник запущено — він виконується або призупинений (vTaskSuspendAll). Для пар, що мають бути симетричними
   (sys lock/unlock), і для сповіщень з переривань — саме ця умова: «== RUNNING» усередині vTaskSuspendAll дає
   SUSPENDED, і unlock не викликав би xTaskResumeAll — планувальник лишився б призупиненим назавжди (журнал проблем ЛР4) */
static bool os_started(void)
{
  return xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED;
}

/* М'ютекси беруться лише коли планувальник виконується. Усередині vTaskSuspendAll інших задач і так немає, а блокувальні
   виклики там заборонені (правило FreeRTOS) — тому під app_lock не можна друкувати, писати журнал чи брати шину I2C */
static bool os_running(void)
{
  return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

bool platform_rtos_init(void)
{
  con_mutex = xSemaphoreCreateMutex();
#ifdef RTOS_I2C_SEM
  i2c_lock_h = xSemaphoreCreateBinary();
  if (i2c_lock_h != NULL)
  {
    (void)xSemaphoreGive(i2c_lock_h);   /* двійковий семафор створюється «зайнятим» */
  }
#else
  i2c_lock_h = xSemaphoreCreateMutex();
#endif
  for (uint8_t i = 0; i < SYS_RES_COUNT; i++)
  {
    res_mutex[i] = xSemaphoreCreateMutex();
  }
  return con_mutex != NULL && i2c_lock_h != NULL && res_mutex[SYS_RES_COUNT - 1u] != NULL;
}

void platform_set_notify(TaskHandle_t button_task, TaskHandle_t console_task)
{
  notify_btn = button_task;
  notify_con = console_task;
}

/* З переривання: розбудити задачу; якщо вона пріоритетніша за перервану — перемкнутися одразу після виходу */
static void notify_from_isr(TaskHandle_t t)
{
  BaseType_t woken = pdFALSE;
  if (t != NULL && os_started())   /* і коли задачі призупинено: ядро відкладе пробудження до xTaskResumeAll */
  {
    vTaskNotifyGiveFromISR(t, &woken);
    portYIELD_FROM_ISR(woken);
  }
}

void platform_notify_button(void)
{
  notify_from_isr(notify_btn);
}

void platform_notify_console(void)
{
  notify_from_isr(notify_con);
}

static void take(SemaphoreHandle_t h)
{
  if (os_running())
  {
    (void)xSemaphoreTake(h, portMAX_DELAY);
  }
}

static void give(SemaphoreHandle_t h)
{
  if (os_running())
  {
    (void)xSemaphoreGive(h);
  }
}

void platform_console_lock(void *ctx)
{
  (void)ctx;
  take(con_mutex);
}

void platform_console_unlock(void *ctx)
{
  (void)ctx;
  give(con_mutex);
}

/* ---------- I2C1 ---------- */

void platform_i2c_lock(void)
{
  uint32_t t0;

  if (!os_running())
  {
    return;
  }
  if (i2c_holder == xTaskGetCurrentTaskHandle())
  {
    i2c_depth++;
    return;
  }
  t0 = rtos_run_time_us();
  (void)xSemaphoreTake(i2c_lock_h, portMAX_DELAY);
  i2c_holder = xTaskGetCurrentTaskHandle();
  i2c_depth = 1;
  t0 = rtos_run_time_us() - t0;
  i2c_wait_n++;
  i2c_wait_sum += t0;
  if (t0 > i2c_wait_max)
  {
    i2c_wait_max = t0;
  }
}

void platform_i2c_unlock(void)
{
  if (os_running() && i2c_holder == xTaskGetCurrentTaskHandle() && --i2c_depth == 0u)
  {
    i2c_holder = NULL;
    (void)xSemaphoreGive(i2c_lock_h);
  }
}

TaskHandle_t platform_i2c_holder(void)
{
  return i2c_holder;
}

void platform_bus_wait_stats(uint32_t *n, uint32_t *sum, uint32_t *max)
{
  *n = i2c_wait_n;
  *sum = i2c_wait_sum;
  *max = i2c_wait_max;
}

void platform_bus_wait_reset(void)
{
  i2c_wait_n = 0;
  i2c_wait_sum = 0;
  i2c_wait_max = 0;
}

/* ---------- sys_t: неподільні ділянки і ресурси ---------- */

void platform_sys_lock(void *ctx)
{
  (void)ctx;
  if (os_started())
  {
    vTaskSuspendAll();   /* інші задачі не виконуються, переривання — так; виклики вкладаються */
  }
}

void platform_sys_unlock(void *ctx)
{
  (void)ctx;
  if (os_started())
  {
    (void)xTaskResumeAll();
  }
}

void platform_res_lock(void *ctx, uint8_t res)
{
  (void)ctx;
  take(res_mutex[res]);
}

void platform_res_unlock(void *ctx, uint8_t res)
{
  (void)ctx;
  give(res_mutex[res]);
}
