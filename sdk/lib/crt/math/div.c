/* Copyright (C) 1994 DJ Delorie, see COPYING.DJ for details */
#include <precomp.h>

#if (_MSC_VER >= 1920)
#pragma function(div)
#endif

/*
 * @implemented
 */
div_t
CDECL
div(int num, int denom)
{
  div_t r;

  r.quot = num / denom;
  r.rem = num % denom;
  return r;
}
