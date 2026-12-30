/*
 * PROJECT:     LiberNT shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Drive letter broadcasts and shell notifications for the volumes of the session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelldesktop.h"
#include <dbt.h>

#define VOLUME_RECHECK_DELAY 250
#define VOLUME_RECHECKS 40

static const GUID DesktopVolumeInterface = { 0x53f5630d, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

struct _DESKTOP_VOLUMES
{
    HDEVNOTIFY Notify;
    HANDLE Changed;
    HANDLE Stop;
    HANDLE Thread;
    LONG Pending;
    WCHAR Targets[26][MAX_PATH];
};

static
BOOL
DesktopVolumeTarget(
    _In_ ULONG Drive,
    _Out_writes_(MAX_PATH) PWSTR Target)
{
    WCHAR Name[] = L"A:";
    PCWSTR Rest;

    Name[0] = (WCHAR)(L'A' + Drive);
    Target[0] = UNICODE_NULL;
    if (!QueryDosDeviceW(Name, Target, MAX_PATH))
    {
        Target[0] = UNICODE_NULL;
        return FALSE;
    }
    if (_wcsnicmp(Target, L"\\Device\\", 8))
    {
        Target[0] = UNICODE_NULL;
        return FALSE;
    }
    Rest = Target + 8;
    if (!*Rest || wcschr(Rest, L'\\'))
    {
        Target[0] = UNICODE_NULL;
        return FALSE;
    }
    return TRUE;
}

static
VOID
DesktopVolumeBroadcast(
    _In_ WPARAM Event,
    _In_ DWORD Letters)
{
    DEV_BROADCAST_VOLUME Volume;
    DWORD Recipients = BSM_APPLICATIONS;

    if (!Letters)
        return;
    ZeroMemory(&Volume, sizeof(Volume));
    Volume.dbcv_size = sizeof(Volume);
    Volume.dbcv_devicetype = DBT_DEVTYP_VOLUME;
    Volume.dbcv_unitmask = Letters;
    BroadcastSystemMessageExW(BSF_NOHANG | BSF_NOTIMEOUTIFNOTHUNG | BSF_FORCEIFHUNG, &Recipients, WM_DEVICECHANGE, Event,
                              (LPARAM)&Volume, NULL);
}

static
VOID
DesktopVolumeScan(
    _Inout_ PDESKTOP_VOLUMES Volumes,
    _In_ BOOL Announce)
{
    WCHAR Target[MAX_PATH];
    DWORD Added = 0, Removed = 0, Present = GetLogicalDrives();
    ULONG Drive;

    for (Drive = 0; Drive < 26; Drive++)
    {
        if (!(Present & (1UL << Drive)) || !DesktopVolumeTarget(Drive, Target))
            Target[0] = UNICODE_NULL;
        if (!_wcsicmp(Target, Volumes->Targets[Drive]))
            continue;
        if (Volumes->Targets[Drive][0])
            Removed |= 1UL << Drive;
        if (Target[0])
            Added |= 1UL << Drive;
        StringCchCopyW(Volumes->Targets[Drive], MAX_PATH, Target);
    }
    if (!Announce)
        return;
    DesktopVolumeBroadcast(DBT_DEVICEREMOVECOMPLETE, Removed);
    DesktopVolumeBroadcast(DBT_DEVICEARRIVAL, Added);
}

static
DWORD
WINAPI
DesktopVolumeThread(
    _In_ LPVOID Parameter)
{
    PDESKTOP_VOLUMES Volumes = (PDESKTOP_VOLUMES)Parameter;
    HANDLE Waits[2] = { Volumes->Stop, Volumes->Changed };
    ULONG Rechecks = 0;

    for (;;)
    {
        DWORD Wait = WaitForMultipleObjects(2, Waits, FALSE, Rechecks ? VOLUME_RECHECK_DELAY : INFINITE);

        if (Wait == WAIT_OBJECT_0)
            break;
        if (Wait == WAIT_OBJECT_0 + 1)
        {
            if (InterlockedExchange(&Volumes->Pending, 0))
                Rechecks = VOLUME_RECHECKS;
        }
        else if (Wait == WAIT_TIMEOUT)
        {
            Rechecks--;
        }
        else
        {
            break;
        }
        DesktopVolumeScan(Volumes, TRUE);
    }
    return 0;
}

PDESKTOP_VOLUMES
DesktopVolumesStart(
    _In_ HWND Window)
{
    DEV_BROADCAST_DEVICEINTERFACE_W Filter;
    PDESKTOP_VOLUMES Volumes;

    Volumes = (PDESKTOP_VOLUMES)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Volumes));
    if (!Volumes)
        return NULL;
    Volumes->Changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    Volumes->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Volumes->Changed || !Volumes->Stop)
    {
        DesktopVolumesStop(Volumes);
        return NULL;
    }
    DesktopVolumeScan(Volumes, FALSE);
    Volumes->Thread = CreateThread(NULL, 0, DesktopVolumeThread, Volumes, 0, NULL);
    if (!Volumes->Thread)
    {
        DesktopVolumesStop(Volumes);
        return NULL;
    }
    ZeroMemory(&Filter, sizeof(Filter));
    Filter.dbcc_size = sizeof(Filter);
    Filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    Filter.dbcc_classguid = DesktopVolumeInterface;
    Volumes->Notify = RegisterDeviceNotificationW(Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    return Volumes;
}

VOID
DesktopVolumesStop(
    _In_opt_ PDESKTOP_VOLUMES Volumes)
{
    if (!Volumes)
        return;
    if (Volumes->Notify)
        UnregisterDeviceNotification(Volumes->Notify);
    if (Volumes->Thread)
    {
        MSG Message;

        SetEvent(Volumes->Stop);
        while (MsgWaitForMultipleObjects(1, &Volumes->Thread, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
            PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        CloseHandle(Volumes->Thread);
    }
    if (Volumes->Stop)
        CloseHandle(Volumes->Stop);
    if (Volumes->Changed)
        CloseHandle(Volumes->Changed);
    HeapFree(GetProcessHeap(), 0, Volumes);
}

BOOL
DesktopVolumeInterfaceChange(
    _In_opt_ PDESKTOP_VOLUMES Volumes,
    _In_ WPARAM Event,
    _In_ const DEV_BROADCAST_HDR *Header)
{
    if (!Volumes || !Header || Header->dbch_devicetype != DBT_DEVTYP_DEVICEINTERFACE ||
        !IsEqualGUID(((const DEV_BROADCAST_DEVICEINTERFACE_W *)Header)->dbcc_classguid, DesktopVolumeInterface))
    {
        return FALSE;
    }
    UNREFERENCED_PARAMETER(Event);
    InterlockedExchange(&Volumes->Pending, 1);
    SetEvent(Volumes->Changed);
    return TRUE;
}

LRESULT
DesktopVolumeChange(
    _In_ WPARAM Event,
    _In_ const DEV_BROADCAST_VOLUME *Volume,
    _Inout_ PDWORD KnownDrives)
{
    WCHAR Root[] = L"A:\\";
    ULONG Drive;

    if (Event != DBT_DEVICEARRIVAL && Event != DBT_DEVICEREMOVECOMPLETE)
        return 0;

    for (Drive = 0; Drive < 26; Drive++)
    {
        DWORD Bit = 1UL << Drive;

        if (!(Volume->dbcv_unitmask & Bit))
            continue;
        Root[0] = (WCHAR)(L'A' + Drive);
        if (Event == DBT_DEVICEARRIVAL)
        {
            SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW, Root, NULL);
            *KnownDrives |= Bit;
        }
        else
        {
            SHChangeNotify((Volume->dbcv_flags & DBTF_MEDIA) ? SHCNE_MEDIAREMOVED : SHCNE_DRIVEREMOVED, SHCNF_PATHW, Root,
                           NULL);
            *KnownDrives &= ~Bit;
        }
    }
    return 0;
}
