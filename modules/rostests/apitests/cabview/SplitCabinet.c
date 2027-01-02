/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Extract a cabinet set from a directory with a long name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>

#define TEST_NAME L"SplitCabinet"
#define TEST_DIRECTORY L"C:\\lntsplit"
#define DECOY_DIRECTORY TEST_DIRECTORY L"\\decoy"
#define OUTPUT_DIRECTORY TEST_DIRECTORY L"\\out"
#define CHILD_DONE 0x10000
#define WM_VISIT_DIALOG (WM_APP + 77)

#pragma pack(push, 1)
typedef struct _CABINET
{
    CHAR Signature[4];
    ULONG Reserved1, Size, Reserved2, FilesOffset, Reserved3;
    UCHAR Minor, Major;
    USHORT Folders, Files, Flags, SetId, Index;
    CHAR Other[7];
    ULONG DataOffset;
    USHORT DataBlocks, Compression;
    ULONG FileSize, FolderOffset;
    USHORT Folder, Date, Time, Attributes;
    CHAR Name[6];
    ULONG Checksum;
    USHORT Packed, Unpacked;
    CHAR Data[3];
} CABINET;
#pragma pack(pop)

static const GUID CLSID_CabinetFolder =
    { 0x0cd7a5c0, 0x9f37, 0x11ce, { 0xae, 0x65, 0x08, 0x00, 0x2b, 0x2e, 0x12, 0x62 } };

static const WCHAR *Destination;
static HANDLE Released;
static LONG References = 1;

static void
WriteCabinet(const WCHAR *Directory, const WCHAR *Name, ULONG Index, const char *Data)
{
    CABINET Cabinet = { { 'M', 'S', 'C', 'F' } };
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    Cabinet.Size = sizeof(Cabinet);
    Cabinet.FilesOffset = FIELD_OFFSET(CABINET, FileSize);
    Cabinet.Minor = 3;
    Cabinet.Major = 1;
    Cabinet.Folders = 1;
    Cabinet.Files = 1;
    Cabinet.Flags = Index ? 1 : 2;
    Cabinet.SetId = 0x1234;
    Cabinet.Index = (USHORT)Index;
    CopyMemory(Cabinet.Other, Index ? "a.cab" : "b.cab", 6);
    Cabinet.DataOffset = FIELD_OFFSET(CABINET, Checksum);
    Cabinet.DataBlocks = 1;
    Cabinet.FileSize = 6;
    Cabinet.Folder = Index ? 0xfffd : 0xfffe;
    Cabinet.Date = 0x5a21;
    Cabinet.Attributes = FILE_ATTRIBUTE_ARCHIVE;
    CopyMemory(Cabinet.Name, "a.txt", 6);
    Cabinet.Packed = 3;
    Cabinet.Unpacked = Index ? 6 : 0;
    CopyMemory(Cabinet.Data, Data, 3);

    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Directory, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    WriteFile(File, &Cabinet, sizeof(Cabinet), &Written, NULL);
    CloseHandle(File);
}

static HRESULT WINAPI
Reference_QueryInterface(IUnknown *This, REFIID riid, void **Object)
{
    if (!IsEqualGUID(riid, &IID_IUnknown))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&References);
    *Object = This;
    return S_OK;
}

static ULONG WINAPI
Reference_AddRef(IUnknown *This)
{
    return InterlockedIncrement(&References);
}

static ULONG WINAPI
Reference_Release(IUnknown *This)
{
    LONG Count = InterlockedDecrement(&References);

    if (!Count)
        SetEvent(Released);
    return Count;
}

static IUnknownVtbl ReferenceVtbl = { Reference_QueryInterface, Reference_AddRef, Reference_Release };
static IUnknown Reference = { &ReferenceVtbl };

static LRESULT CALLBACK
MessageHook(int Code, WPARAM wParam, LPARAM lParam)
{
    MSG *Message = (MSG *)lParam;

    if (Code == HC_ACTION && wParam == PM_REMOVE && Message->message == WM_VISIT_DIALOG)
    {
        HWND Dialog = (HWND)Message->lParam;

        Message->message = WM_NULL;
        SendMessageW(Dialog, BFFM_SETSELECTIONW, TRUE, (LPARAM)Destination);
        PostMessageW(Dialog, WM_COMMAND, IDOK, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
ActivateHook(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HCBT_ACTIVATE && !GetPropW((HWND)wParam, TEST_NAME))
    {
        SetPropW((HWND)wParam, TEST_NAME, (HANDLE)1);
        PostThreadMessageW(GetCurrentThreadId(), WM_VISIT_DIALOG, 0, wParam);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD
Extract(const WCHAR *Path)
{
    CMINVOKECOMMANDINFO Invoke = { sizeof(Invoke) };
    IPersistFolder *Persist;
    IShellFolder *Folder;
    IEnumIDList *List = NULL;
    IContextMenu *Menu;
    LPITEMIDLIST Pidl, Item;
    ULONG Fetched;
    HMENU Popup;
    UINT Id;
    MSG Message;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_CabinetFolder, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistFolder, (void **)&Persist);
    if (SUCCEEDED(hr))
        hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = IPersistFolder_Initialize(Persist, Pidl);
    if (SUCCEEDED(hr))
        hr = IPersistFolder_QueryInterface(Persist, &IID_IShellFolder, (void **)&Folder);
    if (SUCCEEDED(hr))
        hr = IShellFolder_EnumObjects(Folder, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &List);
    if (hr != S_OK || !List || IEnumIDList_Next(List, 1, &Item, &Fetched) != S_OK)
        return 1;
    hr = IShellFolder_GetUIObjectOf(Folder, NULL, 1, (LPCITEMIDLIST *)&Item, &IID_IContextMenu, NULL, (void **)&Menu);
    if (FAILED(hr))
        return 2;
    Popup = CreatePopupMenu();
    hr = IContextMenu_QueryContextMenu(Menu, Popup, 0, 1, 0x7fff, CMF_NORMAL);
    Id = GetMenuDefaultItem(Popup, FALSE, 0);
    if (FAILED(hr) || Id == (UINT)-1)
        return 3;

    Released = CreateEventW(NULL, TRUE, FALSE, NULL);
    SHSetThreadRef(&Reference);
    SetWindowsHookExW(WH_CBT, ActivateHook, NULL, GetCurrentThreadId());
    SetWindowsHookExW(WH_GETMESSAGE, MessageHook, NULL, GetCurrentThreadId());
    Invoke.lpVerb = MAKEINTRESOURCEA(Id - 1);
    Invoke.nShow = SW_SHOWNORMAL;
    hr = IContextMenu_InvokeCommand(Menu, &Invoke);
    SHSetThreadRef(NULL);
    Reference_Release(&Reference);
    while (MsgWaitForMultipleObjects(1, &Released, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return SUCCEEDED(hr) ? CHILD_DONE : 4;
}

static void
TestDirectory(const WCHAR *Directory)
{
    WCHAR Self[MAX_PATH], CommandLine[3 * MAX_PATH], Path[MAX_PATH], Output[MAX_PATH];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = ~0u, Read = 0;
    char Data[16] = "";
    HANDLE File;

    ok(CreateDirectoryW(Directory, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    ok(CreateDirectoryW(OUTPUT_DIRECTORY, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    WriteCabinet(Directory, L"a.cab", 0, "abc");
    WriteCabinet(Directory, L"b.cab", 1, "def");

    StringCchPrintfW(Path, _countof(Path), L"%s\\a.cab", Directory);
    GetModuleFileNameW(NULL, Self, _countof(Self));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" " TEST_NAME L" extract %d", Self, lstrlenW(Directory));
    SetEnvironmentVariableW(L"LNT_CABINET", Path);
    if (CreateProcessW(Self, CommandLine, NULL, NULL, FALSE, 0, NULL, DECOY_DIRECTORY, &StartupInfo, &ProcessInfo))
    {
        if (WaitForSingleObject(ProcessInfo.hProcess, 120000) != WAIT_OBJECT_0)
            TerminateProcess(ProcessInfo.hProcess, ~0u);
        WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    ok(ExitCode == CHILD_DONE, "directory of %d characters: the child gave 0x%lx\n", lstrlenW(Directory), ExitCode);

    File = CreateFileW(OUTPUT_DIRECTORY L"\\a.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "directory of %d characters: nothing was extracted\n", lstrlenW(Directory));
    if (File != INVALID_HANDLE_VALUE)
    {
        ReadFile(File, Data, sizeof(Data) - 1, &Read, NULL);
        CloseHandle(File);
        ok(Read == 6 && !strcmp(Data, "abcdef"), "directory of %d characters: got '%s'\n", lstrlenW(Directory), Data);
    }

    DeleteFileW(OUTPUT_DIRECTORY L"\\a.txt");
    RemoveDirectoryW(OUTPUT_DIRECTORY);
    DeleteFileW(Path);
    StringCchPrintfW(Output, _countof(Output), L"%s\\b.cab", Directory);
    DeleteFileW(Output);
    RemoveDirectoryW(Directory);
}

START_TEST(SplitCabinet)
{
    IPersistFolder *Persist;
    WCHAR Path[MAX_PATH];
    ULONG Length, i;
    char **argv;

    if (winetest_get_mainargs(&argv) >= 4)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        GetEnvironmentVariableW(L"LNT_CABINET", Path, _countof(Path));
        Destination = OUTPUT_DIRECTORY;
        TerminateProcess(GetCurrentProcess(), Extract(Path));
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
    CreateDirectoryW(DECOY_DIRECTORY, NULL);
    WriteCabinet(DECOY_DIRECTORY, L"b.cab", 1, "XYZ");

    TestDirectory(TEST_DIRECTORY L"\\short");

    lstrcpyW(Path, TEST_DIRECTORY L"\\");
    Length = lstrlenW(Path);
    for (i = 0; i < 90; i++)
        Path[Length + i] = 0x4e2d;
    Path[Length + i] = UNICODE_NULL;
    TestDirectory(Path);

    DeleteFileW(DECOY_DIRECTORY L"\\b.cab");
    RemoveDirectoryW(DECOY_DIRECTORY);
    RemoveDirectoryW(TEST_DIRECTORY);
    CoUninitialize();
}
