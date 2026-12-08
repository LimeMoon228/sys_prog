#ifndef MPU6050_H
#define MPU6050_H

/* Драйвер MPU-6050 (InvenSense RM-MPU-6000A-00 Rev 4.0). Залежить лише від i2c_bus_t. */

#include <stdint.h>
#include "i2c_bus.h"

#define MPU6050_ADDR_AD0_LOW   0x68u  /* PS-MPU-6000A Rev 3.1, с. 15: AD0 = 0 -> 1101000b */
#define MPU6050_ADDR_AD0_HIGH  0x69u
#define MPU6050_WHO_AM_I_VALUE 0x68u  /* RM, с. 46: значення WHO_AM_I за замовчуванням */

#define MPU6050_REG_GYRO_CONFIG  0x1Bu
#define MPU6050_REG_ACCEL_CONFIG 0x1Cu
#define MPU6050_REG_ACCEL_XOUT_H 0x3Bu  /* початок блоку 14 байтів: accel, temp, gyro */
#define MPU6050_REG_PWR_MGMT_1   0x6Bu
#define MPU6050_REG_WHO_AM_I     0x75u

#define MPU6050_BURST_LEN        14u

typedef enum {
  MPU6050_OK = 0,
  MPU6050_ERR_BUS,  /* NACK або timeout на шині; деталі — у last_bus */
  MPU6050_ERR_ID,   /* WHO_AM_I не збігається з 0x68 */
} mpu6050_status_t;

typedef struct {
  const i2c_bus_t *bus;
  uint8_t addr;
  bus_status_t last_bus;
} mpu6050_t;

typedef struct {
  int16_t ax, ay, az;
  int16_t temp;
  int16_t gx, gy, gz;
} mpu6050_raw_t;

typedef struct {
  int32_t ax_mg, ay_mg, az_mg;
  int32_t temp_cdeg;            /* соті градуса Цельсія */
  int32_t gx_mdps, gy_mdps, gz_mdps;
  uint32_t accel_norm_mg;       /* модуль вектора прискорення */
} mpu6050_data_t;

mpu6050_status_t mpu6050_read_id(mpu6050_t *dev, uint8_t *id);
/* Перевіряє WHO_AM_I, будить датчик, задає діапазони ±2 g і ±250 °/с */
mpu6050_status_t mpu6050_init(mpu6050_t *dev, const i2c_bus_t *bus, uint8_t addr);
/* Одне багатобайтове читання 14 регістрів з 0x3B */
mpu6050_status_t mpu6050_read_burst(mpu6050_t *dev, uint8_t buf[MPU6050_BURST_LEN]);
mpu6050_status_t mpu6050_read(mpu6050_t *dev, mpu6050_raw_t *raw, mpu6050_data_t *data);

/* Чисті перетворення — без шини, покриті хостовими тестами */
void mpu6050_parse_burst(const uint8_t buf[MPU6050_BURST_LEN], mpu6050_raw_t *raw);
int32_t mpu6050_accel_mg(int16_t raw);     /* ±2 g: 16384 LSB/g (RM, с. 30) */
int32_t mpu6050_gyro_mdps(int16_t raw);    /* ±250 °/с: 131 LSB/(°/с) (RM, с. 32) */
int32_t mpu6050_temp_cdeg(int16_t raw);    /* T = raw/340 + 36.53 (RM, с. 31) */
uint32_t mpu6050_norm_mg(int32_t x, int32_t y, int32_t z);
void mpu6050_convert(const mpu6050_raw_t *raw, mpu6050_data_t *data);

#endif /* MPU6050_H */
