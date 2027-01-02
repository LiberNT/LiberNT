/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List cabinets whose names need more bytes than characters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <strsafe.h>

#define TEST_NAME L"LongCabinetName"
#define TEST_DIRECTORY L"C:\\lntcab"
#define CHILD_LISTED 0x10000

static const GUID CLSID_CabinetFolder =
    { 0x0cd7a5c0, 0x9f37, 0x11ce, { 0xae, 0x65, 0x08, 0x00, 0x2b, 0x2e, 0x12, 0x62 } };

static const UCHAR Cabinet[] =
{
    'M', 'S', 'C', 'F', 0, 0, 0, 0,
    0x4d, 0, 0, 0, 0, 0, 0, 0,
    0x2c, 0, 0, 0, 0, 0, 0, 0,
    3, 1, 1, 0, 1, 0, 0, 0,
    0x34, 0x12, 0, 0,
    0x42, 0, 0, 0, 1, 0, 0, 0,
    3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x21, 0x5a, 0, 0, 0x20, 0,
    'a', '.', 't', 'x', 't', 0,
    0, 0, 0, 0, 3, 0, 3, 0, 'a', 'b', 'c',
};

static void
MakeCabinetPath(WCHAR *Path, WCHAR Character, ULONG Count)
{
    ULONG Length = lstrlenW(TEST_DIRECTORY L"\\"), i;

    lstrcpyW(Path, TEST_DIRECTORY L"\\");
    for (i = 0; i < Count; i++)
        Path[Length + i] = Character;
    lstrcpyW(Path + Length + Count, L".cab");
}

static DWORD
ListCabinet(const WCHAR *Path)
{
    IPersistFolder *Persist;
    IShellFolder *Folder;
    IEnumIDList *List = NULL;
    LPITEMIDLIST Pidl, Item;
    ULONG Fetched, Count = 0;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_CabinetFolder, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistFolder, (void **)&Persist);
    if (FAILED(hr))
        return hr & 0xffff;
    hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = IPersistFolder_Initialize(Persist, Pidl);
    if (SUCCEEDED(hr))
        hr = IPersistFolder_QueryInterface(Persist, &IID_IShellFolder, (void **)&Folder);
    if (SUCCEEDED(hr))
        hr = IShellFolder_EnumObjects(Folder, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &List);
    if (hr != S_OK || !List)
        return hr & 0xffff;
    while (IEnumIDList_Next(List, 1, &Item, &Fetched) == S_OK)
        Count++;
    return CHILD_LISTED + Count;
}

static DWORD
RunSelf(WCHAR Character, ULONG Count)
{
    WCHAR Self[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = ~0u;

    GetModuleFileNameW(NULL, Self, _countof(Self));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" " TEST_NAME L" %u %lu", Self, Character, Count);
    if (!CreateProcessW(Self, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
        return ExitCode;
    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

static void
TestName(WCHAR Character, ULONG Count)
{
    WCHAR Path[MAX_PATH];
    DWORD Written, ExitCode;
    HANDLE File;

    MakeCabinetPath(Path, Character, Count);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "U+%04X x %lu: CreateFileW failed with %lu\n", Character, Count, GetLastError());
    WriteFile(File, Cabinet, sizeof(Cabinet), &Written, NULL);
    CloseHandle(File);

    ExitCode = RunSelf(Character, Count);
    ok(ExitCode == CHILD_LISTED + 1, "U+%04X x %lu: 0x%lx\n", Character, Count, ExitCode);
    DeleteFileW(Path);
}

START_TEST(LongCabinetName)
{
    static const ULONG Counts[] = { 84, 85, 86, 100, 128, 168 };
    IPersistFolder *Persist;
    WCHAR Path[MAX_PATH];
    char **argv;
    ULONG i;

    if (winetest_get_mainargs(&argv) >= 4)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        MakeCabinetPath(Path, (WCHAR)atoi(argv[2]), atoi(argv[3]));
        TerminateProcess(GetCurrentProcess(), ListCabinet(Path));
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
    TestName(L'a', 10);
    TestName(L'a', 235);
    TestName(0x4e2d, 10);
    TestName(0x4e2d, 78);
    for (i = 0; i < _countof(Counts); i++)
        TestName(0x4e2d, Counts[i]);
    RemoveDirectoryW(TEST_DIRECTORY);
    CoUninitialize();
}
