#ifndef APP_H
#define APP_H

/* Прикладний шар. Не знає ні про HAL, ні про ОС: апаратура і сервіси ОС — лише через інтерфейси (Interfaces/).
   Роботу продукту поділено на задачі (docs/tasks.md); одна одиниця роботи задачі — app_step(). Хто і коли її
   викликає, вирішує виконавчий шар:
     - ЛР4, прошивка: Rtos/ — кожна задача FreeRTOS блокується (vTaskDelayUntil, сповіщення, черга) і викликає
       app_step() своєї задачі;
     - без ОС (тести на хості, ЛР3): app_loop() — super loop, що викликає задачі по черзі за розкладом. */

#include <stdbool.h>
#include <stdint.h>
#include "hw_io.h"
#include "i2c_bus.h"
#include "block_dev.h"
#include "perf.h"

/* Службові піни для логічного аналізатора (методичка ЛР3 п. 5.3) */
enum {
  PROBE_CTRL = 0,   /* високий рівень на час задачі керування (АЦП + регулятор) */
  PROBE_REACT,      /* імпульс на початку реакції на подію (кнопка, команда CLI) */
  PROBE_LONG,       /* високий рівень на час довгої операції (кадр OLED, запис/читання SD, log dump) */
  PROBE_COUNT
};

/* Задачі продукту. Номер = індекс статистики (STAT name=<ім'я>); порядок = порядок проходу app_loop() */
typedef enum {
  APP_T_CLI = 0,   /* рядок з UART: розбір і короткі команди */
  APP_T_BTN,       /* фронти кнопки, класифікація, зміна режиму */
  APP_T_CTRL,      /* АЦП, регулятор, серво — період cfg.ctrl_ms */
  APP_T_IMU,       /* MPU-6050 — 100 мс */
  APP_T_OLED,      /* кадр OLED — cfg.oled_ms */
  APP_T_LED,       /* шаблон LD4 */
  APP_T_LOG,       /* записи журналу на microSD */
  APP_T_TLM,       /* телеметрія */
  APP_T_LONGOP,    /* довгі команди (log dump/test/clear, selftest, stats, trace) — ЛР4 */
  APP_T_COUNT
} app_task_t;

typedef struct {
  const console_t *console;
  const time_src_t *time;
  const i2c_bus_t *i2c;        /* I2C1: SSD1306 і MPU-6050 */
  const block_dev_t *sd;       /* SPI1 + /CS: microSD */
  const pwm_out_t *servo_az;
  const pwm_out_t *servo_el;
  const adc_in_t *ldr_adc;     /* 4 канали: TL, TR, BL, BR */
  const gpio_out_t *led;
  const gpio_out_t *probe[PROBE_COUNT];
  const button_src_t *button;
  const stim_t *stim;
  const sys_t *sys;
  /* ЛР4: черги між задачами (NULL — без ОС: подієві записи пишуться одразу, довгі команди виконуються в CLI) */
  const msgq_t *logq;          /* записи журналу (log_rec_t) від задач до задачі log */
  const msgq_t *longq;         /* рядки довгих команд від CLI до задачі longop */
  /* ЛР4: команди і звіти виконавчого шару ОС (tasks, heap, hog, ...). NULL — немає */
  bool (*cli_ext)(char *tok[], uint8_t ntok);   /* true — команду виконано */
  void (*os_report)(void);                      /* додаткові рядки до stats */
  void (*os_reset)(void);                       /* stats reset для метрик ОС */
  uint32_t sysclk_hz;
  uint32_t hal_version;        /* 0xMMmmpp00 */
  bool adc_calibrated;
  const char *fw;              /* "lr3" — super loop, "lr4" — FreeRTOS */
  const char *build_id;        /* хеш вихідних файлів прошивки (Makefile) */
  const char *git_id;          /* git-хеш, якщо переданий у збірку; інакше "local" */
} app_hw_t;

void app_init(const app_hw_t *hw);

/* Super loop (ЛР3): усі задачі по черзі, періодичні — за розкладом. Використовується без ОС і в тестах */
void app_loop(void);

/* Одна одиниця роботи задачі (ЛР4). true — задача виконала роботу. Для періодичних задач виклик означає «настав
   час», для подієвих — «могла статися подія» (порожній виклик безпечний). APP_T_LOG і APP_T_LONGOP блокуються в
   черзі (logq/longq) до появи запису або до наступного періодичного запису */
bool app_step(app_task_t t);
/* Період задачі, мс: CTRL, IMU, OLED, TLM (0 — телеметрію вимкнено); 0 — задача не періодична */
uint32_t app_period_ms(app_task_t t);
/* Кадр OLED передається по сторінці (cfg oledmode 1) і ще не завершений: викликати app_step(APP_T_OLED) знову */
bool app_oled_pending(void);
/* Кнопку утримують: довге натискання визначається за часом, тож задачу btn треба будити періодично */
bool app_btn_held(void);
/* Тривалість однієї одиниці роботи задачі (від початку до кінця, разом з витісненням) — STAT name=<задача> */
void app_task_time(app_task_t t, uint32_t us);
/* Зайнятий час CPU за проміжок (ЛР4: усе, крім idle) — для рядка LOAD (вікна по 1 с) */
void app_load_add(uint32_t busy_us, uint32_t now_us);
/* Ім'я задачі для статистики */
const char *app_task_name(app_task_t t);

/* Виконати команду CLI (те саме, що введення рядка в консоль) */
void app_execute(const char *line);
/* Сценарій «вичерпання черги» (ЛР4 п. 7.2.4): n подієвих записів журналу поспіль без очікування.
   Повертає, скільки не вмістилося в чергу (вони враховані й у лічильнику evq_lost) */
uint32_t app_flood_log(uint16_t n);
/* Рядок у консоль (через console_t: на ОС — цілим рядком під м'ютексом) */
void app_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* Подія трасування з міткою часу МК (ідентифікатори — app_internal.h; для ОС — APP_EV_OS_*) */
void app_trace_ev(uint8_t id, uint32_t t_us, uint16_t arg);
/* Те саме з обробника перемикання контексту (переривання заборонені, блокувати не можна) */
void app_trace_isr(uint8_t id, uint32_t t_us, uint16_t arg);
/* Скільки задачі log чекати наступного періодичного запису, мс */
uint32_t app_log_wait_ms(void);
/* Записати на картку подієвий запис, отриманий задачею log з черги hw->logq (log_rec_t) */
void app_log_put(const void *rec);
uint32_t app_now_us(void);
/* Рядок «STAT name=... n= min_us= avg_us= max_us=» — той самий формат, що в stats */
void app_print_stat(const char *name, const perf_stat_t *s);

/* Події трасування, які пише виконавчий шар ОС */
enum {
  APP_EV_OS_SWITCH = 29,   /* перемикання контексту: arg — номер задачі, що отримала процесор (swtrace on) */
  APP_EV_OS_HOG0,          /* початок і кінець штучного навантаження (hog) */
  APP_EV_OS_HOG1,
  APP_EV_OS_START          /* планувальник запущено, задачі почали роботу */
};

#endif /* APP_H */
