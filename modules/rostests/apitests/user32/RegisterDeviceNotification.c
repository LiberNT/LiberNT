/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the registration and delivery of window device notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <dbt.h>
#include <initguid.h>
#include <winioctl.h>
#include <virtdisk.h>
#include <ntddstor.h>

typedef struct _REGISTER_CONTEXT
{
    HWND Window;
    HANDLE Done;
    HDEVNOTIFY Notify;
    DWORD Error;
} REGISTER_CONTEXT, *PREGISTER_CONTEXT;

static DWORD WINAPI RegisterThread(PVOID Parameter)
{
    PREGISTER_CONTEXT Context = Parameter;
    DEV_BROADCAST_DEVICEINTERFACE_W Filter;

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.dbcc_size = sizeof(Filter);
    Filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    SetLastError(0xdeadbeef);
    Context->Notify = RegisterDeviceNotificationW(Context->Window, &Filter,
                                                  DEVICE_NOTIFY_WINDOW_HANDLE | DEVICE_NOTIFY_ALL_INTERFACE_CLASSES);
    Context->Error = GetLastError();
    SetEvent(Context->Done);
    return 0;
}

static void PumpUntilSignaled(HANDLE Event, DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    while (MsgWaitForMultipleObjects(1, &Event, FALSE, 50, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        if (GetTickCount() - Start > Milliseconds)
            return;
    }
}

typedef struct _ARRIVAL_WINDOW
{
    HWND Window;
    HDEVNOTIFY Notify;
    HANDLE Ready;
    HANDLE Release;
    HANDLE Done;
    LONG Arrivals;
    BOOL Expected;
} ARRIVAL_WINDOW, *PARRIVAL_WINDOW;

static const GUID VendorMicrosoft = { 0xEC984AEC, 0xA0F9, 0x47E9, { 0x90, 0x1F, 0x71, 0x41, 0x5A, 0x66, 0x34, 0x5B } };

static LRESULT CALLBACK ArrivalWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    PARRIVAL_WINDOW Arrival = (PARRIVAL_WINDOW)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    PDEV_BROADCAST_DEVICEINTERFACE_W Interface = (PDEV_BROADCAST_DEVICEINTERFACE_W)lParam;

    if (Msg == WM_DEVICECHANGE && wParam == DBT_DEVICEARRIVAL && Arrival != NULL &&
        Interface->dbcc_devicetype == DBT_DEVTYP_DEVICEINTERFACE &&
        IsEqualGUID(&Interface->dbcc_classguid, &GUID_DEVINTERFACE_DISK))
    {
        InterlockedIncrement(&Arrival->Arrivals);
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static BOOL CreateArrivalWindow(PARRIVAL_WINDOW Arrival)
{
    DEV_BROADCAST_DEVICEINTERFACE_W Filter;

    Arrival->Window = CreateWindowExW(0, L"DevNotifyArrival", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Arrival->Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Arrival->Window)
        return FALSE;
    SetWindowLongPtrW(Arrival->Window, GWLP_USERDATA, (LONG_PTR)Arrival);

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.dbcc_size = sizeof(Filter);
    Filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    Filter.dbcc_classguid = GUID_DEVINTERFACE_DISK;
    Arrival->Notify = RegisterDeviceNotificationW(Arrival->Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    ok(Arrival->Notify != NULL, "RegisterDeviceNotificationW failed with %lu\n", GetLastError());
    return Arrival->Notify != NULL;
}

static void DestroyArrivalWindow(PARRIVAL_WINDOW Arrival)
{
    if (Arrival->Notify)
        ok(UnregisterDeviceNotification(Arrival->Notify), "UnregisterDeviceNotification failed with %lu\n", GetLastError());
    if (Arrival->Window)
        DestroyWindow(Arrival->Window);
}

static void PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

/* Registers its window first, then neither reads nor waits for messages until it is released */
static DWORD WINAPI BusyWindowThread(PVOID Parameter)
{
    PARRIVAL_WINDOW Arrival = Parameter;

    CreateArrivalWindow(Arrival);
    SetEvent(Arrival->Ready);
    WaitForSingleObject(Arrival->Release, INFINITE);
    while (Arrival->Expected && Arrival->Arrivals == 0 &&
           MsgWaitForMultipleObjects(0, NULL, FALSE, 30000, QS_ALLINPUT) == WAIT_OBJECT_0)
    {
        PumpMessages();
    }
    SetEvent(Arrival->Done);
    WaitForSingleObject(Arrival->Release, INFINITE);
    DestroyArrivalWindow(Arrival);
    return 0;
}

static void TestBusyWindowDoesNotHoldOthers(void)
{
    DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                       CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED, PHANDLE);
    DWORD (WINAPI *pAttachVirtualDisk)(HANDLE, PSECURITY_DESCRIPTOR, ATTACH_VIRTUAL_DISK_FLAG, ULONG,
                                       PATTACH_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED);
    DWORD (WINAPI *pDetachVirtualDisk)(HANDLE, DETACH_VIRTUAL_DISK_FLAG, ULONG);
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    ARRIVAL_WINDOW Busy, Pumping;
    WNDCLASSW Class;
    WCHAR Path[MAX_PATH];
    HMODULE VirtDisk;
    HANDLE Thread, Disk = NULL;
    DWORD Error, Wait;

    VirtDisk = LoadLibraryW(L"virtdisk.dll");
    pCreateVirtualDisk = VirtDisk ? (PVOID)GetProcAddress(VirtDisk, "CreateVirtualDisk") : NULL;
    pAttachVirtualDisk = VirtDisk ? (PVOID)GetProcAddress(VirtDisk, "AttachVirtualDisk") : NULL;
    pDetachVirtualDisk = VirtDisk ? (PVOID)GetProcAddress(VirtDisk, "DetachVirtualDisk") : NULL;
    if (!pCreateVirtualDisk || !pAttachVirtualDisk || !pDetachVirtualDisk)
    {
        skip("virtdisk.dll is not available\n");
        return;
    }

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = ArrivalWndProc;
    Class.lpszClassName = L"DevNotifyArrival";
    RegisterClassW(&Class);

    ZeroMemory(&Busy, sizeof(Busy));
    ZeroMemory(&Pumping, sizeof(Pumping));
    Busy.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Busy.Release = CreateEventW(NULL, FALSE, FALSE, NULL);
    Busy.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, BusyWindowThread, &Busy, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(Busy.Ready, INFINITE);

    if (Busy.Notify && CreateArrivalWindow(&Pumping))
    {
        GetTempPathW(ARRAYSIZE(Path), Path);
        lstrcatW(Path, L"devnotify.vhd");
        DeleteFileW(Path);
        Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
        Type.VendorId = VendorMicrosoft;
        ZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
        Parameters.Version2.MaximumSize = 8 * 1024 * 1024;
        Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE,
                                   0, &Parameters, NULL, &Disk);
        ok(Error == ERROR_SUCCESS, "CreateVirtualDisk failed with %lu\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            Error = pAttachVirtualDisk(Disk, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
            if (Error == ERROR_PRIVILEGE_NOT_HELD)
                skip("only an administrator can attach a disk\n");
            else
                ok(Error == ERROR_SUCCESS, "AttachVirtualDisk failed with %lu\n", Error);
        }

        /* The pumping window gets the arrival while the window registered before it is not reading messages */
        while (Error == ERROR_SUCCESS && Pumping.Arrivals == 0)
        {
            Wait = MsgWaitForMultipleObjects(0, NULL, FALSE, 30000, QS_ALLINPUT);
            ok(Wait == WAIT_OBJECT_0, "no disk arrival reached the pumping window (%lu)\n", Wait);
            if (Wait != WAIT_OBJECT_0)
                break;
            PumpMessages();
        }
        ok(Busy.Arrivals == 0, "the busy window read %ld arrivals\n", Busy.Arrivals);

        /* The arrival waits for the busy window until it reads its messages */
        Busy.Expected = Pumping.Arrivals > 0;
        SetEvent(Busy.Release);
        WaitForSingleObject(Busy.Done, INFINITE);
        if (Error == ERROR_SUCCESS)
        {
            ok(Pumping.Arrivals > 0, "the pumping window got no disk arrival\n");
            ok(Busy.Arrivals > 0, "the busy window lost its disk arrival\n");
        }

        if (Disk)
        {
            if (Error == ERROR_SUCCESS)
                ok(pDetachVirtualDisk(Disk, DETACH_VIRTUAL_DISK_FLAG_NONE, 0) == ERROR_SUCCESS, "DetachVirtualDisk failed\n");
            CloseHandle(Disk);
        }
        DeleteFileW(Path);
    }
    else
    {
        SetEvent(Busy.Release);
        WaitForSingleObject(Busy.Done, INFINITE);
    }

    DestroyArrivalWindow(&Pumping);
    SetEvent(Busy.Release);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Busy.Ready);
    CloseHandle(Busy.Release);
    CloseHandle(Busy.Done);
    UnregisterClassW(L"DevNotifyArrival", NULL);
}

START_TEST(RegisterDeviceNotification)
{
    REGISTER_CONTEXT Context;
    HANDLE Thread;
    DWORD Wait;

    ZeroMemory(&Context, sizeof(Context));
    Context.Window = CreateWindowExW(0, L"STATIC", L"b1", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(Context.Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Context.Window)
        return;
    Context.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Context.Done != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (!Context.Done)
    {
        DestroyWindow(Context.Window);
        return;
    }

    Thread = CreateThread(NULL, 0, RegisterThread, &Context, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        Wait = WaitForSingleObject(Context.Done, 2000);
        ok(Wait == WAIT_OBJECT_0, "RegisterDeviceNotificationW from another thread waited for the window's thread (%lu)\n", Wait);
        if (Wait != WAIT_OBJECT_0)
            PumpUntilSignaled(Context.Done, 5000);
        ok(WaitForSingleObject(Thread, 1000) == WAIT_OBJECT_0, "the registering thread did not finish\n");
        CloseHandle(Thread);
        ok(Context.Notify != NULL, "RegisterDeviceNotificationW failed with %lu\n", Context.Error);
        if (Context.Notify)
            ok(UnregisterDeviceNotification(Context.Notify), "UnregisterDeviceNotification failed with %lu\n", GetLastError());
    }

    CloseHandle(Context.Done);
    DestroyWindow(Context.Window);

    TestBusyWindowDoesNotHoldOthers();
}
