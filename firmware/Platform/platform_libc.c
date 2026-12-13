/* Компактні memcpy, memset, strcmp замість оптимізованих версій newlib-nano (ЛР4): разом ≈ 0,4 КБ flash, а ядру
   FreeRTOS у 32 КБ STM32C031C6 бракувало місця. Копіювання побайтне: найбільший блок у прошивці — очищення кадру
   OLED (1 КБ, раз на 500 мс, ≈ 0,1 мс), решта — десятки байтів, тож різниця в часі нехтовно мала.
   no-tree-loop-distribute-patterns: інакше GCC розпізнає цикл і замінить його викликом memcpy — рекурсія */

#include <stddef.h>
#include <stdint.h>

#define LIBC_FN __attribute__((used, optimize("no-tree-loop-distribute-patterns")))

LIBC_FN void *memcpy(void *dst, const void *src, size_t n)
{
  uint8_t *d = (uint8_t *)dst;
  const uint8_t *s = (const uint8_t *)src;
  while (n-- > 0u)
  {
    *d++ = *s++;
  }
  return dst;
}

LIBC_FN void *memset(void *dst, int c, size_t n)
{
  uint8_t *d = (uint8_t *)dst;
  while (n-- > 0u)
  {
    *d++ = (uint8_t)c;
  }
  return dst;
}

LIBC_FN int strcmp(const char *a, const char *b)
{
  while (*a != '\0' && *a == *b)
  {
    a++;
    b++;
  }
  return (int)(unsigned char)*a - (int)(unsigned char)*b;
}
