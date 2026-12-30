/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the defrag command joins a fragmented file and keeps its data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <initguid.h>
#include <virtdisk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command.h"

#define FMIFS_HARDDISK 0xC
#define DISK_SIZE (48ULL * 1024 * 1024)
#define PARTITION_OFFSET (1024 * 1024)
#define FILE_BYTES (8 * 1024 * 1024)
#define PIECE_CLUSTERS 32
#define MAX_EXTENTS 1024

typedef BOOLEAN (NTAPI *PFORMAT_CALLBACK)(ULONG Command, ULONG SubAction, PVOID ActionInfo);
typedef VOID (NTAPI *PFORMAT_EX)(PWCHAR Root, ULONG MediaFlag, PWCHAR Format, PWCHAR Label, BOOLEAN Quick, ULONG ClusterSize,
                                 PFORMAT_CALLBACK Callback);

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED,
                                          PHANDLE);
static DWORD (WINAPI *pAttachVirtualDisk)(HANDLE, PSECURITY_DESCRIPTOR, ATTACH_VIRTUAL_DISK_FLAG, ULONG,
                                          PATTACH_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED);
static DWORD (WINAPI *pDetachVirtualDisk)(HANDLE, DETACH_VIRTUAL_DISK_FLAG, ULONG);
static DWORD (WINAPI *pGetVirtualDiskPhysicalPath)(HANDLE, PULONG, PWSTR);
static PFORMAT_EX pFormatEx;
static BOOLEAN Formatted;

static BOOLEAN NTAPI
FormatCallback(ULONG Command, ULONG SubAction, PVOID ActionInfo)
{
    if (Command == 11 && ActionInfo)
        Formatted = *(PBOOLEAN)ActionInfo;
    return TRUE;
}

static BOOL
PartitionDisk(PCWSTR Device)
{
    UCHAR Buffer[FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry) + 4 * sizeof(PARTITION_INFORMATION_EX)] = { 0 };
    PDRIVE_LAYOUT_INFORMATION_EX Layout = (PDRIVE_LAYOUT_INFORMATION_EX)Buffer;
    CREATE_DISK Create = { PARTITION_STYLE_MBR };
    HANDLE Disk;
    DWORD Size;
    ULONG Index;
    BOOL Success;

    Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Disk == INVALID_HANDLE_VALUE)
        return FALSE;
    Create.Mbr.Signature = 0x4C4E5446;
    Layout->PartitionStyle = PARTITION_STYLE_MBR;
    Layout->PartitionCount = 4;
    Layout->Mbr.Signature = Create.Mbr.Signature;
    for (Index = 0; Index < 4; ++Index)
        Layout->PartitionEntry[Index].RewritePartition = TRUE;
    Layout->PartitionEntry[0].StartingOffset.QuadPart = PARTITION_OFFSET;
    Layout->PartitionEntry[0].PartitionLength.QuadPart = DISK_SIZE - 2 * PARTITION_OFFSET;
    Layout->PartitionEntry[0].PartitionNumber = 1;
    Layout->PartitionEntry[0].Mbr.PartitionType = PARTITION_IFS;
    Layout->PartitionEntry[0].Mbr.RecognizedPartition = TRUE;
    Layout->PartitionEntry[0].Mbr.HiddenSectors = PARTITION_OFFSET / 512;
    Success = DeviceIoControl(Disk, IOCTL_DISK_CREATE_DISK, &Create, sizeof(Create), NULL, 0, &Size, NULL) &&
              DeviceIoControl(Disk, IOCTL_DISK_SET_DRIVE_LAYOUT_EX, Layout, sizeof(Buffer), NULL, 0, &Size, NULL);
    DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Size, NULL);
    CloseHandle(Disk);
    return Success;
}

/* The mount manager gives the volume its letter on its own time and signals nothing a console program can wait for. */
static WCHAR
FindLetter(ULONG DiskNumber)
{
    WCHAR Volume[] = L"\\\\.\\C:";
    STORAGE_DEVICE_NUMBER Number;
    HANDLE Handle;
    ULONG Attempt;
    DWORD Size;
    BOOL Found;

    for (Attempt = 0; Attempt < 200; ++Attempt, Sleep(50))
    {
        for (Volume[4] = L'C'; Volume[4] <= L'Z'; ++Volume[4])
        {
            Handle = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (Handle == INVALID_HANDLE_VALUE)
                continue;
            Found = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Size, NULL) &&
                    Number.DeviceType == FILE_DEVICE_DISK && Number.DeviceNumber == DiskNumber;
            CloseHandle(Handle);
            if (Found)
                return Volume[4];
        }
    }
    return 0;
}

static ULONG
CountExtents(HANDLE File)
{
    static UCHAR Buffer[FIELD_OFFSET(RETRIEVAL_POINTERS_BUFFER, Extents) + MAX_EXTENTS * 2 * sizeof(LARGE_INTEGER)];
    PRETRIEVAL_POINTERS_BUFFER Pointers = (PRETRIEVAL_POINTERS_BUFFER)Buffer;
    STARTING_VCN_INPUT_BUFFER Input = { { { 0 } } };
    ULONG Index, Count = 1;
    LONGLONG Vcn = 0;
    DWORD Size;

    if (!DeviceIoControl(File, FSCTL_GET_RETRIEVAL_POINTERS, &Input, sizeof(Input), Buffer, sizeof(Buffer), &Size, NULL))
    {
        ok(FALSE, "FSCTL_GET_RETRIEVAL_POINTERS failed with %lu\n", GetLastError());
        return 0;
    }
    for (Index = 0; Index + 1 < Pointers->ExtentCount; ++Index)
    {
        Count += Pointers->Extents[Index].Lcn.QuadPart + Pointers->Extents[Index].NextVcn.QuadPart - Vcn !=
                 Pointers->Extents[Index + 1].Lcn.QuadPart;
        Vcn = Pointers->Extents[Index].NextVcn.QuadPart;
    }
    return Count;
}

static LONGLONG
FindFreeRun(HANDLE Volume, LONGLONG Needed)
{
    static UCHAR Buffer[64 * 1024];
    PVOLUME_BITMAP_BUFFER Bitmap = (PVOLUME_BITMAP_BUFFER)Buffer;
    STARTING_LCN_INPUT_BUFFER Input = { { { 0 } } };
    LONGLONG Lcn, Run = 0;
    DWORD Size;

    if (!DeviceIoControl(Volume, FSCTL_GET_VOLUME_BITMAP, &Input, sizeof(Input), Buffer, sizeof(Buffer), &Size, NULL))
        return -1;
    for (Lcn = 0; Lcn < Bitmap->BitmapSize.QuadPart; ++Lcn)
    {
        Run = Bitmap->Buffer[Lcn / 8] & (1 << (Lcn % 8)) ? 0 : Run + 1;
        if (Run == Needed)
            return Lcn + 1 - Needed;
    }
    return -1;
}

/* Spreads the file over every second piece of a free region, so each piece is a fragment of its own. */
static BOOL
Scatter(HANDLE Volume, HANDLE File, ULONG Pieces)
{
    MOVE_FILE_DATA Move = { File };
    LONGLONG Target = FindFreeRun(Volume, 2LL * Pieces * PIECE_CLUSTERS);
    ULONG Index;
    DWORD Size;

    ok(Target >= 0, "no free region for the file\n");
    if (Target < 0)
        return FALSE;
    Move.ClusterCount = PIECE_CLUSTERS;
    for (Index = 0; Index < Pieces; ++Index)
    {
        Move.StartingVcn.QuadPart = (LONGLONG)Index * PIECE_CLUSTERS;
        Move.StartingLcn.QuadPart = Target + 2LL * Index * PIECE_CLUSTERS;
        if (!DeviceIoControl(Volume, FSCTL_MOVE_FILE, &Move, sizeof(Move), NULL, 0, &Size, NULL))
        {
            ok(FALSE, "moving piece %lu failed with %lu\n", Index, GetLastError());
            return FALSE;
        }
    }
    return TRUE;
}

static VOID
FillData(PULONG Data)
{
    ULONG Index, Value = 1;

    for (Index = 0; Index < FILE_BYTES / sizeof(*Data); ++Index)
        Data[Index] = Value = Value * 1664525 + 1013904223;
}

static VOID
CheckData(PCWSTR Path, const ULONG *Data, PULONG Read)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
    DWORD Size = 0;

    ok(File != INVALID_HANDLE_VALUE, "opening the file failed with %lu\n", GetLastError());
    memset(Read, 0, FILE_BYTES);
    ok(ReadFile(File, Read, FILE_BYTES, &Size, NULL) && Size == FILE_BYTES, "reading the file failed with %lu\n", GetLastError());
    ok(!memcmp(Read, Data, FILE_BYTES), "the data of the file changed\n");
    CloseHandle(File);
}

static VOID
RunOnVolume(WCHAR Letter)
{
    WCHAR Device[] = L"\\\\.\\A:", Path[] = L"A:\\scattered.bin", Arguments[16];
    PULONG Data = VirtualAlloc(NULL, 2 * FILE_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD Sectors, Bytes, Free, Total, Size, Result;
    WCHAR Root[] = L"A:\\";
    HANDLE Volume, File;
    ULONG Pieces, Count;
    BOOL Scattered;

    Device[4] = Path[0] = Root[0] = Letter;
    ok(GetDiskFreeSpaceW(Root, &Sectors, &Bytes, &Free, &Total), "GetDiskFreeSpaceW failed with %lu\n", GetLastError());
    Pieces = FILE_BYTES / (Sectors * Bytes) / PIECE_CLUSTERS;
    FillData(Data);
    Volume = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "opening the volume failed with %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "creating the file failed with %lu\n", GetLastError());
    ok(WriteFile(File, Data, FILE_BYTES, &Size, NULL) && Size == FILE_BYTES, "writing failed with %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "flushing failed with %lu\n", GetLastError());
    Scattered = Scatter(Volume, File, Pieces);
    Count = CountExtents(File);
    ok(Count == Pieces, "the file has %lu fragments, expected %lu\n", Count, Pieces);
    CloseHandle(File);
    CloseHandle(Volume);
    if (Scattered)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%lc: /A", Letter);
        Result = RunDefrag(Arguments);
        ok(Result == 0, "the analysis returned %lu\n", Result);
        if (IsEnglish())
        {
            ok(!strncmp(CommandOutput, "\nInvoking analysis on LNTFRAG (", 31), "the analysis wrote '%s'\n", CommandOutput);
            ok(strstr(CommandOutput, "\n\tIt is recommended that you defragment this volume.\n") != NULL,
               "the analysis wrote '%s'\n", CommandOutput);
        }

        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%lc: /D", Letter);
        Result = RunDefrag(Arguments);
        ok(Result == 0, "the defragmentation returned %lu\n", Result);
        if (IsEnglish())
            ok(strstr(CommandOutput, "\nThe operation completed successfully.\n") != NULL, "the defragmentation wrote '%s'\n",
               CommandOutput);
        File = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        Count = CountExtents(File);
        ok(Count == 1, "the file still has %lu fragments\n", Count);
        CloseHandle(File);
        CheckData(Path, Data, Data + FILE_BYTES / sizeof(*Data));

        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%lc: /A", Letter);
        Result = RunDefrag(Arguments);
        ok(Result == 0, "the second analysis returned %lu\n", Result);
        if (IsEnglish())
            ok(strstr(CommandOutput, "\n\tYou do not need to defragment this volume.\n") != NULL,
               "the second analysis wrote '%s'\n", CommandOutput);
    }
    VirtualFree(Data, 0, MEM_RELEASE);
}

START_TEST(optimize)
{
    static const WCHAR Prefix[] = L"\\\\.\\PhysicalDrive";
    VIRTUAL_STORAGE_TYPE Type = { VIRTUAL_STORAGE_TYPE_DEVICE_VHD, VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT };
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters = { CREATE_VIRTUAL_DISK_VERSION_2 };
    WCHAR Temp[MAX_PATH], Path[MAX_PATH], Device[MAX_PATH] = L"", Root[] = L"A:\\";
    HMODULE Virtual = LoadLibraryW(L"virtdisk.dll"), Fmifs = LoadLibraryW(L"fmifs.dll");
    ULONG Size = sizeof(Device);
    HANDLE Disk;
    DWORD Error;

    pCreateVirtualDisk = (PVOID)GetProcAddress(Virtual, "CreateVirtualDisk");
    pAttachVirtualDisk = (PVOID)GetProcAddress(Virtual, "AttachVirtualDisk");
    pDetachVirtualDisk = (PVOID)GetProcAddress(Virtual, "DetachVirtualDisk");
    pGetVirtualDiskPhysicalPath = (PVOID)GetProcAddress(Virtual, "GetVirtualDiskPhysicalPath");
    pFormatEx = (PFORMAT_EX)GetProcAddress(Fmifs, "FormatEx");
    if (!pCreateVirtualDisk || !pAttachVirtualDisk || !pDetachVirtualDisk || !pGetVirtualDiskPhysicalPath || !pFormatEx)
    {
        skip("Virtual disks are not available\n");
        return;
    }
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    _snwprintf(Path, ARRAYSIZE(Path), L"%lsdefrag%lu.vhd", Temp, GetCurrentProcessId());
    Parameters.Version2.MaximumSize = DISK_SIZE;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION, 0,
                               &Parameters, NULL, &Disk);
    ok(Error == ERROR_SUCCESS, "CreateVirtualDisk returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Disk, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "AttachVirtualDisk returned %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = pGetVirtualDiskPhysicalPath(Disk, &Size, Device);
        ok(Error == ERROR_SUCCESS && !_wcsnicmp(Device, Prefix, ARRAYSIZE(Prefix) - 1), "got %lu and '%ls'\n", Error, Device);
        ok(PartitionDisk(Device), "partitioning failed with %lu\n", GetLastError());
        Root[0] = FindLetter(wcstoul(Device + ARRAYSIZE(Prefix) - 1, NULL, 10));
        ok(Root[0] != 0, "the volume got no letter\n");
        if (Root[0])
        {
            pFormatEx(Root, FMIFS_HARDDISK, L"NTFS", L"LNTFRAG", TRUE, 0, FormatCallback);
            ok(Formatted, "formatting %ls failed\n", Root);
            if (Formatted)
                RunOnVolume(Root[0]);
        }
        Error = pDetachVirtualDisk(Disk, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        ok(Error == ERROR_SUCCESS, "DetachVirtualDisk returned %lu\n", Error);
    }
    CloseHandle(Disk);
    ok(DeleteFileW(Path), "deleting the disk failed with %lu\n", GetLastError());
}
