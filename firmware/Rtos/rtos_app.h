#ifndef RTOS_APP_H
#define RTOS_APP_H

/* Виконавчий шар ЛР4: задачі FreeRTOS, черги, хуки ядра, метрики ОС. Схема задач і пріоритети —
   docs/rtos-design.md. Знає App (через app.h) і FreeRTOS; App про ОС не знає. */

#include <stdint.h>
#include "app.h"

/* Створити черги, м'ютекси і задачі, заповнити сервіси ОС у hw і запустити планувальник. Не повертається.
   Ініціалізацію продукту (app_init: self-test, калібрування, журнал) виконує перша задача вже під ОС */
void rtos_start(app_hw_t *hw);

/* З обробника SysTick: тривалість обробки тіку (HAL + ядро), мкс */
void rtos_tick_done(uint32_t us);

#endif /* RTOS_APP_H */
