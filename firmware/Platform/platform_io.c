/* ШІМ, АЦП, час, GPIO, кнопка, консоль і ініціалізація платформи поверх HAL */

#include "board.h"
#include "platform.h"

/* ---------- ШІМ (TIM3, 1 тік = 1 мкс) ---------- */

static bus_status_t pwm_set(void *ctx, uint32_t pulse_us)
{
  (&BOARD_SERVO_TIM->CCR1)[(uint32_t)(uintptr_t)ctx >> 2] = pulse_us;   /* TIM_CHANNEL_1/2 = 0/4 -> CCR1/CCR2 */
  return BUS_OK;
}

static uint32_t pwm_get(void *ctx)
{
  return (&BOARD_SERVO_TIM->CCR1)[(uint32_t)(uintptr_t)ctx >> 2];
}

const pwm_out_t plat_servo_az = { .set_pulse_us = pwm_set, .get_pulse_us = pwm_get,
                                  .ctx = (void *)(uintptr_t)BOARD_SERVO_AZ_CHANNEL };
const pwm_out_t plat_servo_el = { .set_pulse_us = pwm_set, .get_pulse_us = pwm_get,
                                  .ctx = (void *)(uintptr_t)BOARD_SERVO_EL_CHANNEL };

/* ---------- АЦП ----------
   HAL використовується лише для ініціалізації (MX_ADC1_Init) і калібрування. Вимірювання — на регістрах: у ЛР2 через
   HAL кожне читання вмикало й вимикало АЦП і чотири рази викликало HAL_ADC_ConfigChannel (573 мкс на 4 канали, ≈ 1,3 КБ
   flash). Режим той самий, що в ЛР2 (Wokwi симулює лише його): sequencer «not fully configurable», у CHSELR — один
   канал, одне перетворення = один датчик. АЦП лишається ввімкненим після калібрування. */

static const uint32_t ldr_chsel[BOARD_LDR_COUNT] = BOARD_LDR_CHSEL;
static bool adc_calibrated;

static bus_status_t adc_convert(uint8_t index, uint16_t *raw)
{
  ADC_TypeDef *adc = BOARD_ADC;
  uint32_t t0 = HAL_GetTick();

  adc->CHSELR = ldr_chsel[index];
  for (volatile uint8_t i = 0; i < 8u; i++)
  {
    /* кілька тактів АЦП на застосування CHSELR (CCRDY); HAL так само покладається на час виконання коду */
  }
  adc->ISR = ADC_ISR_CCRDY | ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
  adc->CR |= ADC_CR_ADSTART;
  while ((adc->ISR & ADC_ISR_EOC) == 0u)
  {
    if ((HAL_GetTick() - t0) > BOARD_ADC_TIMEOUT_MS)
    {
      return BUS_TIMEOUT;
    }
  }
  *raw = (uint16_t)adc->DR;   /* читання DR скидає EOC */
  return BUS_OK;
}

/* ЛР4: АЦП читають задачі ctrl, cli (cal) і longop (self-test). Одне перетворення (≈ 37 мкс) — без перемикання
   задач, інакше ctrl, витіснивши читача посеред перетворення, переписав би CHSELR */
static bus_status_t adc_read(void *ctx, uint8_t index, uint16_t *raw)
{
  bus_status_t st;
  (void)ctx;

  if (index >= BOARD_LDR_COUNT)
  {
    return BUS_ERROR;
  }
  platform_sys_lock(NULL);
  st = adc_convert(index, raw);
  platform_sys_unlock(NULL);
  return st;
}

static bool adc_enable(void)
{
  ADC_TypeDef *adc = BOARD_ADC;
  uint32_t t0 = HAL_GetTick();

  adc->ISR = ADC_ISR_ADRDY;
  adc->CR |= ADC_CR_ADEN;
  while ((adc->ISR & ADC_ISR_ADRDY) == 0u)
  {
    if ((HAL_GetTick() - t0) > BOARD_ADC_TIMEOUT_MS)
    {
      return false;
    }
  }
  return true;
}

/* Калібрування тією самою процедурою, що HAL_ADCEx_Calibration_Start для C0 (RM0490, «ADC calibration»):
   при ADEN = 0 вісім запусків ADCAL, середнє (CALFACT + 1), запис у CALFACT після ввімкнення. Своя реалізація лише
   тому, що HAL-версія разом з ADC_Disable займає ≈ 0,5 КБ, а flash заповнена на 99 % */
static bool adc_calibrate(void)
{
  ADC_TypeDef *adc = BOARD_ADC;
  uint32_t acc = 0;
  uint32_t t0 = HAL_GetTick();

  /* ADCAL можна ставити лише при ADEN = 0. Після програмного скидання (команда reboot) у Wokwi АЦП лишався
     ввімкненим — калібрування не стартувало і self-test давав ADC FAIL (журнал проблем ЛР3). HAL це робив у
     ADC_Disable, тут — те саме вручну */
  if ((adc->CR & ADC_CR_ADEN) != 0u)
  {
    adc->CR |= ADC_CR_ADDIS;
    while ((adc->CR & ADC_CR_ADEN) != 0u)
    {
      if ((HAL_GetTick() - t0) > BOARD_ADC_TIMEOUT_MS)
      {
        return false;
      }
    }
  }
  for (uint32_t i = 0; i < 8u; i++)
  {
    uint32_t t0 = HAL_GetTick();
    adc->CR |= ADC_CR_ADCAL;
    while ((adc->CR & ADC_CR_ADCAL) != 0u)
    {
      if ((HAL_GetTick() - t0) > BOARD_ADC_TIMEOUT_MS)
      {
        return false;
      }
    }
    acc += (adc->CALFACT & ADC_CALFACT_CALFACT) + 1u;
  }
  if (!adc_enable())
  {
    return false;
  }
  adc->CALFACT = (acc + 4u) / 8u;
  return true;
}

const adc_in_t plat_ldr_adc = {
  .read = adc_read,
  .channels = BOARD_LDR_COUNT,
  .resolution_bits = BOARD_ADC_BITS,
  .vref_mv = BOARD_ADC_VREF_MV,
  .ctx = BOARD_ADC,
};

/* ---------- Час: HAL_GetTick (мс) і TIM14 (мкс) ---------- */

static volatile uint32_t perf_hi = BOARD_PERF_START_HI;   /* старші 16 біт micros(), рахує переповнення TIM14 */
static volatile uint32_t perf_wraps;                      /* переповнення 32-бітного micros() */

/* Обробник з таблиці векторів (слабкий символ у startup). TIM14 налаштовується тут, а не в .ioc: це вимірювальна
   інфраструктура, а не периферія продукту, і повторна генерація CubeMX її не зачепить */
void TIM14_IRQHandler(void)
{
  platform_perf_irq();
}

void platform_perf_irq(void)
{
  if ((BOARD_PERF_TIM->SR & TIM_SR_UIF) != 0u)
  {
    BOARD_PERF_TIM->SR = ~TIM_SR_UIF;
    perf_hi++;
    if ((perf_hi & 0xFFFFu) == 0u)
    {
      perf_wraps++;
    }
  }
}

/* Узгоджене читання двох половин без заборони переривань. Якщо переповнення вже сталося, а обробник ще не виконано
   (виклик з переривання того самого пріоритету), UIF = 1 і CNT малий — старшу половину збільшуємо тут.
   Перші 4 мкс після переповнення чекаємо: у Wokwi CNT обнуляється на кілька тактів раніше, ніж з'являється UIF,
   і без цього одне читання з ~1000 відставало на 65,5 мс (ЛР3, журнал проблем). На залізі очікування — ≤ 4 мкс
   раз на 65,5 мс, і лише якщо виклик потрапив саме в це вікно */
static uint32_t time_micros(void *ctx)
{
  uint32_t hi;
  uint32_t lo;
  (void)ctx;
  do
  {
    hi = perf_hi;
    lo = BOARD_PERF_TIM->CNT;
  } while (hi != perf_hi || (lo < 4u && (BOARD_PERF_TIM->CR1 & TIM_CR1_CEN) != 0u));
  if ((BOARD_PERF_TIM->SR & TIM_SR_UIF) != 0u && lo < 0x8000u)
  {
    hi++;
  }
  return (hi << 16) | lo;
}

/* Лічильник run-time stats FreeRTOS (FreeRTOSConfig.h): той самий годинник TIM14, що й усі вимірювання ЛР3 */
uint32_t rtos_run_time_us(void)
{
  return time_micros(NULL);
}

static uint32_t time_millis(void *ctx)
{
  (void)ctx;
  return HAL_GetTick();
}

static void time_delay(void *ctx, uint32_t ms)
{
  (void)ctx;
  HAL_Delay(ms);
}

const time_src_t plat_time = { .millis = time_millis, .micros = time_micros, .delay_ms = time_delay, .ctx = NULL };

uint32_t platform_timer_wraps(void)
{
  return perf_wraps;
}

/* ---------- GPIO: LED і службові піни (запис у BSRR через HAL_GPIO_WritePin) ---------- */

typedef struct {
  GPIO_TypeDef *port;
  uint16_t pin;
} gpio_ref_t;

static const gpio_ref_t led_ref = { BOARD_LED_PORT, BOARD_LED_PIN };
static const gpio_ref_t prb_ctrl_ref = { BOARD_PRB_CTRL_PORT, BOARD_PRB_CTRL_PIN };
static const gpio_ref_t prb_react_ref = { BOARD_PRB_REACT_PORT, BOARD_PRB_REACT_PIN };
static const gpio_ref_t prb_long_ref = { BOARD_PRB_LONG_PORT, BOARD_PRB_LONG_PIN };

static void gpio_write(void *ctx, bool level)
{
  const gpio_ref_t *g = (const gpio_ref_t *)ctx;
  HAL_GPIO_WritePin(g->port, g->pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

const gpio_out_t plat_led = { .write = gpio_write, .ctx = (void *)&led_ref };
const gpio_out_t plat_prb_ctrl = { .write = gpio_write, .ctx = (void *)&prb_ctrl_ref };
const gpio_out_t plat_prb_react = { .write = gpio_write, .ctx = (void *)&prb_react_ref };
const gpio_out_t plat_prb_long = { .write = gpio_write, .ctx = (void *)&prb_long_ref };

/* ---------- Кнопка (EXTI13 за обома фронтами) ----------
   Переривання бере мітку часу і приймає фронт, лише якщо від попереднього прийнятого минуло >= 50 мс і рівень
   змінився. Прийняті фронти — у черзі для головного циклу. Фронт, «з'їдений» антибрязкотом (імпульс < 50 мс),
   цикл добирає з останнього сирого фронту (button_pop) — у критичній секції, бо ті самі змінні пише переривання. */

#define BTN_FIFO_LEN 8u

typedef struct {
  uint32_t t_us;
  bool pressed;
} btn_edge_t;

static volatile btn_edge_t btn_fifo[BTN_FIFO_LEN];
static volatile uint8_t btn_w;
static volatile uint8_t btn_r;
static volatile bool btn_acc_pressed;
static volatile uint32_t btn_acc_t;
static volatile bool btn_raw_pressed;
static volatile uint32_t btn_raw_t;

static bool button_level(void *ctx)
{
  (void)ctx;
  return HAL_GPIO_ReadPin(BOARD_BUTTON_PORT, BOARD_BUTTON_PIN) == GPIO_PIN_RESET;  /* підтяжка вгору, кнопка на GND */
}

static void button_isr(void)
{
  uint32_t now = time_micros(NULL);
  bool pressed = button_level(NULL);

  btn_raw_t = now;
  btn_raw_pressed = pressed;
  if (pressed != btn_acc_pressed && (now - btn_acc_t) >= BOARD_BUTTON_DEBOUNCE_US)
  {
    uint8_t next = (uint8_t)((btn_w + 1u) % BTN_FIFO_LEN);
    btn_acc_pressed = pressed;
    btn_acc_t = now;
    if (next != btn_r)
    {
      btn_fifo[btn_w].t_us = now;
      btn_fifo[btn_w].pressed = pressed;
      btn_w = next;
    }
  }
  /* ЛР4: будь-який фронт будить задачу btn (і «з'їдений» антибрязкотом — його вона добере за часом) */
  platform_notify_button();
}

/* З EXTI4_15_IRQHandler (Core/Src/stm32c0xx_it.c) на кожен фронт PC13 */
void platform_button_irq(void)
{
  button_isr();
}

static bool button_pop(void *ctx, uint32_t *t_us, bool *pressed)
{
  bool got = false;
  (void)ctx;

  if (btn_r != btn_w)
  {
    *t_us = btn_fifo[btn_r].t_us;
    *pressed = btn_fifo[btn_r].pressed;
    btn_r = (uint8_t)((btn_r + 1u) % BTN_FIFO_LEN);
    return true;
  }
  uint32_t primask = __get_PRIMASK();   /* ЛР4: відновити попередній стан, а не вмикати переривання безумовно. У Wokwi */
  __disable_irq();                      /* PRIMASK не діє (журнал проблем ЛР4) — гонка з EXTI та сама, що в ЛР3 */
  if (btn_raw_pressed != btn_acc_pressed && (time_micros(NULL) - btn_raw_t) >= BOARD_BUTTON_DEBOUNCE_US)
  {
    btn_acc_pressed = btn_raw_pressed;
    btn_acc_t = btn_raw_t;
    *t_us = btn_raw_t;
    *pressed = btn_raw_pressed;
    got = true;
  }
  __set_PRIMASK(primask);
  return got;
}

const button_src_t plat_button = { .pop_edge = button_pop, .is_pressed = button_level, .ctx = NULL };

/* ---------- Консоль (USART2): передача блокуюча (HAL), прийом за перериванням RXNE у кільцевий буфер ----------
   Прийом без HAL_UART_Receive_IT: HAL_UART_IRQHandler + RxISR-функції займають ~3 КБ із 32 КБ флешу.
   Для кожного прийнятого CR/LF переривання запам'ятовує момент прийому — від нього рахується затримка CLI. */

#define RX_BUF_SIZE 64u
#define EOL_FIFO_LEN 16u
static volatile uint8_t rx_buf[RX_BUF_SIZE];
static volatile uint8_t rx_head;
static volatile uint8_t rx_tail;
static volatile uint32_t eol_t[EOL_FIFO_LEN];
static volatile uint8_t eol_w;
static volatile uint8_t eol_r;
static volatile uint32_t rx_drop;

void platform_console_irq(void)
{
  USART_TypeDef *uart = BOARD_CONSOLE_UART;
  uint32_t isr = uart->ISR;

  if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0u)
  {
    if ((isr & USART_ISR_ORE) != 0u)
    {
      rx_drop++;   /* апаратне переповнення: попередній байт не встигли забрати з RDR */
    }
    uart->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
  }
  if ((isr & USART_ISR_RXNE_RXFNE) != 0u)
  {
    uint8_t c = (uint8_t)uart->RDR;  /* читання RDR скидає RXNE */
    uint8_t next = (uint8_t)((rx_head + 1u) % RX_BUF_SIZE);
    bool eol = (c == '\r' || c == '\n');
    uint8_t eol_next = (uint8_t)((eol_w + 1u) % EOL_FIFO_LEN);

    if (next == rx_tail || (eol && eol_next == eol_r))
    {
      rx_drop++;   /* кільцевий буфер повний: головний цикл не встигає забирати символи */
      return;
    }
    rx_buf[rx_head] = c;
    rx_head = next;
    if (eol)
    {
      eol_t[eol_w] = time_micros(NULL);
      eol_w = eol_next;
    }
    platform_notify_console();   /* ЛР4: задача cli спить, доки немає байтів */
  }
}

/* Блокувальна передача, як HAL_UART_Transmit: байт у TDR, щойно звільнився; повернення — коли останній байт
   вийшов з передавача (TC). 10 біт на байт при 115200 Бод = 86,8 мкс/байт */
static void console_write(void *ctx, const char *buf, size_t len)
{
  USART_TypeDef *uart = BOARD_CONSOLE_UART;
  (void)ctx;
  while (len-- > 0u)
  {
    while ((uart->ISR & USART_ISR_TXE_TXFNF) == 0u)
    {
    }
    uart->TDR = (uint8_t)*buf++;
  }
  while ((uart->ISR & USART_ISR_TC) == 0u)
  {
  }
}

static int console_read_char(void *ctx)
{
  (void)ctx;
  if (rx_tail == rx_head)
  {
    return -1;
  }
  uint8_t c = rx_buf[rx_tail];
  rx_tail = (uint8_t)((rx_tail + 1u) % RX_BUF_SIZE);
  return c;
}

static bool console_pop_eol(void *ctx, uint32_t *t_us)
{
  (void)ctx;
  if (eol_r == eol_w)
  {
    return false;
  }
  *t_us = eol_t[eol_r];
  eol_r = (uint8_t)((eol_r + 1u) % EOL_FIFO_LEN);
  return true;
}

static uint32_t console_rx_dropped(void *ctx)
{
  (void)ctx;
  return rx_drop;
}

const console_t plat_console = { .write = console_write, .lock = platform_console_lock,
                                 .unlock = platform_console_unlock, .read_char = console_read_char,
                                 .pop_eol = console_pop_eol, .rx_dropped = console_rx_dropped, .ctx = NULL };

/* ---------- Ініціалізація ---------- */

void platform_init(void)
{
  HAL_GPIO_WritePin(BOARD_PRB_CTRL_PORT, BOARD_PRB_CTRL_PIN, GPIO_PIN_RESET);
  /* TIM14: PSC = 47 -> 1 МГц, ARR = 0xFFFF, переривання переповнення з найвищим пріоритетом */
  __HAL_RCC_TIM14_CLK_ENABLE();
  BOARD_PERF_TIM->PSC = 47u;
  BOARD_PERF_TIM->ARR = 0xFFFFu;
  BOARD_PERF_TIM->EGR = TIM_EGR_UG;
  BOARD_PERF_TIM->SR = 0;
  BOARD_PERF_TIM->DIER = TIM_DIER_UIE;
  NVIC_SetPriority(TIM14_IRQn, 0);
  NVIC_EnableIRQ(TIM14_IRQn);
  BOARD_PERF_TIM->CR1 = TIM_CR1_CEN;
  platform_stim_init();
  adc_calibrated = adc_calibrate();   /* АЦП лишається ввімкненим */
  /* ШІМ серво: виходи CH1/CH2 і лічильник (замість HAL_TIM_PWM_Start, ЛР4) */
  BOARD_SERVO_TIM->CCER |= TIM_CCER_CC1E | TIM_CCER_CC2E;
  BOARD_SERVO_TIM->CR1 |= TIM_CR1_CEN;
  BOARD_CONSOLE_UART->CR1 |= USART_CR1_RXNEIE_RXFNEIE;   /* переривання прийому */
}

bool platform_adc_calibrated(void)
{
  return adc_calibrated;
}
