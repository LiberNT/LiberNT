/* Copyright (C) 1994 DJ Delorie, see COPYING.DJ for details */
#include <precomp.h>

#if (_MSC_VER >= 1920)
#pragma function(ldiv)
#endif

/*
 * @implemented
 */
ldiv_t
ldiv(long num, long denom)
{
  ldiv_t r;

  r.quot = num / denom;
  r.rem = num % denom;
  return r;
}
