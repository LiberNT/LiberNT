/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Documents, pages and spooler messages of printer DCs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdip.h"

/* TODO: printer DCs of kernel and user-mode printer drivers; win32k opens none, so every DC refuses the document calls */
/* FIXME: the result and last error a display, memory or information DC gets stand in until measured */
static
BOOL
W32kRefusePrintDc(
    _In_ HDC Handle)
{
    PW32K_DC Dc = W32kReferenceDc(Handle);

    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    ASSERT(Dc->Kind == W32kDcDisplay || Dc->Kind == W32kDcMemory || Dc->Kind == W32kDcInfo);
    W32kDereferenceGdiObject(Dc);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

INT
APIENTRY
NtGdiStartDoc(
    _In_ HDC Handle,
    _In_ DOCINFOW *Info,
    _Out_opt_ BOOL *Banding,
    _In_ INT Job)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(Banding);
    UNREFERENCED_PARAMETER(Job);
    return W32kRefusePrintDc(Handle);
}

BOOL
APIENTRY
NtGdiStartPage(
    _In_ HDC Handle)
{
    PAGED_CODE();

    return W32kRefusePrintDc(Handle);
}

BOOL
APIENTRY
NtGdiEndPage(
    _In_ HDC Handle)
{
    PAGED_CODE();

    return W32kRefusePrintDc(Handle);
}

BOOL
APIENTRY
NtGdiEndDoc(
    _In_ HDC Handle)
{
    PAGED_CODE();

    return W32kRefusePrintDc(Handle);
}

BOOL
APIENTRY
NtGdiAbortDoc(
    _In_ HDC Handle)
{
    PAGED_CODE();

    return W32kRefusePrintDc(Handle);
}

BOOL
APIENTRY
NtGdiResetDC(
    _In_ HDC Handle,
    _In_opt_ LPDEVMODEW DevMode,
    _Out_opt_ PBOOL Banding,
    _In_opt_ PVOID DriverInfo,
    _Out_opt_ PVOID UserModeDhpdev)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DevMode);
    UNREFERENCED_PARAMETER(Banding);
    UNREFERENCED_PARAMETER(DriverInfo);
    UNREFERENCED_PARAMETER(UserModeDhpdev);
    return W32kRefusePrintDc(Handle);
}

INT
APIENTRY
NtGdiGetSpoolMessage(
    _In_ PVOID Message,
    _In_ DWORD MessageSize,
    _In_ PVOID Reply,
    _In_ DWORD ReplySize)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(MessageSize);
    UNREFERENCED_PARAMETER(Reply);
    UNREFERENCED_PARAMETER(ReplySize);
    /* TODO: the requests kernel printer drivers send to the spooler; without printer DCs there is never one */
    return 0;
}

/* TODO: kernel and user-mode printer drivers; with none loaded, no DC bands and no printer driver object exists */
BOOL
APIENTRY
NtGdiDoBanding(
    _In_ HDC Handle,
    _In_ BOOL Start,
    _Out_ POINTL *Origin,
    _Out_ PSIZE Size)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Start);
    UNREFERENCED_PARAMETER(Origin);
    UNREFERENCED_PARAMETER(Size);
    return FALSE;
}

ULONG
APIENTRY
NtGdiGetPerBandInfo(
    _In_ HDC Handle,
    _Inout_ PVOID Info)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Info);
    return GDI_ERROR;
}

BOOL
APIENTRY
NtGdiUnloadPrinterDriver(
    _In_reads_bytes_(Size) LPWSTR DriverName,
    _In_ ULONG Size)
{
    UNREFERENCED_PARAMETER(DriverName);
    UNREFERENCED_PARAMETER(Size);
    return TRUE;
}

BOOL
APIENTRY
NtGdiSetPUMPDOBJ(
    _In_opt_ HANDLE Umpd,
    _In_ BOOL StoreId,
    _Inout_opt_ HANDLE *UmpdOut,
    _Out_opt_ BOOL *Wow64)
{
    UNREFERENCED_PARAMETER(Umpd);
    UNREFERENCED_PARAMETER(StoreId);
    UNREFERENCED_PARAMETER(UmpdOut);
    UNREFERENCED_PARAMETER(Wow64);
    return FALSE;
}

BOOL
APIENTRY
NtGdiUMPDEngFreeUserMem(
    _In_ PVOID *Memory)
{
    UNREFERENCED_PARAMETER(Memory);
    return FALSE;
}
