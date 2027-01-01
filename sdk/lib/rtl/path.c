/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Path names and the current directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define MAX_NAME_BYTES      (UNICODE_STRING_MAX_BYTES - sizeof(WCHAR))
#define MAX_PATH_BYTES      (MAX_PATH * sizeof(WCHAR))
#define MAX_CURRENT_BYTES   (UNICODE_STRING_MAX_BYTES - 3 * sizeof(WCHAR))
#define NT_PREFIX_CHARS     4
#define SEARCH_ISOLATION            0x1
#define SEARCH_NOT_DOT_RELATIVE     0x2
#define SEARCH_ALWAYS_EXTENSION     0x4
#define SEARCH_FLAGS                (SEARCH_ISOLATION | SEARCH_NOT_DOT_RELATIVE | SEARCH_ALWAYS_EXTENSION)

static const WCHAR RtlpNtPrefix[] = L"\\??\\";
static const WCHAR RtlpNtUncPrefix[] = L"\\??\\UNC\\";

/* compat/amd64/msys2.S refers to this by name */
PRTLP_CURDIR_REF RtlpCurDirRef;

/* The caller holds the PEB lock. Windows keeps its own copy of the path and ignores changes of the PEB */
static
PUNICODE_STRING
RtlpGetCurrentPath(VOID)
{
    return RtlpCurDirRef ? &RtlpCurDirRef->Path : &NtCurrentPeb()->ProcessParameters->CurrentDirectory.DosPath;
}

static
BOOLEAN
RtlpIsSeparator(
    _In_ WCHAR Char)
{
    return Char == L'\\' || Char == L'/';
}

static
BOOLEAN
RtlpIsRawNtPrefix(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length)
{
    if (Length < NT_PREFIX_CHARS || Name[0] != L'\\' || Name[2] != L'?' || Name[3] != L'\\')
        return FALSE;
    return Name[1] == L'\\' || (Name[1] == L'?' && Length > NT_PREFIX_CHARS);
}

static
ULONG
RtlpFileNameOffset(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length)
{
    while (Length && !RtlpIsSeparator(Name[Length - 1]))
        Length--;
    return Length;
}

static
BOOLEAN
RtlpHasExtension(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length)
{
    while (Length && !RtlpIsSeparator(Name[Length - 1]))
    {
        if (Name[--Length] == L'.')
            return TRUE;
    }
    return FALSE;
}

/* PATH TYPES ****************************************************************/

RTL_PATH_TYPE
NTAPI
RtlDetermineDosPathNameType_Ustr(
    _In_ PCUNICODE_STRING PathString)
{
    PCWSTR Path = PathString->Buffer;
    ULONG Length = PathString->Length / sizeof(WCHAR);

    if (Length >= 1 && RtlpIsSeparator(Path[0]))
    {
        if (Length < 2 || !RtlpIsSeparator(Path[1]))
            return RtlPathTypeRooted;
        if (Length < 3 || (Path[2] != L'.' && Path[2] != L'?'))
            return RtlPathTypeUncAbsolute;
        if (Length == 3)
            return RtlPathTypeRootLocalDevice;
        return RtlpIsSeparator(Path[3]) ? RtlPathTypeLocalDevice : RtlPathTypeUncAbsolute;
    }

    if (Length < 2 || Path[1] != L':')
        return RtlPathTypeRelative;
    return Length >= 3 && RtlpIsSeparator(Path[2]) ? RtlPathTypeDriveAbsolute : RtlPathTypeDriveRelative;
}

RTL_PATH_TYPE
NTAPI
RtlDetermineDosPathNameType_U(
    _In_ PCWSTR Path)
{
    UNICODE_STRING PathString;
    ULONG Length = 0;

    while (Length < NT_PREFIX_CHARS && Path[Length])
        Length++;
    PathString.Buffer = (PWSTR)Path;
    PathString.Length = PathString.MaximumLength = (USHORT)(Length * sizeof(WCHAR));
    return RtlDetermineDosPathNameType_Ustr(&PathString);
}

static
BOOLEAN
RtlpIsDeviceBaseName(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length,
    _In_ BOOLEAN InDirectory)
{
    static const UNICODE_STRING Fixed[] =
    {
        RTL_CONSTANT_STRING(L"NUL"),
        RTL_CONSTANT_STRING(L"CON"),
        RTL_CONSTANT_STRING(L"PRN"),
        RTL_CONSTANT_STRING(L"AUX"),
        RTL_CONSTANT_STRING(L"CONIN$"),
        RTL_CONSTANT_STRING(L"CONOUT$"),
    };
    static const UNICODE_STRING Numbered[] = { RTL_CONSTANT_STRING(L"COM"), RTL_CONSTANT_STRING(L"LPT") };
    UNICODE_STRING String;
    WCHAR Digit;
    ULONG i;

    if (Length < 3 || Length > 7)
        return FALSE;
    String.Buffer = (PWSTR)Name;
    String.Length = String.MaximumLength = (USHORT)(Length * sizeof(WCHAR));
    /* In a directory only NUL is a device, the first of the table */
    for (i = 0; i < (InDirectory ? 1 : RTL_NUMBER_OF(Fixed)); i++)
    {
        if (RtlEqualUnicodeString(&String, &Fixed[i], TRUE))
            return TRUE;
    }

    if (InDirectory || Length != 4)
        return FALSE;
    Digit = Name[3];
    if (!(Digit >= L'1' && Digit <= L'9') && Digit != 0xB9 && Digit != 0xB2 && Digit != 0xB3)
        return FALSE;
    String.Length = 3 * sizeof(WCHAR);
    return RtlEqualUnicodeString(&String, &Numbered[0], TRUE) || RtlEqualUnicodeString(&String, &Numbered[1], TRUE);
}

ULONG
NTAPI
RtlIsDosDeviceName_Ustr(
    _In_ PCUNICODE_STRING Name)
{
    PCWSTR Path = Name->Buffer;
    ULONG Length = Name->Length / sizeof(WCHAR), Start;

    switch (RtlDetermineDosPathNameType_Ustr(Name))
    {
        case RtlPathTypeUnknown:
        case RtlPathTypeUncAbsolute:
        case RtlPathTypeLocalDevice:
        case RtlPathTypeRootLocalDevice:
            return 0;
        default:
            break;
    }

    if (Length && Path[Length - 1] == L':')
        Length--;
    while (Length && (Path[Length - 1] == L' ' || Path[Length - 1] == L'.'))
        Length--;
    if (Length && Path[Length - 1] == L':')
        Length--;
    Start = RtlpFileNameOffset(Path, Length);
    if (Start < 2 && Length > 2 && Path[1] == L':')
        Start = 2;

    if (!RtlpIsDeviceBaseName(Path + Start, Length - Start, Start != 0))
        return 0;
    return MAKELONG((Length - Start) * sizeof(WCHAR), Start * sizeof(WCHAR));
}

ULONG
NTAPI
RtlIsDosDeviceName_U(
    _In_ PCWSTR Name)
{
    UNICODE_STRING NameString;

    if (!NT_SUCCESS(RtlInitUnicodeStringEx(&NameString, Name)))
        return 0;
    return RtlIsDosDeviceName_Ustr(&NameString);
}

ULONG
NTAPI
RtlGetLongestNtPathLength(VOID)
{
    return MAX_PATH + RTL_NUMBER_OF(RtlpNtUncPrefix);
}

BOOLEAN
NTAPI
RtlAreLongPathsEnabled(VOID)
{
    return NtCurrentPeb()->IsLongPathAwareProcess;
}

/* FULL PATH NAMES ***********************************************************/

static
ULONG
RtlpUncRootLength(
    _In_reads_(Length) PCWSTR Path,
    _In_ ULONG Length)
{
    ULONG Index = 2, Parts;

    for (Parts = 0; Parts < 2; Parts++)
    {
        while (Index < Length && !RtlpIsSeparator(Path[Index]))
            Index++;
        if (Parts == 0 && Index < Length)
            Index++;
    }
    return Index;
}

/* Adds the parts of Tail to Path, whose first Root characters stay */
static
ULONG
RtlpAppendPathParts(
    _Inout_ PWSTR Path,
    _In_ ULONG Root,
    _In_ ULONG Length,
    _In_reads_(TailLength) PCWSTR Tail,
    _In_ ULONG TailLength)
{
    ULONG Index = 0, End, Count;
    BOOLEAN DropSeparator = !TailLength;

    while (Index < TailLength)
    {
        if (RtlpIsSeparator(Tail[Index]))
        {
            if (!Length || Path[Length - 1] != L'\\')
                Path[Length++] = L'\\';
            DropSeparator = FALSE;
            Index++;
            continue;
        }

        for (End = Index; End < TailLength && !RtlpIsSeparator(Tail[End]); End++);
        Count = End - Index;
        DropSeparator = FALSE;
        if (Count == 1 && Tail[Index] == L'.')
        {
            DropSeparator = TRUE;
        }
        else if (Count == 2 && Tail[Index] == L'.' && Tail[Index + 1] == L'.')
        {
            if (Length > Root && Path[Length - 1] == L'\\')
                Length--;
            while (Length > Root && Path[Length - 1] != L'\\')
                Length--;
            if (Length > Root)
                Length--;
            DropSeparator = TRUE;
        }
        else
        {
            if (End < TailLength && Tail[End - 1] == L'.' && Count > 1 && Tail[End - 2] != L'.')
                Count--;
            RtlMoveMemory(Path + Length, Tail + Index, Count * sizeof(WCHAR));
            Length += Count;
        }
        Index = End;
    }

    if (DropSeparator && Length > Root && Path[Length - 1] == L'\\')
        Length--;
    while (Length && (Path[Length - 1] == L' ' || Path[Length - 1] == L'.'))
        Length--;
    return Length;
}

static
BOOLEAN
RtlpIsDirectory(
    _In_ PCWSTR Name)
{
    FILE_BASIC_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING NtName;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(Name, &NtName, NULL, NULL))
        return FALSE;
    InitializeObjectAttributes(&ObjectAttributes, &NtName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtQueryAttributesFile(&ObjectAttributes, &Information);
    RtlFreeUnicodeString(&NtName);
    return NT_SUCCESS(Status) && (Information.FileAttributes & FILE_ATTRIBUTE_DIRECTORY);
}

/* Gives the directory that a drive has in the environment, or its root */
static
NTSTATUS
RtlpGetDriveDirectory(
    _In_ WCHAR Drive,
    _Out_ PUNICODE_STRING Directory)
{
    WCHAR VariableBuffer[] = { L'=', Drive, L':', UNICODE_NULL };
    UNICODE_STRING Variable;
    NTSTATUS Status;

    RtlInitUnicodeString(&Variable, VariableBuffer);
    Directory->Length = 0;
    Directory->MaximumLength = MAX_PATH_BYTES;
    Directory->Buffer = RtlpAllocateStringMemory(Directory->MaximumLength, TAG_USTR);
    if (!Directory->Buffer)
        return STATUS_NO_MEMORY;

    Status = RtlQueryEnvironmentVariable_U(NULL, &Variable, Directory);
    if (NT_SUCCESS(Status) && Directory->Length + sizeof(UNICODE_NULL) <= Directory->MaximumLength)
    {
        Directory->Buffer[Directory->Length / sizeof(WCHAR)] = UNICODE_NULL;
        if (RtlDetermineDosPathNameType_Ustr(Directory) == RtlPathTypeDriveAbsolute && RtlpIsDirectory(Directory->Buffer))
            return STATUS_SUCCESS;
    }

    Directory->Buffer[0] = RtlUpcaseUnicodeChar(Drive);
    Directory->Buffer[1] = L':';
    Directory->Buffer[2] = L'\\';
    Directory->Length = 3 * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static
BOOLEAN
RtlpDeviceDirectoryExists(
    _In_ PCUNICODE_STRING FileName,
    _In_ ULONG DirectoryBytes)
{
    PWSTR Directory;
    BOOLEAN Exists;
    ULONG Index;

    while (DirectoryBytes && RtlpIsSeparator(FileName->Buffer[DirectoryBytes / sizeof(WCHAR) - 1]) &&
           !(DirectoryBytes == 3 * sizeof(WCHAR) && FileName->Buffer[1] == L':'))
    {
        DirectoryBytes -= sizeof(WCHAR);
    }
    if (!DirectoryBytes)
        return RtlpIsDirectory(L"\\");
    for (Index = 0; Index < DirectoryBytes / sizeof(WCHAR) && FileName->Buffer[Index] == L' '; Index++);
    if (Index == DirectoryBytes / sizeof(WCHAR))
        return RtlpIsDirectory(L".");

    Directory = RtlpAllocateStringMemory(DirectoryBytes + sizeof(UNICODE_NULL), TAG_USTR);
    if (!Directory)
        return FALSE;
    RtlCopyMemory(Directory, FileName->Buffer, DirectoryBytes);
    Directory[DirectoryBytes / sizeof(WCHAR)] = UNICODE_NULL;
    Exists = RtlpIsDirectory(Directory);
    RtlpFreeStringMemory(Directory, TAG_USTR);
    return Exists;
}

/* Returns the bytes of the full path, or the bytes with the terminator that Buffer needs, or 0 for a wrong name */
static
ULONG
RtlpGetFullPathNameString(
    _In_ PCUNICODE_STRING FileName,
    _In_ ULONG Size,
    _Out_writes_bytes_opt_(Size) PWSTR Buffer,
    _Out_opt_ PWSTR *FilePart,
    _Out_opt_ PBOOLEAN NameInvalid,
    _Out_ RTL_PATH_TYPE *PathType)
{
    PCWSTR Name = FileName->Buffer, Prefix = NULL;
    ULONG NameLength = FileName->Length / sizeof(WCHAR), PrefixLength = 0, Skip = 0, Root = 0, Length, Device, Needed, Index;
    UNICODE_STRING DriveDirectory = { 0 };
    PUNICODE_STRING Current;
    WCHAR PrefixBuffer[4];
    BOOLEAN Locked = FALSE;

    if (FilePart)
        *FilePart = NULL;
    if (NameInvalid)
        *NameInvalid = FALSE;
    *PathType = RtlPathTypeUnknown;

    for (Index = NameLength; Index && Name[Index - 1] == L' '; Index--);
    if (!Index)
        return 0;
    ASSERT(Size == 0 || (ULONG_PTR)Name + FileName->Length <= (ULONG_PTR)Buffer ||
           (ULONG_PTR)Buffer + Size <= (ULONG_PTR)Name);
    /* Callers pass sizes that are too large, so no more than this is ever touched */
    Size = min(Size, MAXUSHORT);
    RtlZeroMemory(Buffer, Size);

    Device = RtlIsDosDeviceName_Ustr(FileName);
    if (Device)
    {
        if (NameInvalid && HIWORD(Device) && !RtlpDeviceDirectoryExists(FileName, HIWORD(Device)))
        {
            *NameInvalid = TRUE;
            return 0;
        }
        Needed = NT_PREFIX_CHARS * sizeof(WCHAR) + LOWORD(Device);
        if (Needed + sizeof(UNICODE_NULL) > Size)
            return Needed + sizeof(UNICODE_NULL);
        RtlCopyMemory(Buffer, L"\\\\.\\", NT_PREFIX_CHARS * sizeof(WCHAR));
        RtlCopyMemory(Buffer + NT_PREFIX_CHARS, Name + HIWORD(Device) / sizeof(WCHAR), LOWORD(Device));
        Buffer[Needed / sizeof(WCHAR)] = UNICODE_NULL;
        return Needed;
    }

    *PathType = RtlDetermineDosPathNameType_Ustr(FileName);
    switch (*PathType)
    {
        case RtlPathTypeUncAbsolute:
            Root = Skip = PrefixLength = RtlpUncRootLength(Name, NameLength);
            Prefix = Name;
            break;

        case RtlPathTypeLocalDevice:
            Root = Skip = PrefixLength = NT_PREFIX_CHARS;
            Prefix = Name;
            break;

        case RtlPathTypeRootLocalDevice:
            RtlCopyMemory(PrefixBuffer, L"\\\\.\\", sizeof(PrefixBuffer));
            PrefixBuffer[2] = Name[2];
            Prefix = PrefixBuffer;
            Root = PrefixLength = NT_PREFIX_CHARS;
            Skip = 3;
            break;

        case RtlPathTypeDriveAbsolute:
            Root = Skip = PrefixLength = 3;
            Prefix = Name;
            break;

        case RtlPathTypeDriveRelative:
            Skip = 2;
            RtlAcquirePebLock();
            Current = RtlpGetCurrentPath();
            if (Current->Length >= 2 * sizeof(WCHAR) && Current->Buffer[1] == L':' &&
                RtlUpcaseUnicodeChar(Current->Buffer[0]) == RtlUpcaseUnicodeChar(Name[0]))
            {
                Locked = TRUE;
                Prefix = Current->Buffer;
                PrefixLength = Current->Length / sizeof(WCHAR);
            }
            else
            {
                RtlReleasePebLock();
                if (!NT_SUCCESS(RtlpGetDriveDirectory(Name[0], &DriveDirectory)))
                    return 0;
                Prefix = DriveDirectory.Buffer;
                PrefixLength = DriveDirectory.Length / sizeof(WCHAR);
            }
            Root = 3;
            break;

    case RtlPathTypeRooted:
    case RtlPathTypeRelative:
        default:
            RtlAcquirePebLock();
            Locked = TRUE;
            Current = RtlpGetCurrentPath();
            Prefix = Current->Buffer;
            PrefixLength = Current->Length / sizeof(WCHAR);
            Root = RtlDetermineDosPathNameType_Ustr(Current) == RtlPathTypeUncAbsolute ?
                   min(RtlpUncRootLength(Prefix, PrefixLength) + 1, PrefixLength) : 3;
            if (*PathType == RtlPathTypeRooted)
            {
                PrefixLength = min(Root, PrefixLength);
                if (PrefixLength && Root == 3)
                    PrefixLength--;
            }
            break;
    }

    /* A small buffer gets the current directory without its separator, even for a root */
    if (NameLength == 1 && Name[0] == L'.' && Size < (PrefixLength + 2) * sizeof(WCHAR))
    {
        ASSERT(PrefixLength != 0);
        PrefixLength--;
        Skip = 1;
    }
    Needed = (PrefixLength + NameLength - Skip) * sizeof(WCHAR);
    if (DriveDirectory.Buffer && (PrefixLength > Root || Size < (PrefixLength + 1) * sizeof(WCHAR)))
        Needed += sizeof(WCHAR);
    if (Needed > MAX_NAME_BYTES)
    {
        Length = 0;
        goto Exit;
    }
    if (Needed + sizeof(UNICODE_NULL) > Size)
    {
        /* A short rooted path keeps the colon after the initial null. */
        if (*PathType == RtlPathTypeRooted && PrefixLength == 2 &&
            Prefix[1] == L':' && Size >= 2 * sizeof(WCHAR))
        {
            ASSERT(Locked);
            Buffer[1] = Prefix[1];
        }
        Length = Needed + sizeof(UNICODE_NULL);
        goto Exit;
    }

    for (Index = 0; Index < PrefixLength; Index++)
        Buffer[Index] = Prefix[Index] == L'/' ? L'\\' : Prefix[Index];
    Length = PrefixLength;
    if (DriveDirectory.Buffer && Length > Root)
        Buffer[Length++] = L'\\';
    Length = RtlpAppendPathParts(Buffer, Root, Length, Name + Skip, NameLength - Skip);
    ASSERT(Length * sizeof(WCHAR) + sizeof(UNICODE_NULL) <= Size);
    Buffer[Length] = UNICODE_NULL;

    if (FilePart && Length > Root)
    {
        Index = RtlpFileNameOffset(Buffer, Length);
        if (Index < Length && !(Index == 2 && Buffer[0] == L'\\' && Buffer[1] == L'\\'))
            *FilePart = Buffer + Index;
    }
    Length *= sizeof(WCHAR);

Exit:
    if (Locked)
        RtlReleasePebLock();
    if (DriveDirectory.Buffer)
        RtlpFreeStringMemory(DriveDirectory.Buffer, TAG_USTR);
    return Length;
}

NTSTATUS
NTAPI
    RtlGetFullPathName_UEx(
    _In_ PCWSTR FileName,
    _In_ ULONG BufferLength,
    _Out_writes_bytes_(BufferLength) PWSTR Buffer,
    _Out_opt_ PWSTR *FilePart,
    _Out_opt_ PULONG BytesRequired)
{
    UNICODE_STRING FileNameString;
    RTL_PATH_TYPE PathType;
    PWSTR FileNameCopy = NULL;
    ULONG Length;
    NTSTATUS Status;

    if (BytesRequired)
        *BytesRequired = 0;
    Status = RtlInitUnicodeStringEx(&FileNameString, FileName);
    if (!NT_SUCCESS(Status))
        return Status;
    if (FilePart)
        *FilePart = NULL;

    if (Buffer && BufferLength &&
        (ULONG_PTR)FileName < (ULONG_PTR)Buffer + BufferLength &&
        (ULONG_PTR)Buffer < (ULONG_PTR)FileName + FileNameString.MaximumLength)
    {
        FileNameCopy = RtlpAllocateStringMemory(FileNameString.MaximumLength, TAG_USTR);
        if (!FileNameCopy)
            return STATUS_NO_MEMORY;
        RtlCopyMemory(FileNameCopy, FileName, FileNameString.MaximumLength);
        FileNameString.Buffer = FileNameCopy;
    }

    Length = RtlpGetFullPathNameString(&FileNameString, BufferLength, Buffer, FilePart, NULL, &PathType);
    if (FileNameCopy)
        RtlpFreeStringMemory(FileNameCopy, TAG_USTR);
    if (BytesRequired)
        *BytesRequired = Length;
    return Length ? STATUS_SUCCESS : STATUS_OBJECT_NAME_INVALID;
}

ULONG
NTAPI
    RtlGetFullPathName_U(
        _In_ PCWSTR FileName,
        _In_ ULONG Size,
    _Out_writes_bytes_(Size) PWSTR Buffer,
    _Out_opt_ PWSTR *ShortName)
{
    ULONG Length;

    RtlGetFullPathName_UEx(FileName, Size, Buffer, ShortName, &Length);
    return Length;
}

NTSTATUS
NTAPI
RtlGetFullPathName_UstrEx(
    _In_ PUNICODE_STRING FileName,
    _In_opt_ PUNICODE_STRING StaticString,
    _In_opt_ PUNICODE_STRING DynamicString,
    _Out_opt_ PUNICODE_STRING *StringUsed,
    _Out_opt_ PSIZE_T FilePartSize,
    _Out_opt_ PBOOLEAN NameInvalid,
    _Out_ RTL_PATH_TYPE *PathType,
    _Out_opt_ PSIZE_T LengthNeeded)
{
    PUNICODE_STRING Result = NULL;
    PWSTR Buffer = NULL, Allocated = NULL, FilePart = NULL;
    RTL_PATH_TYPE LocalPathType;
    ULONG Size, Length;
    NTSTATUS Status;

    if (StringUsed)
        *StringUsed = NULL;
    if (FilePartSize)
        *FilePartSize = 0;
    if (LengthNeeded)
        *LengthNeeded = 0;
    (VOID)*(volatile RTL_PATH_TYPE *)PathType;
    if (NameInvalid)
        *NameInvalid = FALSE;
    if (StaticString && DynamicString && !StringUsed)
        return STATUS_INVALID_PARAMETER;

    if (StaticString)
    {
        Buffer = StaticString->Buffer;
        Size = StaticString->MaximumLength;
        Result = StaticString;
    }
    else
    {
        Size = MAX_PATH_BYTES;
        Buffer = Allocated = RtlpAllocateStringMemory(Size, TAG_USTR);
        if (!Allocated)
            return STATUS_NO_MEMORY;
        Result = DynamicString;
    }

    for (;;)
    {
        Length = RtlpGetFullPathNameString(FileName, Size, Buffer, &FilePart, NameInvalid, &LocalPathType);
        if (!Length)
        {
            Status = STATUS_OBJECT_NAME_INVALID;
            break;
        }
        if (!Result || (Length >= Size && !DynamicString))
        {
            if (LengthNeeded)
                *LengthNeeded = Length;
            Status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        if (Length < Size)
        {
            Status = STATUS_SUCCESS;
            break;
        }

        if (Allocated)
            RtlpFreeStringMemory(Allocated, TAG_USTR);
        Allocated = NULL;
        Size = Length + sizeof(WCHAR);
        if (Size > UNICODE_STRING_MAX_BYTES)
        {
            Status = STATUS_NAME_TOO_LONG;
            break;
        }
        Buffer = Allocated = RtlpAllocateStringMemory(Size, TAG_USTR);
        if (!Allocated)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        Result = DynamicString;
    }

    if (NT_SUCCESS(Status))
    {
        ASSERT(Length + sizeof(UNICODE_NULL) <= Size);
        ASSERT((Result == DynamicString && Allocated) || (Result == StaticString && !Allocated));
        if (Result == DynamicString)
        {
            Result->Buffer = Allocated;
            Result->MaximumLength = (USHORT)Size;
            Allocated = NULL;
        }
        Result->Length = (USHORT)Length;
        if (StringUsed)
            *StringUsed = Result;
        if (FilePartSize && FilePart)
            *FilePartSize = FilePart - Buffer;
    }
    if (Allocated)
        RtlpFreeStringMemory(Allocated, TAG_USTR);
    *PathType = LocalPathType;
    return Status;
}

NTSTATUS
NTAPI
RtlGetLengthWithoutLastFullDosOrNtPathElement(
    _Reserved_ ULONG Flags,
    _In_ PCUNICODE_STRING Path,
    _Out_ PULONG LengthOut)
{
    static const UNICODE_STRING Unc = RTL_CONSTANT_STRING(L"UNC");
    UNICODE_STRING Tail;
    PCWSTR Name;
    ULONG Length, Root;

    if (LengthOut)
        *LengthOut = 0;
    if (Flags || !Path || !LengthOut)
        return STATUS_INVALID_PARAMETER;

    Name = Path->Buffer;
    Length = Path->Length / sizeof(WCHAR);
    if (!Length)
        return STATUS_SUCCESS;
    switch (RtlDetermineDosPathNameType_Ustr(Path))
    {
        case RtlPathTypeRooted:
            Root = 1;
            break;
        case RtlPathTypeUncAbsolute:
            Root = 2;
            break;
        case RtlPathTypeDriveAbsolute:
            Root = 3;
            break;
        case RtlPathTypeLocalDevice:
            Root = NT_PREFIX_CHARS;
            if (RtlpIsRawNtPrefix(Name, Length) && Length > Root)
            {
                Tail.Buffer = (PWSTR)Name + NT_PREFIX_CHARS;
                Tail.Length = Tail.MaximumLength = Path->Length - NT_PREFIX_CHARS * sizeof(WCHAR);
                if ((RtlDetermineDosPathNameType_Ustr(&Tail) != RtlPathTypeDriveAbsolute || RtlpIsSeparator(Tail.Buffer[0])) &&
                    (!RtlPrefixUnicodeString(&Unc, &Tail, TRUE) || (Length > 7 && Name[7] != L'\\')))
                {
                    return STATUS_INVALID_PARAMETER;
                }
            }
            break;
        case RtlPathTypeRootLocalDevice:
            Root = Length;
            break;
        default:
            return STATUS_INVALID_PARAMETER;
    }

    while (Length > Root && RtlpIsSeparator(Name[Length - 1]))
        Length--;
    if (Length <= Root)
        return STATUS_SUCCESS;
    Length = RtlpFileNameOffset(Name, Length);
    while (Length >= 2 && RtlpIsSeparator(Name[Length - 2]))
        Length--;
    *LengthOut = Length > 1 ? Length : 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlGetLengthWithoutTrailingPathSeperators(
    _Reserved_ ULONG Flags,
    _In_ PCUNICODE_STRING PathString,
    _Out_ PULONG Length)
{
    ULONG Count;

    if (Length)
        *Length = 0;
    if (Flags || !PathString || !Length)
        return STATUS_INVALID_PARAMETER;

    Count = PathString->Length / sizeof(WCHAR);
    while (Count && RtlpIsSeparator(PathString->Buffer[Count - 1]))
        Count--;
    *Length = Count;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlpApplyLengthFunction(
    _In_ ULONG Flags,
    _In_ ULONG Type,
    _Inout_ PVOID StringOrStringBuffer,
    _In_ NTSTATUS (NTAPI *LengthFunction)(ULONG, PUNICODE_STRING, PULONG))
{
    PUNICODE_STRING String = StringOrStringBuffer;
    ULONG Length = 0;
    NTSTATUS Status;

    if (Flags || !String || !LengthFunction ||
        (Type != sizeof(UNICODE_STRING) && Type != sizeof(RTL_UNICODE_STRING_BUFFER)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = LengthFunction(0, String, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length > UNICODE_STRING_MAX_CHARS)
        return STATUS_NAME_TOO_LONG;

    String->Length = (USHORT)(Length * sizeof(WCHAR));
    if (Type == sizeof(RTL_UNICODE_STRING_BUFFER))
        String->Buffer[Length] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* CURRENT DIRECTORY *********************************************************/

static
VOID
RtlpDereferenceCurrentDirectory(
    _In_ PRTLP_CURDIR_REF Reference)
{
    LONG Count = InterlockedDecrement(&Reference->RefCount);

    ASSERT(Count >= 0);
    if (Count)
        return;
    if (Reference->Handle)
        NtClose(Reference->Handle);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Reference);
}

VOID
NTAPI
RtlReleaseRelativeName(
    _In_ PRTL_RELATIVE_NAME_U RelativeName)
{
    PRTLP_CURDIR_REF Reference = RelativeName->CurDirRef;

    if (!Reference)
        return;
    RelativeName->CurDirRef = NULL;
    RtlpDereferenceCurrentDirectory(Reference);
}

ULONG
NTAPI
    RtlGetCurrentDirectory_U(
        _In_ ULONG MaximumLength,
    _Out_writes_bytes_opt_(MaximumLength) PWSTR Buffer)
{
    PUNICODE_STRING Current;
    ULONG Bytes;

    RtlAcquirePebLock();
    Current = RtlpGetCurrentPath();
    Bytes = Current->Length;
    if (Bytes > sizeof(WCHAR) && Current->Buffer[Bytes / sizeof(WCHAR) - 1] == L'\\' &&
        Current->Buffer[Bytes / sizeof(WCHAR) - 2] != L':')
    {
        Bytes -= sizeof(WCHAR);
    }

    if (Bytes + sizeof(UNICODE_NULL) > MaximumLength)
    {
        Bytes += sizeof(UNICODE_NULL);
    }
    else
    {
        RtlCopyMemory(Buffer, Current->Buffer, Bytes);
        Buffer[Bytes / sizeof(WCHAR)] = UNICODE_NULL;
    }
    RtlReleasePebLock();
    return Bytes;
}

NTSTATUS
NTAPI
RtlSetCurrentDirectory_U(
    _In_ PUNICODE_STRING Path)
{
    PCURDIR Current = &NtCurrentPeb()->ProcessParameters->CurrentDirectory;
    PRTLP_CURDIR_REF NewReference, OldReference, Smaller;
    FILE_FS_DEVICE_INFORMATION DeviceInformation;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING NtName = { 0 };
    RTL_PATH_TYPE PathType;
    HANDLE OldHandle = NULL;
    ULONG Length, Size;
    BOOLEAN NameInvalid;
    NTSTATUS Status;

    if (RtlIsDosDeviceName_Ustr(Path))
        return STATUS_NOT_A_DIRECTORY;

    Size = RtlAreLongPathsEnabled() ? UNICODE_STRING_MAX_BYTES : MAX_PATH_BYTES;
    NewReference = RtlAllocateHeap(RtlGetProcessHeap(), 0, FIELD_OFFSET(RTLP_CURDIR_REF, Buffer) + Size);
    if (!NewReference)
        return STATUS_NO_MEMORY;
    NewReference->RefCount = 1;
    NewReference->Handle = NULL;
    NewReference->OldDismountCount = SharedUserData->DismountCount;

    Length = RtlpGetFullPathNameString(Path, Size, NewReference->Buffer, NULL, &NameInvalid, &PathType);
    if (!Length)
    {
        Status = STATUS_OBJECT_NAME_INVALID;
        goto Exit;
    }
    if (Length >= Size)
    {
        Status = STATUS_NAME_TOO_LONG;
        goto Exit;
    }
    if (Length > MAX_CURRENT_BYTES)
    {
        Status = STATUS_INTEGER_OVERFLOW;
        goto Exit;
    }

    Status = RtlDosPathNameToNtPathName_U_WithStatus(NewReference->Buffer, &NtName, NULL, NULL);
    if (!NT_SUCCESS(Status))
        goto Exit;
    InitializeObjectAttributes(&ObjectAttributes, &NtName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&NewReference->Handle,
                        FILE_TRAVERSE | SYNCHRONIZE,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&NtName);
    if (!NT_SUCCESS(Status))
    {
        NewReference->Handle = NULL;
        goto Exit;
    }
    Status = NtQueryVolumeInformationFile(NewReference->Handle, &IoStatusBlock, &DeviceInformation,
                                          sizeof(DeviceInformation), FileFsDeviceInformation);
    if (!NT_SUCCESS(Status))
        goto Exit;

    while (Length > sizeof(WCHAR) && NewReference->Buffer[Length / sizeof(WCHAR) - 1] == L'\\')
        Length -= sizeof(WCHAR);
    if (Length + sizeof(WCHAR) + sizeof(UNICODE_NULL) > Size)
    {
        Status = STATUS_NAME_TOO_LONG;
        goto Exit;
    }
    NewReference->Buffer[Length / sizeof(WCHAR)] = L'\\';
    Length += sizeof(WCHAR);
    NewReference->Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;

    if (Size > MAX_PATH_BYTES)
    {
        Smaller = RtlReAllocateHeap(RtlGetProcessHeap(), 0, NewReference, FIELD_OFFSET(RTLP_CURDIR_REF, Buffer) +
                                    max(Length + sizeof(UNICODE_NULL), MAX_PATH_BYTES));
        if (Smaller)
            NewReference = Smaller;
    }
    NewReference->Path.Buffer = NewReference->Buffer;
    NewReference->Path.Length = (USHORT)Length;
    NewReference->Path.MaximumLength = MAX_PATH_BYTES;
    NewReference->FSCharacteristics = (LONG)DeviceInformation.Characteristics;

    RtlAcquirePebLock();
    OldReference = RtlpCurDirRef;
    if (!OldReference)
        OldHandle = Current->Handle;
    RtlpCurDirRef = NewReference;
    Current->DosPath = NewReference->Path;
    Current->Handle = NewReference->Handle;
    RtlReleasePebLock();

    if (OldReference)
        RtlpDereferenceCurrentDirectory(OldReference);
    else if (OldHandle)
        NtClose(OldHandle);
    return STATUS_SUCCESS;

Exit:
    RtlpDereferenceCurrentDirectory(NewReference);
    return Status;
}

/* NT PATH NAMES *************************************************************/

/* Leaves room for Prefix in front of the path when it allocates */
static
NTSTATUS
RtlpBuildNtPathName(
    _In_ PCWSTR Prefix,
    _In_ ULONG PrefixBytes,
    _In_ PCWSTR Tail,
    _In_ ULONG TailBytes,
    _Out_ PUNICODE_STRING NtName)
{
    ULONG Length = PrefixBytes + TailBytes;

    if (Length > MAX_NAME_BYTES)
        return STATUS_NAME_TOO_LONG;
    NtName->Buffer = RtlpAllocateStringMemory(Length + sizeof(UNICODE_NULL), TAG_USTR);
    if (!NtName->Buffer)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(NtName->Buffer, Prefix, PrefixBytes);
    RtlCopyMemory((PUCHAR)NtName->Buffer + PrefixBytes, Tail, TailBytes);
    NtName->Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
    NtName->Length = (USHORT)Length;
    NtName->MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));
    return STATUS_SUCCESS;
}

static
VOID
RtlpSetRelativeName(
    _In_ PCUNICODE_STRING FullPath,
    _In_ PCUNICODE_STRING NtName,
    _In_ BOOLEAN Reference,
    _Inout_ PRTL_RELATIVE_NAME_U RelativeName)
{
    PUNICODE_STRING Current;
    HANDLE Handle;
    ULONG Bytes;

    RtlAcquirePebLock();
    Current = RtlpGetCurrentPath();
    Handle = RtlpCurDirRef ? RtlpCurDirRef->Handle : NtCurrentPeb()->ProcessParameters->CurrentDirectory.Handle;
    if (Handle && FullPath->Length >= Current->Length && RtlPrefixUnicodeString(Current, FullPath, TRUE))
    {
        Bytes = FullPath->Length - Current->Length;
        RelativeName->RelativeName.Buffer = NtName->Buffer + (NtName->Length - Bytes) / sizeof(WCHAR);
        RelativeName->RelativeName.Length = RelativeName->RelativeName.MaximumLength = (USHORT)Bytes;
        if (Reference)
        {
            RelativeName->ContainingDirectory = Handle;
            if (RtlpCurDirRef)
            {
                InterlockedIncrement(&RtlpCurDirRef->RefCount);
                RelativeName->CurDirRef = RtlpCurDirRef;
            }
        }
    }
    RtlReleasePebLock();
}

static
NTSTATUS
RtlpDosPathNameToNtPathName(
    _In_ BOOLEAN Reference,
    _In_ PCUNICODE_STRING DosName,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PCWSTR *PartName,
    _Out_opt_ PRTL_RELATIVE_NAME_U RelativeName)
{
    UNICODE_STRING FullPath = { 0 };
    RTL_PATH_TYPE PathType;
    PWSTR FilePart = NULL;
    BOOLEAN NameInvalid;
    ULONG Size, Length;
    NTSTATUS Status;

    if (PartName)
        *PartName = NULL;
    for (Length = DosName->Length / sizeof(WCHAR); Length && DosName->Buffer[Length - 1] == L' '; Length--);
    if (!Length)
        return STATUS_OBJECT_NAME_INVALID;

    if (RtlpIsRawNtPrefix(DosName->Buffer, DosName->Length / sizeof(WCHAR)))
    {
        Status = RtlpBuildNtPathName(RtlpNtPrefix, NT_PREFIX_CHARS * sizeof(WCHAR), DosName->Buffer + NT_PREFIX_CHARS,
                                     DosName->Length - NT_PREFIX_CHARS * sizeof(WCHAR), NtName);
        if (!NT_SUCCESS(Status))
            return Status;
        if (PartName)
        {
            FilePart = wcsrchr(NtName->Buffer, L'\\') + 1;
            *PartName = *FilePart ? FilePart : NULL;
        }
        if (RelativeName)
            RtlZeroMemory(RelativeName, sizeof(*RelativeName));
        return STATUS_SUCCESS;
    }

    Size = RtlAreLongPathsEnabled() ? UNICODE_STRING_MAX_BYTES : MAX_PATH_BYTES;
    FullPath.Buffer = RtlpAllocateStringMemory(Size, TAG_USTR);
    if (!FullPath.Buffer)
        return STATUS_NO_MEMORY;
    Length = RtlpGetFullPathNameString(DosName, Size, FullPath.Buffer, &FilePart, &NameInvalid, &PathType);
    if (!Length || Length >= Size)
    {
        Status = Length ? STATUS_NAME_TOO_LONG : STATUS_OBJECT_NAME_INVALID;
        goto Exit;
    }
    FullPath.Length = (USHORT)Length;
    FullPath.MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));

    switch (RtlDetermineDosPathNameType_Ustr(&FullPath))
    {
        case RtlPathTypeUncAbsolute:
            Status = RtlpBuildNtPathName(RtlpNtUncPrefix, sizeof(RtlpNtUncPrefix) - sizeof(UNICODE_NULL),
                                         FullPath.Buffer + 2, Length - 2 * sizeof(WCHAR), NtName);
            break;
        case RtlPathTypeLocalDevice:
            Status = RtlpBuildNtPathName(RtlpNtPrefix, NT_PREFIX_CHARS * sizeof(WCHAR), FullPath.Buffer + NT_PREFIX_CHARS,
                                         Length - NT_PREFIX_CHARS * sizeof(WCHAR), NtName);
            break;
        default:
            Status = RtlpBuildNtPathName(RtlpNtPrefix, NT_PREFIX_CHARS * sizeof(WCHAR), FullPath.Buffer, Length, NtName);
            break;
    }
    if (!NT_SUCCESS(Status))
        goto Exit;

    if (PartName)
    {
        *PartName = FilePart ? NtName->Buffer + (NtName->Length - Length) / sizeof(WCHAR) + (FilePart - FullPath.Buffer) : NULL;
    }
    if (RelativeName)
        RtlZeroMemory(RelativeName, sizeof(*RelativeName));
    if (RelativeName && PathType == RtlPathTypeRelative)
        RtlpSetRelativeName(&FullPath, NtName, Reference, RelativeName);

Exit:
    RtlpFreeStringMemory(FullPath.Buffer, TAG_USTR);
    return Status;
}

static
NTSTATUS
RtlpDosPathNameToNtPathNameZ(
    _In_ BOOLEAN Reference,
    _In_ PCWSTR DosName,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PCWSTR *PartName,
    _Out_opt_ PRTL_RELATIVE_NAME_U RelativeName)
{
    UNICODE_STRING DosNameString;
    NTSTATUS Status;

    Status = RtlInitUnicodeStringEx(&DosNameString, DosName);
    if (!NT_SUCCESS(Status))
        return Status;
    return RtlpDosPathNameToNtPathName(Reference, &DosNameString, NtName, PartName, RelativeName);
}

BOOLEAN
NTAPI
RtlDosPathNameToNtPathName_U(
    _In_ PCWSTR DosName,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PCWSTR *PartName,
    _Out_opt_ PRTL_RELATIVE_NAME_U RelativeName)
{
    return NT_SUCCESS(RtlpDosPathNameToNtPathNameZ(FALSE, DosName, NtName, PartName, RelativeName));
}

NTSTATUS
NTAPI
RtlDosPathNameToNtPathName_U_WithStatus(
    _In_ PCWSTR DosName,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PCWSTR *PartName,
    _Out_opt_ PRTL_RELATIVE_NAME_U RelativeName)
{
    return RtlpDosPathNameToNtPathNameZ(FALSE, DosName, NtName, PartName, RelativeName);
}

BOOLEAN
NTAPI
RtlDosPathNameToRelativeNtPathName_U(
    _In_ PCWSTR DosName,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PCWSTR *PartName,
    _Out_ PRTL_RELATIVE_NAME_U RelativeName)
{
    return NT_SUCCESS(RtlpDosPathNameToNtPathNameZ(TRUE, DosName, NtName, PartName, RelativeName));
}

NTSTATUS
NTAPI
RtlDosPathNameToRelativeNtPathName_U_WithStatus(
    _In_ PCWSTR DosName,
    _Out_ PUNICODE_STRING NtName,
    _Out_opt_ PCWSTR *PartName,
    _Out_ PRTL_RELATIVE_NAME_U RelativeName)
{
    return RtlpDosPathNameToNtPathNameZ(TRUE, DosName, NtName, PartName, RelativeName);
}

NTSTATUS
NTAPI
RtlNtPathNameToDosPathName(
    _In_ ULONG Flags,
    _Inout_ PRTL_UNICODE_STRING_BUFFER Path,
    _Out_opt_ PULONG PathType,
    _Inout_opt_ PWSTR *FilePart)
{
    UNICODE_STRING Prefix;
    ULONG Type, Remove = 0, Bytes;
    PWSTR Buffer, Source;
    ULONG_PTR Offset;
    NTSTATUS Status;

    if (PathType)
        *PathType = 0;
    if (Flags || !Path)
        return STATUS_INVALID_PARAMETER;
    if (FilePart && *FilePart &&
        (*FilePart < Path->String.Buffer || *FilePart >= Path->String.Buffer + Path->String.Length / sizeof(WCHAR)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Type = RTL_UNCHANGED_UNK_PATH;
    RtlInitUnicodeString(&Prefix, RtlpNtUncPrefix);
    if (RtlPrefixUnicodeString(&Prefix, &Path->String, TRUE))
    {
        Type = RTL_CONVERTED_UNC_PATH;
        Remove = Prefix.Length - 2 * sizeof(WCHAR);
    }
    else
    {
        RtlInitUnicodeString(&Prefix, RtlpNtPrefix);
        if (RtlPrefixUnicodeString(&Prefix, &Path->String, TRUE))
        {
            Type = RTL_CONVERTED_NT_PATH;
            Remove = Prefix.Length;
        }
        else
        {
            switch (RtlDetermineDosPathNameType_Ustr(&Path->String))
            {
                case RtlPathTypeUncAbsolute:
                case RtlPathTypeDriveAbsolute:
                case RtlPathTypeLocalDevice:
                case RtlPathTypeRootLocalDevice:
                    Type = RTL_UNCHANGED_DOS_PATH;
                    break;
                default:
                    break;
            }
        }
    }

    if (Remove)
    {
        Bytes = Path->String.Length - Remove;
        Source = Path->ByteBuffer.Size >= Bytes + sizeof(UNICODE_NULL) ? (PWSTR)Path->ByteBuffer.Buffer : Path->String.Buffer;
        if (Path->ByteBuffer.Size < Bytes + sizeof(UNICODE_NULL))
        {
            Status = RtlpEnsureBufferSize(RTL_SKIP_BUFFER_COPY, &Path->ByteBuffer, Bytes + sizeof(UNICODE_NULL));
            if (!NT_SUCCESS(Status))
                return Status;
        }
        Buffer = (PWSTR)Path->ByteBuffer.Buffer;
        RtlMoveMemory(Buffer, Source + Remove / sizeof(WCHAR), Bytes);
        if (Type == RTL_CONVERTED_UNC_PATH)
            Buffer[0] = L'\\';
        Buffer[Bytes / sizeof(WCHAR)] = UNICODE_NULL;
        if (FilePart && *FilePart)
        {
            Offset = *FilePart - Path->String.Buffer;
            *FilePart = Buffer + (Offset > Remove / sizeof(WCHAR) ? Offset - Remove / sizeof(WCHAR) : 0);
        }
        Path->String.Buffer = Buffer;
        Path->String.Length = (USHORT)Bytes;
        Path->String.MaximumLength = (USHORT)min(Path->ByteBuffer.Size, UNICODE_STRING_MAX_BYTES);
    }
    if (PathType)
        *PathType = Type;
    return STATUS_SUCCESS;
}

/* FILE SEARCH ***************************************************************/

BOOLEAN
NTAPI
RtlDoesFileExists_UstrEx(
    _In_ PCUNICODE_STRING FileName,
    _In_ BOOLEAN SucceedIfBusy)
{
    FILE_BASIC_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    RTL_RELATIVE_NAME_U RelativeName;
    UNICODE_STRING NtName;
    NTSTATUS Status;

    Status = RtlpDosPathNameToNtPathName(TRUE, FileName, &NtName, NULL, &RelativeName);
    if (!NT_SUCCESS(Status))
        return FALSE;
    InitializeObjectAttributes(&ObjectAttributes, &NtName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (RelativeName.RelativeName.Length)
    {
        ObjectAttributes.ObjectName = &RelativeName.RelativeName;
        ObjectAttributes.RootDirectory = RelativeName.ContainingDirectory;
    }
    Status = NtQueryAttributesFile(&ObjectAttributes, &Information);
    RtlReleaseRelativeName(&RelativeName);
    RtlFreeUnicodeString(&NtName);

    if (Status == STATUS_SHARING_VIOLATION || Status == STATUS_ACCESS_DENIED)
        return SucceedIfBusy;
    return NT_SUCCESS(Status);
}

BOOLEAN
NTAPI
RtlDoesFileExists_UStr(
    _In_ PUNICODE_STRING FileName)
{
    return RtlDoesFileExists_UstrEx(FileName, TRUE);
}

BOOLEAN
NTAPI
RtlDoesFileExists_U(
    _In_ PCWSTR FileName)
{
    UNICODE_STRING FileNameString;

    if (!NT_SUCCESS(RtlInitUnicodeStringEx(&FileNameString, FileName)))
        return FALSE;
    return RtlDoesFileExists_UstrEx(&FileNameString, TRUE);
}

/* Gives the next directory of a search path and moves Position behind it */
static
BOOLEAN
RtlpNextSearchDirectory(
    _In_ PCUNICODE_STRING SearchPath,
    _Inout_ PULONG Position,
    _Out_ PUNICODE_STRING Directory)
{
    ULONG Length = SearchPath->Length / sizeof(WCHAR), Start = *Position, End;

    if (Start > Length || (Start && Start == Length))
        return FALSE;
    for (End = Start; End < Length && SearchPath->Buffer[End] != L';'; End++);
    Directory->Buffer = SearchPath->Buffer + Start;
    Directory->Length = Directory->MaximumLength = (USHORT)((End - Start) * sizeof(WCHAR));
    *Position = End + 1;
    return TRUE;
}

static
ULONG
RtlpBuildSearchName(
    _Out_ PWSTR Buffer,
    _In_opt_ PCUNICODE_STRING Directory,
    _In_ BOOLEAN SlashSeparates,
    _In_ PCUNICODE_STRING FileName,
    _In_opt_ PCUNICODE_STRING Extension)
{
    ULONG Length = 0;

    if (Directory && Directory->Length)
    {
        Length = Directory->Length / sizeof(WCHAR);
        RtlCopyMemory(Buffer, Directory->Buffer, Directory->Length);
        if (Buffer[Length - 1] != L'\\' && !(SlashSeparates && Buffer[Length - 1] == L'/'))
            Buffer[Length++] = L'\\';
    }
    RtlCopyMemory(Buffer + Length, FileName->Buffer, FileName->Length);
    Length += FileName->Length / sizeof(WCHAR);
    if (Extension)
    {
        RtlCopyMemory(Buffer + Length, Extension->Buffer, Extension->Length);
        Length += Extension->Length / sizeof(WCHAR);
    }
    Buffer[Length] = UNICODE_NULL;
    return Length * sizeof(WCHAR);
}

static
NTSTATUS
RtlpSearchPath(
    _In_ PCUNICODE_STRING SearchPath,
    _In_ BOOLEAN SlashSeparates,
    _In_ PCUNICODE_STRING FileName,
    _In_opt_ PCUNICODE_STRING Extension,
    _Out_ PUNICODE_STRING Found)
{
    UNICODE_STRING Directory;
    ULONG Position = 0, Longest = 0, Size, Length;

    while (RtlpNextSearchDirectory(SearchPath, &Position, &Directory))
        Longest = max(Longest, Directory.Length);
    Size = Longest + sizeof(WCHAR) + FileName->Length + (Extension ? Extension->Length : 0) + sizeof(UNICODE_NULL);
    Found->Buffer = RtlpAllocateStringMemory(Size, TAG_USTR);
    if (!Found->Buffer)
        return STATUS_NO_MEMORY;
    Found->MaximumLength = (USHORT)min(Size, UNICODE_STRING_MAX_BYTES);

    for (Position = 0; RtlpNextSearchDirectory(SearchPath, &Position, &Directory);)
    {
        Length = RtlpBuildSearchName(Found->Buffer, &Directory, SlashSeparates, FileName, Extension);
        ASSERT(Length + sizeof(UNICODE_NULL) <= Size);
        if (Length > MAX_NAME_BYTES)
            continue;
        Found->Length = (USHORT)Length;
        if (RtlDoesFileExists_UStr(Found))
            return STATUS_SUCCESS;
    }
    RtlpFreeStringMemory(Found->Buffer, TAG_USTR);
    return STATUS_NO_SUCH_FILE;
}

ULONG
NTAPI
RtlDosSearchPath_U(
    _In_ PCWSTR Path,
    _In_ PCWSTR FileName,
    _In_opt_ PCWSTR Extension,
    _In_ ULONG Size,
    _In_ PWSTR Buffer,
    _Out_ PWSTR *PartName)
{
    UNICODE_STRING PathString, FileNameString, ExtensionString, Found;
    RTL_PATH_TYPE PathType;
    ULONG Length;

    PathType = RtlDetermineDosPathNameType_U(FileName);
    if (PathType != RtlPathTypeRelative)
        return RtlDoesFileExists_U(FileName) ? RtlGetFullPathName_U(FileName, Size, Buffer, PartName) : 0;

    PathString.Buffer = (PWSTR)Path;
    Length = (ULONG)min(wcslen(Path) * sizeof(WCHAR), MAX_NAME_BYTES);
    PathString.Length = PathString.MaximumLength = (USHORT)Length;
    if (!NT_SUCCESS(RtlInitUnicodeStringEx(&FileNameString, FileName)) ||
        !NT_SUCCESS(RtlInitUnicodeStringEx(&ExtensionString, Extension)))
    {
        return 0;
    }
    if (!NT_SUCCESS(RtlpSearchPath(&PathString, FALSE, &FileNameString,
                                   Extension && !wcschr(FileName, L'.') ?
                                   &ExtensionString : NULL, &Found)))
    {
        return 0;
    }
    Length = RtlGetFullPathName_U(Found.Buffer, Size, Buffer, PartName);
    RtlpFreeStringMemory(Found.Buffer, TAG_USTR);
    return Length;
}

NTSTATUS
NTAPI
RtlDosSearchPath_Ustr(
    _In_ ULONG Flags,
    _In_ PUNICODE_STRING PathString,
    _In_ PUNICODE_STRING FileNameString,
    _In_ PUNICODE_STRING ExtensionString,
    _In_ PUNICODE_STRING CallerBuffer,
    _Inout_opt_ PUNICODE_STRING DynamicString,
    _Out_opt_ PUNICODE_STRING *FullNameOut,
    _Out_opt_ PSIZE_T FilePartSize,
    _Out_opt_ PSIZE_T LengthNeeded)
{
    UNICODE_STRING Found, Single;
    PCUNICODE_STRING Extension = NULL;
    RTL_PATH_TYPE PathType;
    BOOLEAN DotRelative, HasExtension;
    PCWSTR Name;
    ULONG Length;
    NTSTATUS Status;

    if (FullNameOut)
        *FullNameOut = NULL;
    if (FilePartSize)
        *FilePartSize = 0;
    if (LengthNeeded)
        *LengthNeeded = 0;
    if ((Flags & ~SEARCH_FLAGS) || !PathString || !FileNameString || (CallerBuffer && DynamicString && !FullNameOut))
        return STATUS_INVALID_PARAMETER;
    if (DynamicString)
        RtlZeroMemory(DynamicString, sizeof(*DynamicString));

    Name = FileNameString->Buffer;
    Length = FileNameString->Length / sizeof(WCHAR);
    HasExtension = RtlpHasExtension(Name, Length);
    DotRelative = (Length >= 2 && Name[0] == L'.' && RtlpIsSeparator(Name[1])) ||
                  (Length >= 3 && Name[0] == L'.' && Name[1] == L'.' && RtlpIsSeparator(Name[2]));
    if (ExtensionString && ExtensionString->Length && !HasExtension)
        Extension = ExtensionString;

    if (RtlDetermineDosPathNameType_Ustr(FileNameString) == RtlPathTypeRelative &&
        !(DotRelative && (Flags & SEARCH_NOT_DOT_RELATIVE)))
    {
        if (Flags & SEARCH_ISOLATION)
        {
            Status = RtlDosApplyFileIsolationRedirection_Ustr(TRUE, FileNameString, ExtensionString,
                                                              CallerBuffer, DynamicString, FullNameOut, NULL,
                                                              FilePartSize, LengthNeeded);
            if (Status != STATUS_SXS_KEY_NOT_FOUND)
                return Status;
        }
        Status = PathString->Length ? RtlpSearchPath(PathString, TRUE, FileNameString, Extension, &Found) : STATUS_NO_SUCH_FILE;
    }
    else
    {
        Single = *FileNameString;
        Status = STATUS_NO_SUCH_FILE;
        if (RtlDoesFileExists_UStr(&Single))
        {
            Status = STATUS_SUCCESS;
            Extension = NULL;
        }
        else if (ExtensionString && ExtensionString->Length &&
                 (!HasExtension || (Flags & SEARCH_ALWAYS_EXTENSION)))
        {
            Status = STATUS_SUCCESS;
            Extension = ExtensionString;
        }
        if (NT_SUCCESS(Status))
        {
            Length = Single.Length + (Extension ? Extension->Length : 0);
            if (Length > MAX_NAME_BYTES)
                return STATUS_NAME_TOO_LONG;
            Found.Buffer = RtlpAllocateStringMemory(Length + sizeof(UNICODE_NULL), TAG_USTR);
            if (!Found.Buffer)
                return STATUS_NO_MEMORY;
            Found.Length = (USHORT)RtlpBuildSearchName(Found.Buffer, NULL, TRUE, &Single, Extension);
            Found.MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));
            if (Extension && !RtlDoesFileExists_UStr(&Found))
            {
                RtlpFreeStringMemory(Found.Buffer, TAG_USTR);
                Status = STATUS_NO_SUCH_FILE;
            }
        }
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlGetFullPathName_UstrEx(&Found, CallerBuffer, DynamicString, FullNameOut, FilePartSize, NULL, &PathType, LengthNeeded);
    RtlpFreeStringMemory(Found.Buffer, TAG_USTR);
    return Status;
}

/* PRIVATE COPIES OF DLLS ****************************************************/

static
NTSTATUS
RtlpBuildPrivatizedName(
    _In_ PCUNICODE_STRING Directory,
    _In_ PCUNICODE_STRING Infix,
    _In_ PCUNICODE_STRING FileName,
    _In_ PCUNICODE_STRING Extension,
    _Out_ PUNICODE_STRING Result)
{
    ULONG Length = Directory->Length + Infix->Length + FileName->Length + Extension->Length;
    PUCHAR Position;

    if (Length > MAX_NAME_BYTES)
        return STATUS_NAME_TOO_LONG;
    Result->Buffer = RtlpAllocateStringMemory(Length + sizeof(UNICODE_NULL), TAG_USTR);
    if (!Result->Buffer)
        return STATUS_NO_MEMORY;
    Result->MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));

    Position = (PUCHAR)Result->Buffer;
    RtlCopyMemory(Position, Directory->Buffer, Directory->Length);
    Position += Directory->Length;
    RtlCopyMemory(Position, Infix->Buffer, Infix->Length);
    Position += Infix->Length;
    RtlCopyMemory(Position, FileName->Buffer, FileName->Length);
    Position += FileName->Length;
    RtlCopyMemory(Position, Extension->Buffer, Extension->Length);
    Result->Length = (USHORT)Length;
    Result->Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlComputePrivatizedDllName_U(
    _In_ PUNICODE_STRING DllName,
    _Inout_ PUNICODE_STRING RealName,
    _Inout_ PUNICODE_STRING LocalName)
{
    static const UNICODE_STRING LocalSuffix = RTL_CONSTANT_STRING(L".Local\\");
    static const UNICODE_STRING DllExtension = RTL_CONSTANT_STRING(L".DLL");
    static const UNICODE_STRING Empty = { 0 };
    PUNICODE_STRING ImagePath = &NtCurrentPeb()->ProcessParameters->ImagePathName;
    UNICODE_STRING Directory = *ImagePath, FileName = *DllName;
    PCUNICODE_STRING Extension;
    ULONG Offset;
    NTSTATUS Status;

    /* As in Windows the first character of the name is neither a separator nor starts an extension */
    Offset = RtlpFileNameOffset(DllName->Buffer, DllName->Length / sizeof(WCHAR));
    if (Offset == 1)
        Offset = 0;
    FileName.Buffer += Offset;
    FileName.Length -= (USHORT)(Offset * sizeof(WCHAR));
    Extension = &DllExtension;
    if (DllName->Length > sizeof(WCHAR) &&
        RtlpHasExtension(DllName->Buffer + 1, DllName->Length / sizeof(WCHAR) - 1))
    {
        Extension = &Empty;
    }
    Directory.Length = (USHORT)(RtlpFileNameOffset(ImagePath->Buffer, ImagePath->Length / sizeof(WCHAR)) * sizeof(WCHAR));

    Status = RtlpBuildPrivatizedName(&Directory, &Empty, &FileName, Extension, RealName);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlpBuildPrivatizedName(ImagePath, &LocalSuffix, &FileName, Extension, LocalName);
    if (!NT_SUCCESS(Status))
        RtlFreeUnicodeString(RealName);
    return Status;
}
