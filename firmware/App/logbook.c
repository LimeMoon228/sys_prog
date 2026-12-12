#include "logbook.h"
#include <string.h>
#include "config.h"

static const char *const type_names[LOG_TYPE_COUNT] = {
  "?", "BOOT", "PERIODIC", "MODE", "NIGHT", "DAY", "CAL", "LIMIT", "ERROR", "TILT", "GUST", "TEST"
};

const char *logrec_type_name(uint8_t type)
{
  return (type < LOG_TYPE_COUNT) ? type_names[type] : "?";
}

static void put16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)(v & 0xFFu);
  p[1] = (uint8_t)(v >> 8);
}

static uint16_t get16(const uint8_t *p)
{
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static void put32(uint8_t *p, uint32_t v)
{
  put16(p, (uint16_t)(v & 0xFFFFu));
  put16(p + 2, (uint16_t)(v >> 16));
}

static uint32_t get32(const uint8_t *p)
{
  return get16(p) | ((uint32_t)get16(p + 2) << 16);
}

/* Розкладка: [0..3] seq, [4..7] t_s, [8] type, [9] mode, [10..11] az, [12..13] el, [14..21] raw[4], [22..23] arg,
   [24..29] резерв (0), [30..31] CRC-16/CCITT-FALSE байтів 0..29 (старший байт першим) */
void logrec_pack(const log_rec_t *r, uint8_t out[LOG_REC_SIZE])
{
  uint16_t crc;

  memset(out, 0, LOG_REC_SIZE);
  put32(&out[0], r->seq);
  put32(&out[4], r->t_s);
  out[8] = r->type;
  out[9] = r->mode;
  put16(&out[10], r->az_ddeg);
  put16(&out[12], r->el_ddeg);
  for (uint8_t i = 0; i < 4u; i++)
  {
    put16(&out[14u + 2u * i], r->raw[i]);
  }
  put16(&out[22], r->arg);
  crc = crc16_ccitt(out, LOG_REC_SIZE - 2u);
  out[30] = (uint8_t)(crc >> 8);
  out[31] = (uint8_t)(crc & 0xFFu);
}

bool logrec_unpack(log_rec_t *r, const uint8_t in[LOG_REC_SIZE])
{
  uint16_t crc = (uint16_t)(((uint16_t)in[30] << 8) | in[31]);

  if (in[8] == 0u || in[8] >= LOG_TYPE_COUNT || crc16_ccitt(in, LOG_REC_SIZE - 2u) != crc)
  {
    return false;
  }
  r->seq = get32(&in[0]);
  r->t_s = get32(&in[4]);
  r->type = in[8];
  r->mode = in[9];
  r->az_ddeg = get16(&in[10]);
  r->el_ddeg = get16(&in[12]);
  for (uint8_t i = 0; i < 4u; i++)
  {
    r->raw[i] = get16(&in[14u + 2u * i]);
  }
  r->arg = get16(&in[22]);
  return true;
}

static uint32_t lba_of(const logbook_t *lb, uint32_t sector_no)
{
  return lb->base_lba + sector_no % LOG_SECTORS;
}

/* Номер першого запису сектора кільця idx, якщо сектор дійсний */
static bool first_seq(logbook_t *lb, uint32_t idx, uint8_t *tmp, uint32_t *seq, bus_status_t *st)
{
  log_rec_t r;
  *st = lb->dev->read(lb->dev->ctx, lb->base_lba + idx, tmp, 1);
  if (*st != BUS_OK || !logrec_unpack(&r, tmp) || (r.seq % LOG_RECS_PER_SECTOR) != 0u ||
      (r.seq / LOG_RECS_PER_SECTOR) % LOG_SECTORS != idx)
  {
    return false;
  }
  *seq = r.seq;
  return true;
}

bus_status_t logbook_open(logbook_t *lb, const block_dev_t *dev, uint32_t base_lba, uint8_t *tmp)
{
  bus_status_t st;
  uint32_t s0 = 0;
  uint32_t lo = 0;
  uint32_t hi = LOG_SECTORS - 1u;
  uint32_t first = 0;
  uint32_t n = 0;

  memset(lb, 0, sizeof(*lb));
  lb->dev = dev;
  lb->base_lba = base_lba;
  if (!first_seq(lb, 0, tmp, &s0, &st))
  {
    lb->ready = (st == BUS_OK);  /* сектор 0 порожній — журнал порожній */
    return st;
  }
  /* Сектори 0..h записані в останньому «колі» (seq >= s0), далі — старше коло або порожні: предикат монотонний */
  while (lo < hi)
  {
    uint32_t mid = (lo + hi + 1u) / 2u;
    uint32_t s = 0;
    if (first_seq(lb, mid, tmp, &s, &st) && s >= s0)
    {
      lo = mid;
    }
    else if (st != BUS_OK)
    {
      return st;
    }
    else
    {
      hi = mid - 1u;
    }
  }
  if (!first_seq(lb, lo, tmp, &first, &st))
  {
    return (st != BUS_OK) ? st : BUS_ERROR;
  }
  /* У секторі голови — записи підряд від першого, поки CRC і номер сходяться */
  while (n < LOG_RECS_PER_SECTOR)
  {
    log_rec_t r;
    if (!logrec_unpack(&r, &tmp[n * LOG_REC_SIZE]) || r.seq != first + n)
    {
      break;
    }
    n++;
  }
  lb->head = first + n;
  lb->ready = true;
  return BUS_OK;
}

uint32_t logbook_oldest(const logbook_t *lb)
{
  uint32_t cur_first;

  if (lb->head == 0u)
  {
    return 0u;
  }
  cur_first = ((lb->head - 1u) / LOG_RECS_PER_SECTOR) * LOG_RECS_PER_SECTOR;
  return (cur_first >= (LOG_SECTORS - 1u) * LOG_RECS_PER_SECTOR) ?
         cur_first - (LOG_SECTORS - 1u) * LOG_RECS_PER_SECTOR : 0u;
}

bus_status_t logbook_append(logbook_t *lb, log_rec_t *r)
{
  uint32_t sector_no = lb->head / LOG_RECS_PER_SECTOR;
  uint32_t slot = lb->head % LOG_RECS_PER_SECTOR;
  bus_status_t st;

  if (!lb->ready)
  {
    return BUS_ERROR;
  }
  if (!lb->buf_valid || lb->buf_sector != sector_no)
  {
    if (slot == 0u)
    {
      memset(lb->buf, 0, sizeof(lb->buf));
    }
    else
    {
      st = lb->dev->read(lb->dev->ctx, lba_of(lb, sector_no), lb->buf, 1);
      if (st != BUS_OK)
      {
        return st;
      }
    }
    lb->buf_valid = true;
    lb->buf_sector = sector_no;
  }
  r->seq = lb->head;
  logrec_pack(r, &lb->buf[slot * LOG_REC_SIZE]);
  st = lb->dev->write(lb->dev->ctx, lba_of(lb, sector_no), lb->buf, 1);
  if (st == BUS_OK)
  {
    lb->head++;
  }
  else
  {
    lb->buf_valid = false;   /* вміст сектора на картці невідомий — перечитати перед наступним записом */
  }
  return st;
}

bus_status_t logbook_read(logbook_t *lb, uint32_t seq, log_rec_t *r, uint8_t *tmp, uint32_t *cache_sector)
{
  uint32_t sector_no = seq / LOG_RECS_PER_SECTOR;

  if (*cache_sector != sector_no)
  {
    bus_status_t st = lb->dev->read(lb->dev->ctx, lba_of(lb, sector_no), tmp, 1);
    if (st != BUS_OK)
    {
      *cache_sector = UINT32_MAX;
      return st;
    }
    *cache_sector = sector_no;
  }
  if (!logrec_unpack(r, &tmp[(seq % LOG_RECS_PER_SECTOR) * LOG_REC_SIZE]) || r->seq != seq)
  {
    r->type = 0u;   /* пошкоджений або чужий запис */
  }
  return BUS_OK;
}

bus_status_t logbook_clear(logbook_t *lb, uint8_t *tmp)
{
  bus_status_t st = BUS_OK;

  memset(tmp, 0, BLOCK_DEV_SECTOR_SIZE);
  for (uint32_t i = 0; i < LOG_SECTORS && st == BUS_OK; i++)
  {
    st = lb->dev->write(lb->dev->ctx, lb->base_lba + i, tmp, 1);
  }
  lb->head = 0;
  lb->buf_valid = false;
  return st;
}
