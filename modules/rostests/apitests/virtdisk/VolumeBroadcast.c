/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the volume broadcasts sent when a disc image is attached and detached
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <dbt.h>
#include <virtdisk.h>
#include <strsafe.h>
#include "IsoImage.h"

#define BROADCAST_WAIT_MS 15000

typedef struct _VOLUME_EVENT
{
    WPARAM EventType;
    DWORD UnitMask;
    DWORD Flags;
    DWORD DrivesAtDelivery;
} VOLUME_EVENT, *PVOLUME_EVENT;

static VOLUME_EVENT Events[32];
static ULONG EventCount;
static ULONG OtherDeviceTypes;

static
LRESULT
CALLBACK
BroadcastWndProc(
    _In_ HWND hwnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PDEV_BROADCAST_HDR Header = (PDEV_BROADCAST_HDR)lParam;
    PDEV_BROADCAST_VOLUME Volume;

    if (uMsg != WM_DEVICECHANGE)
        return DefWindowProcW(hwnd, uMsg, wParam, lParam);

    if ((wParam != DBT_DEVICEARRIVAL && wParam != DBT_DEVICEREMOVECOMPLETE) || Header == NULL)
        return TRUE;

    if (Header->dbch_devicetype != DBT_DEVTYP_VOLUME)
    {
        OtherDeviceTypes++;
        return TRUE;
    }

    ok(Header->dbch_size >= sizeof(DEV_BROADCAST_VOLUME), "Volume broadcast of %lu bytes\n", Header->dbch_size);
    Volume = (PDEV_BROADCAST_VOLUME)Header;
    if (EventCount < ARRAYSIZE(Events))
    {
        Events[EventCount].EventType = wParam;
        Events[EventCount].UnitMask = Volume->dbcv_unitmask;
        Events[EventCount].Flags = Volume->dbcv_flags;
        Events[EventCount].DrivesAtDelivery = GetLogicalDrives();
        EventCount++;
    }
    return TRUE;
}

static
VOID
PumpMessages(
    _In_ DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    DWORD Elapsed;
    MSG Msg;

    for (;;)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
        }
        Elapsed = GetTickCount() - Start;
        if (Elapsed >= Milliseconds)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, Milliseconds - Elapsed, QS_ALLINPUT);
    }
}

static
PVOLUME_EVENT
WaitForVolumeEvent(
    _In_ WPARAM EventType,
    _In_ DWORD Drive)
{
    DWORD Start = GetTickCount();
    ULONG Index;

    for (;;)
    {
        for (Index = 0; Index < EventCount; Index++)
        {
            if (Events[Index].EventType == EventType && (Events[Index].UnitMask & Drive))
                return &Events[Index];
        }
        if (GetTickCount() - Start >= BROADCAST_WAIT_MS)
            return NULL;
        PumpMessages(100);
    }
}

static
WCHAR
WaitForNewDrive(
    _In_ DWORD Before,
    _Out_ PDWORD Drive)
{
    DWORD Start = GetTickCount();
    DWORD Added;
    WCHAR Root[] = L"A:\\";
    ULONG Bit;

    *Drive = 0;
    for (;;)
    {
        Added = GetLogicalDrives() & ~Before;
        for (Bit = 0; Bit < 26; Bit++)
        {
            if (!(Added & (1UL << Bit)))
                continue;
            Root[0] = (WCHAR)(L'A' + Bit);
            if (GetDriveTypeW(Root) == DRIVE_CDROM)
            {
                *Drive = 1UL << Bit;
                return Root[0];
            }
        }
        if (GetTickCount() - Start >= BROADCAST_WAIT_MS)
            return 0;
        PumpMessages(100);
    }
}

static
VOID
TestAttachDetach(
    _In_z_ PCWSTR IsoPath)
{
    VIRTUAL_STORAGE_TYPE StorageType;
    PVOLUME_EVENT Event;
    HANDLE Handle = NULL;
    DWORD Before;
    DWORD Drive;
    DWORD Error;
    WCHAR Letter;

    StorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    StorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Error = OpenVirtualDisk(&StorageType, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening the ISO gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    PumpMessages(500);
    EventCount = 0;
    Before = GetLogicalDrives();

    Error = AttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "Attaching the ISO gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }

    Letter = WaitForNewDrive(Before, &Drive);
    ok(Letter != 0, "The attached ISO got no drive letter\n");
    if (Letter != 0)
    {
        Event = WaitForVolumeEvent(DBT_DEVICEARRIVAL, Drive);
        /* FIXME: LiberNT cannot broadcast from the Plug and Play service in session 0 into user sessions yet */
        todo_ros ok(Event != NULL, "No DBT_DEVICEARRIVAL volume broadcast for drive %C\n", Letter);
        if (Event != NULL)
        {
            ok(Event->DrivesAtDelivery & Drive, "Drive %C was not there yet when its arrival was broadcast\n", Letter);
            ok(Event->Flags == 0, "Arrival of drive %C has flags 0x%lx\n", Letter, Event->Flags);
        }
    }

    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "DetachVirtualDisk gave %lu\n", Error);
    CloseHandle(Handle);

    if (Letter != 0)
    {
        Event = WaitForVolumeEvent(DBT_DEVICEREMOVECOMPLETE, Drive);
        todo_ros ok(Event != NULL, "No DBT_DEVICEREMOVECOMPLETE volume broadcast for drive %C\n", Letter);
        if (Event != NULL)
        {
            ok(!(Event->DrivesAtDelivery & Drive), "Drive %C was still there when its removal was broadcast\n", Letter);
            ok(Event->Flags == 0, "Removal of drive %C has flags 0x%lx\n", Letter, Event->Flags);
        }
        ok(!(GetLogicalDrives() & Drive), "Drive %C is still present after detaching\n", Letter);
    }
}

START_TEST(VolumeBroadcast)
{
    WCHAR Directory[MAX_PATH];
    WCHAR Path[MAX_PATH];
    WNDCLASSW Class;
    HWND Window;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = BroadcastWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"VirtdiskVolumeBroadcast";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                             0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (Window == NULL)
        return;

    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed\n");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%svirtdisk_apitest_broadcast.iso", Directory);
    DeleteFileW(Path);

    if (!BuildIso(Path))
    {
        skip("Cannot write the test image to %S\n", Directory);
    }
    else
    {
        TestAttachDetach(Path);
        TestAttachDetach(Path);
        ok(DeleteFileW(Path), "The image is still attached after detaching: %lu\n", GetLastError());
    }

    trace("%lu device broadcasts of other types\n", OtherDeviceTypes);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
