/* Copyright (C) 1994 DJ Delorie, see COPYING.DJ for details */
#include <errno.h>
#include <math.h>

#ifdef _MSC_VER
#pragma function(sinh)
#endif

/*
 * @implemented
 */
double sinh(double x)
{
 if (x != x)
 {
     unsigned long long u64 = *(unsigned long long *)&x;

     u64 |= 0x0008000000000000ULL;
     return *(double *)&u64;
 }

 const double a = fabs(x);
 double half, result;

 if (a < 0x1p-28)
   return x;
 if (a < 22.0)
 {
   const double e = exp(a);
   result = (e - 1.0/e) / 2.0;
 }
 else
 {
   half = exp(0.5 * a);
   result = (0.5 * half) * half;
   if (isinf(result) && !isinf(a))
     errno = ERANGE;
 }
 return (x < 0.0) ? -result : result;
}
