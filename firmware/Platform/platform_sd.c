/* microSD через готовий драйвер Middlewares/Third_Party/sd_spi_kiwih (порт драйвера ChaN для FatFs).
   Тут лише перетворення його кодів DSTATUS/DRESULT у bus_status_t. */

#include "board.h"
#include "platform.h"
#include "user_diskio_spi.h"

static bus_status_t sd_result(DRESULT r)
{
  switch (r)
  {
    case RES_OK:     return BUS_OK;
    case RES_NOTRDY: return BUS_TIMEOUT;
    default:         return BUS_ERROR;
  }
}

static bus_status_t sd_init(void *ctx)
{
  (void)ctx;
  return ((USER_SPI_initialize(0) & STA_NOINIT) == 0u) ? BUS_OK : BUS_TIMEOUT;
}

static bus_status_t sd_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t count)
{
  (void)ctx;
  return sd_result(USER_SPI_read(0, buf, lba, count));
}

static bus_status_t sd_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t count)
{
  (void)ctx;
  return sd_result(USER_SPI_write(0, buf, lba, count));
}

static uint32_t sd_sector_count(void *ctx)
{
  DWORD sectors = 0;
  (void)ctx;
  return (USER_SPI_ioctl(0, GET_SECTOR_COUNT, &sectors) == RES_OK) ? (uint32_t)sectors : 0u;
}

const block_dev_t plat_sd = {
  .init = sd_init,
  .read = sd_read,
  .write = sd_write,
  .sector_count = sd_sector_count,
  .ctx = NULL,
};
