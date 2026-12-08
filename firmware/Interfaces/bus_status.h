#ifndef BUS_STATUS_H
#define BUS_STATUS_H

typedef enum {
  BUS_OK = 0,
  BUS_NACK,     /* I2C: пристрій не відповів ACK */
  BUS_TIMEOUT,
  BUS_ERROR,
} bus_status_t;

static inline const char *bus_status_str(bus_status_t s)
{
  switch (s)
  {
    case BUS_OK:      return "OK";
    case BUS_NACK:    return "NACK";
    case BUS_TIMEOUT: return "TIMEOUT";
    default:          return "ERROR";
  }
}

#endif /* BUS_STATUS_H */
