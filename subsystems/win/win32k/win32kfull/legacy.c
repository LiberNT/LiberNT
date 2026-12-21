/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Services of older user components: DDE instances, 16-bit classes, the code page tables, CSRSS and Terminal Server controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <ddeml.h>

#define W32K_CODE_PAGE_TABLE 256

static
BOOLEAN
W32kLegacyCallerTrusted(VOID)
{
    if (SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return TRUE;
    W32kSetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

/* TODO: DDE instances kept by the kernel; the DDE management library keeps its instances in user mode */
UINT
APIENTRY
NtUserDdeInitialize(
    _Out_opt_ PHANDLE Instance,
    _Out_opt_ HWND *EventWindow,
    _Out_opt_ PDWORD MonitorFlags,
    _In_ DWORD Commands,
    _In_opt_ PVOID Callback)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(EventWindow);
    UNREFERENCED_PARAMETER(MonitorFlags);
    UNREFERENCED_PARAMETER(Commands);
    UNREFERENCED_PARAMETER(Callback);
    return DMLERR_SYS_ERROR;
}

/* TODO: DDE instances kept by the kernel; none is ever created */
UINT
APIENTRY
NtUserUpdateInstance(
    _In_ HANDLE Instance,
    _Inout_opt_ PDWORD MonitorFlags,
    _In_ DWORD Commands)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(MonitorFlags);
    UNREFERENCED_PARAMETER(Commands);
    return DMLERR_INVALIDPARAMETER;
}

/* TODO: DDE instances kept by the kernel; none is ever created */
BOOL
APIENTRY
NtUserCsDdeUninitialize(
    _In_ HANDLE Instance)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Instance);
    W32kSetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

/* TODO: DDE monitor events; there are no kernel DDE instances to report them to */
DWORD
APIENTRY
NtUserEvent(
    _In_opt_ PVOID Event)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Event);
    return DMLERR_INVALIDPARAMETER;
}

/* The OEM to ANSI and ANSI to OEM tables of the system code pages, one byte for each of the 256 values */
BOOL
APIENTRY
NtUserInitAnsiOem(
    _Out_writes_bytes_(W32K_CODE_PAGE_TABLE) PCHAR UserOemToAnsi,
    _Out_writes_bytes_(W32K_CODE_PAGE_TABLE) PCHAR UserAnsiToOem)
{
    CHAR OemToAnsi[W32K_CODE_PAGE_TABLE], AnsiToOem[W32K_CODE_PAGE_TABLE];
    NTSTATUS Status = STATUS_SUCCESS;
    WCHAR Char;
    ULONG Index;
    CHAR Byte;

    PAGED_CODE();

    for (Index = 0; Index < W32K_CODE_PAGE_TABLE; Index++)
    {
        Byte = (CHAR)Index;
        OemToAnsi[Index] = Byte;
        if (NT_SUCCESS(RtlOemToUnicodeN(&Char, sizeof(Char), NULL, &Byte, sizeof(Byte))))
            RtlUnicodeToMultiByteN(&OemToAnsi[Index], sizeof(CHAR), NULL, &Char, sizeof(Char));
        AnsiToOem[Index] = Byte;
        if (NT_SUCCESS(RtlMultiByteToUnicodeN(&Char, sizeof(Char), NULL, &Byte, sizeof(Byte))))
            RtlUnicodeToOemN(&AnsiToOem[Index], sizeof(CHAR), NULL, &Char, sizeof(Char));
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserOemToAnsi, sizeof(OemToAnsi), sizeof(CHAR));
        ProbeForWrite(UserAnsiToOem, sizeof(AnsiToOem), sizeof(CHAR));
        RtlCopyMemory(UserOemToAnsi, OemToAnsi, sizeof(OemToAnsi));
        RtlCopyMemory(UserAnsiToOem, AnsiToOem, sizeof(AnsiToOem));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* TODO: classes of 16-bit modules; there is no 16-bit subsystem, so none exists */
PVOID
APIENTRY
NtUserGetWOWClass(
    _In_opt_ HINSTANCE Instance,
    _In_ PCUNICODE_STRING ClassName)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(ClassName);
    W32kSetLastError(ERROR_CLASS_DOES_NOT_EXIST);
    return NULL;
}

/* TODO: the desktop a 16-bit task starts on; there is no 16-bit subsystem */
/* FIXME: the status returned is not measured */
NTSTATUS
APIENTRY
NtUserResolveDesktopForWOW(
    _Inout_ PUNICODE_STRING Desktop)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Desktop);
    return STATUS_NOT_SUPPORTED;
}

/* TODO: CSRSS switching to and from the desktop it shows hard errors on; hard errors are shown on the input desktop */
/* FIXME: the status returned is not measured */
NTSTATUS
APIENTRY
NtUserHardErrorControl(
    _In_ DWORD Command,
    _In_opt_ HANDLE Thread,
    _Inout_opt_ PVOID RestoreData)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Command);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(RestoreData);
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return STATUS_ACCESS_DENIED;
    return STATUS_NOT_SUPPORTED;
}

/* TODO: the information classes of a thread that CSRSS queries; none is measured */
NTSTATUS
APIENTRY
NtUserQueryInformationThread(
    _In_ HANDLE Thread,
    _In_ DWORD InfoClass,
    _Out_writes_bytes_opt_(Size) PVOID Info,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(InfoClass);
    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(Size);
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return STATUS_ACCESS_DENIED;
    return STATUS_INVALID_INFO_CLASS;
}

/* TODO: the information classes of a thread that CSRSS sets; none is measured */
NTSTATUS
APIENTRY
NtUserSetInformationThread(
    _In_ HANDLE Thread,
    _In_ DWORD InfoClass,
    _In_reads_bytes_opt_(Size) PVOID Info,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(InfoClass);
    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(Size);
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return STATUS_ACCESS_DENIED;
    return STATUS_INVALID_INFO_CLASS;
}

/* TODO: display controls of a Terminal Server protocol driver; there is none */
BOOL
APIENTRY
NtUserCtxDisplayIOCtl(
    _In_ DWORD Code,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Code);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    if (!W32kLegacyCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the statistics of the Terminal Server display protocol; there is no protocol driver */
BOOL
APIENTRY
NtUserRemoteThinwireStats(
    _Out_opt_ PVOID Stats)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Stats);
    if (!W32kLegacyCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the Terminal Server information of the window station; its layout is not measured */
BOOL
APIENTRY
NtUserGetWinStationInfo(
    _Out_opt_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Info);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: call procedure data for A and W window procedures; procedures are converted through their winproc handles in user mode */
ULONG_PTR
APIENTRY
NtUserGetCPD(
    _In_ HWND Handle,
    _In_ DWORD Flags,
    _In_ ULONG_PTR Procedure)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Procedure);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return 0;
}

/* TODO: the default window procedure's text in the large string layout, whose shape is not measured */
BOOL
APIENTRY
NtUserDefSetText(
    _In_ HWND Handle,
    _In_opt_ PVOID Text)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Text);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the OEM system bitmaps; the frame is drawn without them */
BOOL
APIENTRY
NtUserGetOemBitmapSize(
    _In_ DWORD Bitmap,
    _Out_opt_ PSIZE Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Bitmap);
    UNREFERENCED_PARAMETER(Size);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

/* TODO: the OEM system bitmaps; the frame is drawn without them */
BOOL
APIENTRY
NtUserBitBltSysBmp(
    _In_ HDC Dc,
    _In_ INT X,
    _In_ INT Y,
    _In_ DWORD Bitmap,
    _In_ DWORD Rop)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Dc);
    UNREFERENCED_PARAMETER(X);
    UNREFERENCED_PARAMETER(Y);
    UNREFERENCED_PARAMETER(Bitmap);
    UNREFERENCED_PARAMETER(Rop);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

/* TODO: offsets into the desktop heap of a window's menus; menus are not kept in a mapped desktop heap, so there is none */
ULONG_PTR
APIENTRY
NtUserGetSysMenuOffset(
    _In_ HWND Handle)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    return 0;
}

/* TODO: offsets into the desktop heap of a window's menus; menus are not kept in a mapped desktop heap, so there is none */
NTSTATUS
APIENTRY
NtUserDWP_GetEnabledPopupOffset(
    _In_ HWND Handle)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    return STATUS_NOT_FOUND;
}

/* TODO: the input locale information of a keyboard layout; its layout is not measured, so none is returned */
BOOL
APIENTRY
NtUserGetInputLocaleInfo(
    _In_opt_ HKL Layout,
    _Out_opt_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Layout);
    UNREFERENCED_PARAMETER(Info);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: a monitor's part of the desktop painted on request; the monitor's desktop is painted by the desktop window */
BOOL
APIENTRY
NtUserPaintMonitor(
    _In_ HMONITOR Monitor,
    _In_ HDC Dc,
    _In_opt_ const RECT *Rect)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Monitor);
    UNREFERENCED_PARAMETER(Dc);
    UNREFERENCED_PARAMETER(Rect);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: updating a set of windows at once; each window updates on its own */
BOOL
APIENTRY
NtUserUpdateWindows(
    _In_opt_ PVOID Windows,
    _In_ ULONG Count)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Windows);
    UNREFERENCED_PARAMETER(Count);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}
