/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for removing a USB stick through the PnP manager, with and without open files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <ntddstor.h>

static WCHAR StickId[] = L"USB\\VID_46F4&PID_0001\\STICK01";
static BYTE Written[64 * 1024], ReadBack[64 * 1024];

static BOOL
GetDiskNumber(PCWSTR Path, DWORD *Number)
{
    STORAGE_DEVICE_NUMBER Storage;
    DWORD Returned;
    HANDLE Handle;
    BOOL Success;

    Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Storage, sizeof(Storage), &Returned, NULL);
    CloseHandle(Handle);
    if (!Success || Returned != sizeof(Storage) || Storage.DeviceType != FILE_DEVICE_DISK)
        return FALSE;

    *Number = Storage.DeviceNumber;
    return TRUE;
}

typedef struct
{
    DEVINST Device;
    WCHAR DiskId[MAX_DEVICE_ID_LEN];
    WCHAR Interfaces[MAX_PATH];
    WCHAR Volume[50];
} STICK;

static BOOL
FindStick(STICK *Stick)
{
    GUID DiskClass = GUID_DEVINTERFACE_DISK;
    WCHAR Root[] = L"C:\\", Volume[ARRAYSIZE(Stick->Volume)], Name[MAX_PATH];
    DEVINST Child;
    DWORD Disk, Number, Length;

    if (CM_Locate_DevNodeW(&Stick->Device, StickId, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
        CM_Get_Child(&Child, Stick->Device, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Stick->DiskId, ARRAYSIZE(Stick->DiskId), 0) != CR_SUCCESS ||
        CM_Get_Device_Interface_ListW(&DiskClass, Stick->DiskId, Stick->Interfaces, ARRAYSIZE(Stick->Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
        !Stick->Interfaces[0] || !GetDiskNumber(Stick->Interfaces, &Disk))
    {
        return FALSE;
    }

    Stick->Volume[0] = 0;
    for (; Root[0] <= L'Z'; Root[0]++)
    {
        if (GetDriveTypeW(Root) != DRIVE_REMOVABLE ||
            !GetVolumeNameForVolumeMountPointW(Root, Volume, ARRAYSIZE(Volume)))
        {
            continue;
        }
        Length = lstrlenW(Volume);
        if (!Length || Volume[Length - 1] != L'\\')
            continue;
        Volume[Length - 1] = 0;
        if (!GetDiskNumber(Volume, &Number) || Number != Disk)
            continue;
        Volume[Length - 1] = L'\\';
        wsprintfW(Name, L"%sHELLO.TXT", Volume);
        if (GetFileAttributesW(Name) == INVALID_FILE_ATTRIBUTES)
            continue;
        if (Stick->Volume[0])
        {
            ok(0, "Multiple marked roots for %ls on disk %lu\n", StickId, Disk);
            return FALSE;
        }
        trace("Found %ls on disk %lu, root %ls, volume %ls\n", StickId, Disk, Root, Volume);
        lstrcpyW(Stick->Volume, Volume);
    }
    return Stick->Volume[0] != 0;
}

static CONFIGRET
QueryRemoval(DEVINST Device, PNP_VETO_TYPE *Veto, PWSTR VetoName)
{
    CONFIGRET Result;

    *Veto = PNP_VetoTypeUnknown;
    ZeroMemory(VetoName, MAX_PATH * sizeof(*VetoName));
    Result = CM_Query_And_Remove_SubTreeW(Device, Veto, VetoName, MAX_PATH - 1, 0);
    trace("Query remove: cr %lu veto %d name '%ls'\n", Result, *Veto, VetoName);
    return Result;
}

static BOOL
TestVetoes(const STICK *Stick)
{
    WCHAR Name[MAX_PATH], VetoName[MAX_PATH];
    PNP_VETO_TYPE Veto;
    CONFIGRET Result;
    HANDLE File;
    BYTE Before = 0, After = 0;
    DWORD Expected = 0, Done = 0;

    wsprintfW(Name, L"%sHELLO.TXT", Stick->Volume);
    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening '%ls' failed: %lu\n", Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    ok(ReadFile(File, &Before, sizeof(Before), &Expected, NULL), "Reading the marker failed: %lu\n", GetLastError());
    Result = QueryRemoval(Stick->Device, &Veto, VetoName);
    ok(Result == CR_REMOVE_VETOED, "Removing with a file open: cr %lu\n", Result);
    ok(Veto == PNP_VetoDevice, "Removing with a file open: veto %d\n", Veto);
    CloseHandle(File);
    if (Result != CR_REMOVE_VETOED || Veto != PNP_VetoDevice)
        return FALSE;

    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The file went away after the veto\n");
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);

    /* A handle on the parent disk vetoes removal after the volume has agreed. */
    File = CreateFileW(Stick->Interfaces, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening the disk failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = QueryRemoval(Stick->Device, &Veto, VetoName);
    CloseHandle(File);
    ok(Result == CR_REMOVE_VETOED, "Removing with the disk open: cr %lu\n", Result);
    ok(Veto == PNP_VetoOutstandingOpen, "Removing with the disk open: veto %d\n", Veto);
    ok(!lstrcmpiW(VetoName, Stick->DiskId), "Expected a veto on %ls, got %ls\n", Stick->DiskId, VetoName);
    if (Result != CR_REMOVE_VETOED || Veto != PNP_VetoOutstandingOpen || lstrcmpiW(VetoName, Stick->DiskId))
        return FALSE;

    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Reopening after cancel-remove failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ok(ReadFile(File, &After, sizeof(After), &Done, NULL), "Reading after cancel-remove failed: %lu\n", GetLastError());
    ok(Done == Expected && After == Before, "The marker changed after cancel-remove\n");
    CloseHandle(File);
    return TRUE;
}

static DWORD CALLBACK
VolumeChange(HCMNOTIFICATION Notify, PVOID Context, CM_NOTIFY_ACTION Action, PCM_NOTIFY_EVENT_DATA Data, DWORD Size)
{
    if (Action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL)
        SetEvent(Context);
    return ERROR_SUCCESS;
}

static BOOL
ReenumerateStick(const STICK *Stick, HANDLE Arrival)
{
    STICK Current;
    DEVINST Root;
    CONFIGRET Result;
    DWORD Start, Elapsed;

    Result = CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL);
    ok(Result == CR_SUCCESS, "CM_Locate_DevNodeW failed: %lu\n", Result);
    if (Result == CR_SUCCESS)
    {
        Result = CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS);
        ok(Result == CR_SUCCESS, "CM_Reenumerate_DevNode failed: %lu\n", Result);
    }

    Start = GetTickCount();
    for (;;)
    {
        if (FindStick(&Current) && !lstrcmpiW(Current.DiskId, Stick->DiskId) && !lstrcmpiW(Current.Volume, Stick->Volume))
            return TRUE;
        Elapsed = GetTickCount() - Start;
        if (Result != CR_SUCCESS || Elapsed >= 5000 || WaitForSingleObject(Arrival, 5000 - Elapsed) != WAIT_OBJECT_0)
            return FALSE;
    }
}

static VOID
TestRemoval(const STICK *Stick, HANDLE Arrival)
{
    PNP_VETO_TYPE Veto;
    WCHAR VetoName[MAX_PATH], WrittenName[MAX_PATH];
    HANDLE File;
    CONFIGRET Result;
    DWORD Done, Index;
    BOOL Success;

    for (Index = 0; Index < sizeof(Written); Index++)
        Written[Index] = (BYTE)(Index * 7 + 3);
    wsprintfW(WrittenName, L"%sWRITTEN.BIN", Stick->Volume);
    File = CreateFileW(WrittenName, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot create '%ls': %lu\n", WrittenName, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Done = 0;
    Success = WriteFile(File, Written, sizeof(Written), &Done, NULL);
    ok(Success && Done == sizeof(Written), "Writing '%ls': %lu bytes, error %lu\n", WrittenName, Done, GetLastError());
    CloseHandle(File);
    if (!Success || Done != sizeof(Written))
        goto Cleanup;

    Result = QueryRemoval(Stick->Device, &Veto, VetoName);
    ok(Result == CR_SUCCESS, "Removing with no file open: cr %lu veto %d name '%ls'\n", Result, Veto, VetoName);
    if (Result != CR_SUCCESS)
        goto Cleanup;

    File = CreateFileW(WrittenName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE, "The removed stick still serves '%ls'\n", WrittenName);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    Success = ReenumerateStick(Stick, Arrival);
    ok(Success, "Cannot find %ls to verify and delete '%ls'\n", StickId, WrittenName);
    if (!Success)
        return;

    File = CreateFileW(WrittenName, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The file written before the removal is gone: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Done = 0;
        ok(ReadFile(File, ReadBack, sizeof(ReadBack), &Done, NULL), "ReadFile failed: %lu\n", GetLastError());
        ok(Done == sizeof(Written) && !memcmp(ReadBack, Written, sizeof(Written)),
           "The file written before the removal has %lu bytes, %s\n", Done,
           memcmp(ReadBack, Written, sizeof(Written)) ? "not the ones written" : "the ones written");
        CloseHandle(File);
    }

Cleanup:
    ok(DeleteFileW(WrittenName), "Deleting '%ls' failed: %lu\n", WrittenName, GetLastError());
}

START_TEST(DeviceRemoveVeto)
{
    STICK Stick;
    CM_NOTIFY_FILTER Filter = {0};
    HCMNOTIFICATION Notification;
    HANDLE Arrival;
    CONFIGRET Result;

    if (!FindStick(&Stick))
    {
        skip("No removable volume with HELLO.TXT on %ls\n", StickId);
        return;
    }
    if (!TestVetoes(&Stick))
        return;

    Arrival = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Arrival != NULL, "Cannot create the arrival event: %lu\n", GetLastError());
    if (!Arrival)
        return;
    Filter.cbSize = sizeof(Filter);
    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    Filter.u.DeviceInterface.ClassGuid = GUID_DEVINTERFACE_VOLUME;
    Result = CM_Register_Notification(&Filter, Arrival, VolumeChange, &Notification);
    ok(Result == CR_SUCCESS, "CM_Register_Notification failed: %lu\n", Result);
    if (Result == CR_SUCCESS)
    {
        TestRemoval(&Stick, Arrival);
        Result = CM_Unregister_Notification(Notification);
        ok(Result == CR_SUCCESS, "CM_Unregister_Notification failed: %lu\n", Result);
        if (Result != CR_SUCCESS)
            return;
    }
    CloseHandle(Arrival);
}
