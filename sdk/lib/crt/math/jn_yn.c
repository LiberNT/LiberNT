#include <math.h>
#include <float.h>
#include "ieee754/ieee754.h"

typedef int fpclass_t;
fpclass_t _fpclass(double __d);
int *_errno(void);

static double MakeDouble(unsigned long long Bits)
{
  union { unsigned long long l; double d; } u;
  u.l = Bits;
  return u.d;
}

/*
 * @unimplemented
 */
double _jn(int n, double num)
{
  if (num == 0.0)
  {
    if (n == 0)
      return 1.0;
    if (n == 1)
      return num;
    if (n == -1)
      return -num;
    return 0.0;
  }
  if (_isnan(num))
  {
    double result = num + num;
    return (n < 0 && (n & 1)) ? -result : result;
  }
  if (!_finite(num))
  {
    *_errno() = EDOM;
    return MakeDouble(0xFFF8000000000000ULL);
  }
  return __ieee754_jn(n, num);
}

/*
 * @implemented
 */
double _yn(int order, double num)
{
  if (_isnan(num))
    return num + num;
  if (num == 0.0)
  {
    *_errno() = ERANGE;
    if (order == 0 || order == 1)
      return -HUGE_VAL;
    if (order == -1 || (order == 2 && _fpclass(num) == _FPCLASS_NZ))
      return HUGE_VAL;
    return MakeDouble(0xFFF8000000000000ULL);
  }
  if (!_finite(num) || num < 0.0)
  {
    *_errno() = EDOM;
    return MakeDouble(0xFFF8000000000000ULL);
  }
  return __ieee754_yn(order, num);
}
