/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor's private calls into win32k, one per operation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winternl.h>
#include <libernt/dwmframe.h>

NTSTATUS
NTAPI
DwmKmAttach(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmGetFrame(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

BOOL
NTAPI
DwmKmIsEnabled(
    _In_ ULONG_PTR Param)
{
    /* TODO: ask win32kfull whether a compositor is attached once its composition is ported; none is until then */
    UNREFERENCED_PARAMETER(Param);
    return FALSE;
}

NTSTATUS
NTAPI
DwmKmOpenSurface(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmDxSurface(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmSetBlur(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmSetGpuOutput(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmFlush(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmPresented(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmDComposition(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to W32kDCompositionCall in win32kbase once the compositor attach is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
DwmKmChrome(
    _In_ ULONG_PTR Param)
{
    /* TODO: carry the request to win32kfull once its composition is ported; there is no compositor until then */
    UNREFERENCED_PARAMETER(Param);
    return STATUS_NOT_IMPLEMENTED;
}
