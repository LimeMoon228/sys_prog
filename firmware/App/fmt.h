#ifndef FMT_H
#define FMT_H

/* Мінімальне форматування рядків замість vsnprintf з newlib-nano (≈ 2,8 КБ flash разом із malloc, який той тягне).
   Підтримується рівно те, що використовує прошивка: %s %c %d %u %X %%, довжина l, прапорці + і 0, ширина 1–9.
   Результат завжди завершується нулем; повертається довжина без нуля (обрізана до size − 1). */

#include <stdarg.h>
#include <stddef.h>

size_t fmt_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
size_t fmt_snprintf(char *buf, size_t size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

#endif /* FMT_H */
