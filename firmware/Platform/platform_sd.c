/* microSD через готовий драйвер Middlewares/Third_Party/sd_spi_kiwih (порт драйвера ChaN для FatFs).
   Тут лише перетворення його кодів DSTATUS/DRESULT у bus_status_t. ЛР4: картку використовують задачі log (запис),
   longop (log dump, self-test) і cli (cal save) — усі під м'ютексом ресурсу SYS_RES_LOG у App, тож окремого
   м'ютекса шини SPI1 тут немає. */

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
  bus_status_t st;
  (void)ctx;
  st = ((USER_SPI_initialize(0) & STA_NOINIT) == 0u) ? BUS_OK : BUS_TIMEOUT;
  return st;
}

static bus_status_t sd_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t count)
{
  bus_status_t st;
  (void)ctx;
  st = sd_result(USER_SPI_read(0, buf, lba, count));
  return st;
}

static bus_status_t sd_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t count)
{
  bus_status_t st;
  (void)ctx;
  st = sd_result(USER_SPI_write(0, buf, lba, count));
  return st;
}

static uint32_t sd_sector_count(void *ctx)
{
  DWORD sectors = 0;
  DRESULT r;
  (void)ctx;
  r = USER_SPI_ioctl(0, GET_SECTOR_COUNT, &sectors);
  return (r == RES_OK) ? (uint32_t)sectors : 0u;
}

const block_dev_t plat_sd = {
  .init = sd_init,
  .read = sd_read,
  .write = sd_write,
  .sector_count = sd_sector_count,
  .ctx = NULL,
};
