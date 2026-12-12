#ifndef LOGBOOK_H
#define LOGBOOK_H

/* Журнал роботи (PRD FR-08) у сирих секторах картки microSD, без файлової системи: кільцевий буфер записів по 32 Б,
   16 записів на сектор 512 Б, CRC-16 у кожному записі. Номер запису (seq) зростає монотонно; сектор кільця для
   запису seq — (seq / 16) mod LOG_SECTORS. Після перезавантаження голова шукається двійковим пошуком (~7 читань). */

#include <stdbool.h>
#include <stdint.h>
#include "block_dev.h"

#define LOG_REC_SIZE        32u
#define LOG_RECS_PER_SECTOR (BLOCK_DEV_SECTOR_SIZE / LOG_REC_SIZE)
#define LOG_SECTORS         64u       /* 1024 записи, при періоді 60 с — понад 17 год */

typedef enum {
  LOG_BOOT = 1, LOG_PERIODIC, LOG_MODE, LOG_NIGHT, LOG_DAY, LOG_CAL, LOG_LIMIT, LOG_ERROR, LOG_TILT, LOG_GUST,
  LOG_TEST, LOG_TYPE_COUNT
} log_type_t;

typedef struct {
  uint32_t seq;
  uint32_t t_s;          /* час від старту, с */
  uint8_t type;
  uint8_t mode;
  uint16_t az_ddeg;
  uint16_t el_ddeg;
  uint16_t raw[4];       /* сирі коди АЦП TL, TR, BL, BR */
  uint16_t arg;          /* залежить від типу (номер помилки, кількість тощо) */
} log_rec_t;

typedef struct {
  const block_dev_t *dev;
  uint32_t base_lba;
  uint32_t head;         /* номер наступного запису */
  bool ready;
  bool buf_valid;
  uint32_t buf_sector;   /* seq / 16 сектора, що лежить у buf */
  uint8_t buf[BLOCK_DEV_SECTOR_SIZE];
} logbook_t;

void logrec_pack(const log_rec_t *r, uint8_t out[LOG_REC_SIZE]);
/* false — порожній слот або CRC не збігається */
bool logrec_unpack(log_rec_t *r, const uint8_t in[LOG_REC_SIZE]);
const char *logrec_type_name(uint8_t type);

/* Знайти голову кільця на картці; tmp — робочий буфер сектора */
bus_status_t logbook_open(logbook_t *lb, const block_dev_t *dev, uint32_t base_lba, uint8_t *tmp);
/* Дописати запис (seq призначається тут); один запис сектора на картку */
bus_status_t logbook_append(logbook_t *lb, log_rec_t *r);
uint32_t logbook_oldest(const logbook_t *lb);
/* Прочитати запис seq; *cache_sector — номер сектора, що вже лежить у tmp (UINT32_MAX — нічого) */
bus_status_t logbook_read(logbook_t *lb, uint32_t seq, log_rec_t *r, uint8_t *tmp, uint32_t *cache_sector);
/* Стерти кільце (записати нулі в усі LOG_SECTORS секторів) */
bus_status_t logbook_clear(logbook_t *lb, uint8_t *tmp);

#endif /* LOGBOOK_H */
