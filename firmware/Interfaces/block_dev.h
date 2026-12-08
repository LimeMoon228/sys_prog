#ifndef BLOCK_DEV_H
#define BLOCK_DEV_H

/* Блоковий накопичувач (microSD у режимі SPI): сектори по 512 байт, адреса — номер сектора (LBA) */

#include <stdint.h>
#include "bus_status.h"

#define BLOCK_DEV_SECTOR_SIZE 512u

typedef struct {
  /* Ініціалізація картки (CMD0, CMD8, ACMD41, CMD58) */
  bus_status_t (*init)(void *ctx);
  bus_status_t (*read)(void *ctx, uint32_t lba, uint8_t *buf, uint32_t count);
  bus_status_t (*write)(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t count);
  /* Ємність у секторах (з регістра CSD); 0 — не вдалося прочитати */
  uint32_t (*sector_count)(void *ctx);
  void *ctx;
} block_dev_t;

#endif /* BLOCK_DEV_H */
