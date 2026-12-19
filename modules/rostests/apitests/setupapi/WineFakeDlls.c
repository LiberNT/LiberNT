/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the WineFakeDlls section Wine Mono installs with copies the DLLs the system has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <winreg.h>
#include <winnls.h>
#include <setupapi.h>
#include <strsafe.h>

static const char Inf[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "\r\n"
    "[Install]\r\n"
    "WineFakeDlls=Dlls\r\n"
    "\r\n"
    "[Dlls]\r\n"
    "30,%s,missing_from_system.dll\r\n"
    "30,%s,version.dll\r\n"
    "30,%s,renamed.dll,version.dll\r\n"
    "30,%s,kept.dll,version.dll\r\n";

static void WriteText(PCWSTR Path, PCSTR Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    ok(WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(File);
}

static ULONGLONG Size(PCWSTR Folder, PCWSTR Name)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Name);
    if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Data))
        return 0;
    return ((ULONGLONG)Data.nFileSizeHigh << 32) | Data.nFileSizeLow;
}

START_TEST(WineFakeDlls)
{
    static const PCWSTR Names[] = { L"version.dll", L"renamed.dll", L"kept.dll", L"test.inf" };
    WCHAR Root[MAX_PATH], Folder[MAX_PATH], System[MAX_PATH], Path[MAX_PATH];
    char Text[1024], Relative[MAX_PATH];
    ULONGLONG Expected;
    UINT Index;
    HINF File;

    if (!is_reactos())
    {
        skip("Windows does not know this section\n");
        return;
    }

    GetWindowsDirectoryW(Root, ARRAYSIZE(Root));
    StringCchCatW(Root, ARRAYSIZE(Root), L"\\Temp");
    ok(GetTempFileNameW(Root, L"wfd", 0, Folder) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    DeleteFileW(Folder);
    ok(CreateDirectoryW(Folder, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    WideCharToMultiByte(CP_ACP, 0, Folder + 3, -1, Relative, sizeof(Relative), NULL, NULL);
    StringCchPrintfA(Text, sizeof(Text), Inf, Relative, Relative, Relative, Relative);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\kept.dll", Folder);
    WriteText(Path, "another file");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\test.inf", Folder);
    WriteText(Path, Text);

    File = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
    ok(File != INVALID_HANDLE_VALUE, "SetupOpenInfFileW failed with %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SetupInstallFromInfSectionW(NULL, File, L"Install", SPINST_REGSVR, NULL, NULL, 0, NULL, NULL, NULL, NULL),
           "SetupInstallFromInfSectionW failed with %lu\n", GetLastError());
        SetupCloseInfFile(File);
    }

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    Expected = Size(System, L"version.dll");
    ok(Expected != 0, "The system has no version.dll\n");
    ok(Size(Folder, L"version.dll") == Expected, "version.dll was not copied\n");
    ok(Size(Folder, L"renamed.dll") == Expected, "version.dll was not copied as renamed.dll\n");
    ok(Size(Folder, L"kept.dll") == strlen("another file"), "A file that was already there was replaced\n");
    ok(Size(Folder, L"missing_from_system.dll") == 0, "A file the system does not have was created\n");

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Names[Index]);
        DeleteFileW(Path);
    }
    ok(RemoveDirectoryW(Folder), "RemoveDirectoryW failed with %lu\n", GetLastError());
}
