/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the shell notification for the drive of a USB stick that is removed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <cfgmgr32.h>

#define WM_DRIVE_NOTIFY (WM_APP + 0x200)

static WCHAR s_Root[4];
static LONG s_Event;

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
            {
                s_Event = Event;
                PostQuitMessage(0);
            }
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
    WCHAR Letter, Name[16], VetoName[MAX_PATH];
    CONFIGRET Result;
    ULONG Registration;
    HWND hwnd;
    MSG Msg;

    if (!FindWindowW(L"Progman", NULL))
    {
        skip("No shell desktop\n");
        return;
    }
    if (CM_Locate_DevNodeW(&Device, (DEVINSTID_W)L"USB\\VID_46F4&PID_0001\\STICK01", CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    {
        skip("No USB stick with serial number STICK01\n");
        return;
    }
    for (Letter = L'D'; Letter <= L'Z'; Letter++)
    {
        wsprintfW(Name, L"%c:\\HELLO.TXT", Letter);
        if (GetFileAttributesW(Name) != INVALID_FILE_ATTRIBUTES)
            break;
    }
    if (Letter > L'Z')
    {
        skip("The stick has no HELLO.TXT\n");
        return;
    }
    wsprintfW(s_Root, L"%c:\\", Letter);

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

    Veto = PNP_VetoTypeUnknown;
    VetoName[0] = 0;
    Result = CM_Query_And_Remove_SubTreeW(Device, &Veto, VetoName, ARRAYSIZE(VetoName), 0);
    ok(Result == CR_SUCCESS, "Removing the stick: cr %lu veto %d '%ls'\n", Result, Veto, VetoName);
    if (Result == CR_SUCCESS && Registration)
    {
        while (!s_Event && GetMessageW(&Msg, NULL, 0, 0) > 0)
            DispatchMessageW(&Msg);
        ok(s_Event == SHCNE_DRIVEREMOVED, "The removal of %ls sent event 0x%lx\n", s_Root, s_Event);
    }

    if (Registration)
        SHChangeNotifyDeregister(Registration);
    DestroyWindow(hwnd);
    ILFree(Desktop);
    if (Result == CR_SUCCESS)
    {
        ok(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "CM_Locate_DevNodeW failed\n");
        ok(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS) == CR_SUCCESS, "CM_Reenumerate_DevNode failed\n");
    }
}
