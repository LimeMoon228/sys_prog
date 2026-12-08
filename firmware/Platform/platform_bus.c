/* I2C1 на регістрах (SPI1 обслуговує готовий драйвер SD: Middlewares/Third_Party/sd_spi_kiwih) */

#include "board.h"
#include "platform.h"

/* ---------- I2C1 ----------
   HAL використовується лише для ініціалізації (MX_I2C1_Init). Передачі — власні, на регістрах, бо
   HAL-функції передач не працюють з моделлю I2C у Wokwi для STM32C0 (перевірено логічним аналізатором,
   docs/captures/analysis.md):
     1) HAL_I2C_Master_Transmit кладе перший байт у TXDR ще до START, а модель після запису в TXDR
        інколи лишає TXIS = 1 при TXE = 0 — HAL пише наступний байт поверх і байти губляться;
     2) Mem_Read/Mem_Write чекають прапорці TCR/TC (режими RELOAD/SOFTEND) і повторний START —
        модель повторний START не виконує, передача зависає з SCL = 0.
   Тут: лише режим AUTOEND, байт пишеться в TXDR, коли TXIS = 1 і TXE = 1 (на реальному кристалі TXIS
   завжди означає й TXE, тож умова рівнозначна), читання регістру — через STOP + новий START
   (BOARD_I2C_USE_RESTART = 1 вмикає класичний повторний START для реальної плати). */

static void i2c_recover(I2C_TypeDef *i2c)
{
  /* Програмний скид (PE = 0 щонайменше на 3 такти APB) звільняє SCL/SDA після зависання посеред кадру */
  i2c->CR1 &= ~I2C_CR1_PE;
  for (volatile uint32_t i = 0; i < 8u; i++)
  {
  }
  i2c->CR1 |= I2C_CR1_PE;
}

/* Чекає, доки в ISR будуть усі біти flags; NACK і помилки шини перериваюють очікування */
static bus_status_t i2c_wait(I2C_TypeDef *i2c, uint32_t flags, uint32_t t0)
{
  for (;;)
  {
    uint32_t isr = i2c->ISR;
    if ((isr & flags) == flags)
    {
      return BUS_OK;
    }
    if ((isr & I2C_ISR_NACKF) != 0u)
    {
      return BUS_NACK;
    }
    if ((isr & (I2C_ISR_BERR | I2C_ISR_ARLO)) != 0u)
    {
      return BUS_ERROR;
    }
    if ((HAL_GetTick() - t0) > BOARD_I2C_TIMEOUT_MS)
    {
      return BUS_TIMEOUT;
    }
  }
}

static bus_status_t i2c_begin(I2C_TypeDef *i2c, uint32_t t0)
{
  while ((i2c->ISR & I2C_ISR_BUSY) != 0u)
  {
    if ((HAL_GetTick() - t0) > BOARD_I2C_TIMEOUT_MS)
    {
      i2c_recover(i2c);
      return BUS_TIMEOUT;
    }
  }
  i2c->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
  return BUS_OK;
}

static void i2c_start(I2C_TypeDef *i2c, uint8_t addr7, size_t n, bool read, bool autoend)
{
  i2c->CR2 = ((uint32_t)addr7 << 1) | ((uint32_t)n << I2C_CR2_NBYTES_Pos) | (read ? I2C_CR2_RD_WRN : 0u) |
             (autoend ? I2C_CR2_AUTOEND : 0u) | I2C_CR2_START;
}

/* STOPF і NACKF можуть з'явитися одночасно (NACK на адресі при NBYTES = 0), тож NACKF перевіряється
   після STOPF, а не замість нього */
static bus_status_t i2c_wait_stop(I2C_TypeDef *i2c, uint32_t t0)
{
  while ((i2c->ISR & I2C_ISR_STOPF) == 0u)
  {
    if ((HAL_GetTick() - t0) > BOARD_I2C_TIMEOUT_MS)
    {
      return BUS_TIMEOUT;
    }
  }
  return ((i2c->ISR & I2C_ISR_NACKF) != 0u) ? BUS_NACK : BUS_OK;
}

/* Після NACK кристал сам формує STOP; чекаємо його, а після таймауту чи помилки скидаємо модуль.
   CR2 обнуляється: наступний START має бути переходом 0 -> 1 (модель Wokwi реагує лише на нього) */
static bus_status_t i2c_finish(I2C_TypeDef *i2c, bus_status_t st, uint32_t t0)
{
  if (st == BUS_OK || st == BUS_NACK)
  {
    bus_status_t stop = i2c_wait_stop(i2c, t0);
    if (stop == BUS_TIMEOUT || st == BUS_OK)
    {
      st = stop;
    }
  }
  if (st == BUS_TIMEOUT || st == BUS_ERROR)
  {
    i2c_recover(i2c);
  }
  i2c->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF;
  i2c->CR2 = 0;
  return st;
}

static bus_status_t i2c_send(I2C_TypeDef *i2c, const uint8_t *d, size_t n, uint32_t t0)
{
  bus_status_t st = BUS_OK;
  for (size_t i = 0; i < n && st == BUS_OK; i++)
  {
    st = i2c_wait(i2c, I2C_ISR_TXIS | I2C_ISR_TXE, t0);
    if (st == BUS_OK)
    {
      i2c->TXDR = d[i];
    }
  }
  return st;
}

static bus_status_t i2c_recv(I2C_TypeDef *i2c, uint8_t *d, size_t n, uint32_t t0)
{
  bus_status_t st = BUS_OK;
  for (size_t i = 0; i < n && st == BUS_OK; i++)
  {
    st = i2c_wait(i2c, I2C_ISR_RXNE, t0);
    if (st == BUS_OK)
    {
      d[i] = (uint8_t)i2c->RXDR;
    }
  }
  return st;
}

/* START, адреса+W, STOP (NBYTES = 0): ACK -> BUS_OK, NACK -> BUS_NACK */
static bus_status_t i2c_probe(void *ctx, uint8_t addr7)
{
  I2C_TypeDef *i2c = ((I2C_HandleTypeDef *)ctx)->Instance;
  uint32_t t0 = HAL_GetTick();
  bus_status_t st = i2c_begin(i2c, t0);

  if (st != BUS_OK)
  {
    return st;
  }
  i2c_start(i2c, addr7, 0, false, true);
  return i2c_finish(i2c, BUS_OK, t0);
}

static bus_status_t i2c_write(void *ctx, uint8_t addr7, const uint8_t *data, size_t len)
{
  I2C_TypeDef *i2c = ((I2C_HandleTypeDef *)ctx)->Instance;
  uint32_t t0 = HAL_GetTick();
  bus_status_t st = (len <= BOARD_I2C_MAX_XFER) ? i2c_begin(i2c, t0) : BUS_ERROR;

  if (st != BUS_OK)
  {
    return st;
  }
  i2c_start(i2c, addr7, len, false, true);
  return i2c_finish(i2c, i2c_send(i2c, data, len, t0), t0);
}

static bus_status_t i2c_write_read(void *ctx, uint8_t addr7, const uint8_t *wr, size_t wr_len,
                                   uint8_t *rd, size_t rd_len)
{
  I2C_TypeDef *i2c = ((I2C_HandleTypeDef *)ctx)->Instance;
  uint32_t t0 = HAL_GetTick();
  bus_status_t st = (wr_len <= BOARD_I2C_MAX_XFER && rd_len <= BOARD_I2C_MAX_XFER) ? i2c_begin(i2c, t0) : BUS_ERROR;

  if (st != BUS_OK)
  {
    return st;
  }
#if BOARD_I2C_USE_RESTART
  /* S, адреса+W, регістр, Sr, адреса+R, дані, P — як у документації MPU-6050 */
  i2c_start(i2c, addr7, wr_len, false, false);
  st = i2c_send(i2c, wr, wr_len, t0);
  if (st == BUS_OK)
  {
    st = i2c_wait(i2c, I2C_ISR_TC, t0);
  }
  if (st != BUS_OK)
  {
    return i2c_finish(i2c, st, t0);
  }
#else
  /* S, адреса+W, регістр, P, S, адреса+R, дані, P: покажчик регістру MPU-6050 після STOP
     зберігається; модель Wokwi повторний START не підтримує */
  i2c_start(i2c, addr7, wr_len, false, true);
  st = i2c_finish(i2c, i2c_send(i2c, wr, wr_len, t0), t0);
  if (st == BUS_OK)
  {
    st = i2c_begin(i2c, t0);
  }
  if (st != BUS_OK)
  {
    return st;
  }
#endif
  i2c_start(i2c, addr7, rd_len, true, true);
  return i2c_finish(i2c, i2c_recv(i2c, rd, rd_len, t0), t0);
}

const i2c_bus_t plat_i2c1 = {
  .probe = i2c_probe,
  .write = i2c_write,
  .write_read = i2c_write_read,
  .ctx = BOARD_I2C,
};
