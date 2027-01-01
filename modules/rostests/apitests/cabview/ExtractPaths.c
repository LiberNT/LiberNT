/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the files of a cabinet are extracted to
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>

#define TEST_NAME L"ExtractPaths"
#include "ExtractUI.h"

#define TEST_DIRECTORY L"C:\\lntpaths"
#define CABINET_PATH TEST_DIRECTORY L"\\names.cab"
#define OUTPUT_DIRECTORY TEST_DIRECTORY L"\\x\\y\\out"

/* Each file holds "file N": plain.txt, sub\inner.txt, ..\up.txt, a\..\..\over.txt, .\dot.txt, b/../../slash.txt, \root.txt, c\..\within.txt */
static const UCHAR Cabinet[] =
{
    0x4d, 0x53, 0x43, 0x46, 0x00, 0x00, 0x00, 0x00, 0x55, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x2c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x34, 0x12, 0x00, 0x00, 0x15, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x5a, 0x00, 0x00, 0x20, 0x00, 0x70, 0x6c, 0x61, 0x69,
    0x6e, 0x2e, 0x74, 0x78, 0x74, 0x00, 0x07, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x21, 0x5a, 0x00, 0x00, 0x20, 0x00, 0x73, 0x75, 0x62, 0x5c, 0x69, 0x6e, 0x6e, 0x65, 0x72, 0x2e,
    0x74, 0x78, 0x74, 0x00, 0x07, 0x00, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x5a,
    0x00, 0x00, 0x20, 0x00, 0x2e, 0x2e, 0x5c, 0x75, 0x70, 0x2e, 0x74, 0x78, 0x74, 0x00, 0x07, 0x00,
    0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x5a, 0x00, 0x00, 0x20, 0x00, 0x61, 0x5c,
    0x2e, 0x2e, 0x5c, 0x2e, 0x2e, 0x5c, 0x6f, 0x76, 0x65, 0x72, 0x2e, 0x74, 0x78, 0x74, 0x00, 0x07,
    0x00, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x5a, 0x00, 0x00, 0x20, 0x00, 0x2e,
    0x5c, 0x64, 0x6f, 0x74, 0x2e, 0x74, 0x78, 0x74, 0x00, 0x07, 0x00, 0x00, 0x00, 0x23, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x21, 0x5a, 0x00, 0x00, 0x20, 0x00, 0x62, 0x2f, 0x2e, 0x2e, 0x2f, 0x2e, 0x2e,
    0x2f, 0x73, 0x6c, 0x61, 0x73, 0x68, 0x2e, 0x74, 0x78, 0x74, 0x00, 0x07, 0x00, 0x00, 0x00, 0x2a,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x5a, 0x00, 0x00, 0x20, 0x00, 0x5c, 0x72, 0x6f, 0x6f, 0x74,
    0x2e, 0x74, 0x78, 0x74, 0x00, 0x07, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21,
    0x5a, 0x00, 0x00, 0x20, 0x00, 0x63, 0x5c, 0x2e, 0x2e, 0x5c, 0x77, 0x69, 0x74, 0x68, 0x69, 0x6e,
    0x2e, 0x74, 0x78, 0x74, 0x00, 0x00, 0x00, 0x00, 0x00, 0x38, 0x00, 0x38, 0x00, 0x66, 0x69, 0x6c,
    0x65, 0x20, 0x30, 0x0a, 0x66, 0x69, 0x6c, 0x65, 0x20, 0x31, 0x0a, 0x66, 0x69, 0x6c, 0x65, 0x20,
    0x32, 0x0a, 0x66, 0x69, 0x6c, 0x65, 0x20, 0x33, 0x0a, 0x66, 0x69, 0x6c, 0x65, 0x20, 0x34, 0x0a,
    0x66, 0x69, 0x6c, 0x65, 0x20, 0x35, 0x0a, 0x66, 0x69, 0x6c, 0x65, 0x20, 0x36, 0x0a, 0x66, 0x69,
    0x6c, 0x65, 0x20, 0x37, 0x0a,
};

static const struct
{
    PCWSTR Path;
    PCSTR Text;
} Expected[] =
{
    { L"\\x\\y\\out\\plain.txt", "file 0\n" },
    { L"\\x\\y\\out\\sub\\inner.txt", "file 1\n" },
    { L"\\x\\y\\out\\dot.txt", "file 4\n" },
    { L"\\x\\y\\out\\root.txt", "file 6\n" },
};

static ULONG Found;

static void
ListFiles(const WCHAR *Directory, BOOL Remove)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    char Text[32] = "";
    DWORD Read = 0;
    HANDLE File;
    ULONG i;

    StringCchPrintfW(Path, _countof(Path), L"%s\\*", Directory);
    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Directory, Data.cFileName);
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            ListFiles(Path, Remove);
            continue;
        }
        if (Remove)
        {
            DeleteFileW(Path);
            continue;
        }
        if (!lstrcmpiW(Path, CABINET_PATH))
            continue;
        memset(Text, 0, sizeof(Text));
        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            ReadFile(File, Text, sizeof(Text) - 1, &Read, NULL);
            CloseHandle(File);
        }
        for (i = 0; i < _countof(Expected); i++)
            if (!lstrcmpiW(Path + lstrlenW(TEST_DIRECTORY), Expected[i].Path))
                break;
        ok(i < _countof(Expected), "%ls was extracted\n", Path + lstrlenW(TEST_DIRECTORY));
        if (i < _countof(Expected))
        {
            ok(!strcmp(Text, Expected[i].Text), "%ls holds '%s'\n", Expected[i].Path, Text);
            Found++;
        }
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    if (Remove)
        RemoveDirectoryW(Directory);
}

START_TEST(ExtractPaths)
{
    IPersistFolder *Persist;
    WCHAR Self[MAX_PATH], CommandLine[2 * MAX_PATH];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = ~0u, Written;
    HANDLE File;
    char **argv;

    if (winetest_get_mainargs(&argv) >= 3)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        Destination = OUTPUT_DIRECTORY;
        TerminateProcess(GetCurrentProcess(), Extract(CABINET_PATH));
    }

    if (!is_reactos())
    {
        skip("the extraction dialog of this system cannot be driven\n");
        return;
    }
    CoInitialize(NULL);
    if (FAILED(CoCreateInstance(&CLSID_CabinetFolder, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistFolder, (void **)&Persist)))
    {
        skip("the cabinet folder is not available\n");
        CoUninitialize();
        return;
    }
    IPersistFolder_Release(Persist);
    if (!CreateDirectoryW(TEST_DIRECTORY, NULL))
    {
        skip("%ls cannot be created\n", TEST_DIRECTORY);
        CoUninitialize();
        return;
    }
    CreateDirectoryW(TEST_DIRECTORY L"\\x", NULL);
    CreateDirectoryW(TEST_DIRECTORY L"\\x\\y", NULL);
    CreateDirectoryW(OUTPUT_DIRECTORY, NULL);
    File = CreateFileW(CABINET_PATH, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    WriteFile(File, Cabinet, sizeof(Cabinet), &Written, NULL);
    CloseHandle(File);

    GetModuleFileNameW(NULL, Self, _countof(Self));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" " TEST_NAME L" extract", Self);
    if (CreateProcessW(Self, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        if (WaitForSingleObject(ProcessInfo.hProcess, 120000) != WAIT_OBJECT_0)
            TerminateProcess(ProcessInfo.hProcess, ~0u);
        WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    ok(ExitCode == CHILD_DONE, "the child gave 0x%lx\n", ExitCode);
    ListFiles(TEST_DIRECTORY, FALSE);
    ok(Found == _countof(Expected), "%lu files are where they belong\n", Found);
    ListFiles(TEST_DIRECTORY, TRUE);
    CoUninitialize();
}
