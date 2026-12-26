/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll/shellext/stobject/hotplug.cpp
 * PURPOSE:     Removable devices notification icon handler
 * PROGRAMMERS: Shriraj Sawant a.k.a SR13 <sr.official@hotmail.com>
 */

#include "precomp.h"
#include <libernt/buttonmenu.h>

#include <atlsimpcoll.h>
#include <dbt.h>
#include <cfgmgr32.h>
#include <shlwapi.h>
#include <winioctl.h>
#include <initguid.h>
#include <devpkey.h>
#include <ntddstor.h>

CSimpleArray<DEVINST> g_devList;
CString g_strHotplugTooltip;
static HICON g_hIconHotplug = NULL;
static CString g_strMenuSel;

static BOOL
HotplugRequiresSafeRemoval(
    _In_ DEVINST DevInst)
{
    DEVPROP_BOOLEAN Required = DEVPROP_FALSE;
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Size = sizeof(Required);
    ULONG Status = 0, Problem = 0;

    if (CM_Get_DevNode_Status(&Status, &Problem, DevInst, 0) != CR_SUCCESS || Problem != 0)
        return FALSE;
    if (CM_Get_DevNode_PropertyW(DevInst, &DEVPKEY_Device_SafeRemovalRequired, &Type, (PBYTE)&Required, &Size, 0) != CR_SUCCESS)
        return FALSE;
    return Type == DEVPROP_TYPE_BOOLEAN && Size == sizeof(Required) && Required != DEVPROP_FALSE;
}

static DEVINST
HotplugGetEjectTarget(
    _In_ DEVINST DevInst)
{
    DEVINST Node = DevInst, Parent;
    ULONG Capabilities, Size;

    for (;;)
    {
        Capabilities = 0;
        Size = sizeof(Capabilities);
        if (CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_CAPABILITIES, NULL, &Capabilities, &Size, 0) == CR_SUCCESS &&
            (Capabilities & CM_DEVCAP_REMOVABLE))
        {
            return Node;
        }
        if (CM_Get_Parent(&Parent, Node, 0) != CR_SUCCESS)
            return DevInst;
        Node = Parent;
    }
}

static BOOL
HotplugGetDiskNumber(
    _In_ PCWSTR Path,
    _Out_ PULONG Number)
{
    STORAGE_DEVICE_NUMBER DeviceNumber;
    DWORD Returned = 0;
    HANDLE Handle;
    BOOL Result;

    Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &DeviceNumber, sizeof(DeviceNumber), &Returned, NULL) &&
             Returned >= sizeof(DeviceNumber) && DeviceNumber.DeviceType == FILE_DEVICE_DISK;
    CloseHandle(Handle);
    if (Result)
        *Number = DeviceNumber.DeviceNumber;
    return Result;
}

static VOID
HotplugAppendDrives(
    _In_ DEVINST DevInst,
    _Inout_ CString &Name)
{
    WCHAR DeviceId[MAX_DEVICE_ID_LEN];
    WCHAR Interfaces[1024];
    WCHAR Path[] = L"\\\\.\\?:";
    WCHAR Root[] = L"?:\\";
    CString Drives, Format;
    ULONG Disk, VolumeDisk, Count = 0;
    DWORD Mask;
    UINT Type;

    if (CM_Get_Device_IDW(DevInst, DeviceId, _countof(DeviceId), 0) != CR_SUCCESS)
        return;
    if (CM_Get_Device_Interface_ListW((LPGUID)&GUID_DEVINTERFACE_DISK, DeviceId, Interfaces, _countof(Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || !Interfaces[0])
        return;
    if (!HotplugGetDiskNumber(Interfaces, &Disk))
        return;

    Mask = GetLogicalDrives();
    for (WCHAR Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        if (!(Mask & (1UL << (Letter - L'A'))))
            continue;
        Root[0] = Letter;
        Type = GetDriveTypeW(Root);
        if (Type != DRIVE_REMOVABLE && Type != DRIVE_FIXED)
            continue;
        Path[4] = Letter;
        if (!HotplugGetDiskNumber(Path, &VolumeDisk) || VolumeDisk != Disk)
            continue;
        if (Count++)
            Drives += CString(MAKEINTRESOURCEW(IDS_HOTPLUG_COMMA));
        Drives.AppendFormat(L"%c:", Letter);
    }
    if (Count == 0)
        return;
    Format.LoadStringW(Count == 1 ? IDS_HOTPLUG_DRIVE : IDS_HOTPLUG_DRIVES);
    Name.AppendFormat(Format, Drives.GetString());
}

static VOID
HotplugGetDisplayName(
    _In_ DEVINST DevInst,
    _Out_ CString &Name)
{
    WCHAR Buffer[MAX_PATH];
    ULONG Length = sizeof(Buffer);
    CONFIGRET cr;

    cr = CM_Get_DevNode_Registry_PropertyW(DevInst, CM_DRP_FRIENDLYNAME, NULL, Buffer, &Length, 0);
    if (cr != CR_SUCCESS)
    {
        Length = sizeof(Buffer);
        cr = CM_Get_DevNode_Registry_PropertyW(DevInst, CM_DRP_DEVICEDESC, NULL, Buffer, &Length, 0);
    }
    Name = (cr == CR_SUCCESS) ? Buffer : L"Unknown Device";
    HotplugAppendDrives(DevInst, Name);
}

/*++
* @name EnumHotpluggedDevices
*
* Enumerates the connected safely removable devices.
*
* @param devList
*        List of device instances, representing the currently attached devices.
*
* @return The error code.
*
*--*/
HRESULT EnumHotpluggedDevices(CSimpleArray<DEVINST> &devList)
{
    devList.RemoveAll(); // Clear current devList
    HDEVINFO hdev = SetupDiGetClassDevs(NULL, NULL, 0, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (INVALID_HANDLE_VALUE == hdev)
        return E_HANDLE;
    SP_DEVINFO_DATA did = { 0 };
    did.cbSize = sizeof(did);

    // Enumerate all the attached devices.
    for (int idev = 0; SetupDiEnumDeviceInfo(hdev, idev, &did); idev++)
    {
        if (HotplugRequiresSafeRemoval(did.DevInst))
            devList.Add(did.DevInst);
    }
    SetupDiDestroyDeviceInfoList(hdev);

    if (NO_ERROR != GetLastError() && ERROR_NO_MORE_ITEMS != GetLastError())
    {
        return E_UNEXPECTED;
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE Hotplug_Init(_In_ CSysTray * pSysTray)
{
    TRACE("Hotplug_Init\n");

    g_hIconHotplug = StoLoadTrayIcon(g_hInstance, IDI_HOTPLUG_OK);
    g_strHotplugTooltip.LoadStringW(IDS_HOTPLUG_REMOVE_1);

    EnumHotpluggedDevices(g_devList);

    if (g_devList.GetSize() > 0)
        return pSysTray->NotifyIcon(NIM_ADD, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip);
    else
        return pSysTray->NotifyIcon(NIM_ADD, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip, NIS_HIDDEN);
}

HRESULT STDMETHODCALLTYPE Hotplug_Update(_In_ CSysTray * pSysTray)
{
    TRACE("Hotplug_Update\n");
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Hotplug_Shutdown(_In_ CSysTray * pSysTray)
{
    TRACE("Hotplug_Shutdown\n");

    HotplugEndEjectBalloon(pSysTray);

    DestroyIcon(g_hIconHotplug);
    g_hIconHotplug = NULL;

    return pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_HOTPLUG, NULL, NULL);
}

static void _RunHotplug(CSysTray * pSysTray)
{
    pSysTray->RunDll("hotplug.dll", "");
}

static void _ShowContextMenu(CSysTray * pSysTray)
{
    HMENU hPopup = CreatePopupMenu();

    for (INT index = 0; index < g_devList.GetSize(); index++)
    {
        CString dispName;
        CString menuName;
        HotplugGetDisplayName(g_devList[index], dispName);

        menuName.Format(IDS_HOTPLUG_REMOVE_3, dispName.GetString());
        AppendMenuW(hPopup, MF_STRING, index+1, menuName);
        ShellFrame::SetMenuGlyph(hPopup, index + 1, FALSE, L"arrow_eject_20_regular");
    }

    SetForegroundWindow(pSysTray->GetHWnd());
    DWORD flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN;
    POINT pt;
    GetCursorPos(&pt);

    DWORD id = LntTrackButtonMenu(hPopup, flags, pt.x, pt.y, pSysTray->GetHWnd(), NULL, NULL);

    if (id > 0)
    {
        id--; // since array indices starts from zero.
        HotplugGetDisplayName(g_devList[id], g_strMenuSel);

        CONFIGRET cr = CM_Request_Device_Eject_Ex(HotplugGetEjectTarget(g_devList[id]), 0, 0, 0, 0, 0);
        if (cr != CR_SUCCESS)
        {
            CString strInfo;
            strInfo.Format(L"Problem Ejecting %ls", g_strMenuSel.GetString());
            MessageBox(0, L"The device cannot be stopped right now! Try stopping it again later!", strInfo, MB_OK | MB_ICONEXCLAMATION);
        }
        else
        {
            //MessageBox(0, L"Device ejected successfully!! You can safely remove the device now!", L"Safely Remove Hardware", MB_OK | MB_ICONINFORMATION);
            HotplugShowEjectBalloon(pSysTray, g_strMenuSel);
            g_devList.RemoveAt(id); /* thing is.. even after removing id at this point, the devnode_change occurs after some seconds of sucessful removal
                                       and since pendrive is still plugged in it gets enumerated, if problem number is not filtered.
                                    */
        }
    }

    DestroyMenu(hPopup);
}

static void _ShowContextMenuR(CSysTray * pSysTray)
{
    CString strMenu((LPWSTR)IDS_HOTPLUG_REMOVE_2);
    HMENU hPopup = CreatePopupMenu();
    AppendMenuW(hPopup, MF_STRING, IDS_HOTPLUG_REMOVE_2, strMenu);
    ShellFrame::SetMenuGlyph(hPopup, IDS_HOTPLUG_REMOVE_2, FALSE, L"arrow_eject_20_regular");
    SetMenuDefaultItem(hPopup, IDS_HOTPLUG_REMOVE_2, FALSE);

    SetForegroundWindow(pSysTray->GetHWnd());
    DWORD flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN;
    POINT pt;
    GetCursorPos(&pt);

    DWORD id = LntTrackButtonMenu(hPopup, flags, pt.x, pt.y, pSysTray->GetHWnd(), NULL, NULL);

    if (id == IDS_HOTPLUG_REMOVE_2)
    {
        _RunHotplug(pSysTray);
    }

    DestroyMenu(hPopup);
}


VOID
HotplugDeviceTimer(
    _In_ CSysTray *pSysTray)
{
    TRACE("HotplugDeviceTimer()\n");

    EnumHotpluggedDevices(g_devList);

    if (g_devList.GetSize() > 0 || HotplugEjectBalloonShown())
        pSysTray->NotifyIcon(NIM_MODIFY, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip);
    else
        pSysTray->NotifyIcon(NIM_MODIFY, ID_ICON_HOTPLUG, g_hIconHotplug, g_strHotplugTooltip, NIS_HIDDEN);
}


HRESULT STDMETHODCALLTYPE Hotplug_Message(_In_ CSysTray * pSysTray, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult)
{
    TRACE("Hotplug_Message uMsg=%d, wParam=%x, lParam=%x\n", uMsg, wParam, lParam);

    switch (uMsg)
    {
        case WM_USER + 220:
            TRACE("Hotplug_Message: WM_USER+220\n");
            if (wParam == HOTPLUG_SERVICE_FLAG)
            {
                if (lParam)
                {
                    pSysTray->EnableService(HOTPLUG_SERVICE_FLAG, TRUE);
                    return Hotplug_Init(pSysTray);
                }
                else
                {
                    pSysTray->EnableService(HOTPLUG_SERVICE_FLAG, FALSE);
                    return Hotplug_Shutdown(pSysTray);
                }
            }
            return S_FALSE;

        case WM_USER + 221:
            TRACE("Hotplug_Message: WM_USER+221\n");
            if (wParam == HOTPLUG_SERVICE_FLAG)
            {
                lResult = (LRESULT)pSysTray->IsServiceEnabled(HOTPLUG_SERVICE_FLAG);
                return S_OK;
            }
            return S_FALSE;

        case WM_TIMER:
            if (wParam == HOTPLUG_TIMER_ID)
            {
                KillTimer(pSysTray->GetHWnd(), HOTPLUG_TIMER_ID);
                _ShowContextMenu(pSysTray);
            }
            else if (wParam == HOTPLUG_DEVICE_TIMER_ID)
            {
                KillTimer(pSysTray->GetHWnd(), HOTPLUG_DEVICE_TIMER_ID);
                HotplugDeviceTimer(pSysTray);
            }
            else if (wParam == HOTPLUG_BALLOON_TIMER_ID)
            {
                HotplugEndEjectBalloon(pSysTray);
                HotplugDeviceTimer(pSysTray);
            }
            break;

        case ID_ICON_HOTPLUG:
            switch (lParam)
            {
                case WM_LBUTTONDOWN:
                    SetTimer(pSysTray->GetHWnd(), HOTPLUG_TIMER_ID, GetDoubleClickTime(), NULL);
                    break;

                case WM_LBUTTONUP:
                    break;

                case WM_LBUTTONDBLCLK:
                    KillTimer(pSysTray->GetHWnd(), HOTPLUG_TIMER_ID);
                    _RunHotplug(pSysTray);
                    break;

                case WM_RBUTTONDOWN:
                    break;

                case WM_RBUTTONUP:
                    _ShowContextMenuR(pSysTray);
                    break;

                case WM_RBUTTONDBLCLK:
                    break;

                case WM_MOUSEMOVE:
                    break;
            }
            return S_OK;

        case WM_DEVICECHANGE:
            switch (wParam)
            {
                case DBT_DEVNODES_CHANGED:
                    TRACE("WM_DEVICECHANGE : DBT_DEVNODES_CHANGED\n");
                    SetTimer(pSysTray->GetHWnd(), HOTPLUG_DEVICE_TIMER_ID, 100, NULL);
                    lResult = true;
                    break;

                case DBT_DEVICEARRIVAL:
                    break;
                case DBT_DEVICEQUERYREMOVE:
                    break;
                case DBT_DEVICEQUERYREMOVEFAILED:
                    break;
                case DBT_DEVICEREMOVECOMPLETE:
                    lResult = true;
                    break;
                case DBT_DEVICEREMOVEPENDING:
                    break;
            }
            return S_OK;

        default:
            TRACE("Hotplug_Message received for unknown ID %d, ignoring.\n");
            return S_FALSE;
    }

    return S_FALSE;
}
