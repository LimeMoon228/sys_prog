#include "fmt.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  char *buf;
  size_t size;
  size_t len;        /* без flush — скільки символів сформовано; з flush — заповнення buf */
  fmt_flush_t flush;
  void *ctx;
  size_t total;      /* з flush — скільки вже віддано */
} out_t;

static void put(out_t *o, char c)
{
  if (o->flush != NULL)
  {
    o->buf[o->len++] = c;
    if (o->len == o->size)
    {
      o->flush(o->ctx, o->buf, o->len);
      o->total += o->len;
      o->len = 0;
    }
    return;
  }
  if (o->len + 1u < o->size)
  {
    o->buf[o->len] = c;
  }
  o->len++;
}

static void put_num(out_t *o, uint32_t v, unsigned base, bool neg, bool plus, char pad, unsigned width)
{
  char tmp[12];
  unsigned n = 0;

  do
  {
    unsigned d = v % base;
    tmp[n++] = (char)((d < 10u) ? '0' + d : 'A' + d - 10u);
    v /= base;
  } while (v != 0u);
  if (neg || plus)
  {
    tmp[n++] = neg ? '-' : '+';
  }
  while (n < width)
  {
    put(o, pad);
    width--;
  }
  while (n > 0u)
  {
    put(o, tmp[--n]);
  }
}

static void format(out_t *o, const char *fmt, va_list ap)
{
  for (; *fmt != '\0'; fmt++)
  {
    bool plus = false;
    bool lng = false;
    char pad = ' ';
    unsigned width = 0;

    if (*fmt != '%')
    {
      put(o, *fmt);
      continue;
    }
    fmt++;
    if (*fmt == '+')
    {
      plus = true;
      fmt++;
    }
    if (*fmt == '0')
    {
      pad = '0';
      fmt++;
    }
    if (*fmt >= '1' && *fmt <= '9')
    {
      width = (unsigned)(*fmt++ - '0');
    }
    if (*fmt == 'l')
    {
      lng = true;
      fmt++;
    }
    switch (*fmt)
    {
      case 'd':
      {
        int32_t v = lng ? (int32_t)va_arg(ap, long) : (int32_t)va_arg(ap, int);
        put_num(o, (v < 0) ? (uint32_t)(-(v + 1)) + 1u : (uint32_t)v, 10u, v < 0, plus, pad, width);
        break;
      }
      case 'u':
      case 'X':
      {
        uint32_t v = lng ? (uint32_t)va_arg(ap, unsigned long) : (uint32_t)va_arg(ap, unsigned);
        put_num(o, v, (*fmt == 'u') ? 10u : 16u, false, false, pad, width);
        break;
      }
      case 's':
      {
        const char *s = va_arg(ap, const char *);
        while (*s != '\0')
        {
          put(o, *s++);
        }
        break;
      }
      case 'c':
        put(o, (char)va_arg(ap, int));
        break;
      case '\0':
        fmt--;   /* '%' у кінці рядка */
        break;
      default:
        put(o, *fmt);
        break;
    }
  }
}

size_t fmt_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
  out_t o = { buf, size, 0, NULL, NULL, 0 };

  format(&o, fmt, ap);
  if (size > 0u)
  {
    buf[(o.len < size) ? o.len : size - 1u] = '\0';
  }
  return (o.len < size) ? o.len : (size > 0u ? size - 1u : 0u);
}

size_t fmt_snprintf(char *buf, size_t size, const char *fmt, ...)
{
  va_list ap;
  size_t n;
  va_start(ap, fmt);
  n = fmt_vsnprintf(buf, size, fmt, ap);
  va_end(ap);
  return n;
}

size_t fmt_vstream(char *buf, size_t size, fmt_flush_t flush, void *ctx, const char *fmt, va_list ap)
{
  out_t o = { buf, size, 0, flush, ctx, 0 };

  format(&o, fmt, ap);
  if (o.len > 0u)
  {
    flush(ctx, buf, o.len);
    o.total += o.len;
  }
  return o.total;
}
