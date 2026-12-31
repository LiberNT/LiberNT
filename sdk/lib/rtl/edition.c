/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Product type reported for a requested system version
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

BOOLEAN
NTAPI
RtlGetProductInfo(ULONG Major, ULONG Minor, ULONG ServicePackMajor, ULONG ServicePackMinor, PULONG Product)
{
    NT_PRODUCT_TYPE Type;

    UNREFERENCED_PARAMETER(ServicePackMajor);
    UNREFERENCED_PARAMETER(ServicePackMinor);

    if (!Product)
        return FALSE;

    *Product = PRODUCT_UNDEFINED;
    if (Major < 6 || !RtlGetNtProductType(&Type))
        return FALSE;

    switch (Type)
    {
        case NtProductWinNt:
            /* Version 6.0 has no Professional edition; its equivalent is Business. */
            *Product = (Major == 6 && Minor == 0) ? PRODUCT_BUSINESS : PRODUCT_PROFESSIONAL;
            return TRUE;

        case NtProductLanManNt:
            *Product = PRODUCT_ENTERPRISE_SERVER;
            return TRUE;

        case NtProductServer:
            *Product = PRODUCT_STANDARD_SERVER;
            return TRUE;
    }

    return FALSE;
}
