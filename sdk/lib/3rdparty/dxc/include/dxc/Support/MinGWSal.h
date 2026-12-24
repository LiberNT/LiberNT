//===- MinGWSal.h - SAL annotations missing from MinGW headers -*- C++ -*-===//
// This file is distributed under the University of Illinois Open Source
// License. See LICENSE.TXT for details.
//===----------------------------------------------------------------------===//

#pragma once

#include <assert.h>

#ifndef ATLASSERT
#define ATLASSERT(expr) assert(expr)
#endif
#ifndef __in_range
#define __in_range(lb, ub)
#endif
#ifndef __field_ecount_part
#define __field_ecount_part(size, init)
#endif
#ifndef __in_ecount
#define __in_ecount(size)
#endif
#ifndef __out_ecount
#define __out_ecount(size)
#endif

#ifndef __override
#define __override
#endif
