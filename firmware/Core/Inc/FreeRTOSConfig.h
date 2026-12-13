/* Конфігурація ядра FreeRTOS V10.3.1 для прошивки ЛР4 (STM32C031C6, Cortex-M0+, 48 МГц).
   Значення, що відрізняються від типових (FreeRTOSConfig_template.h / FreeRTOS.h), пояснено поруч;
   обґрунтування схеми задач — docs/rtos-design.md. Частину параметрів можна змінити при збірці
   (make RTOS_TICK_HZ=100, RTOS_HEAP=..., RTOS_STACK_CHECK=0) — для сценаріїв ЛР4 п. 7.2. */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

/* Годинник вимірювань TIM14 (1 мкс) з ЛР3: ним рахуються run-time stats, щоб час задач і час із ЛР3 мали
   одну шкалу. Реалізація — Platform/platform_io.c; тут лише оголошення (FreeRTOSConfig.h включається і в
   асемблерні файли порту не потрапляє — у порту CM0 асемблера немає) */
extern uint32_t rtos_run_time_us(void);
extern void rtos_switched_in(void *tcb);

/* ---------- планувальник ---------- */
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0          /* на ARMv6-M немає CLZ — лише загальний спосіб */
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      48000000u
#ifndef RTOS_TICK_HZ
#define RTOS_TICK_HZ                            1000
#endif
#define configTICK_RATE_HZ                      RTOS_TICK_HZ /* 1 мс: період керування 50 мс = 50 тіків без похибки */
#define configMAX_PRIORITIES                    7           /* idle 0; tlm/oled/longop 1; log 2; cli 3; imu 4; btn 5; ctrl 6 */
#define configMINIMAL_STACK_SIZE                48          /* слів; стек idle-задачі (виміряно — docs/rtos-design.md) */
#define configMAX_TASK_NAME_LEN                 8
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TIME_SLICING                  1           /* tlm, oled і longop мають однаковий пріоритет 1 */

/* ---------- синхронізація ---------- */
#define configUSE_TASK_NOTIFICATIONS            1           /* переривання -> задача (кнопка, UART) */
#define configUSE_MUTEXES                       1           /* шина I2C, консоль, журнал на microSD (з успадкуванням пріоритету) */
#define configUSE_RECURSIVE_MUTEXES             0
#define configUSE_COUNTING_SEMAPHORES           0
#define configQUEUE_REGISTRY_SIZE               0
#define configUSE_QUEUE_SETS                    0
#define configUSE_TIMERS                        0           /* програмних таймерів продукт не має: періоди — vTaskDelayUntil */
#define configUSE_CO_ROUTINES                   0
#define configUSE_NEWLIB_REENTRANT              0           /* newlib-функцій зі станом немає: malloc не лінкується,
                                                               форматування власне (App/fmt.c) */

/* ---------- пам'ять ---------- */
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1           /* heap_1: задачі, черги, м'ютекси створюються один раз при
                                                               старті й ніколи не видаляються — звільнення не потрібне */
#ifndef RTOS_HEAP
#define RTOS_HEAP                               6304
#endif
#define configTOTAL_HEAP_SIZE                   RTOS_HEAP   /* сума TCB + стеків + черг, з запасом; див. команду heap */
#define configAPPLICATION_ALLOCATED_HEAP        0

/* ---------- діагностика (ЛР4 п. 4.11, 6.2–6.5) ---------- */
#ifndef RTOS_STACK_CHECK
#define RTOS_STACK_CHECK                        2
#endif
#define configCHECK_FOR_STACK_OVERFLOW          RTOS_STACK_CHECK /* 2: межа + шаблон 0xA5 у кінці стека */
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0           /* вартість тіку міряє обгортка SysTick_Handler */
/* Час CPU кожної задачі (ЛР4 п. 6.2) рахується trace-макросом, а не configGENERATE_RUN_TIME_STATS +
   configUSE_TRACE_FACILITY: ті разом із uxTaskGetSystemState займають ≈ 0,9 КБ flash, якого в STM32C031C6 немає.
   Методичка дозволяє обидва способи. При кожному перемиканні контексту хук (Rtos/rtos_app.c) додає час, що минув
   з попереднього перемикання (TIM14, 1 мкс), задачі, яка щойно втратила процесор, і, якщо увімкнено командою
   swtrace, пише подію в буфер трасування ЛР3 — хронологія «яка задача коли виконувалась» */
#define configUSE_TRACE_FACILITY                0
#define configUSE_STATS_FORMATTING_FUNCTIONS    0
#define configGENERATE_RUN_TIME_STATS           0
#define traceTASK_SWITCHED_IN()                 rtos_switched_in((void *)pxCurrentTCB)

/* configASSERT не визначено (вимкнено): перевірки API ядра — ≈ 0,6 КБ flash. Неправильне використання API ловили
   під час розробки збіркою з RTOS_ASSERT=1 (зупинка з номером рядка); у вимірювальній збірці — хуки переповнення
   стека і вичерпання heap */
#ifdef RTOS_ASSERT
extern void rtos_assert_failed(uint32_t line);
#define configASSERT(x)                         if ((x) == 0) { rtos_assert_failed(__LINE__); }
#endif

/* ---------- API, що використовується ---------- */
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      0           /* паузи — ulTaskNotifyTake з тайм-аутом */
#define INCLUDE_vTaskSuspend                    0           /* portMAX_DELAY — тайм-аут 2^32 тіків (49 діб) */
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_uxTaskPriorityGet               0
#define INCLUDE_vTaskPrioritySet                0
#define INCLUDE_vTaskDelete                     0
#define INCLUDE_xTaskResumeFromISR              0
#define INCLUDE_eTaskGetState                   0

/* ---------- переривання ----------
   Cortex-M0+ має 2 біти пріоритету (0 — найвищий, 3 — найнижчий) і не має BASEPRI: порт ARM_CM0 у критичних
   секціях вимикає всі переривання (PRIMASK), тому configMAX_SYSCALL_INTERRUPT_PRIORITY тут не діє, а функції
   ...FromISR можна викликати з переривання будь-якого пріоритету. PendSV і SysTick порт ставить на найнижчий (3).
   Пріоритети: TIM14 (годинник вимірювань) 0; EXTI кнопки, USART2, TIM16 1; SysTick і PendSV 3. */
#define configKERNEL_INTERRUPT_PRIORITY         (3u << 6)
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (1u << 6)   /* не використовується портом CM0; для узгодженості */

/* Обробники винятків ядра під іменами з таблиці векторів (startup_stm32c031xx.s). SysTick_Handler —
   власний (Core/Src/stm32c0xx_it.c): тік HAL + тік ядра + вимірювання тривалості */
#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler

#endif /* FREERTOS_CONFIG_H */
