/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winlogon starts the blank screen saver for a user whose choice of logon.scr an upgrade kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval winlogon_timeval
#include "base/system/winlogon/screensaver.c"
#undef timeval

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define USER ((HKEY)0x100)
#define DESKTOP ((HKEY)0x200)
#define SYSTEM_DIRECTORY L"C:\\Windows\\system32"
#define RETIRED L"C:\\Windows\\system32\\logon.scr"
#define REPLACEMENT L"C:\\Windows\\system32\\scrnsave.scr"

static unsigned Checks, Failures;
static WCHAR Chosen[MAX_PATH], Started[MAX_PATH], CommandLine[MAX_PATH + 3];
static BOOL RetiredExists, ReplacementExists, ReplacementStarts, KeyWritable;
static LONG Writes;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}
BOOL WINAPI ImpersonateLoggedOnUser(HANDLE Token) { return TRUE; }
BOOL WINAPI RevertToSelf(VOID) { return TRUE; }
DWORD WINAPI GetLastError(VOID) { return 0; }
DWORD WINAPI GetTickCount(VOID) { return 0; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) { return TRUE; }
BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Parameter, PVOID Value, UINT Flags) { return TRUE; }
DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout) { return WAIT_OBJECT_0; }
VOID CallNotificationDlls(PWLSESSION Session, NOTIFICATION_TYPE Type) { }

LONG WINAPI RegOpenCurrentUser(REGSAM Access, PHKEY Key)
{
    *Key = USER;
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    CHECK(Key == USER);
    if (Access & KEY_SET_VALUE && !KeyWritable)
        return ERROR_ACCESS_DENIED;
    *Result = DESKTOP;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    DWORD Length = (DWORD)(wcslen(Chosen) + 1) * sizeof(WCHAR);

    CHECK(Key == DESKTOP && !wcscmp(Name, L"SCRNSAVE.EXE") && *Size >= Length);
    memcpy(Data, Chosen, Length);
    *Size = Length;
    *Type = REG_SZ;
    return ERROR_SUCCESS;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    CHECK(Key == DESKTOP && !wcscmp(Name, L"SCRNSAVE.EXE") && Type == REG_SZ);
    CHECK(Size == (wcslen((PCWSTR)Data) + 1) * sizeof(WCHAR));
    wcscpy(Chosen, (PCWSTR)Data);
    Writes++;
    return ERROR_SUCCESS;
}

UINT WINAPI GetSystemDirectoryW(LPWSTR Buffer, UINT Size)
{
    wcscpy(Buffer, SYSTEM_DIRECTORY);
    return (UINT)wcslen(Buffer);
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    BOOL Exists = !wcscmp(Path, RETIRED) ? RetiredExists : !wcscmp(Path, REPLACEMENT) ? ReplacementExists : FALSE;

    return Exists ? FILE_ATTRIBUTE_ARCHIVE : INVALID_FILE_ATTRIBUTES;
}

int WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    va_list Arguments;

    CHECK(!wcscmp(Format, L"%s /s"));
    va_start(Arguments, Format);
    wcscpy(Buffer, va_arg(Arguments, PCWSTR));
    va_end(Arguments);
    wcscat(Buffer, L" /s");
    return (int)wcslen(Buffer);
}

BOOL WINAPI CreateProcessAsUserW(HANDLE Token, LPCWSTR Application, LPWSTR Command, LPSECURITY_ATTRIBUTES Process,
                                 LPSECURITY_ATTRIBUTES Thread, BOOL Inherit, DWORD Flags, LPVOID Environment,
                                 LPCWSTR Directory, LPSTARTUPINFOW Startup, LPPROCESS_INFORMATION Information)
{
    wcscpy(Started, Application);
    wcscpy(CommandLine, Command);
    CHECK(!Writes);
    return !wcscmp(Application, REPLACEMENT) ? ReplacementStarts : RetiredExists;
}

static VOID Start(PCWSTR Path)
{
    static WLSESSION Session;

    wcscpy(Chosen, Path);
    Started[0] = CommandLine[0] = 0;
    Writes = 0;
    StartScreenSaver(&Session);
}

/* The choice is neither replaced nor stored */
static VOID CheckKept(PCWSTR Path)
{
    Start(Path);
    CHECK(!Writes && !wcscmp(Chosen, Path) && !wcscmp(Started, Path));
}

int main(void)
{
    static WCHAR Long[MAX_PATH];
    ULONG Index;

    setvbuf(stdout, NULL, _IONBF, 0);
    ReplacementExists = ReplacementStarts = KeyWritable = TRUE;
    Start(RETIRED);
    CHECK(!wcscmp(Started, REPLACEMENT));
    CHECK(!wcscmp(CommandLine, REPLACEMENT L" /s"));
    CHECK(Writes == 1 && !wcscmp(Chosen, REPLACEMENT));
    Start(L"c:\\WINDOWS\\System32\\LOGON.SCR");
    CHECK(Writes == 1 && !wcscmp(Chosen, REPLACEMENT));
    Start(L"logon.scr");
    CHECK(Writes == 1 && !wcscmp(Chosen, REPLACEMENT));

    KeyWritable = FALSE;
    Start(RETIRED);
    CHECK(!wcscmp(Started, REPLACEMENT) && !Writes && !wcscmp(Chosen, RETIRED));
    KeyWritable = TRUE;

    ReplacementStarts = FALSE;
    Start(RETIRED);
    CHECK(!wcscmp(Started, REPLACEMENT) && !Writes && !wcscmp(Chosen, RETIRED));
    ReplacementExists = FALSE;
    CheckKept(RETIRED);
    CheckKept(L"logon.scr");
    ReplacementExists = ReplacementStarts = TRUE;

    CheckKept(L"D:\\Savers\\logon.scr");
    CheckKept(L"C:\\Windows\\logon.scr");
    CheckKept(L"C:\\Windows\\system32\\mylogon.scr");
    for (Index = 0; Index < MAX_PATH - 12; Index++)
        Long[Index] = L'a';
    Long[Index++] = L'\\';
    wcscpy(Long + Index, L"logon.scr");
    CheckKept(Long);
    RetiredExists = TRUE;
    CheckKept(RETIRED);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
