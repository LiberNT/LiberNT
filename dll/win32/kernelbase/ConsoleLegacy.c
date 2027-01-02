/*
 * PROJECT:     LiberNT Kernel Base
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Console entry points outside the console driver protocol
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <wincon_undoc.h>
#include <winbase_undoc.h>
#include <winioctl.h>
#include <winternl.h>
#include "wine/kernelbase.h"

typedef struct _CONSOLE_FS_DEVICE_INFORMATION
{
    DEVICE_TYPE DeviceType;
    ULONG Characteristics;
} CONSOLE_FS_DEVICE_INFORMATION;

static
VOID
ConsoleSetLastNtError(
    _In_ NTSTATUS Status)
{
    SetLastError(RtlNtStatusToDosError(Status));
}

static
BOOL
ConsoleNotImplemented(VOID)
{
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

static
VOID
ConsoleDropShellStartupFlags(VOID)
{
    PEB *Peb = NtCurrentTeb()->Peb;
    IMAGE_NT_HEADERS *Headers = RtlImageNtHeader(Peb->ImageBaseAddress);

    if (!Headers || Headers->OptionalHeader.Subsystem != IMAGE_SUBSYSTEM_WINDOWS_CUI)
        return;

    Peb->ProcessParameters->dwFlags &= ~(STARTF_USEHOTKEY | STARTF_HASSHELLDATA);
}

BOOLEAN
WINAPI
ConDllInitialize(
    _In_ ULONG Reason,
    _In_opt_ PWSTR SessionDir)
{
    WCHAR Path[MAX_PATH];
    UNICODE_STRING FullName = { 0, sizeof(Path), Path };
    PWSTR Name;

    UNREFERENCED_PARAMETER(SessionDir);

    if (Reason != DLL_PROCESS_ATTACH)
        return TRUE;

    ConsoleDropShellStartupFlags();

    /* GetModuleFileNameW can already be hooked, and the imports that the hook uses are not resolved yet */
    if (NT_SUCCESS(LdrGetDllFullName(NULL, &FullName)))
    {
        Name = wcsrchr(Path, L'\\');
        SetConsoleInputExeNameW(Name ? Name + 1 : Path);
    }
    init_console();
    return TRUE;
}

HANDLE
WINAPI
GetStdHandle(
    _In_ DWORD nStdHandle)
{
    RTL_USER_PROCESS_PARAMETERS *Parameters = NtCurrentTeb()->Peb->ProcessParameters;

    switch (nStdHandle)
    {
        case STD_INPUT_HANDLE:
            if (Parameters->dwFlags & STARTF_USEHOTKEY)
                return NULL;
            return Parameters->hStdInput;
        case STD_OUTPUT_HANDLE:
            if (Parameters->dwFlags & STARTF_HASSHELLDATA)
                return NULL;
            return Parameters->hStdOutput;
        case STD_ERROR_HANDLE:
            return Parameters->hStdError;
    }
    SetLastError(ERROR_INVALID_HANDLE);
    return INVALID_HANDLE_VALUE;
}

BOOL
WINAPI
SetStdHandle(
    _In_ DWORD nStdHandle,
    _In_ HANDLE hHandle)
{
    return SetStdHandleEx(nStdHandle, hHandle, NULL);
}

BOOL
WINAPI
SetStdHandleEx(
    _In_ DWORD nStdHandle,
    _In_ HANDLE hHandle,
    _Out_opt_ PHANDLE phPrevValue)
{
    RTL_USER_PROCESS_PARAMETERS *Parameters = NtCurrentTeb()->Peb->ProcessParameters;
    HANDLE *Slot;

    switch (nStdHandle)
    {
        case STD_INPUT_HANDLE:
            Slot = &Parameters->hStdInput;
            break;
        case STD_OUTPUT_HANDLE:
            Slot = &Parameters->hStdOutput;
            break;
        case STD_ERROR_HANDLE:
            Slot = &Parameters->hStdError;
            break;
        default:
            if (phPrevValue)
                *phPrevValue = NULL;
            SetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
    }
    if (phPrevValue)
        *phPrevValue = *Slot;
    *Slot = hHandle;
    return TRUE;
}

HANDLE
WINAPI
OpenConsoleW(
    _In_ LPCWSTR wsName,
    _In_ DWORD dwDesiredAccess,
    _In_ BOOL bInheritHandle,
    _In_ DWORD dwShareMode)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Name;
    HANDLE Handle;
    NTSTATUS Status;

    if (dwShareMode != OPEN_EXISTING)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (wsName && !_wcsicmp(wsName, L"CONIN$"))
        RtlInitUnicodeString(&Name, L"\\Device\\ConDrv\\CurrentIn");
    else if (wsName && !_wcsicmp(wsName, L"CONOUT$"))
        RtlInitUnicodeString(&Name, L"\\Device\\ConDrv\\CurrentOut");
    else
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    InitializeObjectAttributes(&ObjectAttributes, &Name,
                               OBJ_CASE_INSENSITIVE | (bInheritHandle ? OBJ_INHERIT : 0),
                               NULL, NULL);
    Status = NtCreateFile(&Handle, dwDesiredAccess | SYNCHRONIZE | FILE_READ_ATTRIBUTES,
                          &ObjectAttributes, &IoStatusBlock, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        ConsoleSetLastNtError(Status);
        return INVALID_HANDLE_VALUE;
    }
    return Handle;
}

BOOL
WINAPI
VerifyConsoleIoHandle(
    _In_ HANDLE hIoHandle)
{
    CONSOLE_FS_DEVICE_INFORMATION DeviceInfo;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(hIoHandle, &IoStatusBlock, &DeviceInfo,
                                          sizeof(DeviceInfo), FileFsDeviceInformation);
    return NT_SUCCESS(Status) && DeviceInfo.DeviceType == FILE_DEVICE_CONSOLE;
}

BOOL
WINAPI
CloseConsoleHandle(
    _In_ HANDLE hHandle)
{
    return CloseHandle(hHandle);
}

HANDLE
WINAPI
DuplicateConsoleHandle(
    _In_ HANDLE hSourceHandle,
    _In_ DWORD dwDesiredAccess,
    _In_ BOOL bInheritHandle,
    _In_ DWORD dwOptions)
{
    HANDLE Handle;

    if (!DuplicateHandle(GetCurrentProcess(), hSourceHandle, GetCurrentProcess(), &Handle,
                         dwDesiredAccess, bInheritHandle, dwOptions))
    {
        return INVALID_HANDLE_VALUE;
    }
    return Handle;
}

HANDLE
WINAPI
GetConsoleInputWaitHandle(VOID)
{
    return GetStdHandle(STD_INPUT_HANDLE);
}

BOOL
WINAPI
ReadConsoleInputExW(
    _In_ HANDLE hConsoleInput,
    _Out_writes_to_(nLength, *lpNumberOfEventsRead) PINPUT_RECORD lpBuffer,
    _In_ DWORD nLength,
    _Out_ LPDWORD lpNumberOfEventsRead,
    _In_ WORD wFlags)
{
    DWORD Count;

    if (wFlags & ~(CONSOLE_READ_NOREMOVE | CONSOLE_READ_NOWAIT))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (wFlags & CONSOLE_READ_NOREMOVE)
        return PeekConsoleInputW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
    if (wFlags & CONSOLE_READ_NOWAIT)
    {
        if (!GetNumberOfConsoleInputEvents(hConsoleInput, &Count))
            return FALSE;
        if (!Count)
        {
            *lpNumberOfEventsRead = 0;
            return TRUE;
        }
    }
    return ReadConsoleInputW(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
}

BOOL
WINAPI
ReadConsoleInputExA(
    _In_ HANDLE hConsoleInput,
    _Out_writes_to_(nLength, *lpNumberOfEventsRead) PINPUT_RECORD lpBuffer,
    _In_ DWORD nLength,
    _Out_ LPDWORD lpNumberOfEventsRead,
    _In_ WORD wFlags)
{
    DWORD Count;

    if (wFlags & ~(CONSOLE_READ_NOREMOVE | CONSOLE_READ_NOWAIT))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (wFlags & CONSOLE_READ_NOREMOVE)
        return PeekConsoleInputA(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
    if (wFlags & CONSOLE_READ_NOWAIT)
    {
        if (!GetNumberOfConsoleInputEvents(hConsoleInput, &Count))
            return FALSE;
        if (!Count)
        {
            *lpNumberOfEventsRead = 0;
            return TRUE;
        }
    }
    return ReadConsoleInputA(hConsoleInput, lpBuffer, nLength, lpNumberOfEventsRead);
}

DWORD
WINAPI
GetNumberOfConsoleFonts(VOID)
{
    return 1;
}

DWORD
WINAPI
GetConsoleFontInfo(
    _In_ HANDLE hConsoleOutput,
    _In_ BOOL bMaximumWindow,
    _In_ DWORD nFontCount,
    _Out_ PCONSOLE_FONT_INFO lpConsoleFontInfo)
{
    SetLastError(LOWORD(E_NOTIMPL));
    return FALSE;
}

BOOL
WINAPI
SetConsoleFont(
    _In_ HANDLE hConsoleOutput,
    _In_ DWORD nFont)
{
    SetLastError(LOWORD(E_NOTIMPL));
    return FALSE;
}

HMENU
WINAPI
ConsoleMenuControl(
    _In_ HANDLE hConsoleOutput,
    _In_ DWORD dwCmdIdLow,
    _In_ DWORD dwCmdIdHigh)
{
    ConsoleNotImplemented();
    return NULL;
}

INT
WINAPI
ShowConsoleCursor(
    _In_ HANDLE hConsoleOutput,
    _In_ BOOL bShow)
{
    ConsoleNotImplemented();
    return -1;
}

DWORD
WINAPI
SetLastConsoleEventActive(VOID)
{
    return ConsoleNotImplemented();
}

/* Entry points the console host has no request for. They fail the way a console without the feature does */
#define CONSOLE_UNSUPPORTED(Name, ...) \
    BOOL WINAPI Name(__VA_ARGS__) { return ConsoleNotImplemented(); }

CONSOLE_UNSUPPORTED(GetConsoleCharType, _In_ HANDLE hConsole, _In_ COORD coordCheck, _Out_ PDWORD pdwType)
CONSOLE_UNSUPPORTED(GetConsoleCursorMode, _In_ HANDLE hConsoleHandle, _Out_ PBOOL pbBlink, _Out_ PBOOL pbDBEnable)
CONSOLE_UNSUPPORTED(GetConsoleHardwareState, _In_ HANDLE hConsoleOutput, _Out_ PDWORD Flags, _Out_ PDWORD State)
CONSOLE_UNSUPPORTED(GetConsoleHistoryInfo, _Out_ PCONSOLE_HISTORY_INFO lpConsoleHistoryInfo)
CONSOLE_UNSUPPORTED(GetConsoleKeyboardLayoutNameA, _Out_ LPSTR pszLayout)
CONSOLE_UNSUPPORTED(GetConsoleKeyboardLayoutNameW, _Out_ LPWSTR pszLayout)
CONSOLE_UNSUPPORTED(GetConsoleNlsMode, _In_ HANDLE hConsole, _Out_ PDWORD lpdwNlsMode)
CONSOLE_UNSUPPORTED(GetConsoleSelectionInfo, _Out_ PCONSOLE_SELECTION_INFO lpConsoleSelectionInfo)
CONSOLE_UNSUPPORTED(InvalidateConsoleDIBits, _In_ HANDLE hConsoleOutput, _In_ PSMALL_RECT lpRect)
CONSOLE_UNSUPPORTED(RegisterConsoleIME, _In_ HWND hWndConsoleIME, _Out_opt_ DWORD *lpdwConsoleThreadId)
CONSOLE_UNSUPPORTED(RegisterConsoleOS2, _In_ BOOL fOs2Register)
CONSOLE_UNSUPPORTED(SetConsoleCursor, _In_ HANDLE hConsoleOutput, _In_ HCURSOR hCursor)
CONSOLE_UNSUPPORTED(SetConsoleCursorMode, _In_ HANDLE hConsoleHandle, _In_ BOOL Blink, _In_ BOOL DBEnable)
CONSOLE_UNSUPPORTED(SetConsoleHardwareState, _In_ HANDLE hConsoleOutput, _In_ DWORD Flags, _In_ DWORD State)
CONSOLE_UNSUPPORTED(SetConsoleHistoryInfo, _In_ PCONSOLE_HISTORY_INFO lpConsoleHistoryInfo)
CONSOLE_UNSUPPORTED(SetConsoleIcon, _In_ HICON hIcon)
CONSOLE_UNSUPPORTED(SetConsoleKeyShortcuts, _In_ BOOL bSet, _In_ BYTE bReserveKeys, _In_ LPAPPKEY lpAppKeys,
                    _In_ DWORD dwNumAppKeys)
CONSOLE_UNSUPPORTED(SetConsoleLocalEUDC, _In_ HANDLE hConsoleHandle, _In_ WORD wCodePoint, _In_ COORD cFontSize,
                    _In_ PCHAR lpSB)
CONSOLE_UNSUPPORTED(SetConsoleMaximumWindowSize, _In_ HANDLE hConsoleOutput, _In_ COORD dwMaximumSize)
CONSOLE_UNSUPPORTED(SetConsoleMenuClose, _In_ BOOL bEnable)
CONSOLE_UNSUPPORTED(SetConsoleNlsMode, _In_ HANDLE hConsole, _In_ DWORD fdwNlsMode)
CONSOLE_UNSUPPORTED(SetConsoleOS2OemFormat, _In_ BOOL fOs2OemFormat)
CONSOLE_UNSUPPORTED(SetConsolePalette, _In_ HANDLE hConsoleOutput, _In_ HPALETTE hPalette, _In_ UINT dwUsage)
CONSOLE_UNSUPPORTED(UnregisterConsoleIME, VOID)
CONSOLE_UNSUPPORTED(WriteConsoleInputVDMA, _In_ HANDLE hConsoleInput,
                    _In_reads_(nLength) const INPUT_RECORD *lpBuffer, _In_ DWORD nLength, _Out_ LPDWORD lpNumberOfEventsWritten)
CONSOLE_UNSUPPORTED(WriteConsoleInputVDMW, _In_ HANDLE hConsoleInput,
                    _In_reads_(nLength) const INPUT_RECORD *lpBuffer, _In_ DWORD nLength, _Out_ LPDWORD lpNumberOfEventsWritten)

#undef CONSOLE_UNSUPPORTED
