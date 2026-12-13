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
   ЛР4: таймаут 20 мс рахується від останнього прогресу (байт, STOP), а не від початку транзакції, і після нього
   прапорець перевіряється ще раз: задачу з транзакцією може витіснити довше, ніж таймаут, і без цього вона
   отримала б хибний TIMEOUT, хоча пристрій давно відповів.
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
      /* ЛР4: задачу могли витіснити довше, ніж таймаут, а пристрій тим часом відповів — перевірити ще раз */
      return ((i2c->ISR & flags) == flags) ? BUS_OK : BUS_TIMEOUT;
    }
  }
}

static bus_status_t i2c_begin(I2C_TypeDef *i2c, uint32_t t0)
{
  while ((i2c->ISR & I2C_ISR_BUSY) != 0u)
  {
    if ((HAL_GetTick() - t0) > BOARD_I2C_TIMEOUT_MS && (i2c->ISR & I2C_ISR_BUSY) != 0u)
    {
      i2c_recover(i2c);
      return BUS_TIMEOUT;
    }
  }
  /* ЛР4: TXDR має бути порожнім. Якщо задачу з передачею витіснили довше, ніж триває байт, модель Wokwi не тримає
     SCL (реальний кристал розтягнув би такт) і завершує кадр без нашого байта — він лишається в TXDR (TXE = 0) і пішов
     би першим байтом наступної транзакції (MPU-6050 отримував би не той номер регістру). Скид модуля очищує TXDR */
  if ((i2c->ISR & I2C_ISR_TXE) == 0u)
  {
    i2c_recover(i2c);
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
    if ((HAL_GetTick() - t0) > BOARD_I2C_TIMEOUT_MS && (i2c->ISR & I2C_ISR_STOPF) == 0u)
    {
      return BUS_TIMEOUT;
    }
  }
  return ((i2c->ISR & I2C_ISR_NACKF) != 0u) ? BUS_NACK : BUS_OK;
}

/* Після NACK кристал сам формує STOP; чекаємо його, а після таймауту чи помилки скидаємо модуль.
   CR2 обнуляється: наступний START має бути переходом 0 -> 1 (модель Wokwi реагує лише на нього) */
static bus_status_t i2c_finish(I2C_TypeDef *i2c, bus_status_t st)
{
  if (st == BUS_OK || st == BUS_NACK)
  {
    bus_status_t stop = i2c_wait_stop(i2c, HAL_GetTick());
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

static bus_status_t i2c_send(I2C_TypeDef *i2c, const uint8_t *d, size_t n)
{
  bus_status_t st = BUS_OK;
  for (size_t i = 0; i < n && st == BUS_OK; i++)
  {
    st = i2c_wait(i2c, I2C_ISR_TXIS | I2C_ISR_TXE, HAL_GetTick());   /* таймаут — без прогресу, а не на всю передачу */
    if (st == BUS_OK)
    {
      i2c->TXDR = d[i];
    }
  }
  return st;
}

static bus_status_t i2c_recv(I2C_TypeDef *i2c, uint8_t *d, size_t n)
{
  bus_status_t st = BUS_OK;
  for (size_t i = 0; i < n && st == BUS_OK; i++)
  {
    st = i2c_wait(i2c, I2C_ISR_RXNE, HAL_GetTick());
    if (st == BUS_OK)
    {
      d[i] = (uint8_t)i2c->RXDR;
    }
  }
  return st;
}

/* START, адреса+W, STOP (NBYTES = 0): ACK -> BUS_OK, NACK -> BUS_NACK */
static bus_status_t probe_raw(I2C_TypeDef *i2c, uint8_t addr7)
{
  uint32_t t0 = HAL_GetTick();
  bus_status_t st = i2c_begin(i2c, t0);

  if (st != BUS_OK)
  {
    return st;
  }
  i2c_start(i2c, addr7, 0, false, true);
  return i2c_finish(i2c, BUS_OK);
}

static bus_status_t i2c_probe(void *ctx, uint8_t addr7)
{
  bus_status_t st;
  platform_i2c_lock();
  st = probe_raw((I2C_TypeDef *)ctx, addr7);
  platform_i2c_unlock();
  return st;
}

static bus_status_t write_raw(I2C_TypeDef *i2c, uint8_t addr7, const uint8_t *data, size_t len)
{
  uint32_t t0 = HAL_GetTick();
  bus_status_t st = (len <= BOARD_I2C_MAX_XFER) ? i2c_begin(i2c, t0) : BUS_ERROR;

  if (st != BUS_OK)
  {
    return st;
  }
  i2c_start(i2c, addr7, len, false, true);
  return i2c_finish(i2c, i2c_send(i2c, data, len));
}

static bus_status_t write_read_raw(I2C_TypeDef *i2c, uint8_t addr7, const uint8_t *wr, size_t wr_len,
                                   uint8_t *rd, size_t rd_len)
{
  uint32_t t0 = HAL_GetTick();
  bus_status_t st = (wr_len <= BOARD_I2C_MAX_XFER && rd_len <= BOARD_I2C_MAX_XFER) ? i2c_begin(i2c, t0) : BUS_ERROR;

  if (st != BUS_OK)
  {
    return st;
  }
#if BOARD_I2C_USE_RESTART
  /* S, адреса+W, регістр, Sr, адреса+R, дані, P — як у документації MPU-6050 */
  i2c_start(i2c, addr7, wr_len, false, false);
  st = i2c_send(i2c, wr, wr_len);
  if (st == BUS_OK)
  {
    st = i2c_wait(i2c, I2C_ISR_TC, HAL_GetTick());
  }
  if (st != BUS_OK)
  {
    return i2c_finish(i2c, st);
  }
#else
  /* S, адреса+W, регістр, P, S, адреса+R, дані, P: покажчик регістру MPU-6050 після STOP
     зберігається; модель Wokwi повторний START не підтримує */
  i2c_start(i2c, addr7, wr_len, false, true);
  st = i2c_finish(i2c, i2c_send(i2c, wr, wr_len));
  if (st == BUS_OK)
  {
    st = i2c_begin(i2c, HAL_GetTick());
  }
  if (st != BUS_OK)
  {
    return st;
  }
#endif
  i2c_start(i2c, addr7, rd_len, true, true);
  return i2c_finish(i2c, i2c_recv(i2c, rd, rd_len));
}

/* ЛР4: шину ділять задачі oled і imu — кожна транзакція під м'ютексом шини (platform_rtos.c) */
static bus_status_t i2c_write(void *ctx, uint8_t addr7, const uint8_t *data, size_t len)
{
  bus_status_t st;
  platform_i2c_lock();
  st = write_raw((I2C_TypeDef *)ctx, addr7, data, len);
  platform_i2c_unlock();
  return st;
}

static bus_status_t i2c_write_read(void *ctx, uint8_t addr7, const uint8_t *wr, size_t wr_len,
                                   uint8_t *rd, size_t rd_len)
{
  bus_status_t st;
  platform_i2c_lock();
  /* ЛР4: читання (MPU-6050, 14 Б ≈ 1,5 мс) без витіснення іншими задачами — планувальник призупинено, переривання
     працюють. Модель I2C у Wokwi не розтягує SCL: якщо задачу витіснили довше, ніж триває байт (~90 мкс), байт
     у RXDR губиться і транзакція закінчується TIMEOUT — датчик вимикався на 5 с (S2, журнал проблем ЛР4). На реальному
     кристалі I2C розтягнув би такт; тут ціна — затримка задач вищого пріоритету до тривалості читання */
  platform_sys_lock(NULL);
  st = write_read_raw((I2C_TypeDef *)ctx, addr7, wr, wr_len, rd, rd_len);
  platform_sys_unlock(NULL);
  platform_i2c_unlock();
  return st;
}

static void i2c_lock(void *ctx)
{
  (void)ctx;
  platform_i2c_lock();
}

static void i2c_unlock(void *ctx)
{
  (void)ctx;
  platform_i2c_unlock();
}

const i2c_bus_t plat_i2c1 = {
  .probe = i2c_probe,
  .write = i2c_write,
  .write_read = i2c_write_read,
  .lock = i2c_lock,
  .unlock = i2c_unlock,
  .ctx = BOARD_I2C,
};
