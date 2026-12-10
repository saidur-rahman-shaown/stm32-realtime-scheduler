#ifndef TELEMETRY_TEXT_H
#define TELEMETRY_TEXT_H

#include <stdint.h>

/* Append decimal digits without a terminator. The caller provides ten bytes. */
static inline char *telemetry_append_u32(char *out, uint32_t value)
{
  char *first = out;
  do
  {
    *out++ = (char)('0' + value % 10U);
    value /= 10U;
  } while (value != 0U);

  for (char *last = out - 1; first < last; ++first, --last)
  {
    const char digit = *first;
    *first = *last;
    *last = digit;
  }
  return out;
}

#endif
