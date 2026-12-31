/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Browse for Folder does not wait for a server that does not answer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <winsock2.h>
#include <undocshell.h>
#include <heldserver.h>
#include <tlhelp32.h>
#include <ndk/psfuncs.h>

typedef struct _BROWSE
{
    const char *Name;
    UCHAR Number;
    PCWSTR Drive;
    PCWSTR Folder;
    BOOL Root;
    void (*Ask)(HWND Dialog, PWSTR Path);
} BROWSE;

typedef struct _BROWSING
{
    const BROWSE *Case;
    WCHAR Path[MAX_PATH];
    BOOL Shown;
} BROWSING;

static BOOL CALLBACK FindTree(HWND Window, LPARAM Param)
{
    WCHAR Class[32];

    if (!GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, WC_TREEVIEWW))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static void Select(HWND Dialog, PWSTR Path)
{
    SendMessageW(Dialog, BFFM_SETSELECTIONW, TRUE, (LPARAM)Path);
}

static void SelectItem(HWND Dialog, PWSTR Path)
{
    PIDLIST_ABSOLUTE Item = SHSimpleIDListFromPath(Path);

    SendMessageW(Dialog, BFFM_SETSELECTIONW, FALSE, (LPARAM)Item);
    ILFree(Item);
}

static void Expand(HWND Dialog, PWSTR Path)
{
    SendMessageW(Dialog, BFFM_SETEXPANDED, TRUE, (LPARAM)Path);
}

static void ExpandRoot(HWND Dialog, PWSTR Path)
{
    HWND Tree = NULL;

    EnumChildWindows(Dialog, FindTree, (LPARAM)&Tree);
    ok(Tree != NULL, "No tree\n");
    TreeView_Expand(Tree, TreeView_GetRoot(Tree), TVE_EXPAND);
}

static void Accept(HWND Dialog, PWSTR Path)
{
    HWND Edit = FindWindowExW(Dialog, NULL, WC_EDITW, NULL);

    ok(Edit != NULL, "No box for a path\n");
    SetWindowTextW(Edit, Path);
    SendMessageW(Dialog, WM_COMMAND, IDOK, (LPARAM)GetDlgItem(Dialog, IDOK));
}

/* Another path is typed while the first one is checked */
static void AcceptOther(HWND Dialog, PWSTR Path)
{
    HWND Edit = FindWindowExW(Dialog, NULL, WC_EDITW, NULL);

    Accept(Dialog, Path);
    ok(!IsWindowEnabled(GetDlgItem(Dialog, IDOK)), "OK can be chosen twice\n");
    SetWindowTextW(Edit, L"C:\\");
    ok(IsWindowEnabled(GetDlgItem(Dialog, IDOK)), "OK is still waiting for the first path\n");
}

/* The threads of the shell, each of which waits for the server */
static UINT ShellThreads(void)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0), Thread;
    THREADENTRY32 Entry = { sizeof(Entry) };
    HMODULE Shell = GetModuleHandleW(L"shell32.dll"), Module;
    PVOID Start;
    UINT Count = 0;

    for (BOOL Found = Thread32First(Snapshot, &Entry); Found; Found = Thread32Next(Snapshot, &Entry))
    {
        if (Entry.th32OwnerProcessID != GetCurrentProcessId())
            continue;
        Thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, Entry.th32ThreadID);
        if (Thread && NT_SUCCESS(NtQueryInformationThread(Thread, ThreadQuerySetWin32StartAddress, &Start, sizeof(Start), NULL)) &&
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (PCWSTR)Start, &Module) &&
            Module == Shell)
        {
            Count++;
        }
        if (Thread)
            CloseHandle(Thread);
    }
    CloseHandle(Snapshot);
    return Count;
}

static BOOL Told;

static LRESULT CALLBACK TellProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP)
        Told = TRUE;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* Ends when the notification that follows this one is there, whether it is sent or posted */
static void Tell(PCWSTR Path)
{
    PIDLIST_ABSOLUTE Item = SHSimpleIDListFromPath(Path);
    HWND Window = CreateWindowW(L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    SHChangeNotifyEntry Entry = { NULL, TRUE };
    ULONG Register;
    MSG Message;

    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)TellProc);
    Told = FALSE;
    SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOP, (PIDLIST_ABSOLUTE *)&Entry.pidl);
    Register = SHChangeNotifyRegister(Window, SHCNRF_ShellLevel, SHCNE_ATTRIBUTES, WM_APP, 1, &Entry);
    ok(Register != 0, "No notification\n");
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST | SHCNF_FLUSH, Item, NULL);
    SHChangeNotify(SHCNE_ATTRIBUTES, SHCNF_IDLIST | SHCNF_FLUSH, Item, NULL);
    while (Register && !Told && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    SHChangeNotifyDeregister(Register);
    DestroyWindow(Window);
    ILFree((PIDLIST_ABSOLUTE)Entry.pidl);
    ILFree(Item);
}

/* A server is asked again when its own folder changed, and not when any other did. The dialog opens with the drive on this
 * computer, so that nobody waits for its folder yet. */
static void Change(HWND Dialog, PWSTR Path)
{
    WCHAR Share[MAX_PATH], Device[MAX_PATH];
    HWND Tree = NULL;
    UINT Before;

    HeldServerPath(181, L"\\data", Share, _countof(Share));
    wsprintfW(Device, L"\\Device\\LanmanRedirector\\;Q:0%s", Share + 1);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, L"Q:", Device), "error %lu\n", GetLastError());
    EnumChildWindows(Dialog, FindTree, (LPARAM)&Tree);
    TreeView_SetItemState(Tree, TreeView_GetRoot(Tree), TVIS_EXPANDEDONCE, TVIS_EXPANDEDONCE);
    Before = ShellThreads();
    Tell(L"C:\\");
    ok(ShellThreads() == Before, "a change of C: asked the server\n");
    Tell(Path);
    ok(ShellThreads() == Before + 1, "a change of its folder did not ask the server\n");
    DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, L"Q:", Device);
}

static const BROWSE Cases[] =
{
    { "Select a path", 171, NULL, L"\\data\\docs", FALSE, Select },
    { "Select an item", 172, NULL, L"\\data\\docs", FALSE, SelectItem },
    { "Expand a path", 173, NULL, L"\\data\\docs", FALSE, Expand },
    { "Root", 174, NULL, L"\\data", TRUE, NULL },
    { "Expand the root", 175, NULL, L"\\data", TRUE, ExpandRoot },
    { "Accept a typed path", 176, NULL, L"\\data\\docs", FALSE, Accept },
    { "Select a folder of a drive", 177, L"Q:", L"\\docs", FALSE, Select },
    { "Accept a typed path of a drive", 178, L"Q:", L"\\docs", FALSE, Accept },
    { "Drive as root", 179, L"Q:", L"\\", TRUE, ExpandRoot },
    { "Type another path", 180, NULL, L"\\data\\docs", FALSE, AcceptOther },
    { "Change", 0, L"Q:", L"\\", TRUE, Change },
};

static int CALLBACK BrowseCallback(HWND Dialog, UINT Message, LPARAM Param, LPARAM Data)
{
    BROWSING *Browsing = (BROWSING *)Data;

    if (Message != BFFM_INITIALIZED)
        return 0;
    Browsing->Shown = TRUE;
    if (Browsing->Case->Ask)
        Browsing->Case->Ask(Dialog, Browsing->Path);
    ok(IsWindow(Dialog) && GetDlgItem(Dialog, IDCANCEL), "%s: the dialog is gone\n", Browsing->Case->Name);
    PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    return 0;
}

static void TestBrowse(const BROWSE *Case)
{
    BROWSING Browsing = { Case };
    BROWSEINFOW Info = { NULL };
    HELD_SERVER Server;
    WCHAR Device[MAX_PATH];
    PIDLIST_ABSOLUTE Root = NULL, Chosen;

    if (!StartHeldServer(&Server))
    {
        skip("Port 445 is taken\n");
        return;
    }
    if (Case->Drive)
    {
        WCHAR Share[MAX_PATH];

        HeldServerPath(Case->Number, L"\\data", Share, _countof(Share));
        wsprintfW(Device, L"\\Device\\LanmanRedirector\\;%s0%s", Case->Drive, Share + 1);
        if (!Case->Number)
            lstrcpyW(Device, L"\\??\\C:");
        ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Case->Drive, Device), "%s: error %lu\n", Case->Name, GetLastError());
        wsprintfW(Browsing.Path, L"%s%s", Case->Drive, Case->Folder);
    }
    else
        HeldServerPath(Case->Number, Case->Folder, Browsing.Path, _countof(Browsing.Path));
    if (Case->Root)
    {
        Root = SHSimpleIDListFromPath(Browsing.Path);
        ok(Root != NULL, "%s: no item\n", Case->Name);
    }

    Info.pidlRoot = Root;
    Info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    Info.lpfn = BrowseCallback;
    Info.lParam = (LPARAM)&Browsing;
    Chosen = SHBrowseForFolderW(&Info);
    ok(Browsing.Shown, "%s: no dialog\n", Case->Name);
    ok(Chosen == NULL, "%s: a folder was chosen\n", Case->Name);
    ok(!EndHeldServer(&Server), "%s: the dialog waited until the client gave up on the server\n", Case->Name);

    ILFree(Chosen);
    ILFree(Root);
    if (Case->Drive)
        DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Case->Drive, Device);
}

START_TEST(BrowseSlow)
{
    WSADATA Data;

    WSAStartup(MAKEWORD(2, 2), &Data);
    OleInitialize(NULL);
    for (UINT i = 0; i < _countof(Cases); i++)
        TestBrowse(&Cases[i]);
    OleUninitialize();
    WSACleanup();
}
