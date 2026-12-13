/* SPI1 для готового драйвера microSD (Middlewares/Third_Party/sd_spi_kiwih) без stm32c0xx_hal_spi.c (ЛР4).
   Драйвер викликає лише HAL_SPI_TransmitReceive і HAL_SPI_Transmit; тут вони з тими самими прототипами й тією
   самою послідовністю, що в HAL: байт у DR, коли TXE; байт з DR, коли RXNE; наприкінці — дочекатися BSY = 0.
   HAL-модуль SPI з усіма режимами (DMA, переривання, CRC, 16 біт) займав ≈ 1,6 КБ flash — це місце потрібне ядру
   FreeRTOS. Драйвер SD не змінено. Ініціалізація SPI1 — MX_SPI1_Init (Core/Src/main.c). */

#include <stdbool.h>
#include "main.h"

/* ЛР4: тайм-аут — від початку цього очікування, а не всієї передачі. Драйвер SD дає 50 мс на кожен байт xchg_spi;
   якщо задачу витіснили довше (у S3 — задача cli на потоці з 20 команд), очікування RXNE одразу після запису байта
   «спливало» до його прийому, драйвер брав старе значення, а прийнятий байт лишався у FIFO — далі всі байти зсувались
   на один: хвіст сектора з поганою CRC у дампі й записи, відкинуті карткою (журнал проблем ЛР4). Після запису DR байт
   приходить за 2,7 мкс, тож після витіснення прапорець уже виставлено — перевірка ще раз прибирає хибний тайм-аут */
static bool spi_wait(const SPI_TypeDef *spi, uint32_t flag, uint32_t timeout)
{
  uint32_t t0 = HAL_GetTick();
  while ((spi->SR & flag) == 0u)
  {
    if (timeout != HAL_MAX_DELAY && (HAL_GetTick() - t0) > timeout && (spi->SR & flag) == 0u)
    {
      return false;
    }
  }
  return true;
}

static HAL_StatusTypeDef spi_xfer(SPI_HandleTypeDef *hspi, const uint8_t *tx, uint8_t *rx, uint16_t n,
                                  uint32_t timeout)
{
  SPI_TypeDef *spi = hspi->Instance;

  if ((spi->CR1 & SPI_CR1_SPE) == 0u)
  {
    spi->CR1 |= SPI_CR1_SPE;
  }
  while (n-- > 0u)
  {
    if (!spi_wait(spi, SPI_SR_TXE, timeout))
    {
      return HAL_TIMEOUT;
    }
    *(volatile uint8_t *)&spi->DR = *tx++;   /* 8-бітний доступ: у FIFO йде один байт */
    if (!spi_wait(spi, SPI_SR_RXNE, timeout))
    {
      return HAL_TIMEOUT;
    }
    uint8_t b = *(volatile uint8_t *)&spi->DR;
    if (rx != NULL)
    {
      *rx++ = b;
    }
  }
  while ((spi->SR & SPI_SR_BSY) != 0u)
  {
  }
  return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef *hspi, const uint8_t *pTxData, uint8_t *pRxData,
                                          uint16_t Size, uint32_t Timeout)
{
  return spi_xfer(hspi, pTxData, pRxData, Size, Timeout);
}

/* Лише передача: прийняті байти читаються й відкидаються (FIFO прийому не переповнюється — HAL натомість скидав
   OVR наприкінці) */
HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *hspi, const uint8_t *pData, uint16_t Size, uint32_t Timeout)
{
  return spi_xfer(hspi, pData, NULL, Size, Timeout);
}
