/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "app.h"
#include "platform.h"
#include "rtos_app.h"
#include "stm32c0xx_ll_rcc.h"
#include "stm32c0xx_ll_system.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/


SPI_HandleTypeDef hspi1;



/* USER CODE BEGIN PV */
static app_hw_t app_hw;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_ADC1_Init(void);
static void MX_I2C1_Init(void);
static void MX_TIM3_Init(void);
static void MX_SPI1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* ЛР4: налаштування піна на регістрах замість HAL_GPIO_Init (≈ 0,4 КБ flash разом з викликами).
   mode: 0 — вхід, 1 — вихід, 2 — альтернативна функція af, 3 — аналоговий; pull: 0 — без, 1 — вгору */
static void pin_cfg(GPIO_TypeDef *port, uint32_t pins, uint32_t mode, uint32_t af, uint32_t pull, bool od)
{
  for (uint32_t n = 0; n < 16U; n++)
  {
    if ((pins & (1UL << n)) != 0U)
    {
      port->MODER = (port->MODER & ~(3UL << (2U * n))) | (mode << (2U * n));
      port->OTYPER = (port->OTYPER & ~(1UL << n)) | ((od ? 1UL : 0UL) << n);
      port->PUPDR = (port->PUPDR & ~(3UL << (2U * n))) | (pull << (2U * n));
      port->AFR[n >> 3] = (port->AFR[n >> 3] & ~(0xFUL << (4U * (n & 7U)))) | (af << (4U * (n & 7U)));
    }
  }
}

/* Точка збирання шарів: Core знає і про Platform, і про App, але App не знає про HAL */
static void app_hw_bind(void)
{
  app_hw.console = &plat_console;
  app_hw.time = &plat_time;
  app_hw.i2c = &plat_i2c1;
  app_hw.sd = &plat_sd;
  app_hw.servo_az = &plat_servo_az;
  app_hw.servo_el = &plat_servo_el;
  app_hw.ldr_adc = &plat_ldr_adc;
  app_hw.led = &plat_led;
  app_hw.probe[PROBE_CTRL] = &plat_prb_ctrl;
  app_hw.probe[PROBE_REACT] = &plat_prb_react;
  app_hw.probe[PROBE_LONG] = &plat_prb_long;
  app_hw.button = &plat_button;
  app_hw.stim = &plat_stim;
  app_hw.sys = &plat_sys;
  app_hw.sysclk_hz = SystemCoreClock;   /* 48 МГц (SystemClock_Config) */
  app_hw.hal_version = HAL_GetHalVersion();
  app_hw.adc_calibrated = platform_adc_calibrated();
  app_hw.fw = "lr4";
  app_hw.build_id = FW_BUILD;   /* хеш вихідних файлів, задає Makefile */
  app_hw.git_id = FW_GIT;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  platform_stack_paint();   /* до першого виклику функцій: вільна RAM — шаблон для виміру глибини стека */
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  MX_I2C1_Init();
  MX_TIM3_Init();
  MX_SPI1_Init();
  /* USER CODE BEGIN 2 */

  platform_init();
  app_hw_bind();
  /* ЛР4: замість while (1) app_loop() — задачі FreeRTOS; app_init() виконує перша задача вже під ОС.
     rtos_start() не повертається */
#if (configTICK_RATE_HZ != 1000)
  /* тік рідший за 1 мс (сценарій ЛР4 п. 7.2.6): HAL_IncTick має додавати стільки мілісекунд, скільки триває тік */
  uwTickFreq = (HAL_TickFreqTypeDef)(1000u / configTICK_RATE_HZ);
#endif
  rtos_start(&app_hw);

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  /* ЛР4: LL замість HAL RCC (HAL_RCC_OscConfig/ClockConfig ≈ 1,4 КБ flash, а ядру ОС потрібно місце). Результат
     той самий: 1 такт очікування flash, HSI48 без дільника -> SYSCLK = HCLK = PCLK = 48 МГц (firmware.ioc) */
  LL_FLASH_SetLatency(LL_FLASH_LATENCY_1);
  while (LL_FLASH_GetLatency() != LL_FLASH_LATENCY_1)
  {
  }
  LL_RCC_SetHSIDiv(LL_RCC_HSI_DIV_1);
  while (LL_RCC_HSI_IsReady() != 1U)
  {
  }
  LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
  LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);
  SystemCoreClock = 48000000U;
  if (HAL_InitTick(TICK_INT_PRIORITY) != HAL_OK)   /* SysTick 1 мс від нової частоти */
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{
  /* ЛР4: регістри замість HAL_ADC_Init/ConfigChannel (≈ 1,1 КБ) — ті самі налаштування, що в ЛР3 (firmware.ioc):
     такт PCLK/4, 12 біт, вирівнювання праворуч, послідовність «not fully configurable» (канал — у CHSELR при кожному
     читанні, Platform/platform_io.c), програмний запуск, перезапис при переповненні, 79,5 такту вибірки.
     PA0, PA1, PA4, PB1 після скидання вже аналогові входи. Калібрування — platform_init() */
  RCC->APBENR2 |= RCC_APBENR2_ADCEN;
  (void)RCC->APBENR2;
  ADC1->CR = ADC_CR_ADVREGEN;                      /* регулятор АЦП: >= 20 мкс до калібрування */
  for (volatile uint32_t i = 0; i < 400U; i++)
  {
  }
  ADC1->CFGR1 = ADC_CFGR1_OVRMOD;
  ADC1->CFGR2 = ADC_CFGR2_CKMODE_1;
  ADC1->SMPR = 6U << ADC_SMPR_SMP1_Pos;            /* SMP1 = 79,5 такту, SMPSELx = 0 для всіх каналів */
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{
  /* ЛР4: регістри замість HAL_I2C_Init (передачі й так на регістрах, Platform/platform_bus.c). TIMINGR — значення
     CubeMX для 100 кГц при PCLK 48 МГц; аналоговий фільтр увімкнено, цифровий — ні. Такт I2C1 — PCLK (після
     скидання) */
  pin_cfg(GPIOB, OLED_SCL_Pin | OLED_SDA_Pin, 2U, 6U, 0U, true);   /* PB8/PB9: AF6, відкритий стік */
  RCC->APBENR1 |= RCC_APBENR1_I2C1EN;
  (void)RCC->APBENR1;
  I2C1->CR1 = 0;
  I2C1->TIMINGR = 0x20303E5DU;
  I2C1->OAR1 = 0;
  I2C1->OAR2 = 0;
  I2C1->CR2 = I2C_CR2_AUTOEND | I2C_CR2_NACK;
  I2C1->CR1 = I2C_CR1_PE;
}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{
  /* ЛР4: регістри замість HAL_SPI_Init; передачі для драйвера SD — Platform/platform_spi.c. Ті самі налаштування
     (firmware.ioc): майстер, 8 біт, CPOL 0 / CPHA 0, MSB першим, програмний NSS, PCLK/16 = 3 МГц (драйвер SD сам
     перемикає дільник: 375 кГц на ініціалізацію картки, 3 МГц — далі). FRXTH: RXNE на кожен байт */
  hspi1.Instance = SPI1;
  RCC->APBENR2 |= RCC_APBENR2_SPI1EN;
  (void)RCC->APBENR2;
  pin_cfg(GPIOB, SD_SCK_Pin | SD_MISO_Pin | SD_MOSI_Pin, 2U, 0U, 0U, false);   /* PB3/PB4/PB5: AF0 */
  SPI1->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | (3U << SPI_CR1_BR_Pos);
  SPI1->CR2 = (7U << SPI_CR2_DS_Pos) | SPI_CR2_FRXTH;
}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{
  /* ЛР4: регістри замість HAL_TIM_PWM_Init/ConfigChannel (≈ 1,4 КБ): PSC 47 -> 1 мкс, ARR 19999 -> 20 мс, CH1 і CH2 —
     PWM1 з попереднім завантаженням CCR, 1500 мкс. Виходи вмикає platform_init() */
  RCC->APBENR1 |= RCC_APBENR1_TIM3EN;
  (void)RCC->APBENR1;
  TIM3->PSC = 47U;
  TIM3->ARR = 19999U;
  TIM3->CCMR1 = (6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE | (6U << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE;
  TIM3->CCR1 = 1500U;
  TIM3->CCR2 = 1500U;
  TIM3->EGR = TIM_EGR_UG;
  pin_cfg(GPIOA, SERVO_AZ_Pin | SERVO_EL_Pin, 2U, 1U, 0U, false);  /* PA6/PA7: TIM3_CH1/CH2 (AF1) */
}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{
  /* ЛР4: регістри замість HAL_UART_Init (≈ 1,2 КБ). 115200 8N1, оверсемплінг 16: BRR = 48 МГц / 115200 = 417
     (як у HAL); такти, PA2/PA3 і переривання — код CubeMX у HAL_UART_MspInit */
  RCC->APBENR1 |= RCC_APBENR1_USART2EN;
  (void)RCC->APBENR1;
  pin_cfg(GPIOA, GPIO_PIN_2 | GPIO_PIN_3, 2U, 1U, 0U, false);       /* PA2 TX / PA3 RX: AF1 */
  NVIC_SetPriority(USART2_IRQn, 0);
  NVIC_EnableIRQ(USART2_IRQn);
  USART2->CR1 = 0;
  USART2->BRR = (48000000U + 115200U / 2U) / 115200U;
  USART2->CR2 = 0;
  USART2->CR3 = 0;
  USART2->PRESC = 0;
  USART2->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* ЛР4: регістри замість HAL_GPIO_Init; конфігурація та сама, що в firmware.ioc */
  RCC->IOPENR |= RCC_IOPENR_GPIOAEN | RCC_IOPENR_GPIOBEN | RCC_IOPENR_GPIOCEN | RCC_IOPENR_GPIOFEN;
  (void)RCC->IOPENR;

  /* початкові рівні виходів: LED, службові піни — 0; /CS картки — 1 */
  GPIOA->BRR = Led_Pin | PRB_CTRL_Pin;
  GPIOC->BRR = PRB_REACT_Pin | PRB_LONG_Pin;
  SD_CS_GPIO_Port->BSRR = SD_CS_Pin;

  pin_cfg(GPIOA, Led_Pin | PRB_CTRL_Pin, 1U, 0U, 0U, false);
  pin_cfg(GPIOC, PRB_REACT_Pin | PRB_LONG_Pin, 1U, 0U, 0U, false);
  pin_cfg(SD_CS_GPIO_Port, SD_CS_Pin, 1U, 0U, 0U, false);
  pin_cfg(STIM_BTN_GPIO_Port, STIM_BTN_Pin, 0U, 0U, 0U, false);            /* PB2: вхід без підтяжки */
  pin_cfg(User_Button_GPIO_Port, User_Button_Pin, 0U, 0U, 1U, false);       /* PC13: вхід, підтяжка вгору */

  /* EXTI13 <- PC13, обидва фронти */
  EXTI->EXTICR[3] = (EXTI->EXTICR[3] & ~(0xFUL << 8U)) | (2UL << 8U);
  EXTI->RTSR1 |= User_Button_Pin;
  EXTI->FTSR1 |= User_Button_Pin;
  EXTI->IMR1 |= User_Button_Pin;
  NVIC_SetPriority(EXTI4_15_IRQn, 0);
  NVIC_EnableIRQ(EXTI4_15_IRQn);
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  /* Без printf: stdio з newlib коштує ~4 КБ флешу. До ініціалізації USART2 виклик просто поверне HAL_ERROR */
  static const char msg[] = "FATAL init\r\n";
  plat_console.write(plat_console.ctx, msg, sizeof(msg) - 1u);
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
