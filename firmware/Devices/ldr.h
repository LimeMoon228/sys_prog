#ifndef LDR_H
#define LDR_H

/* Фоторезистор у дільнику: Rfix від VREF до вузла, LDR від вузла до GND (як модуль у Wokwi).
   Модель LDR: R(E) = R10 * (E / 10 лк)^(-gamma)  (Senba GL55 Manual, с. 2). */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint32_t vref_mv;
  uint32_t r_fixed_ohm;
  uint32_t r10_ohm;     /* опір при 10 лк */
  uint32_t gamma_milli; /* gamma × 1000 */
  uint32_t full_scale;  /* 4095 для 12 біт */
} ldr_params_t;

/* GL5528: R10 = 10–20 кОм (беремо середину 15 кОм), gamma = 0.6 */
#define LDR_GL5528_PARAMS { 3300u, 10000u, 15000u, 600u, 4095u }

uint32_t ldr_raw_to_mv(const ldr_params_t *p, uint16_t raw);
/* false — вузол на рівні VREF (обрив або повна темрява) */
bool ldr_mv_to_ohm(const ldr_params_t *p, uint32_t mv, uint32_t *ohm);
/* Оцінка освітленості, лк; 0 — якщо опір не визначений */
uint32_t ldr_raw_to_lux(const ldr_params_t *p, uint16_t raw);
/* Обернена задача: очікуваний код АЦП для заданої освітленості (для тестів і перевірки правдоподібності) */
uint16_t ldr_lux_to_raw(const ldr_params_t *p, uint32_t lux);

#endif /* LDR_H */
