#ifndef BOARD_H
#define BOARD_H

/* Єдине місце зі знанням про плату NUCLEO-C031C6: хендли периферії, канали, піни.
   Має відповідати docs/pinout.md і firmware/firmware.ioc. */

#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern I2C_HandleTypeDef hi2c1;
extern TIM_HandleTypeDef htim3;
extern UART_HandleTypeDef huart2;

/* I2C1 (PB8 SCL / PB9 SDA, AF6): SSD1306 @0x3C, MPU-6050 @0x68 */
#define BOARD_I2C               (&hi2c1)
#define BOARD_I2C_TIMEOUT_MS    20u
#define BOARD_I2C_MAX_XFER      255u  /* NBYTES — 8 біт; режим RELOAD не використовується */
/* 0 — читання регістру через STOP + START (Wokwi), 1 — повторний START (реальна плата) */
#ifndef BOARD_I2C_USE_RESTART
#define BOARD_I2C_USE_RESTART   0
#endif

/* SPI1 (PB3 SCK / PB4 MISO / PB5 MOSI, AF0) + програмний /CS на PB0: microSD.
   Хендл і пін /CS готовий драйвер бере з main.h: SD_SPI_HANDLE, SD_CS_GPIO_Port, SD_CS_Pin */

/* TIM3: 1 тік = 1 мкс, період 20 мс; CH1 = PA6 (азимут), CH2 = PA7 (елевація) */
#define BOARD_SERVO_TIM         (&htim3)
#define BOARD_SERVO_AZ_CHANNEL  TIM_CHANNEL_1
#define BOARD_SERVO_EL_CHANNEL  TIM_CHANNEL_2

/* ADC1: TL = PA0 (IN0), TR = PA1 (IN1), BL = PA4 (IN4), BR = PB1 (IN18) */
#define BOARD_ADC               (&hadc1)
#define BOARD_LDR_CHANNELS      { ADC_CHANNEL_0, ADC_CHANNEL_1, ADC_CHANNEL_4, ADC_CHANNEL_18 }
#define BOARD_LDR_COUNT         4u
#define BOARD_ADC_BITS          12u
#define BOARD_ADC_VREF_MV       3300u
#define BOARD_ADC_TIMEOUT_MS    10u

/* USART2 (PA2 TX / PA3 RX) — ST-LINK VCP / Wokwi Serial Monitor */
#define BOARD_CONSOLE_UART      (&huart2)

#define BOARD_LED_PORT          Led_GPIO_Port         /* PA5, LD4 */
#define BOARD_LED_PIN           Led_Pin
#define BOARD_DBG_ADC_PORT      DBG_ADC_GPIO_Port     /* PA8, службовий маркер вимірювання АЦП */
#define BOARD_DBG_ADC_PIN       DBG_ADC_Pin
#define BOARD_BUTTON_PIN        User_Button_Pin       /* PC13, EXTI13 */
#define BOARD_BUTTON_DEBOUNCE_MS 200u

#endif /* BOARD_H */
