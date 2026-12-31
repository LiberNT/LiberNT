/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the memory size displayed by ShellAbout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include <hostcheck.h>

/* Do not read an uninitialized or unterminated buffer on the unfixed code. */
static int Written;
static size_t Capacity;
#define swprintf(Buffer, Count, ...) \
    (Capacity = (Count), Written = _snwprintf(Buffer, Count, __VA_ARGS__))
#include "dll/win32/shell32/wine/shell32_main.c"
#undef swprintf

HINSTANCE shell32_hInstance;
static ULONGLONG PhysicalMemory;
static LPCWSTR Separator, Expected;
static BOOL Matches;

BOOL WINAPI GlobalMemoryStatusEx(LPMEMORYSTATUSEX Status)
{
    HOST_CHECK(Status->dwLength == sizeof(*Status));
    Status->ullTotalPhys = PhysicalMemory;
    Written = -2;
    return TRUE;
}

int WINAPI GetLocaleInfoW(LCID Locale, LCTYPE Type, LPWSTR Buffer, int Count)
{
    HOST_CHECK(Locale == LOCALE_USER_DEFAULT);
    HOST_CHECK(Type == LOCALE_SDECIMAL);
    if (!Separator || Count <= (int)wcslen(Separator))
    {
        if (Count > 0)
            Buffer[0] = 0;
        return 0;
    }
    wcscpy(Buffer, Separator);
    return (int)wcslen(Separator) + 1;
}

BOOL WINAPI SetDlgItemTextW(HWND Window, int Control, LPCWSTR Text)
{
    if (Control == IDC_ABOUT_PHYSMEM)
        Matches = Written >= 0 && (size_t)Written < Capacity && !wcscmp(Text, Expected);
    return TRUE;
}

LRESULT WINAPI SendDlgItemMessageW(HWND Window, int Control, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return 0;
}

int WINAPI GetWindowTextW(HWND Window, LPWSTR Text, int Count)
{
    Text[0] = 0;
    return 0;
}

BOOL WINAPI SetWindowTextW(HWND Window, LPCWSTR Text)
{
    return TRUE;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    return ERROR_FILE_NOT_FOUND;
}

HWND WINAPI CreateDialogParamW(HINSTANCE Instance, LPCWSTR Name, HWND Parent, DLGPROC Proc, LPARAM Param)
{
    return NULL;
}

int WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Text, int Count)
{
    Text[0] = 0;
    return 0;
}

static void CheckMemory(ULONGLONG Bytes, LPCWSTR Decimal, LPCWSTR Display)
{
    ABOUT_INFO Info = {0};

    PhysicalMemory = Bytes;
    Separator = Decimal;
    Expected = Display;
    Matches = FALSE;
    AboutDlgProc(NULL, WM_INITDIALOG, 0, (LPARAM)&Info);
    HOST_CHECK_MSG(Matches, "%llu bytes, %s", Bytes,
                   Written == -2 ? "not formatted" : Written < 0 ? "truncated" : "incorrect display");
}

int main(void)
{
    CheckMemory(1ULL << 30, NULL, L"1024 MB");
    CheckMemory(3ULL << 29, NULL, L"1.50 GB");
    CheckMemory(3ULL << 29, L",", L"1,50 GB");
    CheckMemory(2ULL << 40, NULL, L"2.00 TB");
    CheckMemory(MAXULONGLONG, L"...", L"16383...99 PB");
    return HOST_CHECK_DONE();
}
