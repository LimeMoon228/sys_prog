#ifndef CONFIG_H
#define CONFIG_H

/* Параметри й калібрування (PRD FR-07): зберігаються в окремому сирому секторі картки microSD з версією і CRC-16 */

#include <stdbool.h>
#include <stdint.h>

#define CFG_MAGIC        0x4847u   /* "HG" */
#define CFG_VERSION      3u
#define CFG_IMAGE_SIZE   64u       /* байтів на початку сектора */

#define CFG_CAL_DARK     0x01u
#define CFG_CAL_BRIGHT   0x02u

typedef struct {
  uint16_t ldr_dark[4];      /* сирі коди АЦП за рівномірної темряви (cal dark) */
  uint16_t ldr_bright[4];    /* за рівномірного світла (cal bright) */
  uint16_t servo_min_us[2];  /* [0] — азимут, [1] — елевація */
  uint16_t servo_max_us[2];
  uint16_t deadband_pm;      /* мертва зона за похибкою, проміле (30 = 3 %) */
  uint16_t rate_dps;         /* обмеження швидкості осі, °/с */
  uint16_t gain;             /* підсилення регулятора: крок, 0,1°, за похибки 100 % */
  uint16_t log_period_s;     /* період запису в журнал, 10..3600 с */
  uint16_t night_pm;         /* поріг «ніч», проміле від рівня «світло» */
  uint16_t confirm_s;        /* час підтвердження ніч/день */
  uint16_t ctrl_ms;          /* період циклу вимірювання і керування */
  uint16_t oled_ms;          /* період оновлення OLED */
  uint8_t oled_chunked;      /* 0 — кадр цілком за один виклик (≈ 100 мс), 1 — по сторінці за прохід циклу */
  uint8_t cal_flags;         /* CFG_CAL_DARK | CFG_CAL_BRIGHT */
} cfg_t;

void cfg_defaults(cfg_t *c);
/* Образ у сектор: magic, версія, поля (little-endian), CRC-16/CCITT-FALSE останніми двома байтами */
void cfg_pack(const cfg_t *c, uint8_t img[CFG_IMAGE_SIZE]);
/* false — неправильні magic/версія/CRC або значення поза межами; *c тоді не змінюється */
bool cfg_unpack(cfg_t *c, const uint8_t img[CFG_IMAGE_SIZE]);
bool cfg_cal_valid(const cfg_t *c);

uint16_t crc16_ccitt(const uint8_t *data, uint32_t len);

#endif /* CONFIG_H */
