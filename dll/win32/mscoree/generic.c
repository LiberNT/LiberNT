/*
 * PROJECT:     LiberNT .NET Framework shim
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forward the shim exports on architectures whose caller removes the arguments
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shim.h"

#define MSCOREE_PARAMETERS ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4, ULONG_PTR A5, ULONG_PTR A6, \
                           ULONG_PTR A7, ULONG_PTR A8, ULONG_PTR A9, ULONG_PTR A10, ULONG_PTR A11, ULONG_PTR A12
#define MSCOREE_ARGUMENTS A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12

/* FIXME: on a 32-bit target other than x86 the high half of a 64-bit result (ND_RI8) is lost */
typedef ULONG_PTR (WINAPI *MSCOREE_TARGET)(MSCOREE_PARAMETERS);

C_ASSERT(sizeof(ULONG_PTR) == sizeof(ULONGLONG) || sizeof(ULONG_PTR) == sizeof(ULONG));

#define MSCOREE_EXPORT(Name, Ordinal, StackBytes, Kind) \
    C_ASSERT(StackBytes <= 12 * sizeof(ULONG)); \
    ULONG_PTR WINAPI Name(MSCOREE_PARAMETERS); \
    ULONG_PTR WINAPI Name(MSCOREE_PARAMETERS) \
    { \
        return ((MSCOREE_TARGET)MscoreeResolve(Ordinal))(MSCOREE_ARGUMENTS); \
    }
#include "exports.h"
#undef MSCOREE_EXPORT

static ULONG_PTR WINAPI MscoreeFailWithoutRuntime(VOID)
{
    return (ULONG_PTR)(LONG)CLR_E_SHIM_RUNTIMELOAD;
}

static ULONG_PTR WINAPI MscoreeZeroWithoutRuntime(VOID)
{
    return 0;
}

PVOID MscoreeArchFallback(MSCOREE_KIND Kind, USHORT StackBytes)
{
    UNREFERENCED_PARAMETER(StackBytes);

    ASSERT(Kind == MSCOREE_KIND_ERROR || Kind == MSCOREE_KIND_ZERO);
    return Kind == MSCOREE_KIND_ZERO ? (PVOID)MscoreeZeroWithoutRuntime : (PVOID)MscoreeFailWithoutRuntime;
}
