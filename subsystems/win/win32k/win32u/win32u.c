/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The win32u.dll exports that are not system call stubs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>

/* The exports of services the system service table no longer has all run one body */

ULONG_PTR NTAPI Win32uRetiredService0(VOID)
{
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService1(ULONG_PTR A1)
{
    UNREFERENCED_PARAMETER(A1);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService2(ULONG_PTR A1, ULONG_PTR A2)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService3(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService4(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    UNREFERENCED_PARAMETER(A4);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService5(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4, ULONG_PTR A5)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    UNREFERENCED_PARAMETER(A4);
    UNREFERENCED_PARAMETER(A5);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService6(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4, ULONG_PTR A5, ULONG_PTR A6)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    UNREFERENCED_PARAMETER(A4);
    UNREFERENCED_PARAMETER(A5);
    UNREFERENCED_PARAMETER(A6);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService9(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4, ULONG_PTR A5, ULONG_PTR A6, ULONG_PTR A7, ULONG_PTR A8, ULONG_PTR A9)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    UNREFERENCED_PARAMETER(A4);
    UNREFERENCED_PARAMETER(A5);
    UNREFERENCED_PARAMETER(A6);
    UNREFERENCED_PARAMETER(A7);
    UNREFERENCED_PARAMETER(A8);
    UNREFERENCED_PARAMETER(A9);
    /* TODO: the result the retired services return */
    return 0;
}

ULONG_PTR NTAPI Win32uRetiredService12(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4, ULONG_PTR A5, ULONG_PTR A6, ULONG_PTR A7, ULONG_PTR A8, ULONG_PTR A9, ULONG_PTR A10, ULONG_PTR A11, ULONG_PTR A12)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    UNREFERENCED_PARAMETER(A4);
    UNREFERENCED_PARAMETER(A5);
    UNREFERENCED_PARAMETER(A6);
    UNREFERENCED_PARAMETER(A7);
    UNREFERENCED_PARAMETER(A8);
    UNREFERENCED_PARAMETER(A9);
    UNREFERENCED_PARAMETER(A10);
    UNREFERENCED_PARAMETER(A11);
    UNREFERENCED_PARAMETER(A12);
    /* TODO: the result the retired services return */
    return 0;
}

PVOID NTAPI ABI_Get_ForegroundWindow(ULONG_PTR A1)
{
    UNREFERENCED_PARAMETER(A1);
    /* TODO: the shared foreground window field this accessor returns */
    return NULL;
}

PVOID NTAPI ABI_Get_apfnClientWorkerNtDll(ULONG_PTR A1)
{
    UNREFERENCED_PARAMETER(A1);
    /* TODO: the client worker table these accessors return */
    return NULL;
}

ULONG_PTR NTAPI ABI_Get_currentMonitorTopologyId(ULONG_PTR A1)
{
    UNREFERENCED_PARAMETER(A1);
    /* TODO: the monitor topology identifier this accessor returns */
    return 0;
}

PVOID NTAPI ABI_Get_tooltipStrings(ULONG_PTR A1)
{
    UNREFERENCED_PARAMETER(A1);
    /* TODO: the tooltip strings this accessor returns */
    return NULL;
}

/* FIXME: zero-filled; the values of the dispatch table are not published here */
const UCHAR gDispatchTableValues[24] = { 0 };
