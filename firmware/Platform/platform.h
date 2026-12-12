#ifndef PLATFORM_H
#define PLATFORM_H

/* Платформа: реалізації інтерфейсів Interfaces/ поверх STM32 HAL. Використовується лише з Core/ (main.c, *_it.c). */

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
extern const gpio_out_t plat_prb_ctrl;
extern const gpio_out_t plat_prb_react;
extern const gpio_out_t plat_prb_long;
extern const button_src_t plat_button;
extern const console_t plat_console;
extern const stim_t plat_stim;
extern const sys_t plat_sys;

/* Зафарбувати вільну RAM шаблоном (stack painting). Викликати першим рядком main() */
void platform_stack_paint(void);
/* Запуск ШІМ і лічильника часу, калібрування АЦП, прийом UART за перериванням. Викликати після MX_*_Init(). */
void platform_init(void);
bool platform_adc_calibrated(void);
/* Обробники переривань; викликаються з stm32c0xx_it.c замість обробників HAL */
void platform_console_irq(void);
void platform_perf_irq(void);
void platform_stim_irq(void);
void platform_stim_init(void);
/* Скільки разів переповнився 32-бітний micros() (для sys_t) */
uint32_t platform_timer_wraps(void);

#endif /* PLATFORM_H */
