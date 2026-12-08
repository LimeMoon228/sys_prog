/* ШІМ, АЦП, час, GPIO, кнопка, консоль і ініціалізація платформи поверх HAL */

#include "board.h"
#include "platform.h"

/* ---------- ШІМ (TIM3, 1 тік = 1 мкс) ---------- */

static bus_status_t pwm_set(void *ctx, uint32_t pulse_us)
{
  __HAL_TIM_SET_COMPARE(BOARD_SERVO_TIM, (uint32_t)(uintptr_t)ctx, pulse_us);
  return BUS_OK;
}

static uint32_t pwm_get(void *ctx)
{
  return __HAL_TIM_GET_COMPARE(BOARD_SERVO_TIM, (uint32_t)(uintptr_t)ctx);
}

const pwm_out_t plat_servo_az = { .set_pulse_us = pwm_set, .get_pulse_us = pwm_get,
                                  .ctx = (void *)(uintptr_t)BOARD_SERVO_AZ_CHANNEL };
const pwm_out_t plat_servo_el = { .set_pulse_us = pwm_set, .get_pulse_us = pwm_get,
                                  .ctx = (void *)(uintptr_t)BOARD_SERVO_EL_CHANNEL };

/* ---------- АЦП ---------- */

static const uint32_t ldr_channels[BOARD_LDR_COUNT] = BOARD_LDR_CHANNELS;
static bool adc_calibrated;

/* Sequencer «not fully configurable»: у CHSELR лишаємо один канал — одне перетворення = один датчик.
   Інші режими Wokwi не симулює (ЛР1, проблеми 3–4); на залізі цей спосіб теж коректний. */
static HAL_StatusTypeDef adc_select_only(uint32_t channel)
{
  ADC_ChannelConfTypeDef cfg = { 0 };
  for (uint32_t i = 0; i < BOARD_LDR_COUNT; i++)
  {
    cfg.Channel = ldr_channels[i];
    cfg.Rank = (ldr_channels[i] == channel) ? ADC_RANK_CHANNEL_NUMBER : ADC_RANK_NONE;
    cfg.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;
    if (HAL_ADC_ConfigChannel(BOARD_ADC, &cfg) != HAL_OK)
    {
      return HAL_ERROR;
    }
  }
  return HAL_OK;
}

static bus_status_t adc_read(void *ctx, uint8_t index, uint16_t *raw)
{
  (void)ctx;
  HAL_StatusTypeDef st;

  if (index >= BOARD_LDR_COUNT)
  {
    return BUS_ERROR;
  }
  st = adc_select_only(ldr_channels[index]);
  if (st == HAL_OK)
  {
    st = HAL_ADC_Start(BOARD_ADC);
  }
  if (st == HAL_OK)
  {
    st = HAL_ADC_PollForConversion(BOARD_ADC, BOARD_ADC_TIMEOUT_MS);
  }
  if (st == HAL_OK)
  {
    *raw = (uint16_t)HAL_ADC_GetValue(BOARD_ADC);
  }
  (void)HAL_ADC_Stop(BOARD_ADC);
  if (st == HAL_OK)
  {
    return BUS_OK;
  }
  return (st == HAL_TIMEOUT) ? BUS_TIMEOUT : BUS_ERROR;
}

const adc_in_t plat_ldr_adc = {
  .read = adc_read,
  .channels = BOARD_LDR_COUNT,
  .resolution_bits = BOARD_ADC_BITS,
  .vref_mv = BOARD_ADC_VREF_MV,
  .ctx = BOARD_ADC,
};

/* ---------- Час ---------- */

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

const time_src_t plat_time = { .millis = time_millis, .delay_ms = time_delay, .ctx = NULL };

/* ---------- GPIO ---------- */

typedef struct {
  GPIO_TypeDef *port;
  uint16_t pin;
} gpio_ref_t;

static const gpio_ref_t led_ref = { BOARD_LED_PORT, BOARD_LED_PIN };
static const gpio_ref_t dbg_ref = { BOARD_DBG_ADC_PORT, BOARD_DBG_ADC_PIN };

static void gpio_write(void *ctx, bool level)
{
  const gpio_ref_t *g = (const gpio_ref_t *)ctx;
  HAL_GPIO_WritePin(g->port, g->pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

const gpio_out_t plat_led = { .write = gpio_write, .ctx = (void *)&led_ref };
const gpio_out_t plat_dbg_adc = { .write = gpio_write, .ctx = (void *)&dbg_ref };

/* ---------- Кнопка (EXTI13) ---------- */

static volatile bool button_event;
static volatile uint32_t button_last_ms;

void HAL_GPIO_EXTI_Falling_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == BOARD_BUTTON_PIN)
  {
    uint32_t now = HAL_GetTick();
    if ((now - button_last_ms) >= BOARD_BUTTON_DEBOUNCE_MS)
    {
      button_last_ms = now;
      button_event = true;
    }
  }
}

static bool button_take(void *ctx)
{
  (void)ctx;
  if (!button_event)
  {
    return false;
  }
  button_event = false;
  return true;
}

const event_src_t plat_button = { .take = button_take, .ctx = NULL };

/* ---------- Консоль (USART2): передача блокуюча (HAL), прийом за перериванням RXNE у кільцевий буфер ----------
   Прийом без HAL_UART_Receive_IT: HAL_UART_IRQHandler + RxISR-функції займають ~3 КБ із 32 КБ флешу,
   а для консолі потрібне лише «прочитати RDR і скинути прапорці помилок». */

#define RX_BUF_SIZE 64u
static volatile uint8_t rx_buf[RX_BUF_SIZE];
static volatile uint8_t rx_head;
static volatile uint8_t rx_tail;

void platform_console_irq(void)
{
  USART_TypeDef *uart = BOARD_CONSOLE_UART->Instance;
  uint32_t isr = uart->ISR;

  if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0u)
  {
    uart->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
  }
  if ((isr & USART_ISR_RXNE_RXFNE) != 0u)
  {
    uint8_t c = (uint8_t)uart->RDR;  /* читання RDR скидає RXNE */
    uint8_t next = (uint8_t)((rx_head + 1u) % RX_BUF_SIZE);
    if (next != rx_tail)
    {
      rx_buf[rx_head] = c;
      rx_head = next;
    }
  }
}

static void console_write(void *ctx, const char *buf, size_t len)
{
  (void)ctx;
  (void)HAL_UART_Transmit(BOARD_CONSOLE_UART, (const uint8_t *)buf, (uint16_t)len, HAL_MAX_DELAY);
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

const console_t plat_console = { .write = console_write, .read_char = console_read_char, .ctx = NULL };

/* ---------- Ініціалізація ---------- */

void platform_init(void)
{
  HAL_GPIO_WritePin(BOARD_DBG_ADC_PORT, BOARD_DBG_ADC_PIN, GPIO_PIN_RESET);
  adc_calibrated = (HAL_ADCEx_Calibration_Start(BOARD_ADC) == HAL_OK);
  (void)HAL_TIM_PWM_Start(BOARD_SERVO_TIM, BOARD_SERVO_AZ_CHANNEL);
  (void)HAL_TIM_PWM_Start(BOARD_SERVO_TIM, BOARD_SERVO_EL_CHANNEL);
  __HAL_UART_ENABLE_IT(BOARD_CONSOLE_UART, UART_IT_RXNE);
}

bool platform_adc_calibrated(void)
{
  return adc_calibrated;
}
