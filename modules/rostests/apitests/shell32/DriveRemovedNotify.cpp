/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the shell notification for the drive of a USB stick that is removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <cfgmgr32.h>
#include <initguid.h>
#include <ntddstor.h>

#define WM_DRIVE_NOTIFY (WM_APP + 0x200)

static WCHAR s_StickId[] = L"USB\\VID_46F4&PID_0001\\STICK01";
static WCHAR s_Root[4];
static LONG s_Event;

static BOOL
GetDiskNumber(PCWSTR Path, DWORD *Number)
{
    STORAGE_DEVICE_NUMBER Storage;
    DWORD Returned;
    HANDLE Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;

    BOOL Success = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Storage, sizeof(Storage), &Returned, NULL);
    CloseHandle(Handle);
    if (!Success || Returned != sizeof(Storage) || Storage.DeviceType != FILE_DEVICE_DISK)
        return FALSE;

    *Number = Storage.DeviceNumber;
    return TRUE;
}

static BOOL
FindStickRoot(DEVINST Device)
{
    GUID DiskClass = GUID_DEVINTERFACE_DISK;
    WCHAR Id[MAX_DEVICE_ID_LEN], Interfaces[MAX_PATH], Name[16];
    DEVINST Child;
    DWORD Disk, Volume;

    /* STICK01 has one LUN. Only consider volumes on its disk interface. */
    if (CM_Get_Child(&Child, Device, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Id, ARRAYSIZE(Id), 0) != CR_SUCCESS ||
        CM_Get_Device_Interface_ListW(&DiskClass, Id, Interfaces, ARRAYSIZE(Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
        !Interfaces[0] || !GetDiskNumber(Interfaces, &Disk))
    {
        ok(0, "Cannot identify the disk for %ls\n", s_StickId);
        return FALSE;
    }

    s_Root[0] = 0;
    for (WCHAR Letter = L'D'; Letter <= L'Z'; Letter++)
    {
        wsprintfW(Name, L"%c:\\", Letter);
        if (GetDriveTypeW(Name) != DRIVE_REMOVABLE)
            continue;
        wsprintfW(Name, L"\\\\.\\%c:", Letter);
        if (!GetDiskNumber(Name, &Volume) || Volume != Disk)
            continue;
        wsprintfW(Name, L"%c:\\HELLO.TXT", Letter);
        if (GetFileAttributesW(Name) == INVALID_FILE_ATTRIBUTES)
            continue;
        if (s_Root[0])
        {
            ok(0, "Multiple marked roots for %ls on disk %lu\n", s_StickId, Disk);
            return FALSE;
        }
        wsprintfW(s_Root, L"%c:\\", Letter);
    }
    if (!s_Root[0])
    {
        skip("No removable root with HELLO.TXT for %ls on disk %lu\n", s_StickId, Disk);
        return FALSE;
    }
    trace("Removing %ls on disk %lu, root %ls\n", s_StickId, Disk, s_Root);
    return TRUE;
}

static LRESULT CALLBACK
DriveNotifyWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_DRIVE_NOTIFY)
    {
        PIDLIST_ABSOLUTE *Pidls;
        WCHAR Path[MAX_PATH];
        LONG Event;
        HANDLE hLock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);

        if (hLock)
        {
            Event &= ~SHCNE_INTERRUPT;
            if (!s_Event && (Event == SHCNE_DRIVEREMOVED || Event == SHCNE_MEDIAREMOVED) && Pidls[0] &&
                SHGetPathFromIDListW(Pidls[0], Path) && !lstrcmpiW(Path, s_Root))
                s_Event = Event;
            SHChangeNotification_Unlock(hLock);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

START_TEST(DriveRemovedNotify)
{
    DEVINST Device = 0, Root = 0;
    SHChangeNotifyEntry Entry;
    PIDLIST_ABSOLUTE Desktop = NULL;
    PNP_VETO_TYPE Veto;
    WNDCLASSW Class = { 0 };
    WCHAR VetoName[MAX_PATH];
    CONFIGRET Result;
    ULONG Registration;
    HWND hwnd;
    MSG Msg;

    if (!FindWindowW(L"Progman", NULL))
    {
        skip("No shell desktop\n");
        return;
    }
    if (CM_Locate_DevNodeW(&Device, s_StickId, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    {
        skip("No USB stick with serial number STICK01\n");
        return;
    }
    if (!FindStickRoot(Device))
        return;

    s_Event = 0;
    Class.lpfnWndProc = DriveNotifyWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DriveRemovedNotify";
    RegisterClassW(&Class);
    hwnd = CreateWindowW(L"DriveRemovedNotify", NULL, WS_OVERLAPPEDWINDOW, 0, 0, 10, 10, NULL, NULL, Class.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed: %lu\n", GetLastError());
    if (!hwnd)
        return;
    ok(ChangeWindowMessageFilterEx(hwnd, WM_DRIVE_NOTIFY, MSGFLT_ALLOW, NULL), "ChangeWindowMessageFilterEx failed: %lu\n",
       GetLastError());

    ok(SUCCEEDED(SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOP, &Desktop)), "No desktop folder\n");
    Entry.pidl = Desktop;
    Entry.fRecursive = TRUE;
    Registration = SHChangeNotifyRegister(hwnd, SHCNRF_ShellLevel | SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                          SHCNE_DRIVEREMOVED | SHCNE_MEDIAREMOVED, WM_DRIVE_NOTIFY, 1, &Entry);
    ok(Registration != 0, "SHChangeNotifyRegister failed\n");

    if (!Registration)
    {
        DestroyWindow(hwnd);
        ILFree(Desktop);
        return;
    }

    Veto = PNP_VetoTypeUnknown;
    VetoName[0] = 0;
    Result = CM_Query_And_Remove_SubTreeW(Device, &Veto, VetoName, ARRAYSIZE(VetoName), 0);
    ok(Result == CR_SUCCESS, "Removing the stick: cr %lu veto %d '%ls'\n", Result, Veto, VetoName);
    if (Result == CR_SUCCESS)
    {
        const DWORD Timeout = 5000;
        DWORD Start = GetTickCount();
        while (!s_Event)
        {
            DWORD Elapsed = GetTickCount() - Start;
            if (Elapsed >= Timeout)
                break;
            DWORD Wait = MsgWaitForMultipleObjectsEx(0, NULL, Timeout - Elapsed, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (Wait != WAIT_OBJECT_0)
            {
                if (Wait == WAIT_FAILED)
                    trace("MsgWaitForMultipleObjectsEx failed: %lu\n", GetLastError());
                break;
            }
            if (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            {
                if (Msg.message == WM_QUIT)
                    break;
                DispatchMessageW(&Msg);
            }
        }
        ok(s_Event == SHCNE_DRIVEREMOVED, "Expected SHCNE_DRIVEREMOVED for %ls at %ls, got 0x%lx after %lu ms\n",
           s_StickId, s_Root, s_Event, GetTickCount() - Start);
    }

    SHChangeNotifyDeregister(Registration);
    DestroyWindow(hwnd);
    ILFree(Desktop);
    if (Result == CR_SUCCESS)
    {
        ok(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "CM_Locate_DevNodeW failed\n");
        ok(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS) == CR_SUCCESS, "CM_Reenumerate_DevNode failed\n");
    }
}
