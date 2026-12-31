/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/file/volume.c
 * PURPOSE:         File volume functions
 * PROGRAMMER:      Ariadne ( ariadne@xs4all.nl)
 *                  Erik Bos, Alexandre Julliard :
 *                      GetLogicalDriveStringsA,
 *                      GetLogicalDriveStringsW, GetLogicalDrives
 *                  Pierre Schweitzer (pierre@reactos.org)
 * UPDATE HISTORY:
 *                  Created 01/11/98
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>
#include <mountmgr.h>

#define NDEBUG
#include <debug.h>

typedef struct _FIND_VOLUME
{
    ULONG Next;
    PMOUNTMGR_MOUNT_POINTS Points;
} FIND_VOLUME, *PFIND_VOLUME;

typedef struct _VOLUME_QUERY
{
    PFILE_FS_VOLUME_INFORMATION Volume;
    PFILE_FS_ATTRIBUTE_INFORMATION Attributes;
} VOLUME_QUERY, *PVOLUME_QUERY;

/* \??\UNC\server\share\ */
static BOOL
BasepIsUncRoot(
    _In_ PCUNICODE_STRING NtPath)
{
    static const UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\??\\UNC\\");
    ULONG Length = NtPath->Length / sizeof(WCHAR), Start, i, Parts = 0;

    if (!RtlPrefixUnicodeString(&Prefix, NtPath, TRUE))
        return FALSE;
    for (Start = i = Prefix.Length / sizeof(WCHAR); i < Length; i++)
    {
        if (NtPath->Buffer[i] != L'\\')
            continue;
        if (i == Start)
            return FALSE;
        Start = i + 1;
        Parts++;
    }
    return Start == Length && Parts == 2;
}

static BOOL
BasepIsDosDeviceRoot(
    _In_ PCUNICODE_STRING NtPath)
{
    UNICODE_STRING Name = *NtPath;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Link;

    if (Name.Length < sizeof(WCHAR) || Name.Buffer[Name.Length / sizeof(WCHAR) - 1] != L'\\')
        return FALSE;
    Name.Length -= sizeof(WCHAR);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &Attributes)))
        return FALSE;
    NtClose(Link);
    return TRUE;
}

BOOL
IsThisARootDirectory(
    _In_opt_ HANDLE VolumeHandle,
    _In_opt_ PUNICODE_STRING NtPathName)
{
    FILE_NAME_INFORMATION Name;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    if (NtPathName && (BasepIsUncRoot(NtPathName) || BasepIsDosDeviceRoot(NtPathName)))
        return TRUE;
    if (!VolumeHandle)
        return FALSE;

    /* The root is the only name of one character, longer ones overflow the buffer */
    Status = NtQueryInformationFile(VolumeHandle, &Io, &Name, sizeof(Name), FileNameInformation);
    return (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW) && Name.FileNameLength == sizeof(WCHAR) &&
           Name.FileName[0] == L'\\';
}

/* Opens the root of a volume, which is the one of the current directory without a path */
static BOOL
BasepOpenVolumeRoot(
    _In_opt_ PCWSTR Path,
    _In_ BOOLEAN AcceptDevice,
    _Out_ PHANDLE Volume,
    _Out_ PUNICODE_STRING NtPath)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(Path ? Path : L"\\", NtPath, NULL, NULL))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    ASSERT(NtPath->Length);

    Status = STATUS_OBJECT_NAME_INVALID;
    if (NtPath->Buffer[NtPath->Length / sizeof(WCHAR) - 1] == L'\\')
    {
        InitializeObjectAttributes(&Attributes, NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtOpenFile(Volume, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_DIRECTORY_FILE);
        if (NT_SUCCESS(Status))
        {
            if (IsThisARootDirectory(*Volume, AcceptDevice ? NtPath : NULL))
                return TRUE;
            NtClose(*Volume);
            RtlFreeUnicodeString(NtPath);
            SetLastError(ERROR_DIR_NOT_ROOT);
            return FALSE;
        }
    }
    RtlFreeUnicodeString(NtPath);
    BaseSetLastNTError(Status);
    return FALSE;
}

static VOID
BasepFreeVolumeQuery(
    _In_ PVOLUME_QUERY Query)
{
    if (Query->Volume)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Query->Volume);
    if (Query->Attributes)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Query->Attributes);
}

static PVOID
BasepQueryVolume(
    _In_ HANDLE Volume,
    _In_ FS_INFORMATION_CLASS Class,
    _In_ ULONG HeaderSize,
    _In_ ULONG TextSize)
{
    /* A size that wraps leaves less than the header, which the query refuses */
    ULONG Size = HeaderSize + TextSize;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    PVOID Buffer;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, max(Size, HeaderSize));
    Status = Buffer ? NtQueryVolumeInformationFile(Volume, &Io, Buffer, Size, Class) : STATUS_NO_MEMORY;
    if (!NT_SUCCESS(Status))
    {
        if (Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        BaseSetLastNTError(Status);
        return NULL;
    }
    return Buffer;
}

static BOOL
BasepGetVolumeInformation(
    _In_opt_ PCWSTR RootPath,
    _In_ BOOL NeedVolume,
    _In_ BOOL NeedAttributes,
    _In_ ULONG LabelSize,
    _In_ ULONG FileSystemSize,
    _Out_ PVOLUME_QUERY Query)
{
    UNICODE_STRING NtPath;
    HANDLE Volume;
    BOOL Result = TRUE;

    RtlZeroMemory(Query, sizeof(*Query));
    if (!BasepOpenVolumeRoot(RootPath, TRUE, &Volume, &NtPath))
        return FALSE;
    RtlFreeUnicodeString(&NtPath);
    if (NeedVolume)
    {
        Query->Volume = BasepQueryVolume(Volume, FileFsVolumeInformation, sizeof(*Query->Volume), LabelSize);
        Result = Query->Volume != NULL;
    }
    if (Result && NeedAttributes)
    {
        Query->Attributes = BasepQueryVolume(Volume, FileFsAttributeInformation, sizeof(*Query->Attributes), FileSystemSize);
        Result = Query->Attributes != NULL;
    }
    NtClose(Volume);
    if (!Result)
        BasepFreeVolumeQuery(Query);
    return Result;
}

static BOOL
BasepCopyVolumeText(
    _Out_writes_bytes_(TextSize) PWSTR Text,
    _In_ ULONG TextSize,
    _In_reads_bytes_(Length) PCWSTR Source,
    _In_ ULONG Length)
{
    if (Length >= TextSize)
    {
        SetLastError(ERROR_BAD_LENGTH);
        return FALSE;
    }
    RtlCopyMemory(Text, Source, Length);
    Text[Length / sizeof(WCHAR)] = UNICODE_NULL;
    return TRUE;
}

BOOL
WINAPI
GetVolumeInformationW(
    LPCWSTR lpRootPathName,
    LPWSTR lpVolumeNameBuffer,
    DWORD nVolumeNameSize,
    LPDWORD lpVolumeSerialNumber,
    LPDWORD lpMaximumComponentLength,
    LPDWORD lpFileSystemFlags,
    LPWSTR lpFileSystemNameBuffer,
    DWORD nFileSystemNameSize)
{
    ULONG LabelSize = lpVolumeNameBuffer ? nVolumeNameSize * sizeof(WCHAR) : MAX_PATH * sizeof(WCHAR);
    ULONG FileSystemSize = lpFileSystemNameBuffer ? nFileSystemNameSize * sizeof(WCHAR) : MAX_PATH * sizeof(WCHAR);
    VOLUME_QUERY Query;
    BOOL Result = TRUE;

    if (!BasepGetVolumeInformation(lpRootPathName, lpVolumeNameBuffer || lpVolumeSerialNumber,
                                   lpFileSystemNameBuffer || lpMaximumComponentLength || lpFileSystemFlags,
                                   LabelSize, FileSystemSize, &Query))
    {
        return FALSE;
    }

    if (lpVolumeNameBuffer)
        Result = BasepCopyVolumeText(lpVolumeNameBuffer, LabelSize, Query.Volume->VolumeLabel, Query.Volume->VolumeLabelLength);
    if (Result && lpVolumeSerialNumber)
        *lpVolumeSerialNumber = Query.Volume->VolumeSerialNumber;
    if (Result && lpFileSystemNameBuffer)
    {
        Result = BasepCopyVolumeText(lpFileSystemNameBuffer, FileSystemSize, Query.Attributes->FileSystemName,
                                     Query.Attributes->FileSystemNameLength);
    }
    if (Result && lpMaximumComponentLength)
        *lpMaximumComponentLength = Query.Attributes->MaximumComponentNameLength;
    if (Result && lpFileSystemFlags)
        *lpFileSystemFlags = Query.Attributes->FileSystemAttributes;
    BasepFreeVolumeQuery(&Query);
    return Result;
}

static BOOL
BasepCopyVolumeTextA(
    _Out_writes_z_(TextSize) PSTR Text,
    _In_ ULONG TextSize,
    _In_ PWSTR Source,
    _In_ ULONG Length)
{
    UNICODE_STRING String;
    ANSI_STRING Ansi;
    NTSTATUS Status;

    String.Buffer = Source;
    String.Length = String.MaximumLength = (USHORT)Length;
    Ansi.Buffer = Text;
    Ansi.Length = 0;
    Ansi.MaximumLength = (USHORT)(TextSize + 1);
    Status = RtlUnicodeStringToAnsiString(&Ansi, &String, FALSE);
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
GetVolumeInformationA(
    LPCSTR lpRootPathName,
    LPSTR lpVolumeNameBuffer,
    DWORD nVolumeNameSize,
    LPDWORD lpVolumeSerialNumber,
    LPDWORD lpMaximumComponentLength,
    LPDWORD lpFileSystemFlags,
    LPSTR lpFileSystemNameBuffer,
    DWORD nFileSystemNameSize)
{
    ULONG LabelSize = lpVolumeNameBuffer ? nVolumeNameSize * sizeof(WCHAR) : MAX_PATH * sizeof(WCHAR);
    ULONG FileSystemSize = lpFileSystemNameBuffer ? nFileSystemNameSize * sizeof(WCHAR) : MAX_PATH * sizeof(WCHAR);
    PWSTR RootPath = NULL;
    VOLUME_QUERY Query;
    BOOL Result;

    if (lpRootPathName)
    {
        RootPath = FilenameA2W(lpRootPathName);
        if (!RootPath)
            return FALSE;
    }
    Result = BasepGetVolumeInformation(RootPath, lpVolumeNameBuffer || lpVolumeSerialNumber,
                                       lpFileSystemNameBuffer || lpMaximumComponentLength || lpFileSystemFlags,
                                       LabelSize, FileSystemSize, &Query);
    RtlFreeHeap(RtlGetProcessHeap(), 0, RootPath);
    if (!Result)
        return FALSE;

    if (lpVolumeNameBuffer && Query.Volume->VolumeLabelLength >= LabelSize)
    {
        SetLastError(ERROR_BAD_LENGTH);
        Result = FALSE;
    }
    if (Result && lpVolumeSerialNumber)
        *lpVolumeSerialNumber = Query.Volume->VolumeSerialNumber;
    if (Result && lpFileSystemNameBuffer && Query.Attributes->FileSystemNameLength >= FileSystemSize)
    {
        SetLastError(ERROR_BAD_LENGTH);
        Result = FALSE;
    }
    if (Result && lpMaximumComponentLength)
        *lpMaximumComponentLength = Query.Attributes->MaximumComponentNameLength;
    if (Result && lpFileSystemFlags)
        *lpFileSystemFlags = Query.Attributes->FileSystemAttributes;
    if (Result && lpVolumeNameBuffer)
    {
        Result = BasepCopyVolumeTextA(lpVolumeNameBuffer, nVolumeNameSize, Query.Volume->VolumeLabel,
                                      Query.Volume->VolumeLabelLength);
    }
    if (Result && lpFileSystemNameBuffer)
    {
        Result = BasepCopyVolumeTextA(lpFileSystemNameBuffer, nFileSystemNameSize, Query.Attributes->FileSystemName,
                                      Query.Attributes->FileSystemNameLength);
    }
    BasepFreeVolumeQuery(&Query);
    return Result;
}

BOOL
WINAPI
SetVolumeLabelW(
    LPCWSTR lpRootPathName,
    LPCWSTR lpVolumeName)
{
    SIZE_T Length = lpVolumeName ? wcslen(lpVolumeName) * sizeof(WCHAR) : 0;
    WCHAR VolumeName[MAX_PATH];
    PFILE_FS_LABEL_INFORMATION Label;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING NtPath;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Volume;

    if (!BasepOpenVolumeRoot(lpRootPathName, FALSE, &Volume, &NtPath))
        return FALSE;
    NtClose(Volume);

    /* The label belongs to the volume itself, which is the path without its last backslash */
    NtPath.Length -= sizeof(WCHAR);
    InitializeObjectAttributes(&Attributes, &NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Volume, FILE_WRITE_DATA | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&NtPath);
    if (NT_SUCCESS(Status) && Length > MAXUSHORT)
    {
        NtClose(Volume);
        Status = STATUS_INVALID_VOLUME_LABEL;
    }
    else if (NT_SUCCESS(Status))
    {
        Label = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Label) + Length);
        Status = STATUS_NO_MEMORY;
        if (Label)
        {
            Label->VolumeLabelLength = (ULONG)Length;
            RtlCopyMemory(Label->VolumeLabel, lpVolumeName, Length);
            Status = NtSetVolumeInformationFile(Volume, &Io, Label, sizeof(*Label) + (ULONG)Length, FileFsLabelInformation);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Label);
        }
        NtClose(Volume);
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* Callers see the last error of this lookup after a success */
    if (lpRootPathName)
        GetVolumeNameForVolumeMountPointW(lpRootPathName, VolumeName, RTL_NUMBER_OF(VolumeName));
    return TRUE;
}

BOOL
WINAPI
SetVolumeLabelA(
    LPCSTR lpRootPathName,
    LPCSTR lpVolumeName)
{
    PWSTR RootPath = NULL;
    UNICODE_STRING VolumeName = { 0 };
    BOOL Result;

    if (lpRootPathName)
    {
        RootPath = FilenameA2W(lpRootPathName);
        if (!RootPath)
            return FALSE;
    }
    Result = (!lpVolumeName || Basep8BitStringToDynamicUnicodeString(&VolumeName, lpVolumeName)) &&
             SetVolumeLabelW(RootPath, VolumeName.Buffer);
    RtlFreeUnicodeString(&VolumeName);
    RtlFreeHeap(RtlGetProcessHeap(), 0, RootPath);
    return Result;
}

static BOOL
BasepTakeVolume(
    _Inout_ PFIND_VOLUME Find,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size)
{
    PMOUNTMGR_MOUNT_POINT Point;
    UNICODE_STRING Link;

    for (; Find->Next < Find->Points->NumberOfMountPoints; Find->Next++)
    {
        Point = &Find->Points->MountPoints[Find->Next];
        Link.Buffer = (PWSTR)((PUCHAR)Find->Points + Point->SymbolicLinkNameOffset);
        Link.Length = Link.MaximumLength = Point->SymbolicLinkNameLength;
        if (!Point->SymbolicLinkNameOffset || !MOUNTMGR_IS_NT_VOLUME_NAME(&Link))
            continue;

        /* A name that does not fit stays the next one */
        if (!BasepCopyVolumeName(&Link, VolumeName, Size))
            return FALSE;
        Find->Next++;
        return TRUE;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

HANDLE
WINAPI
FindFirstVolumeW(
    LPWSTR lpszVolumeName,
    DWORD cchBufferLength)
{
    MOUNTMGR_MOUNT_POINT Every = { 0 };
    PFIND_VOLUME Find;
    DWORD Error;

    Find = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Find));
    if (!Find)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    }
    Find->Points = BasepQueryMountManager(IOCTL_MOUNTMGR_QUERY_POINTS, &Every, sizeof(Every));
    if (Find->Points && BasepTakeVolume(Find, lpszVolumeName, cchBufferLength))
        return (HANDLE)Find;

    Error = GetLastError();
    FindVolumeClose((HANDLE)Find);
    SetLastError(Error);
    return INVALID_HANDLE_VALUE;
}

BOOL
WINAPI
FindNextVolumeW(
    HANDLE hFindVolume,
    LPWSTR lpszVolumeName,
    DWORD cchBufferLength)
{
    if (!hFindVolume || hFindVolume == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return BasepTakeVolume(hFindVolume, lpszVolumeName, cchBufferLength);
}

BOOL
WINAPI
FindVolumeClose(
    HANDLE hFindVolume)
{
    PFIND_VOLUME Find = hFindVolume;

    if (!hFindVolume || hFindVolume == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Find->Points)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Find->Points);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Find);
    return TRUE;
}

/* The names hold only ASCII characters */
static VOID
BasepNarrowVolumeName(
    _Out_writes_(BASEP_VOLUME_NAME_SIZE) PSTR Ansi,
    _In_reads_(BASEP_VOLUME_NAME_SIZE) PCWSTR Name)
{
    ULONG i;

    for (i = 0; i < BASEP_VOLUME_NAME_SIZE; i++)
        Ansi[i] = (CHAR)Name[i];
}

HANDLE
WINAPI
FindFirstVolumeA(
    LPSTR lpszVolumeName,
    DWORD cchBufferLength)
{
    WCHAR VolumeName[BASEP_VOLUME_NAME_SIZE];
    HANDLE Find;

    Find = FindFirstVolumeW(VolumeName, min(cchBufferLength, RTL_NUMBER_OF(VolumeName)));
    if (Find != INVALID_HANDLE_VALUE)
        BasepNarrowVolumeName(lpszVolumeName, VolumeName);
    return Find;
}

BOOL
WINAPI
FindNextVolumeA(
    HANDLE hFindVolume,
    LPSTR lpszVolumeName,
    DWORD cchBufferLength)
{
    WCHAR VolumeName[BASEP_VOLUME_NAME_SIZE];

    if (!FindNextVolumeW(hFindVolume, VolumeName, min(cchBufferLength, RTL_NUMBER_OF(VolumeName))))
        return FALSE;
    BasepNarrowVolumeName(lpszVolumeName, VolumeName);
    return TRUE;
}

/* Returns the characters up to the end of the given number of components, or 0 */
static ULONG
BasepComponentsLength(
    _In_ PCWSTR Path,
    _In_ ULONG Start,
    _In_ ULONG Components)
{
    ULONG i = Start;

    for (; Components; Components--)
    {
        Start = i;
        while (Path[i] && Path[i] != L'\\')
            i++;
        if (i == Start || !Path[i])
            return 0;
        i++;
    }
    return i;
}

/* Takes a full path that ends in a backslash */
static ULONG
BasepPathRootLength(
    _In_ PCWSTR Path,
    _Out_ PBOOLEAN Unc)
{
    *Unc = FALSE;
    if (Path[0] != L'\\')
        return Path[1] == L':' && Path[2] == L'\\' ? 3 : 0;
    if (Path[1] != L'\\')
        return 0;
    if ((Path[2] != L'?' && Path[2] != L'.') || Path[3] != L'\\')
    {
        *Unc = TRUE;
        return BasepComponentsLength(Path, 2, 2);
    }
    if (!_wcsnicmp(Path + 4, L"UNC\\", 4))
    {
        *Unc = TRUE;
        return BasepComponentsLength(Path, 8, 2);
    }
    return BasepComponentsLength(Path, 4, 1);
}

static BOOL
BasepIsRootThere(
    _In_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING NtPath;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Root;

    if (!RtlDosPathNameToNtPathName_U(Path, &NtPath, NULL, NULL))
        return FALSE;
    InitializeObjectAttributes(&Attributes, &NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Root, FILE_READ_ATTRIBUTES, &Attributes, &Io, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
    RtlFreeUnicodeString(&NtPath);
    if (NT_SUCCESS(Status))
        NtClose(Root);
    return NT_SUCCESS(Status);
}

/* Cuts the path back to the closest mount point or root above it */
static BOOL
BasepCutToVolumePath(
    _Inout_ PWSTR Path,
    _In_ ULONG Length)
{
    WCHAR VolumeName[BASEP_VOLUME_NAME_SIZE];
    ULONG Root;
    BOOLEAN Unc;

    Root = BasepPathRootLength(Path, &Unc);
    if (!Root)
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    ASSERT(Root <= Length);
    for (; !Unc && Length > Root; Length--)
    {
        Path[Length] = UNICODE_NULL;
        if (Path[Length - 1] == L'\\' && GetVolumeNameForVolumeMountPointW(Path, VolumeName, RTL_NUMBER_OF(VolumeName)))
            return TRUE;
    }
    Path[Root] = UNICODE_NULL;
    if (!Unc && GetVolumeNameForVolumeMountPointW(Path, VolumeName, RTL_NUMBER_OF(VolumeName)))
        return TRUE;

    /* A network drive has no volume name, and other devices only have to open */
    if (Root == 3)
        return GetDriveTypeW(Path) == DRIVE_REMOTE;
    SetLastError(ERROR_INVALID_NAME);
    return BasepIsRootThere(Path);
}

BOOL
WINAPI
GetVolumePathNameW(
    LPCWSTR lpszFileName,
    LPWSTR lpszVolumePathName,
    DWORD cchBufferLength)
{
    ULONG Size, Length;
    PWSTR Path;
    BOOL Result;

    if (!lpszFileName || !lpszVolumePathName || !cchBufferLength)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *lpszVolumePathName = UNICODE_NULL;

    Size = RtlGetFullPathName_U(lpszFileName, 0, NULL, NULL);
    if (!Size)
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    Path = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size + sizeof(L"\\"));
    if (!Path)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Length = RtlGetFullPathName_U(lpszFileName, Size, Path, NULL) / sizeof(WCHAR);
    if (!Length || Length * sizeof(WCHAR) >= Size)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    if (Path[Length - 1] != L'\\')
    {
        Path[Length++] = L'\\';
        Path[Length] = UNICODE_NULL;
    }

    Result = BasepCutToVolumePath(Path, Length);
    if (Result)
    {
        /* The backslash at the end is left out when only it does not fit */
        Length = (ULONG)wcslen(Path);
        if (Length == cchBufferLength)
            Length--;
        if (Length < cchBufferLength)
        {
            RtlCopyMemory(lpszVolumePathName, Path, Length * sizeof(WCHAR));
            lpszVolumePathName[Length] = UNICODE_NULL;
        }
        else
        {
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            Result = FALSE;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    return Result;
}

BOOL
WINAPI
GetVolumePathNameA(
    LPCSTR lpszFileName,
    LPSTR lpszVolumePathName,
    DWORD cchBufferLength)
{
    PWSTR FileName;
    UNICODE_STRING Path;
    ANSI_STRING Ansi;
    NTSTATUS Status;
    ULONG Size;
    BOOL Result;

    if (!lpszVolumePathName || !cchBufferLength)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!lpszFileName)
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    FileName = FilenameA2W(lpszFileName);
    if (!FileName)
        return FALSE;

    Size = min(cchBufferLength, UNICODE_STRING_MAX_CHARS);
    Path.Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
    if (!Path.Buffer)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Result = GetVolumePathNameW(FileName, Path.Buffer, Size);
    RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);
    if (Result)
    {
        RtlInitUnicodeString(&Path, Path.Buffer);
        Ansi.Buffer = lpszVolumePathName;
        Ansi.Length = 0;
        Ansi.MaximumLength = (USHORT)Size;
        if (RtlUnicodeStringToAnsiSize(&Path) > cchBufferLength)
            Status = STATUS_NAME_TOO_LONG;
        else
            Status = RtlUnicodeStringToAnsiString(&Ansi, &Path, FALSE);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            Result = FALSE;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path.Buffer);
    return Result;
}

static VOID
BasepPutPathCharacter(
    _Out_writes_(Size) PWSTR Buffer,
    _In_ ULONG Size,
    _Inout_ PULONG Used,
    _In_ WCHAR Character)
{
    if (*Used < Size)
        Buffer[*Used] = Character;
    ++*Used;
}

BOOL
WINAPI
GetVolumePathNamesForVolumeNameW(
    LPCWSTR lpszVolumeName,
    LPWCH lpszVolumePathNames,
    DWORD cchBufferLength,
    PDWORD lpcchReturnLength)
{
    union
    {
        MOUNTMGR_TARGET_NAME Target;
        WCHAR Text[sizeof(MOUNTMGR_TARGET_NAME) + BASEP_VOLUME_NAME_SIZE];
    } Input;
    PMOUNTMGR_VOLUME_PATHS Paths;
    ULONG Used = 0, Extra = 0;
    UNICODE_STRING Name;
    PCWSTR Path;

    RtlInitUnicodeString(&Name, lpszVolumeName);
    if (lpszVolumeName && (!Name.Length || Name.Buffer[Name.Length / sizeof(WCHAR) - 1] != L'\\'))
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    if (!lpszVolumeName || (cchBufferLength && !lpszVolumePathNames) || !MOUNTMGR_IS_DOS_VOLUME_NAME_WB(&Name))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Input.Target.DeviceNameLength = Name.Length - sizeof(WCHAR);
    RtlCopyMemory(Input.Target.DeviceName, Name.Buffer, Input.Target.DeviceNameLength);
    Input.Target.DeviceName[1] = L'?';
    Paths = BasepQueryMountManager(IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATHS, &Input,
                                   FIELD_OFFSET(MOUNTMGR_TARGET_NAME, DeviceName) + Input.Target.DeviceNameLength);
    if (!Paths)
        return FALSE;

    for (Path = Paths->MultiSz; *Path; Path++)
    {
        for (; *Path; Path++)
            BasepPutPathCharacter(lpszVolumePathNames, cchBufferLength, &Used, *Path);
        if (Path[-1] != L'\\')
            BasepPutPathCharacter(lpszVolumePathNames, cchBufferLength, &Used, L'\\');

        /* A path that ends right at the end of the buffer asks for one more character */
        if (Used == cchBufferLength)
            Extra++;
        BasepPutPathCharacter(lpszVolumePathNames, cchBufferLength, &Used, UNICODE_NULL);
    }
    BasepPutPathCharacter(lpszVolumePathNames, cchBufferLength, &Used, UNICODE_NULL);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Paths);

    if (lpcchReturnLength)
        *lpcchReturnLength = Used + Extra;
    if (Used <= cchBufferLength)
        return TRUE;
    SetLastError(ERROR_MORE_DATA);
    return FALSE;
}

BOOL
WINAPI
GetVolumePathNamesForVolumeNameA(
    LPCSTR lpszVolumeName,
    LPCH lpszVolumePathNames,
    DWORD cchBufferLength,
    PDWORD lpcchReturnLength)
{
    DWORD Needed = 0, Error;
    PWSTR VolumeName, Names = NULL;
    ULONG Length = 0;
    BOOL Result;

    VolumeName = FilenameA2W(lpszVolumeName);
    if (!VolumeName)
        return FALSE;
    if (cchBufferLength && lpszVolumePathNames)
    {
        Names = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)cchBufferLength * sizeof(WCHAR));
        if (!Names)
        {
            RtlFreeHeap(RtlGetProcessHeap(), 0, VolumeName);
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }

    Result = GetVolumePathNamesForVolumeNameW(VolumeName, Names, cchBufferLength, &Needed);
    Error = GetLastError();
    if (Result || Error == ERROR_MORE_DATA)
    {
        /* There is always a NUL of its own behind the converted names */
        if (Names)
        {
            RtlUnicodeToMultiByteN(lpszVolumePathNames, cchBufferLength - 1, &Length, Names,
                                   min(Needed, cchBufferLength) * sizeof(WCHAR));
            lpszVolumePathNames[Length] = ANSI_NULL;
        }
        if (lpcchReturnLength)
            *lpcchReturnLength = Result ? Length : Needed * sizeof(WCHAR);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Names);
    RtlFreeHeap(RtlGetProcessHeap(), 0, VolumeName);
    SetLastError(Error);
    return Result;
}
