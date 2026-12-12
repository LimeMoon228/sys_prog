#ifndef BUTTON_H
#define BUTTON_H

/* Класифікація натискань B1 (PRD FR-06): коротке (< 1 с) — AUTO <-> HOLD або вихід з PARK; довге (>= 2 с) — PARK.
   Тривалість рахується з міток часу фронтів, зафіксованих у перериванні, тому затримка головного циклу не
   спотворює класифікацію. Антибрязкіт (>= 50 мс) — у перериванні (Platform); натискання, коротше за 50 мс,
   ігнорується і тут. */

#include <stdbool.h>
#include <stdint.h>

#define BTN_SHORT_MAX_US   1000000u
#define BTN_LONG_MIN_US    2000000u
#define BTN_DEBOUNCE_US    50000u

typedef enum { BTN_NONE = 0, BTN_SHORT, BTN_LONG } btn_action_t;

typedef struct {
  bool pressed;
  bool long_done;
  uint32_t t_press_us;
} btn_t;

/* Фронт із черги переривання. *t_ref_us — момент події, від якого рахується затримка реакції */
btn_action_t btn_edge(btn_t *b, uint32_t t_us, bool pressed, uint32_t *t_ref_us);
/* Опитування в циклі: довге натискання, поки кнопку тримають */
btn_action_t btn_poll(btn_t *b, uint32_t now_us, uint32_t *t_ref_us);

#endif /* BUTTON_H */
