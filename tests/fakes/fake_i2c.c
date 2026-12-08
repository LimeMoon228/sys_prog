#include "fake_i2c.h"
#include <string.h>

fake_i2c_t fake_i2c;

static bool log_and_check(fake_i2c_op_t op, uint8_t addr, const uint8_t *data, size_t len, size_t rd_len,
                          bus_status_t *st)
{
  size_t idx = fake_i2c.count++;
  if (idx < FAKE_I2C_LOG_MAX)
  {
    fake_i2c_xfer_t *x = &fake_i2c.log[idx];
    x->op = op;
    x->addr = addr;
    x->len = len;
    x->rd_len = rd_len;
    if (len > 0u)
    {
      memcpy(x->data, data, (len < FAKE_I2C_FRAME_MAX) ? len : FAKE_I2C_FRAME_MAX);
    }
  }
  if (fake_i2c.fail_at >= 0 && (size_t)fake_i2c.fail_at == idx)
  {
    *st = fake_i2c.fail_status;
    return false;
  }
  if (addr >= 128u || !fake_i2c.present[addr])
  {
    *st = BUS_NACK;
    return false;
  }
  *st = BUS_OK;
  return true;
}

static bus_status_t i2c_probe(void *ctx, uint8_t addr7)
{
  bus_status_t st;
  (void)ctx;
  (void)log_and_check(FI2C_PROBE, addr7, NULL, 0, 0, &st);
  return st;
}

static bus_status_t i2c_write(void *ctx, uint8_t addr7, const uint8_t *data, size_t len)
{
  bus_status_t st;
  (void)ctx;
  if (log_and_check(FI2C_WRITE, addr7, data, len, 0, &st) && len > 0u)
  {
    uint8_t ptr = data[0];
    for (size_t i = 1; i < len; i++)
    {
      fake_i2c.regs[addr7][ptr++ & 0x7Fu] = data[i];
    }
  }
  return st;
}

static bus_status_t i2c_write_read(void *ctx, uint8_t addr7, const uint8_t *wr, size_t wr_len, uint8_t *rd,
                               size_t rd_len)
{
  bus_status_t st;
  (void)ctx;
  if (log_and_check(FI2C_WRITE_READ, addr7, wr, wr_len, rd_len, &st))
  {
    uint8_t ptr = (wr_len > 0u) ? wr[0] : 0u;
    for (size_t i = 0; i < rd_len; i++)
    {
      rd[i] = fake_i2c.regs[addr7][(ptr + i) & 0x7Fu];
    }
  }
  return st;
}

const i2c_bus_t fake_i2c_bus = { .probe = i2c_probe, .write = i2c_write, .write_read = i2c_write_read, .ctx = &fake_i2c };

void fake_i2c_reset(void)
{
  memset(&fake_i2c, 0, sizeof(fake_i2c));
  fake_i2c.fail_at = -1;
}

void fake_i2c_add_default_devices(void)
{
  /* Блок 0x3B..0x48 — байти з запису логічного аналізатора (docs/captures/i2c_mpu6050_burst.vcd) */
  static const uint8_t burst[14] = { 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0xEF, 0x5C,
                                     0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
  fake_i2c.present[0x3C] = true;
  fake_i2c.present[0x68] = true;
  fake_i2c.regs[0x68][0x75] = 0x68;
  memcpy(&fake_i2c.regs[0x68][0x3B], burst, sizeof(burst));
}

size_t fake_i2c_count(fake_i2c_op_t op, uint8_t addr)
{
  size_t n = 0;
  size_t lim = (fake_i2c.count < FAKE_I2C_LOG_MAX) ? fake_i2c.count : FAKE_I2C_LOG_MAX;
  for (size_t i = 0; i < lim; i++)
  {
    if (fake_i2c.log[i].op == op && fake_i2c.log[i].addr == addr)
    {
      n++;
    }
  }
  return n;
}
