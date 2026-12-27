/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test ShellExecuteEx on a shortcut file with and without a verb
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shellutils.h>
#include <tlhelp32.h>

struct PROCESS_STAMP
{
    DWORD Id;
    FILETIME Created;
};

static UINT GetImageProcesses(PCWSTR Image, PROCESS_STAMP *Stamps, UINT Max)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    FILETIME Exited, Kernel, User;
    HANDLE Process;
    UINT Count = 0;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (Count == Max || Entry.th32ProcessID == GetCurrentProcessId() || _wcsicmp(Entry.szExeFile, Image))
                continue;
            Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
            if (!Process)
                continue;
            if (GetProcessTimes(Process, &Stamps[Count].Created, &Exited, &Kernel, &User))
                Stamps[Count++].Id = Entry.th32ProcessID;
            CloseHandle(Process);
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Count;
}

/* Process ids are reused, so a process counts as new unless its id and creation time were seen before */
static BOOL NewImageProcessStarted(PCWSTR Image, const PROCESS_STAMP *Before, UINT BeforeCount)
{
    PROCESS_STAMP After[32];
    UINT AfterCount = GetImageProcesses(Image, After, ARRAYSIZE(After)), i, j;

    for (i = 0; i < AfterCount; i++)
    {
        for (j = 0; j < BeforeCount; j++)
        {
            if (After[i].Id == Before[j].Id && !CompareFileTime(&After[i].Created, &Before[j].Created))
                break;
        }
        if (j == BeforeCount)
            return TRUE;
    }
    return FALSE;
}

static HRESULT CreateLink(PCWSTR Path, PCWSTR Target, PCWSTR Arguments)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link));
    if (FAILED(hr))
        return hr;
    Link->SetPath(Target);
    Link->SetArguments(Arguments);
    hr = Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File));
    if (FAILED(hr))
        return hr;
    return File->Save(Path, TRUE);
}

static void TestVerb(PCWSTR Folder, PCWSTR Verb, PCWSTR Name, BOOL Runs)
{
    WCHAR Module[MAX_PATH], Link[MAX_PATH], Arguments[MAX_PATH];
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    HANDLE Event;
    BOOL Success;
    HRESULT hr;
    PROCESS_STAMP Before[32];
    UINT BeforeCount = 0;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sselink-%s.lnk", Folder, Name);
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"ShellExecuteLink child LiberNT-selink-%lu-%s",
                     GetCurrentProcessId(), Name);
    hr = CreateLink(Link, Module, Arguments);
    ok(hr == S_OK, "%S: creating the shortcut failed with 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"LiberNT-selink-%lu-%s", GetCurrentProcessId(), Name);
    Event = CreateEventW(NULL, TRUE, FALSE, Arguments);

    Info.fMask = SEE_MASK_FLAG_DDEWAIT | SEE_MASK_FLAG_NO_UI;
    Info.lpVerb = Verb;
    Info.lpFile = Link;
    Info.nShow = SW_SHOWMINNOACTIVE;
    if (!Runs)
        BeforeCount = GetImageProcesses(PathFindFileNameW(Module), Before, ARRAYSIZE(Before));
    SetLastError(0xdeadbeef);
    Success = ShellExecuteExW(&Info);
    if (Runs)
    {
        ok(Success, "%S: ShellExecuteExW failed with %lu\n", Name, GetLastError());
        ok((UINT_PTR)Info.hInstApp > 32, "%S: hInstApp is %Iu\n", Name, (UINT_PTR)Info.hInstApp);
        ok_long(WaitForSingleObject(Event, 10000), WAIT_OBJECT_0);
    }
    else
    {
        ok(!Success, "%S: ShellExecuteExW succeeded\n", Name);
        ok_long(GetLastError(), ERROR_NO_ASSOCIATION);
        ok((UINT_PTR)Info.hInstApp == SE_ERR_NOASSOC, "%S: hInstApp is %Iu\n", Name, (UINT_PTR)Info.hInstApp);
        ok_long(WaitForSingleObject(Event, 0), WAIT_TIMEOUT);
        ok(!NewImageProcessStarted(PathFindFileNameW(Module), Before, BeforeCount), "%S: a child was started\n", Name);
    }
    CloseHandle(Event);
    DeleteFileW(Link);
}

static HRESULT LoadLink(PCWSTR Path, IShellLinkW **Link)
{
    CComPtr<IPersistFile> File;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, Link));

    if (SUCCEEDED(hr))
        hr = (*Link)->QueryInterface(IID_PPV_ARG(IPersistFile, &File));
    return SUCCEEDED(hr) ? File->Load(Path, STGM_READ) : hr;
}

static HRESULT InvokeLink(PCWSTR Path, PCSTR Verb)
{
    CMINVOKECOMMANDINFO Info = { sizeof(Info), CMIC_MASK_FLAG_NO_UI };
    CComPtr<IShellLinkW> Link;
    CComPtr<IContextMenu> Menu;
    HMENU Popup;
    HRESULT hr = LoadLink(Path, &Link);

    if (SUCCEEDED(hr))
        hr = Link->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu));
    if (FAILED(hr))
        return hr;
    Popup = CreatePopupMenu();
    hr = Menu->QueryContextMenu(Popup, 0, 1, 0x7fff, CMF_NORMAL);
    if (SUCCEEDED(hr))
    {
        Info.lpVerb = Verb;
        Info.nShow = SW_SHOWMINNOACTIVE;
        hr = Menu->InvokeCommand(&Info);
    }
    DestroyMenu(Popup);
    return hr;
}

static void TestResolve(PCWSTR Path, PCSTR Name, HRESULT Expected)
{
    static const DWORD Flags[] = { SLR_NO_UI, SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK };
    CComPtr<IShellLinkW> Link;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        Link.Release();
        hr = LoadLink(Path, &Link);
        ok(hr == S_OK, "%s: loading the shortcut failed with 0x%lx\n", Name, hr);
        if (FAILED(hr))
            return;
        hr = Link->Resolve(NULL, Flags[i]);
        ok(hr == Expected, "%s: Resolve with 0x%lx returned 0x%lx\n", Name, Flags[i], hr);
    }
}

static BOOL MenuOffers(PCWSTR Path, UINT Flags, PCWSTR Verb)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IContextMenu> Menu;
    BOOL Found = FALSE;
    WCHAR Name[64];
    HMENU Popup;
    UINT Id;
    int i;

    if (FAILED(LoadLink(Path, &Link)) || FAILED(Link->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu))))
        return FALSE;
    Popup = CreatePopupMenu();
    if (SUCCEEDED(Menu->QueryContextMenu(Popup, 0, 1, 0x7fff, Flags)))
    {
        for (i = 0; i < GetMenuItemCount(Popup); i++)
        {
            Id = GetMenuItemID(Popup, i);
            Name[0] = UNICODE_NULL;
            if (Id && Id != (UINT)-1 &&
                SUCCEEDED(Menu->GetCommandString(Id - 1, GCS_VERBW, NULL, (LPSTR)Name, ARRAYSIZE(Name))) &&
                !_wcsicmp(Name, Verb))
            {
                Found = TRUE;
            }
        }
    }
    DestroyMenu(Popup);
    return Found;
}

static void TestMissingVerb(PCWSTR Link, PCSTR Name, PCWSTR Verb, ULONG Mask)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    BOOL Success;

    Info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | Mask;
    Info.lpVerb = Verb;
    Info.lpFile = Link;
    Info.nShow = SW_SHOWMINNOACTIVE;
    SetLastError(0xdeadbeef);
    Success = ShellExecuteExW(&Info);
    ok(!Success, "%s, %S: ShellExecuteExW succeeded\n", Name, Verb ? Verb : L"default");
    ok(GetLastError() == ERROR_CANCELLED, "%s, %S: error %lu\n", Name, Verb ? Verb : L"default", GetLastError());
    ok((UINT_PTR)Info.hInstApp == SE_ERR_ACCESSDENIED, "%s, %S: hInstApp is %Iu\n", Name, Verb ? Verb : L"default", (UINT_PTR)Info.hInstApp);
    ok(Info.hProcess == NULL, "%s, %S: a process was returned\n", Name, Verb ? Verb : L"default");
    if (Info.hProcess)
        CloseHandle(Info.hProcess);
}

static void TestTargets(PCWSTR Folder)
{
    WCHAR Module[MAX_PATH], Target[MAX_PATH], Link[MAX_PATH];
    HRESULT hr;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sselink-target.lnk", Folder);

    hr = CreateLink(Link, Module, L"");
    ok_hex(hr, S_OK);
    TestResolve(Link, "program", S_OK);
    ok(MenuOffers(Link, CMF_NORMAL, L"runas"), "The menu has no runas\n");
    ok(MenuOffers(Link, CMF_DEFAULTONLY, L"open"), "The default menu has no open\n");
    ok(MenuOffers(Link, CMF_DEFAULTONLY, L"runas"), "The default menu has no runas\n");

    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%sselink-folder", Folder);
    ok(CreateDirectoryW(Target, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    hr = CreateLink(Link, Target, L"");
    ok_hex(hr, S_OK);
    TestResolve(Link, "folder", S_OK);
    ok(RemoveDirectoryW(Target), "RemoveDirectoryW failed with %lu\n", GetLastError());
    TestResolve(Link, "missing folder", S_FALSE);
    TestMissingVerb(Link, "missing folder", NULL, 0);

    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%sselink-gone.exe", Folder);
    ok(CopyFileW(Module, Target, FALSE), "CopyFileW failed with %lu\n", GetLastError());
    hr = CreateLink(Link, Target, L"");
    ok_hex(hr, S_OK);
    ok(DeleteFileW(Target), "DeleteFileW failed with %lu\n", GetLastError());
    TestResolve(Link, "missing program", S_FALSE);
    TestMissingVerb(Link, "missing program", NULL, 0);
    TestMissingVerb(Link, "missing program", L"open", 0);
    TestMissingVerb(Link, "missing program", L"runas", 0);
    TestMissingVerb(Link, "missing program", NULL, SEE_MASK_NOCLOSEPROCESS);
    ok_hex(InvokeLink(Link, "open"), HRESULT_FROM_WIN32(ERROR_CANCELLED));
    ok_hex(InvokeLink(Link, "runas"), HRESULT_FROM_WIN32(ERROR_CANCELLED));
    DeleteFileW(Link);
}

START_TEST(ShellExecuteLink)
{
    WCHAR Folder[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc > 3 && !strcmp(argv[2], "child"))
    {
        HANDLE Event = OpenEventA(EVENT_MODIFY_STATE, FALSE, argv[3]);

        if (Event)
        {
            SetEvent(Event);
            CloseHandle(Event);
        }
        return;
    }

    CoInitialize(NULL);
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    TestVerb(Folder, NULL, L"default", TRUE);
    TestVerb(Folder, L"open", L"open", TRUE);
    TestVerb(Folder, L"OPEN", L"upper", TRUE);
    TestVerb(Folder, L"nosuchverb", L"unknown", FALSE);
    TestTargets(Folder);
    CoUninitialize();
}
