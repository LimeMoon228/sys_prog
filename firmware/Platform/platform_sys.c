/* Системні сервіси: вимірювання пам'яті (stack painting, лічильник heap у _sbrk), перезапуск,
   генератор тестових натискань кнопки на TIM16 (стенд форми B) */

#include <errno.h>
#include <stddef.h>
#include "board.h"
#include "platform.h"

/* ---------- Пам'ять ----------
   Символи лінкер-скрипта CubeMX: end — кінець .bss (початок heap), _estack — вершина стека (кінець RAM),
   _Min_Heap_Size — абсолютний символ, його адреса дорівнює розміру резерву heap. */
extern uint8_t end;
extern uint8_t _estack;
extern uint8_t _Min_Heap_Size;

#define STACK_PATTERN 0xDEADBEEFu

static uint8_t *heap_top;
static uint32_t heap_bytes;

/* Власний _sbrk замість libnosys: те саме, плюс рахує видані байти. newlib-nano викликає його з malloc.
   used: з -flto посилання з бібліотеки newlib не видно оптимізатору, без атрибута функцію буде викинуто */
__attribute__((used)) void *_sbrk(ptrdiff_t incr)
{
  uint8_t *prev;

  if (heap_top == NULL)
  {
    heap_top = &end;
  }
  if (heap_top + incr > &end + (uint32_t)(uintptr_t)&_Min_Heap_Size)
  {
    errno = ENOMEM;
    return (void *)-1;
  }
  prev = heap_top;
  heap_top += incr;
  heap_bytes += (uint32_t)incr;
  return prev;
}

/* Уся вільна RAM між кінцем .bss і поточним SP (крім 64 Б під поточним кадром) заповнюється шаблоном */
void platform_stack_paint(void)
{
  uint32_t *p = (uint32_t *)(void *)&end;
  uint32_t *sp = (uint32_t *)__get_MSP();

  while (p < sp - 16)
  {
    *p++ = STACK_PATTERN;
  }
}

static uint32_t sys_stack_used(void *ctx)
{
  /* шукаємо знизу (над зайнятою частиною heap) першу зіпсовану комірку */
  uint32_t *p = (uint32_t *)(void *)(&end + ((heap_bytes + 3u) & ~3u));
  (void)ctx;
  while (p < (uint32_t *)(void *)&_estack && *p == STACK_PATTERN)
  {
    p++;
  }
  return (uint32_t)(&_estack - (uint8_t *)p);
}

static uint32_t sys_stack_size(void *ctx)
{
  (void)ctx;
  return (uint32_t)(&_estack - &end) - heap_bytes;
}

static uint32_t sys_heap_used(void *ctx)
{
  (void)ctx;
  return heap_bytes;
}

static uint32_t sys_timer_wraps(void *ctx)
{
  (void)ctx;
  return platform_timer_wraps();
}

static void sys_reset(void *ctx)
{
  (void)ctx;
  HAL_Delay(5);   /* дати UART дописати відповідь */
  NVIC_SystemReset();
}

const sys_t plat_sys = { .stack_used = sys_stack_used, .stack_size = sys_stack_size, .heap_used = sys_heap_used,
                         .timer_wraps = sys_timer_wraps, .reset = sys_reset, .ctx = NULL };

/* ---------- Генератор натискань (TIM16, 1 тік = 1 мс) ----------
   Переривання по черзі «натискає» (PB2 — вихід 0) і «відпускає» (PB2 — вхід, лінію тримає підтяжка PC13) кнопку.
   Паузи між натисканнями — псевдовипадкові (xorshift32), тож момент події не пов'язаний з фазою головного циклу,
   а послідовність повторюється з тим самим seed (потрібно для базової лінії ЛР4). */

static volatile uint16_t stim_left;
static volatile bool stim_pressing;
static uint16_t stim_press_ms;
static uint16_t stim_gap_min;
static uint16_t stim_gap_span;
static uint32_t stim_rng;

static uint32_t xorshift32(void)
{
  stim_rng ^= stim_rng << 13;
  stim_rng ^= stim_rng >> 17;
  stim_rng ^= stim_rng << 5;
  return stim_rng;
}

static void stim_pin(bool press)
{
  uint32_t shift = BOARD_STIM_PIN_NUM * 2u;
  if (press)
  {
    BOARD_STIM_PORT->BRR = 1uL << BOARD_STIM_PIN_NUM;                                          /* ODR = 0 */
    BOARD_STIM_PORT->MODER = (BOARD_STIM_PORT->MODER & ~(3uL << shift)) | (1uL << shift);      /* вихід */
  }
  else
  {
    BOARD_STIM_PORT->MODER &= ~(3uL << shift);                                                 /* вхід */
  }
}

static uint16_t stim_gap(void)
{
  return (uint16_t)(stim_gap_min + xorshift32() % stim_gap_span);
}

void TIM16_IRQHandler(void)
{
  platform_stim_irq();
}

/* TIM16: PSC = 47999 -> 1 кГц; запускається командою stim */
void platform_stim_init(void)
{
  __HAL_RCC_TIM16_CLK_ENABLE();
  BOARD_STIM_TIM->PSC = 47999u;
  BOARD_STIM_TIM->ARR = 999u;
  BOARD_STIM_TIM->EGR = TIM_EGR_UG;
  BOARD_STIM_TIM->SR = 0;
  NVIC_SetPriority(TIM16_IRQn, 1);
  NVIC_EnableIRQ(TIM16_IRQn);
}

void platform_stim_irq(void)
{
  if ((BOARD_STIM_TIM->SR & TIM_SR_UIF) == 0u)
  {
    return;
  }
  BOARD_STIM_TIM->SR = ~TIM_SR_UIF;
  if (!stim_pressing)
  {
    stim_pin(true);
    stim_pressing = true;
    BOARD_STIM_TIM->ARR = (uint32_t)stim_press_ms - 1u;
    return;
  }
  stim_pin(false);
  stim_pressing = false;
  if (stim_left > 0u)
  {
    stim_left--;
  }
  if (stim_left == 0u)
  {
    BOARD_STIM_TIM->CR1 &= ~TIM_CR1_CEN;
    return;
  }
  BOARD_STIM_TIM->ARR = (uint32_t)stim_gap() - 1u;
}

static void stim_start(void *ctx, uint16_t count, uint16_t press_ms, uint16_t gap_min_ms, uint16_t gap_max_ms,
                       uint32_t seed)
{
  (void)ctx;
  BOARD_STIM_TIM->CR1 &= ~TIM_CR1_CEN;
  BOARD_STIM_TIM->DIER &= ~TIM_DIER_UIE;
  stim_pin(false);
  stim_pressing = false;
  stim_left = count;
  if (count == 0u)
  {
    return;
  }
  stim_press_ms = press_ms;
  stim_gap_min = gap_min_ms;
  stim_gap_span = (uint16_t)((gap_max_ms > gap_min_ms) ? gap_max_ms - gap_min_ms + 1u : 1u);
  stim_rng = (seed == 0u) ? 1u : seed;
  BOARD_STIM_TIM->CNT = 0;
  BOARD_STIM_TIM->ARR = (uint32_t)stim_gap() - 1u;
  BOARD_STIM_TIM->SR = 0;
  BOARD_STIM_TIM->DIER |= TIM_DIER_UIE;
  BOARD_STIM_TIM->CR1 |= TIM_CR1_CEN;
}

static uint16_t stim_remaining(void *ctx)
{
  (void)ctx;
  return stim_left;
}

const stim_t plat_stim = { .start = stim_start, .remaining = stim_remaining, .ctx = NULL };
