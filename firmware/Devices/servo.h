#ifndef SERVO_H
#define SERVO_H

/* Сервопривід із керуванням шириною імпульсу. Кути — у десятих частках градуса (ddeg). */

#include <stdint.h>
#include "hw_io.h"

/* Шкала моделі Wokwi: 544–2400 мкс -> 0–180° (виміряно в ЛР1). Для SG92R — калібрування (PRD, FR-07). */
#define SERVO_DEFAULT_MIN_US      544u
#define SERVO_DEFAULT_MAX_US      2400u
#define SERVO_DEFAULT_RANGE_DDEG  1800u

typedef struct {
  const pwm_out_t *pwm;
  uint16_t min_us;
  uint16_t max_us;
  uint16_t range_ddeg;
} servo_t;

void servo_init(servo_t *s, const pwm_out_t *pwm, uint16_t min_us, uint16_t max_us, uint16_t range_ddeg);
uint32_t servo_angle_to_pulse(const servo_t *s, uint32_t angle_ddeg);  /* із обмеженням до діапазону */
uint32_t servo_pulse_to_angle(const servo_t *s, uint32_t pulse_us);
bus_status_t servo_set_angle(servo_t *s, uint32_t angle_ddeg);
uint32_t servo_get_angle(const servo_t *s);

#endif /* SERVO_H */
