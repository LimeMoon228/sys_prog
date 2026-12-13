#include "mpu6050.h"

static mpu6050_status_t bus_result(mpu6050_t *dev, bus_status_t st)
{
  dev->last_bus = st;
  return (st == BUS_OK) ? MPU6050_OK : MPU6050_ERR_BUS;
}

static mpu6050_status_t write_reg(mpu6050_t *dev, uint8_t reg, uint8_t value)
{
  const uint8_t frame[2] = { reg, value };
  return bus_result(dev, dev->bus->write(dev->bus->ctx, dev->addr, frame, sizeof(frame)));
}

mpu6050_status_t mpu6050_read_id(mpu6050_t *dev, uint8_t *id)
{
  const uint8_t reg = MPU6050_REG_WHO_AM_I;
  return bus_result(dev, dev->bus->write_read(dev->bus->ctx, dev->addr, &reg, 1, id, 1));
}

mpu6050_status_t mpu6050_init(mpu6050_t *dev, const i2c_bus_t *bus, uint8_t addr)
{
  uint8_t id = 0;
  mpu6050_status_t st;

  dev->bus = bus;
  dev->addr = addr;
  dev->last_bus = BUS_OK;

  st = mpu6050_read_id(dev, &id);
  if (st != MPU6050_OK)
  {
    return st;
  }
  if (id != MPU6050_WHO_AM_I_VALUE)
  {
    return MPU6050_ERR_ID;
  }
  /* PWR_MGMT_1: SLEEP = 0, CLKSEL = 1 (PLL від гіроскопа X) — після скидання датчик спить (RM, с. 8, 41) */
  st = write_reg(dev, MPU6050_REG_PWR_MGMT_1, 0x01u);
  if (st == MPU6050_OK)
  {
    st = write_reg(dev, MPU6050_REG_ACCEL_CONFIG, 0x00u);  /* AFS_SEL = 0: ±2 g (RM, с. 15) */
  }
  if (st == MPU6050_OK)
  {
    st = write_reg(dev, MPU6050_REG_GYRO_CONFIG, 0x00u);   /* FS_SEL = 0: ±250 °/с */
  }
  return st;
}

mpu6050_status_t mpu6050_read_burst(mpu6050_t *dev, uint8_t buf[MPU6050_BURST_LEN])
{
  const uint8_t reg = MPU6050_REG_ACCEL_XOUT_H;
  return bus_result(dev, dev->bus->write_read(dev->bus->ctx, dev->addr, &reg, 1,
                                              buf, MPU6050_BURST_LEN));
}

mpu6050_status_t mpu6050_read(mpu6050_t *dev, mpu6050_raw_t *raw, mpu6050_data_t *data)
{
  uint8_t buf[MPU6050_BURST_LEN];
  mpu6050_status_t st = mpu6050_read_burst(dev, buf);
  if (st != MPU6050_OK)
  {
    return st;
  }
  mpu6050_parse_burst(buf, raw);
  mpu6050_convert(raw, data);
  return MPU6050_OK;
}

static int16_t be16(const uint8_t *p)
{
  return (int16_t)(((uint16_t)p[0] << 8) | p[1]);
}

void mpu6050_parse_burst(const uint8_t buf[MPU6050_BURST_LEN], mpu6050_raw_t *raw)
{
  raw->ax = be16(&buf[0]);
  raw->ay = be16(&buf[2]);
  raw->az = be16(&buf[4]);
  raw->temp = be16(&buf[6]);
  raw->gx = be16(&buf[8]);
  raw->gy = be16(&buf[10]);
  raw->gz = be16(&buf[12]);
}

/* den > 0; ділення беззнакове — без __divsi3 з libgcc (ЛР4, flash) */
static int32_t div_round(int32_t num, int32_t den)
{
  uint32_t d = (uint32_t)den;
  return (num >= 0) ? (int32_t)(((uint32_t)num + d / 2u) / d) : -(int32_t)(((uint32_t)(-num) + d / 2u) / d);
}

int32_t mpu6050_accel_mg(int16_t raw)
{
  return div_round((int32_t)raw * 1000, 16384);
}

int32_t mpu6050_gyro_mdps(int16_t raw)
{
  return div_round((int32_t)raw * 1000, 131);
}

int32_t mpu6050_temp_cdeg(int16_t raw)
{
  return div_round((int32_t)raw * 100, 340) + 3653;
}

uint32_t mpu6050_norm_mg(int32_t x, int32_t y, int32_t z)
{
  uint32_t sq = (uint32_t)(x * x) + (uint32_t)(y * y) + (uint32_t)(z * z);
  uint32_t root = 0;
  uint32_t bit = 1uL << 30;

  while (bit > sq)
  {
    bit >>= 2;
  }
  while (bit != 0)  /* цілочисельний квадратний корінь */
  {
    if (sq >= root + bit)
    {
      sq -= root + bit;
      root = (root >> 1) + bit;
    }
    else
    {
      root >>= 1;
    }
    bit >>= 2;
  }
  return root;
}

void mpu6050_convert(const mpu6050_raw_t *raw, mpu6050_data_t *data)
{
  data->ax_mg = mpu6050_accel_mg(raw->ax);
  data->ay_mg = mpu6050_accel_mg(raw->ay);
  data->az_mg = mpu6050_accel_mg(raw->az);
  data->temp_cdeg = mpu6050_temp_cdeg(raw->temp);
  data->gx_mdps = mpu6050_gyro_mdps(raw->gx);
  data->gy_mdps = mpu6050_gyro_mdps(raw->gy);
  data->gz_mdps = mpu6050_gyro_mdps(raw->gz);
  data->accel_norm_mg = mpu6050_norm_mg(data->ax_mg, data->ay_mg, data->az_mg);
}
