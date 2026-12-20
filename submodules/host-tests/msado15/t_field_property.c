/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO field property allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define timeval host_timeval
#define u_long host_u_long
#define fd_set host_fd_set
#define select host_select
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#undef timeval
#undef u_long
#undef fd_set
#undef select

#undef LONG_MAX
#define LONG_MAX INT32_MAX
#define WINE_NO_TRACE_MSGS
#define wcsicmp _wcsicmp
#define wcsnicmp _wcsnicmp

static void *FailAllocation(size_t Size)
{
    return NULL;
}

#define malloc FailAllocation
#include "dll/win32/msado15/recordset.c"
#undef malloc

int main(void)
{
    struct field Field = {0};
    Property *Output = (Property *)&Field;
    VARIANT Index;
    HRESULT Result;

    V_VT(&Index) = VT_BSTR;
    V_BSTR(&Index) = L"Optimize";
    Result = field_props_get_Item(&Field.Properties_iface, Index, &Output);
    if (Result != E_OUTOFMEMORY || Output != NULL)
    {
        printf("Optimize returned %#x, property %p\n", (unsigned)Result, Output);
        return 1;
    }
    printf("1 check, 0 failures\n");
    return 0;
}
