/*
 * PROJECT:     LiberNT Font Driver Host
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Definitions the Wine font backend takes from win32u
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>
#include "ntgdi.h"
#include "fontbackend.h"

static inline INT GDI_ROUND(double val)
{
    return (int)floor(val + 0.5);
}

extern CPTABLEINFO ansi_cp;

CPTABLEINFO *get_cptable(WORD cp);
DWORD win32u_mbtowc(CPTABLEINFO *info, WCHAR *dst, DWORD dstlen, const char *src, DWORD srclen);
DWORD win32u_wctomb(CPTABLEINFO *info, char *dst, DWORD dstlen, const WCHAR *src, DWORD srclen);
NTSTATUS ntdll_get_unix_file_name(const WCHAR *nt_name, char **name, UINT disposition);
NTSTATUS ntdll_get_dos_file_name(const char *name, WCHAR **nt_name, UINT disposition);
static inline WCHAR *towstr(const char *str)
{
    DWORD len = (DWORD)strlen(str) + 1;
    WCHAR *ret = malloc(len * sizeof(WCHAR));

    if (ret != NULL)
        win32u_mbtowc(&ansi_cp, ret, len, str, len);
    return ret;
}

BOOL host_map_file(const char *name, void **data, SIZE_T *size, ULONG64 *dev, ULONG64 *ino);
void host_unmap_file(void *data);
