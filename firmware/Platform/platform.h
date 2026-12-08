#ifndef PLATFORM_H
#define PLATFORM_H

/* Платформа: реалізації інтерфейсів Interfaces/ поверх STM32 HAL. Використовується лише з Core/ (main.c). */

#include <stdbool.h>
#include "hw_io.h"
#include "i2c_bus.h"
#include "block_dev.h"

extern const i2c_bus_t plat_i2c1;
extern const block_dev_t plat_sd;   /* platform_sd.c: microSD через Middlewares/Third_Party/sd_spi_kiwih */
extern const pwm_out_t plat_servo_az;
extern const pwm_out_t plat_servo_el;
extern const adc_in_t plat_ldr_adc;
extern const time_src_t plat_time;
extern const gpio_out_t plat_led;
extern const gpio_out_t plat_dbg_adc;
extern const event_src_t plat_button;
extern const console_t plat_console;

/* Запуск ШІМ, калібрування АЦП, прийом UART за перериванням. Викликати після MX_*_Init(). */
void platform_init(void);
bool platform_adc_calibrated(void);
/* Обробник прийому консолі; викликається з USART2_IRQHandler замість HAL_UART_IRQHandler */
void platform_console_irq(void);

#endif /* PLATFORM_H */
