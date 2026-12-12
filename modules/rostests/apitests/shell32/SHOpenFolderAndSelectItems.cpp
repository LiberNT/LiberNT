/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for SHOpenFolderAndSelectItems
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <tlhelp32.h>
#include <strsafe.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shellutils.h>

struct FOLDER_WINDOWS
{
    HWND Windows[64];
    UINT Count;
};

static ULONG
CountExplorerProcesses(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    ULONG Count = 0;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!_wcsicmp(Entry.szExeFile, L"explorer.exe"))
                Count++;
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Count;
}

static BOOL CALLBACK
CollectFolderWindow(HWND hwnd, LPARAM lParam)
{
    FOLDER_WINDOWS *List = reinterpret_cast<FOLDER_WINDOWS *>(lParam);
    WCHAR szClass[32];

    if (List->Count < _countof(List->Windows) && IsWindowVisible(hwnd) &&
        GetClassNameW(hwnd, szClass, _countof(szClass)) && !wcscmp(szClass, L"CabinetWClass"))
    {
        List->Windows[List->Count++] = hwnd;
    }
    return TRUE;
}

static HWND
FindNewFolderWindow(const FOLDER_WINDOWS *Before)
{
    FOLDER_WINDOWS After = { { NULL }, 0 };

    EnumWindows(CollectFolderWindow, reinterpret_cast<LPARAM>(&After));
    for (UINT i = 0; i < After.Count; i++)
    {
        UINT j;

        for (j = 0; j < Before->Count && Before->Windows[j] != After.Windows[i]; j++)
            ;
        if (j == Before->Count)
            return After.Windows[i];
    }
    return NULL;
}

static VOID
CheckSelection(HWND hwnd, PCWSTR Expected)
{
    CComPtr<IShellWindows> Windows;
    CComPtr<IFolderView2> View;
    CComPtr<IShellItemArray> Selection;
    CComPtr<IShellItem> Item;
    CComHeapPtr<WCHAR> Path;
    DWORD Count = 0;
    long WindowCount = 0;
    BOOL Listed = FALSE;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, IID_PPV_ARG(IShellWindows, &Windows));
    ok(hr == S_OK && Windows, "%ls: ShellWindows hr 0x%lx\n", Expected, hr);
    if (!Windows || FAILED(Windows->get_Count(&WindowCount)))
        return;
    for (long i = 0; i < WindowCount && !Listed; i++)
    {
        CComPtr<IDispatch> Dispatch;
        CComPtr<IWebBrowser2> Browser;
        CComPtr<IShellBrowser> ShellBrowser;
        CComPtr<IShellView> ShellView;
        SHANDLE_PTR Handle = 0;
        VARIANT Index;

        V_VT(&Index) = VT_I4;
        V_I4(&Index) = i;
        if (Windows->Item(Index, &Dispatch) != S_OK || !Dispatch ||
            FAILED(Dispatch->QueryInterface(IID_PPV_ARG(IWebBrowser2, &Browser))) ||
            FAILED(Browser->get_HWND(&Handle)) || (HWND)Handle != hwnd)
            continue;
        Listed = TRUE;
        if (SUCCEEDED(IUnknown_QueryService(Dispatch, SID_STopLevelBrowser, IID_PPV_ARG(IShellBrowser, &ShellBrowser))) &&
            SUCCEEDED(ShellBrowser->QueryActiveShellView(&ShellView)))
            ShellView->QueryInterface(IID_PPV_ARG(IFolderView2, &View));
    }
    ok(Listed, "%ls: the new window is not in ShellWindows (%ld windows)\n", Expected, WindowCount);
    ok(View != NULL || !Listed, "%ls: no folder view for the new window\n", Expected);
    if (!View)
        return;

    hr = View->GetSelection(FALSE, &Selection);
    ok(hr == S_OK && Selection, "%ls: GetSelection hr 0x%lx\n", Expected, hr);
    if (!Selection)
        return;
    hr = Selection->GetCount(&Count);
    ok(hr == S_OK && Count == 1, "%ls: %lu items selected, hr 0x%lx\n", Expected, Count, hr);
    if (Count < 1 || FAILED(Selection->GetItemAt(0, &Item)) || FAILED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path)))
        return;
    ok(!_wcsicmp(Path, Expected), "selected %ls, expected %ls\n", (PWSTR)Path, Expected);
}

static VOID
TestOpen(PCWSTR Path, UINT cidl, PCWSTR Child, DWORD ShellProcess)
{
    FOLDER_WINDOWS Before = { { NULL }, 0 };
    PIDLIST_ABSOLUTE Folder, Item = NULL;
    PCUITEMID_CHILD Items[1];
    ULONG Explorers;
    DWORD Owner = 0;
    HRESULT hr;
    HWND hwnd;

    Folder = ILCreateFromPathW(Path);
    ok(Folder != NULL, "%ls: no pidl\n", Path);
    if (!Folder)
        return;
    if (cidl)
    {
        Item = ILCreateFromPathW(Child);
        ok(Item != NULL, "%ls: no pidl\n", Child);
        if (!Item)
        {
            ILFree(Folder);
            return;
        }
        Items[0] = ILFindLastID(Item);
    }

    Explorers = CountExplorerProcesses();
    EnumWindows(CollectFolderWindow, reinterpret_cast<LPARAM>(&Before));
    hr = SHOpenFolderAndSelectItems(Folder, cidl, cidl ? Items : NULL, 0);
    ok(hr == S_OK, "%ls: hr 0x%lx\n", Path, hr);
    hwnd = FindNewFolderWindow(&Before);
    ok(hwnd != NULL, "%ls: no visible folder window when the call returned\n", Path);
    ok(CountExplorerProcesses() == Explorers, "%ls: explorer.exe count %lu, before %lu\n",
       Path, CountExplorerProcesses(), Explorers);
    if (hwnd)
    {
        GetWindowThreadProcessId(hwnd, &Owner);
        ok(Owner == ShellProcess, "%ls: window process %lu, shell process %lu\n", Path, Owner, ShellProcess);
        if (cidl)
            CheckSelection(hwnd, Child);
        SendMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
    }

    if (Item)
        ILFree(Item);
    ILFree(Folder);
}

static VOID
TestFromMediumIntegrity(VOID)
{
    SID_IDENTIFIER_AUTHORITY LabelAuthority = SECURITY_MANDATORY_LABEL_AUTHORITY;
    TOKEN_MANDATORY_LABEL Label = { { NULL, SE_GROUP_INTEGRITY } };
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Self[MAX_PATH], CommandLine[MAX_PATH + 64];
    HANDLE Token = NULL, Medium = NULL;
    PSID MediumSid = NULL;

    GetModuleFileNameW(NULL, Self, _countof(Self));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" SHOpenFolderAndSelectItems medium", Self);

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &Token),
       "OpenProcessToken failed with %lu\n", GetLastError());
    ok(DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Medium),
       "DuplicateTokenEx failed with %lu\n", GetLastError());
    ok(AllocateAndInitializeSid(&LabelAuthority, 1, SECURITY_MANDATORY_MEDIUM_RID, 0, 0, 0, 0, 0, 0, 0, &MediumSid),
       "AllocateAndInitializeSid failed with %lu\n", GetLastError());
    Label.Label.Sid = MediumSid;
    ok(Medium && SetTokenInformation(Medium, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(MediumSid)),
       "SetTokenInformation failed with %lu\n", GetLastError());

    if (Medium && CreateProcessAsUserW(Medium, Self, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL,
                                       &StartupInfo, &ProcessInfo))
    {
        winetest_wait_child_process(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hProcess);
        CloseHandle(ProcessInfo.hThread);
    }
    else
    {
        ok(FALSE, "CreateProcessAsUserW failed with %lu\n", GetLastError());
    }

    if (MediumSid)
        FreeSid(MediumSid);
    if (Medium)
        CloseHandle(Medium);
    if (Token)
        CloseHandle(Token);
}

START_TEST(SHOpenFolderAndSelectItems)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    WCHAR WindowsDir[MAX_PATH], SystemDir[MAX_PATH];
    FOLDER_WINDOWS Before = { { NULL }, 0 };
    PIDLIST_ABSOLUTE Folder;
    DWORD ShellProcess = 0;
    HRESULT hr;
    HWND Shell;

    GetWindowsDirectoryW(WindowsDir, _countof(WindowsDir));
    GetSystemDirectoryW(SystemDir, _countof(SystemDir));

    hr = SHOpenFolderAndSelectItems(NULL, 0, NULL, 0);
    ok(hr == E_INVALIDARG, "hr 0x%lx\n", hr);

    Folder = ILCreateFromPathW(SystemDir);
    ok(Folder != NULL, "%ls: no pidl\n", SystemDir);
    if (Folder)
    {
        EnumWindows(CollectFolderWindow, reinterpret_cast<LPARAM>(&Before));
        hr = SHOpenFolderAndSelectItems(Folder, 0, NULL, 0);
        ok(hr == CO_E_NOTINITIALIZED, "without COM: hr 0x%lx\n", hr);
        ok(FindNewFolderWindow(&Before) == NULL, "without COM: a folder window was opened\n");
        ILFree(Folder);
    }

    Shell = GetShellWindow();
    if (!Shell)
    {
        skip("No shell window\n");
        return;
    }
    GetWindowThreadProcessId(Shell, &ShellProcess);

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize: hr 0x%lx\n", hr);
    TestOpen(SystemDir, 0, NULL, ShellProcess);
    if (argc >= 3 && !strcmp(argv[2], "medium"))
    {
        CoUninitialize();
        return;
    }
    TestOpen(WindowsDir, 1, SystemDir, ShellProcess);
    CoUninitialize();

    TestFromMediumIntegrity();
}
