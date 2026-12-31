/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     File positioning, size, attributes, identity and timestamps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

C_ASSERT(sizeof(FILETIME) == sizeof(LARGE_INTEGER));

static BOOL
BasepMetadataResult(NTSTATUS Status)
{
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
FlushFileBuffers(HANDLE File)
{
    IO_STATUS_BLOCK Io;

    return BasepMetadataResult(NtFlushBuffersFile(TranslateStdHandle(File), &Io));
}

DWORD
WINAPI
GetFileType(HANDLE File)
{
    FILE_FS_DEVICE_INFORMATION Device;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(TranslateStdHandle(File),
                                          &Io,
                                          &Device,
                                          sizeof(Device),
                                          FileFsDeviceInformation);
    if (!BasepMetadataResult(Status))
        return FILE_TYPE_UNKNOWN;

    switch (Device.DeviceType)
    {
        case FILE_DEVICE_CD_ROM:
        case FILE_DEVICE_CD_ROM_FILE_SYSTEM:
        case FILE_DEVICE_DISK:
        case FILE_DEVICE_DISK_FILE_SYSTEM:
        case FILE_DEVICE_NETWORK_FILE_SYSTEM:
        case FILE_DEVICE_VIRTUAL_DISK:
            return FILE_TYPE_DISK;

        case FILE_DEVICE_CONSOLE:
        case FILE_DEVICE_KEYBOARD:
        case FILE_DEVICE_NULL:
        case FILE_DEVICE_PARALLEL_PORT:
        case FILE_DEVICE_PRINTER:
        case FILE_DEVICE_SCREEN:
        case FILE_DEVICE_SERIAL_PORT:
            return FILE_TYPE_CHAR;

        case FILE_DEVICE_NAMED_PIPE:
            return FILE_TYPE_PIPE;

        default:
            SetLastError(ERROR_SUCCESS);
            return FILE_TYPE_UNKNOWN;
    }
}

static NTSTATUS
BasepFilePosition(HANDLE File, PLARGE_INTEGER Position)
{
    FILE_POSITION_INFORMATION Info;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtQueryInformationFile(File, &Io, &Info, sizeof(Info), FilePositionInformation);
    if (NT_SUCCESS(Status))
        *Position = Info.CurrentByteOffset;
    return Status;
}

static NTSTATUS
BasepFileLength(HANDLE File, PLARGE_INTEGER Length)
{
    FILE_STANDARD_INFORMATION Info;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtQueryInformationFile(File, &Io, &Info, sizeof(Info), FileStandardInformation);
    if (NT_SUCCESS(Status))
        *Length = Info.EndOfFile;
    return Status;
}

static BOOL
BasepSeekFile(HANDLE File, LARGE_INTEGER Delta, DWORD Method, BOOL Narrow, PLARGE_INTEGER Result)
{
    FILE_POSITION_INFORMATION Position;
    IO_STATUS_BLOCK Io;
    LARGE_INTEGER Origin;
    NTSTATUS Status;
    ULONGLONG Offset;

    switch (Method)
    {
        case FILE_BEGIN:
            Origin.QuadPart = 0;
            break;
        case FILE_CURRENT:
            if (!BasepMetadataResult(BasepFilePosition(File, &Origin)))
                return FALSE;
            break;
        case FILE_END:
            if (!BasepMetadataResult(BasepFileLength(File, &Origin)))
                return FALSE;
            break;
        default:
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }

    /* Both a backwards seek past byte zero and an addition past the
     * largest positive file offset set the sign bit of this sum. */
    Offset = (ULONGLONG)Origin.QuadPart + (ULONGLONG)Delta.QuadPart;
    if (Offset > MAXLONGLONG)
    {
        SetLastError(ERROR_NEGATIVE_SEEK);
        return FALSE;
    }
    if (Narrow && Offset > MAXDWORD)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Position.CurrentByteOffset.QuadPart = (LONGLONG)Offset;
    Status = NtSetInformationFile(File, &Io, &Position, sizeof(Position), FilePositionInformation);
    if (!BasepMetadataResult(Status))
    {
        Result->QuadPart = -1;
        return FALSE;
    }
    ASSERT(!Narrow || Position.CurrentByteOffset.HighPart == 0);
    *Result = Position.CurrentByteOffset;
    return TRUE;
}

BOOL
WINAPI
SetFilePointerEx(HANDLE File, LARGE_INTEGER Delta, PLARGE_INTEGER Result, DWORD Method)
{
    LARGE_INTEGER Position;

    if (!BasepSeekFile(File, Delta, Method, FALSE, &Position))
        return FALSE;
    if (Result)
        *Result = Position;
    return TRUE;
}

DWORD
WINAPI
SetFilePointer(HANDLE File, LONG Low, PLONG High, DWORD Method)
{
    LARGE_INTEGER Delta, Result;
    BOOL Succeeded;

    Delta.QuadPart = Low;
    if (High)
        Delta.HighPart = *High;
    Result = Delta;
    Succeeded = BasepSeekFile(File, Delta, Method, High == NULL, &Result);
    if (High)
        *High = Result.HighPart;
    if (!Succeeded)
        return INVALID_SET_FILE_POINTER;

    if (Result.LowPart == INVALID_SET_FILE_POINTER)
        SetLastError(ERROR_SUCCESS);
    return Result.LowPart;
}

BOOL
WINAPI
SetEndOfFile(HANDLE File)
{
    FILE_END_OF_FILE_INFORMATION End;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = BasepFilePosition(File, &End.EndOfFile);
    if (NT_SUCCESS(Status))
        Status = NtSetInformationFile(File, &Io, &End, sizeof(End), FileEndOfFileInformation);
    return BasepMetadataResult(Status);
}

BOOL
WINAPI
SetFileValidData(HANDLE File, LONGLONG Length)
{
    FILE_VALID_DATA_LENGTH_INFORMATION Info;
    IO_STATUS_BLOCK Io;

    Info.ValidDataLength.QuadPart = Length;
    return BasepMetadataResult(NtSetInformationFile(File, &Io, &Info, sizeof(Info), FileValidDataLengthInformation));
}

BOOL
WINAPI
GetFileSizeEx(HANDLE File, PLARGE_INTEGER Size)
{
    return BasepMetadataResult(BasepFileLength(File, Size));
}

static DWORD
BasepSplitFileSize(NTSTATUS Status, const LARGE_INTEGER *Size, PDWORD High)
{
    if (!BasepMetadataResult(Status))
        return INVALID_FILE_SIZE;
    if (High)
        *High = Size->HighPart;
    if (Size->LowPart == INVALID_FILE_SIZE)
        SetLastError(ERROR_SUCCESS);
    return Size->LowPart;
}

DWORD
WINAPI
GetFileSize(HANDLE File, PDWORD High)
{
    LARGE_INTEGER Size;
    NTSTATUS Status;

    Status = BasepFileLength(File, &Size);
    return BasepSplitFileSize(Status, &Size, High);
}

static NTSTATUS
BasepOpenForMetadata(PCWSTR Name, ACCESS_MASK Access, ULONG Options, PHANDLE File)
{
    OBJECT_ATTRIBUTES Object;
    IO_STATUS_BLOCK Io;
    UNICODE_STRING Path;
    NTSTATUS Status;

    if (!Name || !*Name)
        return STATUS_OBJECT_PATH_NOT_FOUND;
    Status = RtlDosPathNameToNtPathName_U_WithStatus(Name, &Path, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&Object, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(File,
                        Access,
                        &Object,
                        &Io,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN_FOR_BACKUP_INTENT | Options);
    RtlFreeUnicodeString(&Path);
    return Status;
}

DWORD
WINAPI
GetCompressedFileSizeW(LPCWSTR Name, PDWORD High)
{
    HANDLE File;
    FILE_COMPRESSION_INFORMATION Compression;
    LARGE_INTEGER Size;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = BasepOpenForMetadata(Name, FILE_READ_ATTRIBUTES, 0, &File);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryInformationFile(File, &Io, &Compression, sizeof(Compression), FileCompressionInformation);
        if (NT_SUCCESS(Status))
            Size = Compression.CompressedFileSize;
        else if (Status == STATUS_INVALID_INFO_CLASS || Status == STATUS_NOT_SUPPORTED ||
                 Status == STATUS_INVALID_PARAMETER || Status == STATUS_INVALID_DEVICE_REQUEST)
            Status = BasepFileLength(File, &Size);
        NtClose(File);
    }
    return BasepSplitFileSize(Status, &Size, High);
}

DWORD
WINAPI
GetCompressedFileSizeA(LPCSTR Name, PDWORD High)
{
    UNICODE_STRING Path;
    DWORD Result;

    if (!Basep8BitStringToDynamicUnicodeString(&Path, Name))
        return INVALID_FILE_SIZE;
    Result = GetCompressedFileSizeW(Path.Buffer, High);
    RtlFreeUnicodeString(&Path);
    return Result;
}

static VOID
BasepStoreTime(PFILETIME Output, LARGE_INTEGER Value)
{
    if (Output)
    {
        Output->dwLowDateTime = Value.LowPart;
        Output->dwHighDateTime = Value.HighPart;
    }
}

static NTSTATUS
BasepBasicInfo(HANDLE File, PFILE_BASIC_INFORMATION Info)
{
    IO_STATUS_BLOCK Io;

    return NtQueryInformationFile(File, &Io, Info, sizeof(*Info), FileBasicInformation);
}

BOOL
WINAPI
GetFileTime(HANDLE File, LPFILETIME Created, LPFILETIME Accessed, LPFILETIME Written)
{
    FILE_BASIC_INFORMATION Info;

    if (!BasepMetadataResult(BasepBasicInfo(File, &Info)))
        return FALSE;
    BasepStoreTime(Created, Info.CreationTime);
    BasepStoreTime(Accessed, Info.LastAccessTime);
    BasepStoreTime(Written, Info.LastWriteTime);
    return TRUE;
}

BOOL
WINAPI
SetFileTime(HANDLE File, const FILETIME *Created, const FILETIME *Accessed, const FILETIME *Written)
{
    FILE_BASIC_INFORMATION Info = {0};
    IO_STATUS_BLOCK Io;

    /* FILETIME accepts four-byte alignment. Preserve the special bit patterns
     * used to suppress automatic timestamp updates on this handle. */
    if (Created)
        RtlCopyMemory(&Info.CreationTime, Created, sizeof(*Created));
    if (Accessed)
        RtlCopyMemory(&Info.LastAccessTime, Accessed, sizeof(*Accessed));
    if (Written)
        RtlCopyMemory(&Info.LastWriteTime, Written, sizeof(*Written));
    return BasepMetadataResult(NtSetInformationFile(File, &Io, &Info, sizeof(Info), FileBasicInformation));
}

BOOL
WINAPI
GetFileInformationByHandle(HANDLE File, LPBY_HANDLE_FILE_INFORMATION Result)
{
    FILE_BASIC_INFORMATION Basic;
    FILE_INTERNAL_INFORMATION Internal;
    FILE_STANDARD_INFORMATION Standard;
    FILE_FS_VOLUME_INFORMATION Volume;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    /* The serial number precedes the optional label. A truncated label
     * still gives us the complete fixed portion of FileFsVolumeInformation. */
    Status = NtQueryVolumeInformationFile(File, &Io, &Volume, sizeof(Volume), FileFsVolumeInformation);
    if (Status != STATUS_BUFFER_OVERFLOW && !BasepMetadataResult(Status))
        return FALSE;
    Status = BasepBasicInfo(File, &Basic);
    if (NT_SUCCESS(Status))
        Status = NtQueryInformationFile(File, &Io, &Standard, sizeof(Standard), FileStandardInformation);
    if (NT_SUCCESS(Status))
        Status = NtQueryInformationFile(File, &Io, &Internal, sizeof(Internal), FileInternalInformation);
    if (!BasepMetadataResult(Status))
        return FALSE;

    Result->dwFileAttributes = Basic.FileAttributes;
    BasepStoreTime(&Result->ftCreationTime, Basic.CreationTime);
    BasepStoreTime(&Result->ftLastAccessTime, Basic.LastAccessTime);
    BasepStoreTime(&Result->ftLastWriteTime, Basic.LastWriteTime);
    Result->dwVolumeSerialNumber = Volume.VolumeSerialNumber;
    Result->nFileSizeHigh = Standard.EndOfFile.HighPart;
    Result->nFileSizeLow = Standard.EndOfFile.LowPart;
    Result->nNumberOfLinks = Standard.NumberOfLinks;
    Result->nFileIndexHigh = Internal.IndexNumber.HighPart;
    Result->nFileIndexLow = Internal.IndexNumber.LowPart;
    return TRUE;
}

static NTSTATUS
BasepPathInfo(LPCWSTR Name, PFILE_NETWORK_OPEN_INFORMATION Info)
{
    UNICODE_STRING Path;
    OBJECT_ATTRIBUTES Object;
    NTSTATUS Status;

    if (!Name || !*Name)
        return STATUS_OBJECT_PATH_NOT_FOUND;
    Status = RtlDosPathNameToNtPathName_U_WithStatus(Name, &Path, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&Object, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtQueryFullAttributesFile(&Object, Info);
    RtlFreeUnicodeString(&Path);
    return Status;
}

BOOL
WINAPI
GetFileAttributesExW(LPCWSTR Name, GET_FILEEX_INFO_LEVELS Level, PVOID Output)
{
    FILE_NETWORK_OPEN_INFORMATION Info;
    WIN32_FILE_ATTRIBUTE_DATA *Data = Output;

    if (Level != GetFileExInfoStandard)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!BasepMetadataResult(BasepPathInfo(Name, &Info)))
        return FALSE;
    Data->dwFileAttributes = Info.FileAttributes;
    BasepStoreTime(&Data->ftCreationTime, Info.CreationTime);
    BasepStoreTime(&Data->ftLastAccessTime, Info.LastAccessTime);
    BasepStoreTime(&Data->ftLastWriteTime, Info.LastWriteTime);
    Data->nFileSizeLow = Info.EndOfFile.LowPart;
    Data->nFileSizeHigh = Info.EndOfFile.HighPart;
    return TRUE;
}

BOOL
WINAPI
GetFileAttributesExA(LPCSTR Name, GET_FILEEX_INFO_LEVELS Level, PVOID Output)
{
    UNICODE_STRING Path;
    BOOL Result;

    if (!Basep8BitStringToDynamicUnicodeString(&Path, Name))
        return FALSE;
    Result = GetFileAttributesExW(Path.Buffer, Level, Output);
    RtlFreeUnicodeString(&Path);
    return Result;
}

DWORD
WINAPI
GetFileAttributesW(LPCWSTR Name)
{
    FILE_NETWORK_OPEN_INFORMATION Info;
    NTSTATUS Status;

    Status = BasepPathInfo(Name, &Info);
    if (NT_SUCCESS(Status))
        return Info.FileAttributes;
    /* Only the simple query synthesizes attributes for DOS device names. */
    if (Name && RtlIsDosDeviceName_U(Name))
        return FILE_ATTRIBUTE_ARCHIVE;
    BaseSetLastNTError(Status);
    return INVALID_FILE_ATTRIBUTES;
}

DWORD
WINAPI
GetFileAttributesA(LPCSTR Name)
{
    UNICODE_STRING Path;
    DWORD Result;

    if (!Basep8BitStringToDynamicUnicodeString(&Path, Name))
        return INVALID_FILE_ATTRIBUTES;
    Result = GetFileAttributesW(Path.Buffer);
    RtlFreeUnicodeString(&Path);
    return Result;
}

BOOL
WINAPI
GetFileAttributesByHandle(HANDLE File, PDWORD Attributes, DWORD Flags)
{
    FILE_BASIC_INFORMATION Info;

    if (Flags)
        return BasepMetadataResult(STATUS_INVALID_PARAMETER);
    if (!BasepMetadataResult(BasepBasicInfo(File, &Info)))
        return FALSE;
    *Attributes = Info.FileAttributes;
    return TRUE;
}

BOOL
WINAPI
SetFileAttributesByHandle(HANDLE File, DWORD Attributes, DWORD Flags)
{
    FILE_BASIC_INFORMATION Info = {0};
    IO_STATUS_BLOCK Io;

    if (Flags)
        return BasepMetadataResult(STATUS_INVALID_PARAMETER);
    Info.FileAttributes = Attributes & FILE_ATTRIBUTE_VALID_SET_FLAGS;
    if (!Info.FileAttributes)
        Info.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return BasepMetadataResult(NtSetInformationFile(File, &Io, &Info, sizeof(Info), FileBasicInformation));
}

BOOL
WINAPI
SetFileAttributesW(LPCWSTR Name, DWORD Attributes)
{
    HANDLE File;
    NTSTATUS Status;
    BOOL Result;

    Status = BasepOpenForMetadata(Name, FILE_WRITE_ATTRIBUTES, FILE_OPEN_REPARSE_POINT, &File);
    if (!BasepMetadataResult(Status))
        return FALSE;
    Result = SetFileAttributesByHandle(File, Attributes, 0);
    NtClose(File);
    return Result;
}

BOOL
WINAPI
SetFileAttributesA(LPCSTR Name, DWORD Attributes)
{
    UNICODE_STRING Path;
    BOOL Result;

    if (!Basep8BitStringToDynamicUnicodeString(&Path, Name))
        return FALSE;
    Result = SetFileAttributesW(Path.Buffer, Attributes);
    RtlFreeUnicodeString(&Path);
    return Result;
}
