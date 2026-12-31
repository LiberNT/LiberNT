/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The files of the loader and of its runtime support that make up the unit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "dll/ntdll/rtl/dllredirect.c"
#include "dll/ntdll/rtl/imageheader.c"
#include "dll/ntdll/rtl/usersupp.c"
#include "dll/ntdll/ldr/dllname.c"
#include "dll/ntdll/ldr/ldrcall.c"
#include "dll/ntdll/ldr/ldrchecksum.c"
#include "dll/ntdll/ldr/ldrcompat.c"
#include "dll/ntdll/ldr/ldrddag.c"
#include "dll/ntdll/ldr/ldrdelay.c"
#include "dll/ntdll/ldr/ldrdll.c"
#include "dll/ntdll/ldr/ldrentry.c"
#include "dll/ntdll/ldr/ldrfind.c"
#include "dll/ntdll/ldr/ldrload.c"
#include "dll/ntdll/ldr/ldrlock.c"
#include "dll/ntdll/ldr/ldrmap.c"
#include "dll/ntdll/ldr/ldrname.c"
#include "dll/ntdll/ldr/ldrproc.c"
#include "dll/ntdll/ldr/ldrquery.c"
#include "dll/ntdll/ldr/ldrrelease.c"
#include "dll/ntdll/ldr/ldrshim.c"
#ifdef HOST_REAL_START
#include "submodules/host-tests/ntdll/startunits.h"
#endif
#ifdef HOST_REAL_IMPORTS
#include "dll/ntdll/ldr/ldrpe.c"
#endif
#include "sdk/lib/apisets/apisets.c"
#include "sdk/lib/apisets/apisets.table.c"
