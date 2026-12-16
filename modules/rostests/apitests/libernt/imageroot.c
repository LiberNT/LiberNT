/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests LiberNT Setup started from the root of its image while LiberNT is running
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <strsafe.h>

#define SETUP_TIMEOUT 20000

typedef struct _SETUP_WINDOWS
{
    DWORD ProcessId;
    ULONG Count;
    HWND Dialog;
} SETUP_WINDOWS;

static BOOL
HostIsLiberNT(VOID)
{
    static const WCHAR Product[] = L"LiberNT Operating System";
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    HRSRC Resource = FindResourceW(Ntdll, MAKEINTRESOURCEW(VS_VERSION_INFO), (LPCWSTR)RT_VERSION);
    const WCHAR *Block;
    DWORD Count, Index;

    if (!Resource)
        return FALSE;
    Block = LockResource(LoadResource(Ntdll, Resource));
    if (!Block)
        return FALSE;
    Count = SizeofResource(Ntdll, Resource) / sizeof(WCHAR);
    for (Index = 0; Index + ARRAYSIZE(Product) - 1 <= Count; Index++)
    {
        if (!memcmp(Block + Index, Product, sizeof(Product) - sizeof(WCHAR)))
            return TRUE;
    }
    return FALSE;
}

static BOOL CALLBACK
FindSetupWindow(HWND Window, LPARAM Parameter)
{
    SETUP_WINDOWS *Windows = (SETUP_WINDOWS *)Parameter;
    WCHAR Class[16];
    DWORD ProcessId = 0;

    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId != Windows->ProcessId || !IsWindowVisible(Window))
        return TRUE;
    Windows->Count++;
    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"#32770"))
        Windows->Dialog = Window;
    return TRUE;
}

static VOID
RunSetup(PCWSTR Setup, DWORD ExpectedExit, PCSTR What)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SETUP_WINDOWS Windows = { 0 };
    WCHAR CommandLine[MAX_PATH + 2];
    DWORD Wait, ExitCode = 0xDEADBEEF;

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\"", Setup);
    if (!CreateProcessW(Setup, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "%s: Setup did not start: %lu\n", What, GetLastError());
        return;
    }

    Wait = WaitForInputIdle(Process.hProcess, SETUP_TIMEOUT);
    ok(Wait == 0, "%s: Setup did not wait for input: %lu\n", What, Wait);
    Windows.ProcessId = Process.dwProcessId;
    EnumWindows(FindSetupWindow, (LPARAM)&Windows);
    ok(Windows.Count == 1, "%s: Setup shows %lu windows\n", What, Windows.Count);
    ok(Windows.Dialog != NULL, "%s: Setup shows no message\n", What);
    if (Windows.Dialog)
        PostMessageW(Windows.Dialog, TDM_CLICK_BUTTON, IDCLOSE, 0);

    Wait = WaitForSingleObject(Process.hProcess, Windows.Dialog ? SETUP_TIMEOUT : 0);
    ok(Wait == WAIT_OBJECT_0, "%s: Setup did not end after its message was closed: %lu\n", What, Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
        WaitForSingleObject(Process.hProcess, SETUP_TIMEOUT);
    }
    ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "%s: no exit code: %lu\n", What, GetLastError());
    ok(ExitCode == ExpectedExit, "%s: Setup ended with %lu, expected %lu\n", What, ExitCode, ExpectedExit);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(imageroot)
{
    WCHAR Source[MAX_PATH], Root[MAX_PATH], Loader[MAX_PATH], Setup[MAX_PATH], Store[MAX_PATH];
    HANDLE File;
    PWCHAR Name;
    DWORD Length;

    if (!HostIsLiberNT())
    {
        skip("LiberNT Setup takes this path only on LiberNT\n");
        return;
    }

    Length = GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source));
    Name = Length && Length < ARRAYSIZE(Source) ? wcsrchr(Source, L'\\') : NULL;
    if (!Name || FAILED(StringCchCopyW(Name, ARRAYSIZE(Source) - (Name - Source), L"\\libernt.exe")) ||
        GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES)
    {
        skip("libernt.exe is not beside the test\n");
        return;
    }

    Length = GetTempPathW(ARRAYSIZE(Root), Root);
    ok(Length && Length < ARRAYSIZE(Root), "GetTempPathW failed: %lu\n", GetLastError());
    StringCchPrintfW(Root + Length, ARRAYSIZE(Root) - Length, L"libernt-apitest-%lu", GetCurrentProcessId());
    StringCchPrintfW(Loader, ARRAYSIZE(Loader), L"%s\\loader", Root);
    StringCchPrintfW(Setup, ARRAYSIZE(Setup), L"%s\\setup.exe", Root);
    StringCchPrintfW(Store, ARRAYSIZE(Store), L"%s\\media.bcd", Loader);
    ok(CreateDirectoryW(Root, NULL), "CreateDirectoryW(%ls) failed: %lu\n", Root, GetLastError());
    ok(CopyFileW(Source, Setup, TRUE), "CopyFileW(%ls) failed: %lu\n", Setup, GetLastError());

    RunSetup(Setup, ERROR_MOD_NOT_FOUND, "outside an image");

    ok(CreateDirectoryW(Loader, NULL), "CreateDirectoryW(%ls) failed: %lu\n", Loader, GetLastError());
    File = CreateFileW(Store, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Store, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    RunSetup(Setup, ERROR_NOT_SUPPORTED, "at the root of an image");

    ok(DeleteFileW(Store), "DeleteFileW(%ls) failed: %lu\n", Store, GetLastError());
    ok(RemoveDirectoryW(Loader), "RemoveDirectoryW(%ls) failed: %lu\n", Loader, GetLastError());
    ok(DeleteFileW(Setup), "DeleteFileW(%ls) failed: %lu\n", Setup, GetLastError());
    ok(RemoveDirectoryW(Root), "RemoveDirectoryW(%ls) failed: %lu\n", Root, GetLastError());
}
