/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the driver file list shown by the DirectX Diagnostic Tool
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include "precomp.h"
#include <winver.h>

#define SYSTEM_DIR L"C:\\Windows\\system32"
#define MANY_FILES 300

static BOOL QueueFile(HSPFILEQ hQueue, PCWSTR Directory, PCWSTR Name)
{
    return SetupQueueCopyW(hQueue, L"C:\\source", NULL, Name, NULL, NULL, Directory, NULL, 0);
}

static void CheckVersion(void)
{
    WCHAR Path[MAX_PATH], Block[64], Version[100];
    PWORD Translation;
    PWSTR Text = NULL;
    PVOID Info;
    SIZE_T Length;
    BOOL Result;
    UINT Size;

    GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\kernel32.dll");
    Size = GetFileVersionInfoSizeW(Path, NULL);
    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (GetFileVersionInfoW(Path, 0, Size, Info) &&
        VerQueryValueW(Info, L"\\VarFileInfo\\Translation", (PVOID *)&Translation, &Size))
    {
        StringCchPrintfW(Block, ARRAYSIZE(Block), L"\\StringFileInfo\\%04x%04x\\FileVersion", Translation[0],
                         Translation[1]);
        VerQueryValueW(Info, Block, (PVOID *)&Text, &Size);
    }
    ok(Text != NULL, "%S has no version\n", Path);
    if (Text)
    {
        Length = wcscspn(Text, L" ");
        Result = GetFileVersion(Path, Version, ARRAYSIZE(Version));
        ok(Result, "GetFileVersion failed\n");
        if (Result)
        {
            ok(!wcsncmp(Version, Text, Length) && Version[Length] == L' ',
               "version '%S', expected the start of '%S'\n", Version, Text);
        }
    }
    HeapFree(GetProcessHeap(), 0, Info);
}

START_TEST(DriverFiles)
{
    DRIVER_FILES Files;
    HSPFILEQ hQueue;
    WCHAR Name[32];
    SIZE_T Expected = 0;
    UINT i;

    CheckVersion();
    hQueue = SetupOpenFileQueue();
    ok(hQueue != INVALID_HANDLE_VALUE, "SetupOpenFileQueue failed: %lu\n", GetLastError());
    if (hQueue == INVALID_HANDLE_VALUE)
        return;
    ok(!CollectDriverFiles(hQueue, &Files), "an empty queue lists files\n");
    ok(Files.Text == NULL && Files.Length == 0, "empty list %p %Iu\n", Files.Text, (size_t)Files.Length);
    ok(QueueFile(hQueue, SYSTEM_DIR, L"first.dll"), "SetupQueueCopyW failed: %lu\n", GetLastError());
    ok(QueueFile(hQueue, SYSTEM_DIR L"\\DRIVERS", L"miniport.sys"), "SetupQueueCopyW failed: %lu\n", GetLastError());
    ok(QueueFile(hQueue, SYSTEM_DIR, L"second.dll"), "SetupQueueCopyW failed: %lu\n", GetLastError());
    ok(CollectDriverFiles(hQueue, &Files), "no file listed\n");
    ok(Files.Text && !wcscmp(Files.Text, L"first.dll,second.dll"), "list %S\n", Files.Text ? Files.Text : L"(null)");
    ok(Files.Length == wcslen(L"first.dll,second.dll"), "length %Iu\n", (size_t)Files.Length);
    ok(!wcscmp(Files.FirstPath, SYSTEM_DIR L"\\first.dll"), "first path %S\n", Files.FirstPath);
    FreeDriverFiles(&Files);
    ok(Files.Text == NULL && Files.Length == 0 && Files.Capacity == 0, "list not released\n");
    SetupCloseFileQueue(hQueue);

    hQueue = SetupOpenFileQueue();
    ok(hQueue != INVALID_HANDLE_VALUE, "SetupOpenFileQueue failed: %lu\n", GetLastError());
    if (hQueue == INVALID_HANDLE_VALUE)
        return;
    for (i = 0; i < MANY_FILES; i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"file%03u.dll", i);
        ok(QueueFile(hQueue, SYSTEM_DIR, Name), "SetupQueueCopyW %u failed: %lu\n", i, GetLastError());
        Expected += wcslen(Name) + (i ? 1 : 0);
    }
    ok(CollectDriverFiles(hQueue, &Files), "no file listed\n");
    ok(Files.Length == Expected, "length %Iu, expected %Iu\n", (size_t)Files.Length, (size_t)Expected);
    ok(Files.Text && Files.Text[Files.Length] == UNICODE_NULL, "list not terminated\n");
    ok(Files.Text && !wcsncmp(Files.Text, L"file000.dll,file001.dll,", 24),
       "list starts %S\n", Files.Text ? Files.Text : L"");
    ok(Files.Text && !wcscmp(Files.Text + Files.Length - 11, L"file299.dll"),
       "list ends %S\n", Files.Text ? Files.Text + Files.Length - 11 : L"");
    FreeDriverFiles(&Files);
    SetupCloseFileQueue(hQueue);
}
