/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The runtime library routines that the segment space uses
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <intrin.h>
/* rtl.h declares these as functions */
#undef _byteswap_ushort
#undef _byteswap_ulong
#undef _byteswap_uint64
#include <rtl.h>
VOID NTAPI KeBugCheckEx(ULONG, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);
#include "sdk/lib/rtl/rbtree.c"
#include "sdk/lib/rtl/bitmap.c"
