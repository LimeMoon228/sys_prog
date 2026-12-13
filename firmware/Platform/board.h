#ifndef BOARD_H
#define BOARD_H

/* Єдине місце зі знанням про плату NUCLEO-C031C6: периферія, канали, піни.
   Має відповідати docs/pinout.md і firmware/firmware.ioc.
   ЛР4: периферія задається адресою регістрів (I2C1, TIM3, ADC1, USART2), а не HAL-дескриптором — ініціалізація
   і передачі на регістрах, дескриптори займали 408 Б RAM лише заради поля Instance. HAL-дескриптор лишився один —
   hspi1 для драйвера SD (Middlewares/Third_Party/sd_spi_kiwih, HAL_SPI_* — Platform/platform_spi.c). */

#include "main.h"


/* I2C1 (PB8 SCL / PB9 SDA, AF6): SSD1306 @0x3C, MPU-6050 @0x68 */
#define BOARD_I2C               I2C1
#define BOARD_I2C_TIMEOUT_MS    20u
#define BOARD_I2C_MAX_XFER      255u  /* NBYTES — 8 біт; режим RELOAD не використовується */
/* 0 — читання регістру через STOP + START (Wokwi), 1 — повторний START (реальна плата) */
#ifndef BOARD_I2C_USE_RESTART
#define BOARD_I2C_USE_RESTART   0
#endif

/* SPI1 (PB3 SCK / PB4 MISO / PB5 MOSI, AF0) + програмний /CS на PB0: microSD.
   Хендл і пін /CS готовий драйвер бере з main.h: SD_SPI_HANDLE, SD_CS_GPIO_Port, SD_CS_Pin */

/* TIM3: 1 тік = 1 мкс, період 20 мс; CH1 = PA6 (азимут), CH2 = PA7 (елевація) */
#define BOARD_SERVO_TIM         TIM3
#define BOARD_SERVO_AZ_CHANNEL  TIM_CHANNEL_1
#define BOARD_SERVO_EL_CHANNEL  TIM_CHANNEL_2

/* TIM14: вільний лічильник 1 МГц (PSC = 47), 16 біт + переривання переповнення -> 32-бітний micros().
   Замінює DWT CYCCNT, якого на Cortex-M0+ немає. Старт за 60 с до переповнення 32 біт, щоб кожен прогін
   перевіряв обробку переповнення (методичка, п. 6.2.6) */
#define BOARD_PERF_TIM          TIM14
#define BOARD_PERF_START_HI     64620u    /* 64620 · 65536 мкс = 4234,94 с; до 2^32 мкс лишається 60,03 с */

/* TIM16: генератор тестових натискань (стенд форми B), 1 тік = 1 мс (PSC = 47999) */
#define BOARD_STIM_TIM          TIM16

/* ADC1: TL = PA0 (IN0), TR = PA1 (IN1), BL = PA4 (IN4), BR = PB1 (IN18) */
#define BOARD_ADC               ADC1
#define BOARD_LDR_CHSEL         { ADC_CHSELR_CHSEL0, ADC_CHSELR_CHSEL1, ADC_CHSELR_CHSEL4, ADC_CHSELR_CHSEL18 }
#define BOARD_LDR_COUNT         4u
#define BOARD_ADC_BITS          12u
#define BOARD_ADC_VREF_MV       3300u
#define BOARD_ADC_TIMEOUT_MS    10u

/* USART2 (PA2 TX / PA3 RX) — ST-LINK VCP / Wokwi Serial Monitor */
#define BOARD_CONSOLE_UART      USART2

#define BOARD_LED_PORT          Led_GPIO_Port         /* PA5, LD4 */
#define BOARD_LED_PIN           Led_Pin
#define BOARD_BUTTON_PORT       User_Button_GPIO_Port /* PC13, EXTI13 за обома фронтами */
#define BOARD_BUTTON_PIN        User_Button_Pin
#define BOARD_BUTTON_DEBOUNCE_US 50000u               /* FR-06: антибрязкіт >= 50 мс */

/* Службові піни для логічного аналізатора (ЛР3, п. 5.3) */
#define BOARD_PRB_CTRL_PORT     PRB_CTRL_GPIO_Port    /* PA8 */
#define BOARD_PRB_CTRL_PIN      PRB_CTRL_Pin
#define BOARD_PRB_REACT_PORT    PRB_REACT_GPIO_Port   /* PC6 */
#define BOARD_PRB_REACT_PIN     PRB_REACT_Pin
#define BOARD_PRB_LONG_PORT     PRB_LONG_GPIO_Port    /* PC7 */
#define BOARD_PRB_LONG_PIN      PRB_LONG_Pin
/* Вихід генератора натискань: «відкритий стік» — вхід без підтяжки, коли відпущено, вихід 0 — коли натиснуто.
   У diagram.json з'єднаний з PC13 паралельно кнопці. На залізі можна не підключати */
#define BOARD_STIM_PORT         STIM_BTN_GPIO_Port    /* PB2 */
#define BOARD_STIM_PIN_NUM      2u

#endif /* BOARD_H */
