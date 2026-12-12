#include "config.h"
#include <string.h>
#include "servo.h"

void cfg_defaults(cfg_t *c)
{
  memset(c, 0, sizeof(*c));
  for (uint8_t i = 0; i < 2u; i++)
  {
    c->servo_min_us[i] = SERVO_DEFAULT_MIN_US;
    c->servo_max_us[i] = SERVO_DEFAULT_MAX_US;
  }
  c->deadband_pm = 30u;      /* PRD, параметри за замовчуванням: 3 % */
  c->rate_dps = 60u;         /* FR-04 */
  c->gain = 40u;             /* 4° за крок на 100 % похибки; 150 давало коливання через затримку фільтра (ЛР3) */
  c->log_period_s = 60u;     /* FR-08 */
  c->night_pm = 100u;        /* 10 % */
  c->confirm_s = 10u;        /* у симуляції */
  c->ctrl_ms = 50u;          /* FR-01 */
  c->oled_ms = 500u;         /* FR-10: 2 Гц */
  c->oled_chunked = 0u;
}

uint16_t crc16_ccitt(const uint8_t *data, uint32_t len)
{
  uint16_t crc = 0xFFFFu;
  for (uint32_t i = 0; i < len; i++)
  {
    crc ^= (uint16_t)((uint16_t)data[i] << 8);
    for (uint8_t b = 0; b < 8u; b++)
    {
      crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

/* Порядок полів у образі — масив u16; змінювати лише разом із CFG_VERSION */
static uint16_t *field(cfg_t *c, uint8_t i)
{
  if (i < 4u) return &c->ldr_dark[i];
  if (i < 8u) return &c->ldr_bright[i - 4u];
  if (i < 10u) return &c->servo_min_us[i - 8u];
  if (i < 12u) return &c->servo_max_us[i - 10u];
  switch (i)
  {
    case 12u: return &c->deadband_pm;
    case 13u: return &c->rate_dps;
    case 14u: return &c->gain;
    case 15u: return &c->log_period_s;
    case 16u: return &c->night_pm;
    case 17u: return &c->confirm_s;
    case 18u: return &c->ctrl_ms;
    default:  return &c->oled_ms;
  }
}

#define CFG_FIELDS 20u

void cfg_pack(const cfg_t *c, uint8_t img[CFG_IMAGE_SIZE])
{
  cfg_t copy = *c;
  uint16_t crc;

  memset(img, 0, CFG_IMAGE_SIZE);
  img[0] = (uint8_t)(CFG_MAGIC & 0xFFu);
  img[1] = (uint8_t)(CFG_MAGIC >> 8);
  img[2] = CFG_VERSION;
  img[3] = (uint8_t)CFG_FIELDS;
  for (uint8_t i = 0; i < CFG_FIELDS; i++)
  {
    uint16_t v = *field(&copy, i);
    img[4u + 2u * i] = (uint8_t)(v & 0xFFu);
    img[5u + 2u * i] = (uint8_t)(v >> 8);
  }
  img[44] = c->oled_chunked;
  img[45] = c->cal_flags;
  crc = crc16_ccitt(img, CFG_IMAGE_SIZE - 2u);
  img[CFG_IMAGE_SIZE - 2u] = (uint8_t)(crc >> 8);
  img[CFG_IMAGE_SIZE - 1u] = (uint8_t)(crc & 0xFFu);
}

static bool in_range(uint16_t v, uint16_t lo, uint16_t hi)
{
  return v >= lo && v <= hi;
}

bool cfg_unpack(cfg_t *c, const uint8_t img[CFG_IMAGE_SIZE])
{
  cfg_t n;
  uint16_t crc = (uint16_t)(((uint16_t)img[CFG_IMAGE_SIZE - 2u] << 8) | img[CFG_IMAGE_SIZE - 1u]);

  if (img[0] != (uint8_t)(CFG_MAGIC & 0xFFu) || img[1] != (uint8_t)(CFG_MAGIC >> 8) || img[2] != CFG_VERSION ||
      img[3] != CFG_FIELDS || crc16_ccitt(img, CFG_IMAGE_SIZE - 2u) != crc)
  {
    return false;
  }
  memset(&n, 0, sizeof(n));
  for (uint8_t i = 0; i < CFG_FIELDS; i++)
  {
    *field(&n, i) = (uint16_t)(img[4u + 2u * i] | ((uint16_t)img[5u + 2u * i] << 8));
  }
  n.oled_chunked = img[44];
  n.cal_flags = img[45];
  for (uint8_t i = 0; i < 2u; i++)
  {
    if (!in_range(n.servo_min_us[i], 400u, 2600u) || !in_range(n.servo_max_us[i], 400u, 2600u) ||
        n.servo_min_us[i] >= n.servo_max_us[i])
    {
      return false;
    }
  }
  if (!in_range(n.deadband_pm, 1u, 500u) || !in_range(n.rate_dps, 1u, 360u) || !in_range(n.gain, 1u, 2000u) ||
      !in_range(n.log_period_s, 10u, 3600u) || !in_range(n.night_pm, 1u, 900u) ||
      !in_range(n.confirm_s, 1u, 3600u) || !in_range(n.ctrl_ms, 5u, 1000u) || !in_range(n.oled_ms, 100u, 10000u) ||
      n.oled_chunked > 1u)
  {
    return false;
  }
  *c = n;
  return true;
}

bool cfg_cal_valid(const cfg_t *c)
{
  if ((c->cal_flags & (CFG_CAL_DARK | CFG_CAL_BRIGHT)) != (CFG_CAL_DARK | CFG_CAL_BRIGHT))
  {
    return false;
  }
  for (uint8_t i = 0; i < 4u; i++)
  {
    /* більше світла — менший код: темрява має дати код помітно більший, ніж світло */
    if (c->ldr_dark[i] <= c->ldr_bright[i] + 16u)
    {
      return false;
    }
  }
  return true;
}
