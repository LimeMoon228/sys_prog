#ifndef FAKE_I2C_H
#define FAKE_I2C_H

/* Фейк шини I2C: журнал транзакцій + проста модель пристроїв (регістровий файл із покажчиком,
   який задає перший записаний байт, як у MPU-6050). Ін'єкція помилки — на транзакції з номером fail_at. */

#include <stdbool.h>
#include "i2c_bus.h"

#define FAKE_I2C_LOG_MAX   64
#define FAKE_I2C_FRAME_MAX 160

typedef enum { FI2C_PROBE, FI2C_WRITE, FI2C_WRITE_READ } fake_i2c_op_t;

typedef struct {
  fake_i2c_op_t op;
  uint8_t addr;
  uint8_t data[FAKE_I2C_FRAME_MAX];
  size_t len;
  size_t rd_len;
} fake_i2c_xfer_t;

typedef struct {
  bool present[128];
  uint8_t regs[128][128];
  int fail_at;               /* -1 — без помилок */
  bus_status_t fail_status;
  fake_i2c_xfer_t log[FAKE_I2C_LOG_MAX];
  size_t count;
} fake_i2c_t;

extern fake_i2c_t fake_i2c;
extern const i2c_bus_t fake_i2c_bus;

void fake_i2c_reset(void);
/* Пристрої «як у схемі Wokwi»: SSD1306 @0x3C, MPU-6050 @0x68 у спокої (az = +1 g, 24 °C) */
void fake_i2c_add_default_devices(void);
/* Кількість транзакцій із заданою операцією та адресою */
size_t fake_i2c_count(fake_i2c_op_t op, uint8_t addr);

#endif /* FAKE_I2C_H */
