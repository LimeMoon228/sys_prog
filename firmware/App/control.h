#ifndef CONTROL_H
#define CONTROL_H

/* Контур стеження (PRD FR-01…FR-06, FR-13): ковзне середнє АЦП, калібровані яскравості, похибки, регулятор з
   обмеженням швидкості, ніч/день, режими. Чиста логіка без апаратури: на вході коди АЦП і час, на виході —
   кути осей і події. */

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "quadrant.h"

#define CTL_FILTER_LEN   8u        /* FR-01: ковзне середнє за 8 вибірками */
#define CTL_AZ_MAX_DDEG  1800u     /* FR-03: азимут 0…180° */
#define CTL_EL_MAX_DDEG  900u      /* елевація 0…90° */
#define CTL_PARK_AZ_DDEG 0u        /* положення паркування: азимут 0°, елевація 90° */
#define CTL_PARK_EL_DDEG 900u
#define CTL_GUST_PARK_MS 60000u    /* FR-13: PARK на 60 с після пориву */

typedef enum { MODE_AUTO = 0, MODE_HOLD, MODE_PARK, MODE_ERROR } ctl_mode_t;

enum { AX_AZ = 0, AX_EL = 1 };

/* Події одного кроку (бітова маска) */
#define CTL_EV_LOCK    0x01u   /* обидві похибки в мертвій зоні */
#define CTL_EV_UNLOCK  0x02u
#define CTL_EV_LIMIT   0x04u   /* вісь на межі, а похибка ненульова (FR-04) */
#define CTL_EV_NIGHT   0x08u
#define CTL_EV_DAY     0x10u
#define CTL_EV_RESUME  0x20u   /* кінець паркування після пориву */

typedef struct {
  const cfg_t *cfg;
  uint16_t full_scale;

  /* ковзне середнє */
  uint16_t hist[QUAD_COUNT][CTL_FILTER_LEN];
  uint32_t acc[QUAD_COUNT];
  uint8_t idx;
  uint8_t fill;
  uint16_t filt[QUAD_COUNT];

  uint32_t b[QUAD_COUNT];      /* яскравості (калібровані: 1000 = рівень «світло») */
  quad_error_t err;
  uint32_t sum_ref;            /* Σb за рівня «світло»: 4000 після калібрування, 4·full_scale без нього */

  ctl_mode_t mode;
  bool night;
  uint32_t cond_ms;            /* скільки триває умова переходу ніч/день */
  bool locked;
  bool at_limit[2];
  uint16_t pos[2];             /* поточні кути осей, 0,1° */
  uint16_t hold[2];            /* ціль у HOLD (goto) */
  uint32_t park_until_ms;      /* 0 — без автоповернення; інакше момент повернення в AUTO після пориву */
} ctl_t;

void ctl_init(ctl_t *c, const cfg_t *cfg, uint16_t full_scale, uint16_t az_ddeg, uint16_t el_ddeg);
/* Додати вибірку 4 каналів у ковзне середнє; повертає true, коли вікно заповнене */
bool ctl_filter(ctl_t *c, const uint16_t raw[QUAD_COUNT]);
/* Яскравості й похибки з відфільтрованих кодів (з калібруванням, якщо воно дійсне) */
void ctl_measure(ctl_t *c);
/* Крок керування: dt_ms — фактичний час від попереднього кроку (обмеження швидкості рахується від нього).
   Повертає маску CTL_EV_*. */
uint8_t ctl_step(ctl_t *c, uint32_t dt_ms, uint32_t now_ms);

void ctl_set_mode(ctl_t *c, ctl_mode_t m);
/* Порив вітру (FR-13): PARK на CTL_GUST_PARK_MS, потім повернення в AUTO */
void ctl_gust(ctl_t *c, uint32_t now_ms);
/* goto у HOLD: false — не в HOLD або кут поза межами */
bool ctl_goto(ctl_t *c, uint16_t az_ddeg, uint16_t el_ddeg);
const char *ctl_mode_name(ctl_mode_t m);

#endif /* CONTROL_H */
