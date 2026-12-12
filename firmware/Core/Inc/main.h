/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32c0xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define User_Button_Pin GPIO_PIN_13
#define User_Button_GPIO_Port GPIOC
#define User_Button_EXTI_IRQn EXTI4_15_IRQn
#define LDR_TL_Pin GPIO_PIN_0
#define LDR_TL_GPIO_Port GPIOA
#define LDR_TR_Pin GPIO_PIN_1
#define LDR_TR_GPIO_Port GPIOA
#define LDR_BL_Pin GPIO_PIN_4
#define LDR_BL_GPIO_Port GPIOA
#define Led_Pin GPIO_PIN_5
#define Led_GPIO_Port GPIOA
#define SERVO_AZ_Pin GPIO_PIN_6
#define SERVO_AZ_GPIO_Port GPIOA
#define SERVO_EL_Pin GPIO_PIN_7
#define SERVO_EL_GPIO_Port GPIOA
#define SD_CS_Pin GPIO_PIN_0
#define SD_CS_GPIO_Port GPIOB
#define LDR_BR_Pin GPIO_PIN_1
#define LDR_BR_GPIO_Port GPIOB
#define STIM_BTN_Pin GPIO_PIN_2
#define STIM_BTN_GPIO_Port GPIOB
#define PRB_CTRL_Pin GPIO_PIN_8
#define PRB_CTRL_GPIO_Port GPIOA
#define PRB_REACT_Pin GPIO_PIN_6
#define PRB_REACT_GPIO_Port GPIOC
#define PRB_LONG_Pin GPIO_PIN_7
#define PRB_LONG_GPIO_Port GPIOC
#define SD_SCK_Pin GPIO_PIN_3
#define SD_SCK_GPIO_Port GPIOB
#define SD_MISO_Pin GPIO_PIN_4
#define SD_MISO_GPIO_Port GPIOB
#define SD_MOSI_Pin GPIO_PIN_5
#define SD_MOSI_GPIO_Port GPIOB
#define OLED_SCL_Pin GPIO_PIN_8
#define OLED_SCL_GPIO_Port GPIOB
#define OLED_SDA_Pin GPIO_PIN_9
#define OLED_SDA_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */
/* Хендл SPI для готового драйвера microSD (Middlewares/Third_Party/sd_spi_kiwih) */
#define SD_SPI_HANDLE hspi1
/* Ідентифікація збірки в банері й логах (ЛР3 п. 6): задаються Makefile */
#ifndef FW_BUILD
#define FW_BUILD "unknown"
#endif
#ifndef FW_GIT
#define FW_GIT "local"
#endif
/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
