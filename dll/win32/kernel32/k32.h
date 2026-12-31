/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System headers of all sources of kernel32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WIN32_NO_STATUS
#define NTOS_MODE_USER

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <winbase_undoc.h>
#include <wingdi.h>
#include <winnls.h>
#include <winreg.h>
#include <wincon.h>
#include <wincon_undoc.h>
#include <winuser.h>
#include <regstr.h>
#include <tlhelp32.h>

#include <ndk/cmfuncs.h>
#include <ndk/exfuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/iotypes.h>
#include <ndk/kdtypes.h>
#include <ndk/kefuncs.h>
#include <ndk/ldrfuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/sefuncs.h>
#include <ndk/setypes.h>
#include <ndk/umfuncs.h>
#include <ntstrsafe.h>
#include <mountmgr.h>
#include <pseh/pseh2.h>
#include <wine/unicode.h>

#include <csr/csr.h>
#include <win/base.h>
#include <win/basemsg.h>
#include <win/vdm.h>

#include "include/kernel32.h"
