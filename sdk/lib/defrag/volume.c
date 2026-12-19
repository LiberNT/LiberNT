/*
 * PROJECT:     LiberNT Drive Optimization Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reaches mounted volumes through the documented defragmentation controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winioctl.h>
#include <ntddstor.h>

#include "volume.h"

#define DEFRAG_HISTORY_KEY L"SOFTWARE\\LiberNT\\Defrag\\"
#define DEFRAG_SECTION_PREFIX L"Global\\LiberNT.Defrag."

static DWORD
DefragLastError(VOID)
{
    DWORD Error = GetLastError();

    return Error ? Error : ERROR_GEN_FAILURE;
}

static VOID
DefragEnablePrivilege(_In_ PCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid))
        AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
    CloseHandle(Token);
}

BOOL
DefragIsElevated(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    BOOL Member = FALSE;
    PSID Administrators;

    if (!AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                  &Administrators))
        return FALSE;
    CheckTokenMembership(NULL, Administrators, &Member);
    FreeSid(Administrators);
    return Member;
}

DWORD
DefragOpenVolume(_In_ PCWSTR Path, _In_ BOOL Access, _Out_ PDEFRAG_VOLUME Volume)
{
    size_t Length = wcslen(Path);
    WCHAR Device[64];

    memset(Volume, 0, sizeof(*Volume));
    Volume->Handle = INVALID_HANDLE_VALUE;
    if (Length < 2 || Length > MAX_PATH)
        return ERROR_INVALID_NAME;
    wcscpy(Volume->Root, Path);
    if (Volume->Root[Length - 1] != L'\\')
        wcscpy(Volume->Root + Length, L"\\");
    if (!GetVolumeNameForVolumeMountPointW(Volume->Root, Volume->Name, ARRAYSIZE(Volume->Name)))
        return ERROR_INVALID_NAME;
    if (!GetVolumeInformationW(Volume->Root, Volume->Label, ARRAYSIZE(Volume->Label), NULL, NULL, NULL,
                               Volume->FileSystem, ARRAYSIZE(Volume->FileSystem)))
        return DefragLastError();
    if (!Access)
        return ERROR_SUCCESS;

    DefragEnablePrivilege(SE_BACKUP_NAME);
    DefragEnablePrivilege(SE_MANAGE_VOLUME_NAME);
    wcscpy(Device, Volume->Name);
    Length = wcslen(Device);
    if (Length && Device[Length - 1] == L'\\')
        Device[Length - 1] = UNICODE_NULL;
    Volume->Handle = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                 OPEN_EXISTING, 0, NULL);
    return Volume->Handle == INVALID_HANDLE_VALUE ? DefragLastError() : ERROR_SUCCESS;
}

VOID
DefragCloseVolume(_Inout_ PDEFRAG_VOLUME Volume)
{
    if (Volume->State)
        UnmapViewOfFile(Volume->State);
    if (Volume->Section)
        CloseHandle(Volume->Section);
    if (Volume->Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Volume->Handle);
    Volume->State = NULL;
    Volume->Section = NULL;
    Volume->Handle = INVALID_HANDLE_VALUE;
}

static BOOL
DefragGuid(_In_ const DEFRAG_VOLUME *Volume, _Out_writes_(40) PWSTR Guid)
{
    PCWSTR Start = wcschr(Volume->Name, L'{'), End = wcschr(Volume->Name, L'}');

    if (!Start || !End || End < Start || End - Start >= 39)
        return FALSE;
    memcpy(Guid, Start, (End - Start + 1) * sizeof(WCHAR));
    Guid[End - Start + 1] = UNICODE_NULL;
    return TRUE;
}

static BOOL
DefragObjectName(_In_ const DEFRAG_VOLUME *Volume, _In_ PCWSTR Prefix, _Out_writes_(96) PWSTR Name)
{
    wcscpy(Name, Prefix);
    return DefragGuid(Volume, Name + wcslen(Name));
}

DWORD
DefragClaimVolume(_Inout_ PDEFRAG_VOLUME Volume, _In_ DEFRAG_OPERATION Operation)
{
    WCHAR Name[96];

    if (!DefragObjectName(Volume, DEFRAG_SECTION_PREFIX, Name))
        return ERROR_INVALID_NAME;
    Volume->Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Volume->State), Name);
    if (!Volume->Section)
        return DefragLastError();
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(Volume->Section);
        Volume->Section = NULL;
        return ERROR_BUSY;
    }
    Volume->State = MapViewOfFile(Volume->Section, FILE_MAP_WRITE, 0, 0, sizeof(*Volume->State));
    if (!Volume->State)
        return DefragLastError();
    InterlockedExchange(&Volume->State->Operation, Operation);
    return ERROR_SUCCESS;
}

BOOL
DefragQueryRunning(_In_ const DEFRAG_VOLUME *Volume, _Out_ DEFRAG_OPERATION *Operation, _Out_ PULONG Percent)
{
    PDEFRAG_SHARED_STATE State = NULL;
    WCHAR Name[96];
    HANDLE Section;

    if (!DefragObjectName(Volume, DEFRAG_SECTION_PREFIX, Name))
        return FALSE;
    Section = OpenFileMappingW(FILE_MAP_READ, FALSE, Name);
    if (!Section)
        return FALSE;
    State = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, sizeof(*State));
    if (State)
    {
        *Operation = (DEFRAG_OPERATION)State->Operation;
        *Percent = (ULONG)State->Percent;
        UnmapViewOfFile(State);
    }
    CloseHandle(Section);
    return State != NULL;
}

BOOL
DefragReadHistory(_In_ const DEFRAG_VOLUME *Volume, _Out_ PDEFRAG_HISTORY History)
{
    DWORD Size = sizeof(*History), Type;
    WCHAR Name[96];
    LSTATUS Error;
    HKEY Key;

    if (!DefragObjectName(Volume, DEFRAG_HISTORY_KEY, Name) ||
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, Name, 0, KEY_READ, &Key))
        return FALSE;
    Error = RegQueryValueExW(Key, L"LastRun", NULL, &Type, (PBYTE)History, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && Type == REG_BINARY && Size == sizeof(*History);
}

VOID
DefragWriteHistory(_In_ const DEFRAG_VOLUME *Volume, _In_ DEFRAG_OPERATION Operation, _In_ ULONG Percent)
{
    DEFRAG_HISTORY History;
    WCHAR Name[96];
    HKEY Key;

    if (!DefragObjectName(Volume, DEFRAG_HISTORY_KEY, Name) ||
        RegCreateKeyExW(HKEY_LOCAL_MACHINE, Name, 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL))
        return;
    GetSystemTimeAsFileTime(&History.Time);
    History.Operation = Operation;
    History.Percent = Percent;
    RegSetValueExW(Key, L"LastRun", 0, REG_BINARY, (const BYTE *)&History, sizeof(History));
    RegCloseKey(Key);
}

DEFRAG_MEDIA
DefragQueryMedia(_In_ const DEFRAG_VOLUME *Volume)
{
    STORAGE_PROPERTY_QUERY Query = { StorageDeviceSeekPenaltyProperty, PropertyStandardQuery };
    DEVICE_SEEK_PENALTY_DESCRIPTOR Descriptor = { 0 };
    HANDLE Handle = Volume->Handle;
    WCHAR Device[64];
    size_t Length;
    DWORD Size;
    BOOL Success = FALSE;

    if (GetDriveTypeW(Volume->Root) == DRIVE_REMOVABLE)
        return DefragMediaRemovable;
    if (Handle == INVALID_HANDLE_VALUE)
    {
        wcscpy(Device, Volume->Name);
        Length = wcslen(Device);
        if (Length && Device[Length - 1] == L'\\')
            Device[Length - 1] = UNICODE_NULL;
        Handle = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (Handle != INVALID_HANDLE_VALUE)
        Success = DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &Descriptor,
                                  sizeof(Descriptor), &Size, NULL) && Size >= sizeof(Descriptor);
    if (Handle != Volume->Handle && Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
    return Success && !Descriptor.IncursSeekPenalty ? DefragMediaSolidState : DefragMediaHardDisk;
}

static DWORD
DefragReadExtents(_In_ HANDLE File, _Outptr_result_maybenull_ PDEFRAG_EXTENT *Extents, _Out_ PULONG Count)
{
    const DWORD Size = 64 * 1024;
    PRETRIEVAL_POINTERS_BUFFER Buffer = malloc(Size);
    STARTING_VCN_INPUT_BUFFER Input = { { { 0 } } };
    ULONG Capacity = 0, Index;
    ULONGLONG Vcn, Next;
    PDEFRAG_EXTENT Grown;
    DWORD Error = ERROR_MORE_DATA, Returned;

    *Extents = NULL;
    *Count = 0;
    if (!Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    while (Error == ERROR_MORE_DATA)
    {
        Error = DeviceIoControl(File, FSCTL_GET_RETRIEVAL_POINTERS, &Input, sizeof(Input), Buffer, Size, &Returned, NULL)
                    ? ERROR_SUCCESS : DefragLastError();
        if ((Error != ERROR_SUCCESS && Error != ERROR_MORE_DATA) || !Buffer->ExtentCount)
            break;
        if (Capacity - *Count < Buffer->ExtentCount)
        {
            Capacity = 2 * Capacity + Buffer->ExtentCount;
            Grown = realloc(*Extents, Capacity * sizeof(**Extents));
            if (!Grown)
            {
                Error = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            *Extents = Grown;
        }
        Vcn = Buffer->StartingVcn.QuadPart;
        for (Index = 0; Index < Buffer->ExtentCount; ++Index, Vcn = Next)
        {
            Next = Buffer->Extents[Index].NextVcn.QuadPart;
            if (Buffer->Extents[Index].Lcn.QuadPart < 0 || Next <= Vcn)
                continue;
            (*Extents)[*Count].Vcn = Vcn;
            (*Extents)[*Count].Lcn = Buffer->Extents[Index].Lcn.QuadPart;
            (*Extents)[(*Count)++].Count = Next - Vcn;
        }
        if (Vcn <= (ULONGLONG)Input.StartingVcn.QuadPart)
            break;
        Input.StartingVcn.QuadPart = Vcn;
    }
    free(Buffer);
    if (Error == ERROR_HANDLE_EOF || Error == ERROR_MORE_DATA)
        Error = ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
    {
        free(*Extents);
        *Extents = NULL;
        *Count = 0;
    }
    return Error;
}

static HANDLE
DefragOpenPath(_In_ PCWSTR Path)
{
    return CreateFileW(Path, FILE_READ_ATTRIBUTES | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
}

static VOID
DefragQueryMft(_In_ const DEFRAG_VOLUME *Volume, _Inout_ PDEFRAG_GEOMETRY Geometry)
{
    WCHAR Path[80];
    PDEFRAG_EXTENT Extents;
    ULONGLONG Clusters = 0;
    ULONG Count, Index;
    HANDLE File;

    Geometry->MftUsage = 100;
    wcscpy(Path, Volume->Name);
    wcscat(Path, L"$MFT");
    File = DefragOpenPath(Path);
    if (File == INVALID_HANDLE_VALUE)
        return;
    if (DefragReadExtents(File, &Extents, &Count) == ERROR_SUCCESS && Count)
    {
        for (Index = 0; Index < Count; ++Index)
            Clusters += Extents[Index].Count;
        Geometry->MftFragments = Count - 1;
        Geometry->MftUsage = (ULONG)min(Geometry->MftBytes * 100 / (Clusters * Geometry->BytesPerCluster), 100);
    }
    free(Extents);
    CloseHandle(File);
}

static DWORD
DefragQueryGeometry(_In_ PVOID Context, _Out_ PDEFRAG_GEOMETRY Geometry)
{
    const DEFRAG_VOLUME *Volume = Context;
    DWORD Sectors, Bytes, Free, Total, Size;
    NTFS_VOLUME_DATA_BUFFER Data;

    memset(Geometry, 0, sizeof(*Geometry));
    if (DeviceIoControl(Volume->Handle, FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0, &Data, sizeof(Data), &Size, NULL) &&
        Data.BytesPerCluster && Data.BytesPerFileRecordSegment)
    {
        Geometry->TotalClusters = Data.TotalClusters.QuadPart;
        Geometry->BytesPerCluster = Data.BytesPerCluster;
        Geometry->HasMft = TRUE;
        Geometry->MftBytes = Data.MftValidDataLength.QuadPart;
        Geometry->MftRecords = Geometry->MftBytes / Data.BytesPerFileRecordSegment;
        if (Geometry->MftRecords)
            --Geometry->MftRecords;
        DefragQueryMft(Volume, Geometry);
        return ERROR_SUCCESS;
    }
    if (!GetDiskFreeSpaceW(Volume->Root, &Sectors, &Bytes, &Free, &Total))
        return DefragLastError();
    if (!Sectors || !Bytes || !Total)
        return ERROR_UNRECOGNIZED_VOLUME;
    Geometry->TotalClusters = Total;
    Geometry->BytesPerCluster = Sectors * Bytes;
    return ERROR_SUCCESS;
}

static DWORD
DefragReadBitmap(_In_ PVOID Context, _Outptr_ PUCHAR *Bitmap, _Out_ PULONGLONG Clusters)
{
    const DWORD Size = 1024 * 1024;
    const DEFRAG_VOLUME *Volume = Context;
    PVOLUME_BITMAP_BUFFER Buffer = malloc(Size);
    STARTING_LCN_INPUT_BUFFER Input = { { { 0 } } };
    DWORD Error = ERROR_MORE_DATA, Returned;
    ULONGLONG Bytes, Offset;

    *Bitmap = NULL;
    *Clusters = 0;
    if (!Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    while (Error == ERROR_MORE_DATA)
    {
        Error = DeviceIoControl(Volume->Handle, FSCTL_GET_VOLUME_BITMAP, &Input, sizeof(Input), Buffer, Size, &Returned,
                                NULL) ? ERROR_SUCCESS : DefragLastError();
        if (Error != ERROR_SUCCESS && Error != ERROR_MORE_DATA)
            break;
        if (!*Bitmap)
        {
            *Clusters = Buffer->StartingLcn.QuadPart + Buffer->BitmapSize.QuadPart;
            *Bitmap = malloc((size_t)(*Clusters / 8 + 1));
            if (!*Bitmap)
            {
                Error = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            memset(*Bitmap, 0xFF, (size_t)(*Clusters / 8 + 1));
        }
        Offset = Buffer->StartingLcn.QuadPart / 8;
        if (Returned <= FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer) || Offset > *Clusters / 8)
            break;
        Bytes = min(Returned - FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer), (*Clusters + 7) / 8 - Offset);
        memcpy(*Bitmap + Offset, Buffer->Buffer, (size_t)Bytes);
        Input.StartingLcn.QuadPart = (Offset + Bytes) * 8;
        if (!Bytes)
            break;
    }
    free(Buffer);
    if (Error == ERROR_MORE_DATA)
        Error = ERROR_INVALID_DATA;
    if (Error != ERROR_SUCCESS)
    {
        free(*Bitmap);
        *Bitmap = NULL;
    }
    return Error;
}

typedef struct _DEFRAG_WALK
{
    PDEFRAG_STREAM_CALLBACK Callback;
    PVOID Context;
    BOOL Streams;
    BOOL Stopped;
    PWSTR *Pending;
    size_t PendingCount;
    size_t PendingCapacity;
    DWORD Error;
} DEFRAG_WALK, *PDEFRAG_WALK;

static PWSTR
DefragJoin(_In_ PCWSTR First, _In_ PCWSTR Second, _In_ PCWSTR Third)
{
    PWSTR Path = malloc((wcslen(First) + wcslen(Second) + wcslen(Third) + 1) * sizeof(WCHAR));

    if (Path)
    {
        wcscpy(Path, First);
        wcscat(Path, Second);
        wcscat(Path, Third);
    }
    return Path;
}

static BOOL
DefragPush(_Inout_ PDEFRAG_WALK Walk, _In_ PWSTR Path)
{
    size_t Capacity = Walk->PendingCapacity;
    PWSTR *Pending;

    if (Path && Walk->PendingCount == Capacity)
    {
        Capacity = Capacity ? 2 * Capacity : 64;
        Pending = realloc(Walk->Pending, Capacity * sizeof(*Pending));
        if (Pending)
        {
            Walk->Pending = Pending;
            Walk->PendingCapacity = Capacity;
        }
    }
    if (!Path || Walk->PendingCount == Walk->PendingCapacity)
    {
        free(Path);
        Walk->Error = ERROR_NOT_ENOUGH_MEMORY;
        return FALSE;
    }
    Walk->Pending[Walk->PendingCount++] = Path;
    return TRUE;
}

static VOID
DefragWalkStreams(_Inout_ PDEFRAG_WALK Walk, _In_ PCWSTR Path, _In_ ULONG Flags)
{
    WIN32_FIND_STREAM_DATA Data;
    PWSTR Stream;
    HANDLE Find;

    Find = FindFirstStreamW(Path, FindStreamInfoStandard, &Data, 0);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (Data.cStreamName[0] != L':' || Data.cStreamName[1] == L':')
            continue;
        Stream = DefragJoin(Path, Data.cStreamName, L"");
        if (!Stream)
        {
            Walk->Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Walk->Stopped = !Walk->Callback(Walk->Context, Stream, Flags & ~DEFRAG_STREAM_DIRECTORY);
        free(Stream);
    } while (!Walk->Stopped && FindNextStreamW(Find, &Data));
    FindClose(Find);
}

/* The system keeps the clusters of these files by position, so they must stay where they are. */
static BOOL
DefragIsPinned(_In_ const WIN32_FIND_DATAW *Data, _In_ BOOL IsRoot)
{
    static const PCWSTR Names[] = { L"pagefile.sys", L"swapfile.sys", L"hiberfil.sys" };
    ULONG Index;

    if (Data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Names); ++Index)
    {
        if (!_wcsicmp(Data->cFileName, Names[Index]))
            return TRUE;
    }
    return IsRoot && (Data->dwFileAttributes & FILE_ATTRIBUTE_SYSTEM);
}

static VOID
DefragWalkDirectory(_Inout_ PDEFRAG_WALK Walk, _In_ PCWSTR Directory, _In_ BOOL IsRoot)
{
    WIN32_FIND_DATAW Data;
    PWSTR Pattern = DefragJoin(Directory, L"*", L""), Path;
    HANDLE Find;
    ULONG Flags;

    if (!Pattern)
    {
        Walk->Error = ERROR_NOT_ENOUGH_MEMORY;
        return;
    }
    Find = FindFirstFileExW(Pattern, FindExInfoBasic, &Data, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(Pattern);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        Path = DefragJoin(Directory, Data.cFileName, L"");
        if (!Path)
        {
            Walk->Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Flags = Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? DEFRAG_STREAM_DIRECTORY : 0;
        if (DefragIsPinned(&Data, IsRoot))
            Flags |= DEFRAG_STREAM_UNMOVABLE;
        Walk->Stopped = !Walk->Callback(Walk->Context, Path, Flags);
        if (!Walk->Stopped && Walk->Streams)
            DefragWalkStreams(Walk, Path, Flags);
        if (!Walk->Stopped && (Flags & DEFRAG_STREAM_DIRECTORY) && !(Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            DefragPush(Walk, DefragJoin(Path, L"\\", L""));
        free(Path);
    } while (!Walk->Stopped && Walk->Error == ERROR_SUCCESS && FindNextFileW(Find, &Data));
    FindClose(Find);
}

static DWORD
DefragEnumerate(_In_ PVOID Context, _In_ PDEFRAG_STREAM_CALLBACK Callback, _In_ PVOID CallbackContext)
{
    const DEFRAG_VOLUME *Volume = Context;
    DEFRAG_WALK Walk = { Callback, CallbackContext };
    BOOL IsRoot = TRUE;
    PWSTR Directory;

    Walk.Streams = !_wcsicmp(Volume->FileSystem, L"NTFS");
    Walk.Stopped = !Callback(CallbackContext, Volume->Name, DEFRAG_STREAM_DIRECTORY);
    if (!Walk.Stopped)
        DefragPush(&Walk, DefragJoin(Volume->Name, L"", L""));
    while (Walk.PendingCount)
    {
        Directory = Walk.Pending[--Walk.PendingCount];
        if (!Walk.Stopped && Walk.Error == ERROR_SUCCESS)
            DefragWalkDirectory(&Walk, Directory, IsRoot);
        IsRoot = FALSE;
        free(Directory);
    }
    free(Walk.Pending);
    return Walk.Error;
}

static DWORD
DefragOpenStream(_In_ PVOID Context, _In_ PCWSTR Path, _Outptr_ PVOID *Stream)
{
    HANDLE File = DefragOpenPath(Path);

    UNREFERENCED_PARAMETER(Context);
    if (File == INVALID_HANDLE_VALUE)
        return DefragLastError();
    *Stream = File;
    return ERROR_SUCCESS;
}

static VOID
DefragCloseStream(_In_ PVOID Context, _In_ PVOID Stream)
{
    UNREFERENCED_PARAMETER(Context);
    CloseHandle(Stream);
}

static DWORD
DefragGetExtents(_In_ PVOID Context, _In_ PVOID Stream, _Outptr_result_maybenull_ PDEFRAG_EXTENT *Extents, _Out_ PULONG Count)
{
    UNREFERENCED_PARAMETER(Context);
    return DefragReadExtents(Stream, Extents, Count);
}

static DWORD
DefragMove(_In_ PVOID Context, _In_ PVOID Stream, _In_ ULONGLONG Vcn, _In_ ULONGLONG Lcn, _In_ ULONG Count)
{
    const DEFRAG_VOLUME *Volume = Context;
    MOVE_FILE_DATA Data = { 0 };
    DWORD Size;

    Data.FileHandle = Stream;
    Data.StartingVcn.QuadPart = Vcn;
    Data.StartingLcn.QuadPart = Lcn;
    Data.ClusterCount = Count;
    return DeviceIoControl(Volume->Handle, FSCTL_MOVE_FILE, &Data, sizeof(Data), NULL, 0, &Size, NULL)
               ? ERROR_SUCCESS : DefragLastError();
}

static BOOL
DefragReportProgress(_In_ PVOID Context, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent)
{
    const DEFRAG_VOLUME *Volume = Context;

    if (Volume->State)
        InterlockedExchange(&Volume->State->Percent, Percent);
    return !Volume->Progress || Volume->Progress(Volume->ProgressContext, Phase, Percent);
}

VOID
DefragInitializeBackend(_In_ PDEFRAG_VOLUME Volume, _Out_ DEFRAG_BACKEND *Backend)
{
    Backend->Context = Volume;
    Backend->QueryGeometry = DefragQueryGeometry;
    Backend->ReadBitmap = DefragReadBitmap;
    Backend->Enumerate = DefragEnumerate;
    Backend->Open = DefragOpenStream;
    Backend->GetExtents = DefragGetExtents;
    Backend->Move = DefragMove;
    Backend->Close = DefragCloseStream;
    Backend->Progress = DefragReportProgress;
}
