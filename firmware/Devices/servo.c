#include "servo.h"

void servo_init(servo_t *s, const pwm_out_t *pwm, uint16_t min_us, uint16_t max_us, uint16_t range_ddeg)
{
  s->pwm = pwm;
  s->min_us = min_us;
  s->max_us = max_us;
  s->range_ddeg = range_ddeg;
}

uint32_t servo_angle_to_pulse(const servo_t *s, uint32_t angle_ddeg)
{
  uint32_t span = (uint32_t)s->max_us - s->min_us;
  if (angle_ddeg > s->range_ddeg)
  {
    angle_ddeg = s->range_ddeg;
  }
  return s->min_us + (span * angle_ddeg + s->range_ddeg / 2u) / s->range_ddeg;
}

uint32_t servo_pulse_to_angle(const servo_t *s, uint32_t pulse_us)
{
  uint32_t span = (uint32_t)s->max_us - s->min_us;
  if (pulse_us <= s->min_us)
  {
    return 0;
  }
  if (pulse_us >= s->max_us)
  {
    return s->range_ddeg;
  }
  return ((pulse_us - s->min_us) * s->range_ddeg + span / 2u) / span;
}

bus_status_t servo_set_angle(servo_t *s, uint32_t angle_ddeg)
{
  return s->pwm->set_pulse_us(s->pwm->ctx, servo_angle_to_pulse(s, angle_ddeg));
}

uint32_t servo_get_angle(const servo_t *s)
{
  return servo_pulse_to_angle(s, s->pwm->get_pulse_us(s->pwm->ctx));
}
