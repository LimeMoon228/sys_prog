#include "button.h"

btn_action_t btn_edge(btn_t *b, uint32_t t_us, bool pressed, uint32_t *t_ref_us)
{
  if (pressed)
  {
    b->pressed = true;
    b->long_done = false;
    b->t_press_us = t_us;
    return BTN_NONE;
  }
  if (!b->pressed)
  {
    return BTN_NONE;
  }
  b->pressed = false;
  if (!b->long_done && (t_us - b->t_press_us) >= BTN_DEBOUNCE_US && (t_us - b->t_press_us) < BTN_SHORT_MAX_US)
  {
    *t_ref_us = t_us;
    return BTN_SHORT;
  }
  return BTN_NONE;   /* < 50 мс — брязкіт; 1…2 с — невизначене; після довгого дія вже виконана */
}

btn_action_t btn_poll(btn_t *b, uint32_t now_us, uint32_t *t_ref_us)
{
  if (!b->pressed)
  {
    return BTN_NONE;
  }
  if (!b->long_done && (now_us - b->t_press_us) >= BTN_LONG_MIN_US)
  {
    b->long_done = true;
    *t_ref_us = b->t_press_us + BTN_LONG_MIN_US;
    return BTN_LONG;
  }
  return BTN_NONE;
}
