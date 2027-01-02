/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the registry editor numbers the descriptors of a resource requirements list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <winreg.h>
#include <winuser.h>
#include <commctrl.h>
#include <ndk/cmtypes.h>

#define TEST_KEY L"Software\\LiberNTRegeditTest"
#define EDITOR_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit"

typedef struct
{
    ULONG List;
    UCHAR Option;
    PCWSTR Row;
} ENTRY;

typedef struct
{
    LVITEMW Item;
    WCHAR Text[64];
} REMOTE_ITEM;

typedef struct
{
    DWORD ProcessId;
    PCWSTR ClassName;
    HWND Window;
} SEARCH;

static const ENTRY Entries[] =
{
    { 0, 0, L"1 1 1" },
    { 0, 0, L"1 2 1" },
    { 0, IO_RESOURCE_PREFERRED, L"1 3 1" },
    { 0, IO_RESOURCE_ALTERNATIVE, L"1 3 2" },
    { 0, IO_RESOURCE_ALTERNATIVE, L"1 3 3" },
    { 0, 0, L"1 4 1" },
    { 0, IO_RESOURCE_PREFERRED | IO_RESOURCE_ALTERNATIVE, L"1 4 2" },
    { 0, IO_RESOURCE_DEFAULT, L"1 5 1" },
    { 1, IO_RESOURCE_ALTERNATIVE, L"2 1 1" },
    { 1, IO_RESOURCE_ALTERNATIVE, L"2 1 2" },
    { 1, 0, L"2 2 1" },
};

static BOOL
HasClass(HWND Window, PCWSTR Expected)
{
    WCHAR ClassName[64];

    return GetClassNameW(Window, ClassName, _countof(ClassName)) && !lstrcmpiW(ClassName, Expected);
}

static BOOL CALLBACK
FindProc(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;
    DWORD ProcessId;

    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId != Search->ProcessId || !IsWindowVisible(Window) || !HasClass(Window, Search->ClassName))
        return TRUE;
    Search->Window = Window;
    return FALSE;
}

static BOOL CALLBACK
FindListProc(HWND Window, LPARAM Param)
{
    if (!HasClass(Window, WC_LISTVIEWW) && !HasClass(Window, L"ColumnListBox"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static HWND
WaitForList(HANDLE Process, PCWSTR ClassName, int Count)
{
    SEARCH Search = { GetProcessId(Process), ClassName };
    DWORD Start = GetTickCount();
    HWND List;

    do
    {
        Search.Window = NULL;
        EnumWindows(FindProc, (LPARAM)&Search);
        List = NULL;
        if (Search.Window)
            EnumChildWindows(Search.Window, FindListProc, (LPARAM)&List);
        if (List && (HasClass(List, L"ColumnListBox") || ListView_GetItemCount(List) >= Count))
            return List;
    } while (WaitForSingleObject(Process, 50) == WAIT_TIMEOUT && GetTickCount() - Start < 20000);
    return NULL;
}

static BOOL
SetTestValue(HKEY Key)
{
    BYTE Buffer[1024] = { 0 };
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = (PIO_RESOURCE_REQUIREMENTS_LIST)Buffer;
    PIO_RESOURCE_LIST List = Requirements->List;
    PIO_RESOURCE_DESCRIPTOR Descriptor = List->Descriptors;
    ULONG i;

    Requirements->InterfaceType = PCIBus;
    Requirements->AlternativeLists = 1;
    List->Version = List->Revision = 1;
    for (i = 0; i < _countof(Entries); i++)
    {
        if (Entries[i].List == Requirements->AlternativeLists)
        {
            List = (PIO_RESOURCE_LIST)Descriptor;
            List->Version = List->Revision = 1;
            Descriptor = List->Descriptors;
            Requirements->AlternativeLists++;
        }
        Descriptor->Option = Entries[i].Option;
        Descriptor->Type = CmResourceTypePort;
        Descriptor->Flags = CM_RESOURCE_PORT_IO;
        Descriptor->u.Port.Length = 8;
        Descriptor->u.Port.Alignment = 8;
        Descriptor->u.Port.MinimumAddress.QuadPart = 0x1000 + 8 * i;
        Descriptor->u.Port.MaximumAddress.QuadPart = 0x1007 + 8 * i;
        Descriptor++;
        List->Count++;
    }
    Requirements->ListSize = (ULONG)((PBYTE)Descriptor - Buffer);
    return RegSetValueExW(Key, L"Requirements", 0, REG_RESOURCE_REQUIREMENTS_LIST, Buffer, Requirements->ListSize) ==
           ERROR_SUCCESS;
}

static BOOL
Select(HANDLE Process, HWND List, int Index)
{
    REMOTE_ITEM Local = { { 0 } };
    REMOTE_ITEM *Remote = VirtualAllocEx(Process, NULL, sizeof(*Remote), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BOOL Result = FALSE;

    if (!Remote)
        return FALSE;
    Local.Item.state = Local.Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    if (WriteProcessMemory(Process, Remote, &Local, sizeof(Local), NULL))
        Result = (BOOL)SendMessageW(List, LVM_SETITEMSTATE, Index, (LPARAM)&Remote->Item);
    VirtualFreeEx(Process, Remote, 0, MEM_RELEASE);
    return Result;
}

static void
GetListViewRow(HANDLE Process, REMOTE_ITEM *Remote, HWND List, int Index, PWSTR Row)
{
    REMOTE_ITEM Local;
    int i;

    Row[0] = UNICODE_NULL;
    for (i = 0; i < 3; i++)
    {
        ZeroMemory(&Local, sizeof(Local));
        Local.Item.iSubItem = i;
        Local.Item.pszText = Remote->Text;
        Local.Item.cchTextMax = _countof(Remote->Text);
        WriteProcessMemory(Process, Remote, &Local, sizeof(Local), NULL);
        SendMessageW(List, LVM_GETITEMTEXTW, Index, (LPARAM)&Remote->Item);
        ReadProcessMemory(Process, Remote, &Local, sizeof(Local), NULL);
        Local.Text[_countof(Local.Text) - 1] = UNICODE_NULL;
        if (i)
            lstrcatW(Row, L" ");
        lstrcatW(Row, Local.Text);
    }
}

static void
CheckRows(HANDLE Process, HWND List)
{
    REMOTE_ITEM *Remote;
    WCHAR Row[256];
    int i;

    Remote = VirtualAllocEx(Process, NULL, sizeof(*Remote), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Remote != NULL, "VirtualAllocEx failed with error %lu\n", GetLastError());
    if (!Remote)
        return;
    for (i = 0; i < _countof(Entries); i++)
    {
        GetListViewRow(Process, Remote, List, i, Row);
        ok(!lstrcmpW(Row, Entries[i].Row), "row %d (option %u) is '%ls', expected '%ls'\n", i, Entries[i].Option, Row,
           Entries[i].Row);
    }
    VirtualFreeEx(Process, Remote, 0, MEM_RELEASE);
}

START_TEST(requirements)
{
    WCHAR Path[MAX_PATH], OldKey[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD OldSize = sizeof(OldKey);
    BOOL HasOldKey, IsWow64 = FALSE;
    HKEY Key, EditorKey;
    HWND List;

    if (IsWow64Process(GetCurrentProcess(), &IsWow64) && IsWow64)
    {
        skip("The registry editor has another pointer size\n");
        return;
    }
    if (RegCreateKeyW(HKEY_CURRENT_USER, TEST_KEY, &Key) != ERROR_SUCCESS)
    {
        skip("Cannot create the test key\n");
        return;
    }
    ok(SetTestValue(Key), "cannot set the value\n");
    ok(RegCreateKeyW(HKEY_CURRENT_USER, EDITOR_KEY, &EditorKey) == ERROR_SUCCESS, "cannot open the editor key\n");
    HasOldKey = RegQueryValueExW(EditorKey, L"LastKey", NULL, NULL, (BYTE *)OldKey, &OldSize) == ERROR_SUCCESS;
    RegSetValueExW(EditorKey, L"LastKey", 0, REG_SZ, (const BYTE *)L"HKEY_CURRENT_USER\\" TEST_KEY,
                   sizeof(L"HKEY_CURRENT_USER\\" TEST_KEY));

    GetWindowsDirectoryW(Path, _countof(Path) - 20);
    lstrcatW(Path, L"\\regedit.exe");
    if (CreateProcessW(Path, (WCHAR[]){ L"regedit.exe /m" }, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        List = WaitForList(Process.hProcess, L"RegEdit_RegEdit", 2);
        ok(List != NULL, "the registry editor does not show the test key\n");
        if (List)
        {
            ok(Select(Process.hProcess, List, 1), "cannot select the value\n");
            PostMessageW(List, WM_KEYDOWN, VK_RETURN, 0);
            List = WaitForList(Process.hProcess, L"#32770", 1);
            ok(List != NULL, "the requirements list did not open\n");
        }
        if (List && HasClass(List, L"ColumnListBox"))
        {
            skip("The list of this registry editor does not give out its text\n");
        }
        else if (List)
        {
            ok(ListView_GetItemCount(List) == _countof(Entries), "%d rows\n", ListView_GetItemCount(List));
            CheckRows(Process.hProcess, List);
        }
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, 10000);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    else if (GetLastError() == ERROR_ELEVATION_REQUIRED)
    {
        skip("The registry editor needs an elevated process\n");
    }
    else
    {
        ok(FALSE, "CreateProcessW failed with error %lu\n", GetLastError());
    }

    if (HasOldKey)
        RegSetValueExW(EditorKey, L"LastKey", 0, REG_SZ, (const BYTE *)OldKey, OldSize);
    else
        RegDeleteValueW(EditorKey, L"LastKey");
    RegCloseKey(EditorKey);
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
}
