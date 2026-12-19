/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows 11 name casing and alternate-name parity probe
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <ntifs.h>
#include <fltkernel.h>

#define NTFSCASE_TAG 'csTN'
#define REPORT_CAPACITY 65536
#define NTFSCASE_ALTITUDE L"370206"
#define NTFSCASE_INSTANCE_NAME L"NtfsCase Instance"
#define NTFSCASE_REPORT_PATH L"\\??\\C:\\ntfscase-report.txt"

typedef struct _NTFSCASE_REPORT
{
    CHAR Bytes[REPORT_CAPACITY];
    ULONG Length;
} NTFSCASE_REPORT, *PNTFSCASE_REPORT;

static PFLT_FILTER NtfsCaseFilter;

typedef struct _NTFSCASE_RESULT
{
    NTSTATUS OpenStatus;
    NTSTATUS AlternateStatus;
    ULONG AlternateLength;
    WCHAR AlternateName[32];
    BOOLEAN AlternatePresent;
    BOOLEAN FileObjectMatch;
    BOOLEAN FileNameInfoMatch;
    BOOLEAN NormalizedInfoMatch;
    BOOLEAN ObjectNameMatch;
    NTSTATUS FltShortStatus;
    NTSTATUS FltShortFilesystemStatus;
    BOOLEAN FltOpenedMatch;
    BOOLEAN FltNormalizedMatch;
} NTFSCASE_RESULT, *PNTFSCASE_RESULT;

static
BOOLEAN
UnicodeExactMatch(
    _In_opt_ PCUNICODE_STRING String,
    _In_opt_ PCWSTR Expected)
{
    UNICODE_STRING ExpectedString;

    if (String == NULL || Expected == NULL)
    {
        return FALSE;
    }
    RtlInitUnicodeString(&ExpectedString, Expected);
    return RtlEqualUnicodeString(String, &ExpectedString, FALSE);
}

static
BOOLEAN
UnicodeSuffixMatch(
    _In_opt_ PCUNICODE_STRING String,
    _In_opt_ PCWSTR ExpectedSuffix)
{
    UNICODE_STRING ExpectedString;
    UNICODE_STRING Tail;

    if (String == NULL || String->Buffer == NULL || ExpectedSuffix == NULL)
    {
        return FALSE;
    }
    RtlInitUnicodeString(&ExpectedString, ExpectedSuffix);
    if (String->Length < ExpectedString.Length)
    {
        return FALSE;
    }
    Tail.Buffer = String->Buffer + (String->Length - ExpectedString.Length) / sizeof(WCHAR);
    Tail.Length = Tail.MaximumLength = ExpectedString.Length;
    return RtlEqualUnicodeString(&Tail, &ExpectedString, FALSE);
}

static
VOID
ReportRaw(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_reads_(Length) const void *Data,
    _In_ ULONG Length)
{
    ULONG Copy = Length;

    if (Report->Length >= REPORT_CAPACITY)
    {
        return;
    }
    if (Copy > REPORT_CAPACITY - Report->Length)
    {
        Copy = REPORT_CAPACITY - Report->Length;
    }
    RtlCopyMemory(Report->Bytes + Report->Length, Data, Copy);
    Report->Length += Copy;
}

static
VOID
ReportText(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCSTR Text)
{
    ReportRaw(Report, Text, (ULONG)strlen(Text));
}

static
VOID
ReportChar(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ CHAR Char)
{
    ReportRaw(Report, &Char, sizeof(Char));
}

static
VOID
ReportHexNibble(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ UCHAR Value)
{
    static CONST CHAR Hex[] = "0123456789abcdef";

    ReportChar(Report, Hex[Value & 0xf]);
}

static
VOID
ReportHex8(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ UCHAR Value)
{
    ReportHexNibble(Report, Value >> 4);
    ReportHexNibble(Report, Value);
}

static
VOID
ReportHex16(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ USHORT Value)
{
    ReportHex8(Report, (UCHAR)(Value >> 8));
    ReportHex8(Report, (UCHAR)Value);
}

static
VOID
ReportHex32(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ ULONG Value)
{
    ReportHex16(Report, (USHORT)(Value >> 16));
    ReportHex16(Report, (USHORT)Value);
}

static
VOID
ReportHex64(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ ULONG64 Value)
{
    ReportHex32(Report, (ULONG)(Value >> 32));
    ReportHex32(Report, (ULONG)Value);
}

static
VOID
ReportDecimal(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ ULONG Value)
{
    CHAR Digits[16];
    ULONG Count = 0;

    if (Value == 0)
    {
        ReportChar(Report, '0');
        return;
    }
    while (Value != 0 && Count < sizeof(Digits))
    {
        Digits[Count++] = (CHAR)('0' + Value % 10);
        Value /= 10;
    }
    while (Count != 0)
    {
        ReportChar(Report, Digits[--Count]);
    }
}

static
VOID
ReportStatus(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ NTSTATUS Status)
{
    ReportText(Report, "0x");
    ReportHex32(Report, (ULONG)Status);
}

static
VOID
ReportUnicodeText(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_opt_ PCUNICODE_STRING String)
{
    ULONG Index;

    if (String == NULL || String->Buffer == NULL)
    {
        ReportText(Report, "(null)");
        return;
    }

    ReportChar(Report, '"');
    for (Index = 0; Index < String->Length / sizeof(WCHAR); Index++)
    {
        WCHAR Char = String->Buffer[Index];

        if (Char >= 0x20 && Char <= 0x7e && Char != L'"')
        {
            ReportChar(Report, (CHAR)Char);
        }
        else
        {
            ReportText(Report, "\\u");
            ReportHex16(Report, Char);
        }
    }
    ReportChar(Report, '"');
}

static
VOID
ReportUnicodeHex(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_opt_ PCUNICODE_STRING String)
{
    ULONG Index;

    if (String == NULL || String->Buffer == NULL)
    {
        ReportText(Report, "(null)");
        return;
    }

    for (Index = 0; Index < String->Length; Index++)
    {
        ReportHex8(Report, ((PCUCHAR)String->Buffer)[Index]);
    }
}

static
VOID
ReportUnicodeLine(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCSTR Tag,
    _In_opt_ PCUNICODE_STRING String)
{
    ReportText(Report, Tag);
    ReportText(Report, " len=");
    if (String != NULL)
    {
        ReportDecimal(Report, String->Length);
    }
    else
    {
        ReportText(Report, "null");
    }
    ReportText(Report, " text=");
    ReportUnicodeText(Report, String);
    ReportText(Report, " hex=");
    ReportUnicodeHex(Report, String);
    ReportChar(Report, '\n');
}

static
NTSTATUS
WriteInstanceRegistry(
    _In_ PCUNICODE_STRING RegistryPath)
{
    WCHAR Path[320];
    UNICODE_STRING PathString;
    ULONG Flags = 0;
    NTSTATUS Status;

    if (RegistryPath->Length / sizeof(WCHAR) + 40 >= RTL_NUMBER_OF(Path))
    {
        return STATUS_NAME_TOO_LONG;
    }

    RtlInitEmptyUnicodeString(&PathString, Path, sizeof(Path) - sizeof(WCHAR));
    RtlCopyMemory(Path, RegistryPath->Buffer, RegistryPath->Length);
    PathString.Length = RegistryPath->Length;
    Path[PathString.Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (!NT_SUCCESS(RtlAppendUnicodeToString(&PathString, L"\\Instances")))
    {
        return STATUS_NAME_TOO_LONG;
    }

    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE,
                                   Path,
                                   L"DefaultInstance",
                                   REG_SZ,
                                   NTFSCASE_INSTANCE_NAME,
                                   sizeof(NTFSCASE_INSTANCE_NAME));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlCopyMemory(Path, RegistryPath->Buffer, RegistryPath->Length);
    PathString.Length = RegistryPath->Length;
    Path[PathString.Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (!NT_SUCCESS(RtlAppendUnicodeToString(&PathString, L"\\Instances\\" NTFSCASE_INSTANCE_NAME)))
    {
        return STATUS_NAME_TOO_LONG;
    }
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE,
                                   Path,
                                   L"Altitude",
                                   REG_SZ,
                                   NTFSCASE_ALTITUDE,
                                   sizeof(NTFSCASE_ALTITUDE));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE,
                                 Path,
                                 L"Flags",
                                 REG_DWORD,
                                 &Flags,
                                 sizeof(Flags));
}

static
NTSTATUS
FLTAPI
NtfsCaseInstanceSetup(
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ FLT_INSTANCE_SETUP_FLAGS Flags,
    _In_ DEVICE_TYPE VolumeDeviceType,
    _In_ FLT_FILESYSTEM_TYPE VolumeFilesystemType)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(VolumeDeviceType);
    UNREFERENCED_PARAMETER(VolumeFilesystemType);
    return STATUS_SUCCESS;
}

static
NTSTATUS
FLTAPI
NtfsCaseFilterUnload(
    _In_ FLT_FILTER_UNLOAD_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(Flags);

    if (NtfsCaseFilter != NULL)
    {
        FltUnregisterFilter(NtfsCaseFilter);
        NtfsCaseFilter = NULL;
    }
    return STATUS_SUCCESS;
}

static CONST FLT_REGISTRATION NtfsCaseRegistration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    NULL,
    NULL,
    NtfsCaseFilterUnload,
    NtfsCaseInstanceSetup,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
#if FLT_MGR_LONGHORN
    NULL,
    NULL,
#endif
#if FLT_MGR_WIN8
    NULL,
#endif
};

static
VOID
ReportObjectName(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCSTR Tag,
    _In_ PVOID Object,
    _In_opt_ PCWSTR ExpectedSuffix,
    _Out_opt_ PBOOLEAN Match)
{
    POBJECT_NAME_INFORMATION NameInfo;
    ULONG Needed = 0;
    NTSTATUS Status;

    NameInfo = ExAllocatePoolWithTag(PagedPool, 2048, NTFSCASE_TAG);
    if (NameInfo == NULL)
    {
        ReportText(Report, Tag);
        ReportText(Report, " status=0xc0000017\n");
        return;
    }

    if (Match != NULL)
    {
        *Match = FALSE;
    }
    Status = ObQueryNameString(Object, NameInfo, 2048, &Needed);
    ReportText(Report, Tag);
    ReportText(Report, " status=");
    ReportStatus(Report, Status);
    ReportText(Report, " needed=");
    ReportDecimal(Report, Needed);
    if (NT_SUCCESS(Status))
    {
        ReportText(Report, " ");
        ReportUnicodeText(Report, &NameInfo->Name);
        ReportText(Report, " hex=");
        ReportUnicodeHex(Report, &NameInfo->Name);
        if (Match != NULL)
        {
            *Match = UnicodeSuffixMatch(&NameInfo->Name, ExpectedSuffix);
        }
    }
    ReportChar(Report, '\n');
    ExFreePoolWithTag(NameInfo, NTFSCASE_TAG);
}

static
VOID
ReportFileInformationClass(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ HANDLE FileHandle,
    _In_ FILE_INFORMATION_CLASS InformationClass,
    _In_ PCSTR Tag,
    _In_opt_ PCWSTR ExpectedName,
    _Out_opt_ PBOOLEAN Match)
{
    UCHAR Storage[4096];
    PFILE_NAME_INFORMATION NameInfo = (PFILE_NAME_INFORMATION)Storage;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Name;
    NTSTATUS Status;

    RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
    if (Match != NULL)
    {
        *Match = FALSE;
    }
    RtlZeroMemory(Storage, sizeof(Storage));
    Status = ZwQueryInformationFile(FileHandle,
                                    &IoStatusBlock,
                                    Storage,
                                    sizeof(Storage),
                                    InformationClass);
    ReportText(Report, Tag);
    ReportText(Report, " status=");
    ReportStatus(Report, Status);
    ReportText(Report, " iosb=");
    ReportStatus(Report, IoStatusBlock.Status);
    ReportText(Report, " information=0x");
    ReportHex64(Report, (ULONG64)IoStatusBlock.Information);
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
    {
        Name.Buffer = NameInfo->FileName;
        Name.Length = Name.MaximumLength = (USHORT)min(NameInfo->FileNameLength,
                                                       sizeof(Storage) - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName));
        ReportText(Report, " declaredlen=");
        ReportDecimal(Report, NameInfo->FileNameLength);
        ReportText(Report, " text=");
        ReportUnicodeText(Report, &Name);
        ReportText(Report, " hex=");
        ReportUnicodeHex(Report, &Name);
        if (Match != NULL)
        {
            *Match = UnicodeExactMatch(&Name, ExpectedName);
        }
    }
    ReportChar(Report, '\n');
}

static
NTSTATUS
QueryAlternateName(
    _In_ HANDLE FileHandle,
    _Out_ PNTSTATUS IoStatusOut,
    _Out_ PULONG InformationOut,
    _Out_writes_(NameCapacity) PWCHAR Name,
    _In_ ULONG NameCapacity,
    _Out_ PULONG NameLength)
{
    UCHAR Storage[512];
    PFILE_NAME_INFORMATION NameInfo = (PFILE_NAME_INFORMATION)Storage;
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG CopyLength;
    NTSTATUS Status;

    RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
    RtlZeroMemory(Storage, sizeof(Storage));
    Status = ZwQueryInformationFile(FileHandle,
                                    &IoStatusBlock,
                                    Storage,
                                    sizeof(Storage),
                                    FileAlternateNameInformation);
    *IoStatusOut = IoStatusBlock.Status;
    *InformationOut = (ULONG)IoStatusBlock.Information;
    *NameLength = 0;
    if (NameCapacity != 0)
    {
        Name[0] = UNICODE_NULL;
    }
    if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW) &&
        IoStatusBlock.Information >= FIELD_OFFSET(FILE_NAME_INFORMATION, FileName))
    {
        *NameLength = NameInfo->FileNameLength;
        CopyLength = min((ULONG)NameInfo->FileNameLength,
                         (ULONG)sizeof(Storage) - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName));
        CopyLength = min(CopyLength, (NameCapacity - 1) * sizeof(WCHAR));
        CopyLength &= ~(sizeof(WCHAR) - 1);
        if (CopyLength != 0)
        {
            RtlCopyMemory(Name, NameInfo->FileName, CopyLength);
            Name[CopyLength / sizeof(WCHAR)] = UNICODE_NULL;
        }
    }
    return Status;
}

static
VOID
ReportFltName(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PFILE_OBJECT FileObject,
    _In_ FLT_FILE_NAME_OPTIONS Options,
    _In_opt_ PCWSTR ExpectedSuffix,
    _Out_opt_ PBOOLEAN Match,
    _Out_opt_ PNTSTATUS StatusOut)
{
    PFLT_FILE_NAME_INFORMATION NameInfo = NULL;
    NTSTATUS Status;
    NTSTATUS ParseStatus = STATUS_UNSUCCESSFUL;

    if (Match != NULL)
    {
        *Match = FALSE;
    }
    Status = FltGetFileNameInformationUnsafe(FileObject, NULL, Options, &NameInfo);
    if (StatusOut != NULL)
    {
        *StatusOut = Status;
    }
    ReportText(Report, "FLT unsafe options=0x");
    ReportHex32(Report, Options);
    ReportText(Report, " status=");
    ReportStatus(Report, Status);
    if (NT_SUCCESS(Status) && NameInfo != NULL)
    {
        ReportText(Report, " size=");
        ReportDecimal(Report, NameInfo->Size);
        ReportText(Report, " format=0x");
        ReportHex32(Report, NameInfo->Format);
        ReportChar(Report, '\n');
        ReportText(Report, "  FLTNAME ");
        ReportUnicodeLine(Report, "name", &NameInfo->Name);
        if (Match != NULL)
        {
            *Match = UnicodeSuffixMatch(&NameInfo->Name, ExpectedSuffix);
        }

        ParseStatus = FltParseFileNameInformation(NameInfo);
        ReportText(Report, "  FLTPARSE status=");
        ReportStatus(Report, ParseStatus);
        ReportText(Report, " flags=0x");
        ReportHex16(Report, NameInfo->NamesParsed);
        ReportChar(Report, '\n');
        if (NT_SUCCESS(ParseStatus))
        {
            ReportUnicodeLine(Report, "  FLTPART volume", &NameInfo->Volume);
            ReportUnicodeLine(Report, "  FLTPART parent", &NameInfo->ParentDir);
            ReportUnicodeLine(Report, "  FLTPART final", &NameInfo->FinalComponent);
            ReportUnicodeLine(Report, "  FLTPART stream", &NameInfo->Stream);
        }
        FltReleaseFileNameInformation(NameInfo);
    }
    else
    {
        ReportChar(Report, '\n');
    }
}

static
VOID
ReportPathProbe(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCWSTR Path,
    _In_opt_ PCWSTR ExpectedName,
    _In_opt_ PCWSTR ExpectedSuffix,
    _Out_opt_ PNTFSCASE_RESULT Result)
{
    UNICODE_STRING PathName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle = NULL;
    PFILE_OBJECT FileObject = NULL;
    NTSTATUS Status;

    if (Result != NULL)
    {
        RtlZeroMemory(Result, sizeof(*Result));
    }
    RtlInitUnicodeString(&PathName, Path);
    InitializeObjectAttributes(&ObjectAttributes,
                               &PathName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwCreateFile(&FileHandle,
                          FILE_READ_ATTRIBUTES,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN,
                          0,
                          NULL,
                          0);
    ReportText(Report, "PATH ");
    ReportUnicodeText(Report, &PathName);
    ReportText(Report, " zwcreate=");
    ReportStatus(Report, Status);
    ReportText(Report, " iosb=");
    ReportStatus(Report, IoStatusBlock.Status);
    ReportChar(Report, '\n');
    if (!NT_SUCCESS(Status))
    {
        if (Result != NULL)
        {
            Result->OpenStatus = Status;
        }
        return;
    }

    Status = ObReferenceObjectByHandle(FileHandle,
                                       FILE_READ_ATTRIBUTES,
                                       NULL,
                                       KernelMode,
                                       (PVOID *)&FileObject,
                                       NULL);
    ReportText(Report, "  OBREF status=");
    ReportStatus(Report, Status);
    ReportChar(Report, '\n');
    if (!NT_SUCCESS(Status))
    {
        ZwClose(FileHandle);
        return;
    }

    if (Result != NULL)
    {
        Result->OpenStatus = STATUS_SUCCESS;
        Result->FileObjectMatch = UnicodeExactMatch(&FileObject->FileName, ExpectedName);
    }
    ReportUnicodeLine(Report, "  FO filename", &FileObject->FileName);
    if (FileObject->DeviceObject != NULL)
    {
        ReportObjectName(Report, "  FO devobject", FileObject->DeviceObject, NULL, NULL);
    }
    else
    {
        ReportText(Report, "  FO devobject null\n");
    }
    ReportObjectName(Report, "  FO relateddevice", IoGetRelatedDeviceObject(FileObject), NULL, NULL);
    ReportObjectName(Report, "  FO objectname", FileObject, ExpectedSuffix,
                     Result != NULL ? &Result->ObjectNameMatch : NULL);

    ReportFileInformationClass(Report, FileHandle, FileNameInformation, "  FSCLASS FileNameInformation", ExpectedName,
                               Result != NULL ? &Result->FileNameInfoMatch : NULL);
    ReportFileInformationClass(Report, FileHandle, FileNormalizedNameInformation, "  FSCLASS FileNormalizedNameInformation", ExpectedName,
                               Result != NULL ? &Result->NormalizedInfoMatch : NULL);
    ReportFileInformationClass(Report, FileHandle, FileAlternateNameInformation, "  FSCLASS FileAlternateNameInformation", NULL, NULL);
    if (Result != NULL)
    {
        NTSTATUS AlternateIoStatus;
        ULONG AlternateInformation;

        Result->AlternateStatus = QueryAlternateName(FileHandle,
                                                     &AlternateIoStatus,
                                                     &AlternateInformation,
                                                     Result->AlternateName,
                                                     RTL_NUMBER_OF(Result->AlternateName),
                                                     &Result->AlternateLength);
        Result->AlternatePresent = NT_SUCCESS(Result->AlternateStatus) &&
                                   Result->AlternateLength != 0 &&
                                   Result->AlternateLength < sizeof(Result->AlternateName);
    }

    ReportFltName(Report, FileObject, 0x102, ExpectedSuffix,
                  Result != NULL ? &Result->FltOpenedMatch : NULL, NULL);
    ReportFltName(Report, FileObject, 0x101, ExpectedSuffix,
                  Result != NULL ? &Result->FltNormalizedMatch : NULL, NULL);
    ReportFltName(Report, FileObject, 0x301, NULL, NULL, NULL);
    ReportFltName(Report, FileObject, 0x103, NULL, NULL,
                  Result != NULL ? &Result->FltShortStatus : NULL);
    ReportFltName(Report, FileObject, 0x303, NULL, NULL,
                  Result != NULL ? &Result->FltShortFilesystemStatus : NULL);

    ObfDereferenceObject(FileObject);
    ZwClose(FileHandle);
}


static
NTSTATUS
WriteReport(
    _In_ PNTFSCASE_REPORT Report)
{
    UNICODE_STRING ReportPath;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&ReportPath, NTFSCASE_REPORT_PATH);
    InitializeObjectAttributes(&ObjectAttributes,
                               &ReportPath,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwCreateFile(&FileHandle,
                          FILE_WRITE_DATA | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          0,
                          FILE_OVERWRITE_IF,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = ZwWriteFile(FileHandle,
                         NULL,
                         NULL,
                         NULL,
                         &IoStatusBlock,
                         Report->Bytes,
                         Report->Length,
                         NULL,
                         NULL);
    ZwClose(FileHandle);
    return NT_SUCCESS(Status) ? IoStatusBlock.Status : Status;
}

static
NTSTATUS
CreateTestDirectory(
    _In_ PCWSTR Path)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwCreateFile(&Handle,
                          FILE_LIST_DIRECTORY | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_DIRECTORY,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN_IF,
                          FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (NT_SUCCESS(Status))
    {
        ZwClose(Handle);
    }
    return Status;
}

static
NTSTATUS
CreateTestFile(
    _In_ PCWSTR Path)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwCreateFile(&Handle,
                          FILE_WRITE_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN_IF,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (NT_SUCCESS(Status))
    {
        ZwClose(Handle);
    }
    return Status;
}

static
NTSTATUS
OpenProbeFile(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG CreateOptions,
    _Out_ PHANDLE FileHandle)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
    return ZwCreateFile(FileHandle,
                        DesiredAccess,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        NULL,
                        FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN,
                        CreateOptions,
                        NULL,
                        0);
}

static
VOID
ReportAlternateBufferSizes(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCWSTR Path,
    _In_ ULONG FullLength)
{
    static CONST ULONG FixedLengths[] = {0, 3, 4, 5, 6, 7, 8, 9, 10, 12};
    UCHAR Storage[160];
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle = NULL;
    NTSTATUS Status;
    ULONG Index;
    ULONG Length;

    Status = OpenProbeFile(Path, FILE_READ_ATTRIBUTES, FILE_NON_DIRECTORY_FILE, &FileHandle);
    ReportText(Report, "ALTBUF-open status=");
    ReportStatus(Report, Status);
    ReportChar(Report, '\n');
    if (!NT_SUCCESS(Status))
    {
        return;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(FixedLengths) + 3; Index++)
    {
        if (Index < RTL_NUMBER_OF(FixedLengths))
        {
            Length = FixedLengths[Index];
        }
        else if (Index == RTL_NUMBER_OF(FixedLengths))
        {
            Length = FullLength > 0 ? FullLength - 1 : 0;
        }
        else if (Index == RTL_NUMBER_OF(FixedLengths) + 1)
        {
            Length = FullLength;
        }
        else
        {
            Length = FullLength + 1;
        }
        if (Length > sizeof(Storage))
        {
            continue;
        }
        RtlZeroMemory(Storage, sizeof(Storage));
        RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
        Status = ZwQueryInformationFile(FileHandle,
                                        &IoStatusBlock,
                                        Storage,
                                        Length,
                                        FileAlternateNameInformation);
        ReportText(Report, "ALTBUF length=");
        ReportDecimal(Report, Length);
        ReportText(Report, " status=");
        ReportStatus(Report, Status);
        ReportText(Report, " iosb=");
        ReportStatus(Report, IoStatusBlock.Status);
        ReportText(Report, " information=0x");
        ReportHex64(Report, (ULONG64)IoStatusBlock.Information);
        if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW) &&
            IoStatusBlock.Information >= FIELD_OFFSET(FILE_NAME_INFORMATION, FileName))
        {
            PFILE_NAME_INFORMATION NameInfo = (PFILE_NAME_INFORMATION)Storage;
            UNICODE_STRING Name;

            Name.Buffer = NameInfo->FileName;
            Name.Length = Name.MaximumLength = (USHORT)min(NameInfo->FileNameLength,
                                                           (ULONG)sizeof(Storage) - FIELD_OFFSET(FILE_NAME_INFORMATION, FileName));
            ReportText(Report, " declaredlen=");
            ReportDecimal(Report, NameInfo->FileNameLength);
            ReportText(Report, " text=");
            ReportUnicodeText(Report, &Name);
            ReportText(Report, " hex=");
            ReportUnicodeHex(Report, &Name);
        }
        ReportChar(Report, '\n');
    }
    ZwClose(FileHandle);
}

static
VOID
ReportStripShortNameProbe(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCWSTR Path)
{
    FILE_NAME_INFORMATION ShortName;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle = NULL;
    NTSTATUS Status;

    ReportText(Report, "SHORT-STRIP-BEGIN\n");
    Status = OpenProbeFile(Path,
                           DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                           FILE_NON_DIRECTORY_FILE | FILE_OPEN_FOR_BACKUP_INTENT,
                           &FileHandle);
    ReportText(Report, "STRIP open status=");
    ReportStatus(Report, Status);
    ReportChar(Report, '\n');
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&ShortName, sizeof(ShortName));
        RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
        Status = ZwSetInformationFile(FileHandle,
                                      &IoStatusBlock,
                                      &ShortName,
                                      sizeof(ShortName),
                                      FileShortNameInformation);
        ReportText(Report, "STRIP set-zero status=");
        ReportStatus(Report, Status);
        ReportText(Report, " iosb=");
        ReportStatus(Report, IoStatusBlock.Status);
        ReportText(Report, " information=0x");
        ReportHex64(Report, (ULONG64)IoStatusBlock.Information);
        ReportChar(Report, '\n');
        ZwClose(FileHandle);
    }
    ReportPathProbe(Report, Path, NULL, NULL, NULL);
    ReportText(Report, "SHORT-STRIP-END\n");
}

static
VOID
ReportOpenByIdProbe(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCWSTR Path)
{
    FILE_INTERNAL_INFORMATION Internal;
    IO_STATUS_BLOCK IoStatusBlock;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING IdName;
    HANDLE FileHandle = NULL;
    HANDLE RootHandle = NULL;
    HANDLE IdHandle = NULL;
    NTSTATUS Status;

    ReportText(Report, "OPENBYID-BEGIN\n");
    Status = OpenProbeFile(Path, FILE_READ_ATTRIBUTES, FILE_NON_DIRECTORY_FILE, &FileHandle);
    ReportText(Report, "OPENBYID base-open status=");
    ReportStatus(Report, Status);
    ReportChar(Report, '\n');
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
    Status = ZwQueryInformationFile(FileHandle,
                                    &IoStatusBlock,
                                    &Internal,
                                    sizeof(Internal),
                                    FileInternalInformation);
    ReportText(Report, "OPENBYID internal status=");
    ReportStatus(Report, Status);
    ReportText(Report, " fileid=0x");
    if (NT_SUCCESS(Status))
    {
        ReportHex64(Report, (ULONG64)Internal.IndexNumber.QuadPart);
    }
    else
    {
        ReportHex64(Report, 0);
    }
    ReportChar(Report, '\n');
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = OpenProbeFile(L"\\??\\C:",
                           FILE_READ_ATTRIBUTES,
                           FILE_OPEN_FOR_BACKUP_INTENT,
                           &RootHandle);
    ReportText(Report, "OPENBYID volume-open status=");
    ReportStatus(Report, Status);
    ReportChar(Report, '\n');
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    IdName.Length = IdName.MaximumLength = sizeof(Internal.IndexNumber);
    IdName.Buffer = (PWCHAR)&Internal.IndexNumber;
    InitializeObjectAttributes(&ObjectAttributes,
                               &IdName,
                               OBJ_KERNEL_HANDLE,
                               RootHandle,
                               NULL);
    RtlZeroMemory(&IoStatusBlock, sizeof(IoStatusBlock));
    Status = ZwCreateFile(&IdHandle,
                          FILE_READ_ATTRIBUTES,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FILE_OPEN_BY_FILE_ID,
                          NULL,
                          0);
    ReportText(Report, "OPENBYID id-open status=");
    ReportStatus(Report, Status);
    ReportText(Report, " iosb=");
    ReportStatus(Report, IoStatusBlock.Status);
    ReportChar(Report, '\n');
    if (NT_SUCCESS(Status))
    {
        ReportFileInformationClass(Report, IdHandle, FileAlternateNameInformation,
                                   "OPENBYID FileAlternateNameInformation", NULL, NULL);
        ZwClose(IdHandle);
    }

Done:
    if (RootHandle)
        ZwClose(RootHandle);
    if (FileHandle)
        ZwClose(FileHandle);
    ReportText(Report, "OPENBYID-END\n");
}

static
VOID
ReportCheck(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ PCSTR Name,
    _In_ BOOLEAN Pass,
    _In_ NTSTATUS Status)
{
    ReportText(Report, "CHECK ");
    ReportText(Report, Name);
    ReportText(Report, " result=");
    ReportText(Report, Pass ? "pass" : "fail");
    ReportText(Report, " status=");
    ReportStatus(Report, Status);
    ReportChar(Report, '\n');
}

static
VOID
RunProbes(
    _Inout_ PNTFSCASE_REPORT Report,
    _In_ NTSTATUS RegistryStatus,
    _In_ NTSTATUS RegisterStatus,
    _In_ NTSTATUS StartStatus)
{
    static PCWSTR RootDir = L"\\??\\C:\\NtfsCaseProbeZq";
    static PCWSTR SubDir = L"\\??\\C:\\NtfsCaseProbeZq\\MiXeDq";
    static PCWSTR ExactFile = L"\\??\\C:\\NtfsCaseProbeZq\\MiXeDq\\FooBarQ.TXT";
    static PCWSTR LowerFile = L"\\??\\C:\\ntfscaseprobezq\\mixedq\\foobarq.txt";
    static PCWSTR ExpectedName = L"\\NtfsCaseProbeZq\\MiXeDq\\FooBarQ.TXT";
    static PCWSTR LongFile = L"\\??\\C:\\NtfsCaseProbeZq\\MiXeDq\\VeryLongFileNameQ.txt";
    static PCWSTR LongAds = L"\\??\\C:\\NtfsCaseProbeZq\\MiXeDq\\VeryLongFileNameQ.txt:AltStreamQ";
    static PCWSTR ProgramFiles = L"\\??\\C:\\Program Files";
    static PCWSTR ProgramFilesShort = L"\\??\\C:\\progra~1";
    static PCWSTR ExpectedShort = L"VERYLO~1.TXT";
    static PCWSTR ShortPathPrefix = L"\\??\\C:\\NtfsCaseProbeZq\\MiXeDq\\";
    WCHAR ShortPath[160];
    NTFSCASE_RESULT Lower;
    NTFSCASE_RESULT Exact;
    NTFSCASE_RESULT Long;
    NTFSCASE_RESULT LongShortOpen;
    NTFSCASE_RESULT Program;
    NTFSCASE_RESULT ProgramShort;
    NTSTATUS RootStatus;
    NTSTATUS SubStatus;
    NTSTATUS FileStatus;
    NTSTATUS LongStatus;
    NTSTATUS AdsStatus;
    BOOLEAN FixtureCreated;
    BOOLEAN ExactShortMatches;
    BOOLEAN ProgramInvariant;
    UNICODE_STRING ExpectedShortString;
    UNICODE_STRING CapturedShortString;
    UNICODE_STRING ProgramAltString;
    UNICODE_STRING ProgramExpectedString;
    ULONG PrefixChars;
    ULONG AlternateChars;
    ULONG FullLength;

    ReportText(Report, "NTFSCASE-BEGIN version=3\n");
    ReportText(Report, "DRIVER registry=");
    ReportStatus(Report, RegistryStatus);
    ReportText(Report, " register=");
    ReportStatus(Report, RegisterStatus);
    ReportText(Report, " startfilter=");
    ReportStatus(Report, StartStatus);
    ReportChar(Report, '\n');

    RootStatus = CreateTestDirectory(RootDir);
    SubStatus = NT_SUCCESS(RootStatus) ? CreateTestDirectory(SubDir) : RootStatus;
    FileStatus = NT_SUCCESS(SubStatus) ? CreateTestFile(ExactFile) : SubStatus;
    LongStatus = NT_SUCCESS(FileStatus) ? CreateTestFile(LongFile) : FileStatus;
    AdsStatus = NT_SUCCESS(LongStatus) ? CreateTestFile(LongAds) : LongStatus;
    FixtureCreated = NT_SUCCESS(RootStatus) && NT_SUCCESS(SubStatus) &&
                     NT_SUCCESS(FileStatus) && NT_SUCCESS(LongStatus);
    ReportText(Report, "FIXTURE root=");
    ReportStatus(Report, RootStatus);
    ReportText(Report, " subdir=");
    ReportStatus(Report, SubStatus);
    ReportText(Report, " file=");
    ReportStatus(Report, FileStatus);
    ReportText(Report, " longfile=");
    ReportStatus(Report, LongStatus);
    ReportText(Report, " ads=");
    ReportStatus(Report, AdsStatus);
    ReportChar(Report, '\n');

    RtlZeroMemory(&Lower, sizeof(Lower));
    RtlZeroMemory(&Exact, sizeof(Exact));
    RtlZeroMemory(&Long, sizeof(Long));
    RtlZeroMemory(&LongShortOpen, sizeof(LongShortOpen));
    RtlZeroMemory(&Program, sizeof(Program));
    RtlZeroMemory(&ProgramShort, sizeof(ProgramShort));
    Lower.OpenStatus = STATUS_UNSUCCESSFUL;
    Exact.OpenStatus = STATUS_UNSUCCESSFUL;
    Long.OpenStatus = STATUS_UNSUCCESSFUL;
    LongShortOpen.OpenStatus = STATUS_UNSUCCESSFUL;
    Program.OpenStatus = STATUS_UNSUCCESSFUL;
    ProgramShort.OpenStatus = STATUS_UNSUCCESSFUL;
    ExactShortMatches = FALSE;
    if (FixtureCreated)
    {
        ReportPathProbe(Report, LowerFile, ExpectedName, ExpectedName, &Lower);
        ReportPathProbe(Report, ExactFile, ExpectedName, ExpectedName, &Exact);
        ReportPathProbe(Report, LongFile, NULL, NULL, &Long);
        if (Long.AlternatePresent)
        {
            PrefixChars = 0;
            while (ShortPathPrefix[PrefixChars] != UNICODE_NULL)
                PrefixChars++;
            AlternateChars = Long.AlternateLength / sizeof(WCHAR);
            if (PrefixChars + AlternateChars + 1 <= RTL_NUMBER_OF(ShortPath))
            {
                RtlCopyMemory(ShortPath, ShortPathPrefix, PrefixChars * sizeof(WCHAR));
                RtlCopyMemory(&ShortPath[PrefixChars], Long.AlternateName, Long.AlternateLength);
                ShortPath[PrefixChars + AlternateChars] = UNICODE_NULL;
                ReportPathProbe(Report, ShortPath, NULL, NULL, &LongShortOpen);
            }
        }
        FullLength = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Long.AlternateLength;
        if (Long.AlternateLength != 0)
            ReportAlternateBufferSizes(Report, LongFile, FullLength);
        ReportOpenByIdProbe(Report, LongFile);
        ReportPathProbe(Report, LongAds, NULL, NULL, NULL);
    }

    ReportText(Report, "PROGRAM-FILES-PROBE-BEGIN\n");
    ReportPathProbe(Report, ProgramFilesShort, NULL, NULL, &ProgramShort);
    ReportPathProbe(Report, ProgramFiles, NULL, NULL, &Program);
    ReportText(Report, "PROGRAM-FILES-PROBE-END\n");

    if (FixtureCreated)
    {
        ReportStripShortNameProbe(Report, LongFile);
    }

    RtlInitUnicodeString(&ExpectedShortString, ExpectedShort);
    CapturedShortString.Buffer = Long.AlternateName;
    CapturedShortString.Length = CapturedShortString.MaximumLength = (USHORT)Long.AlternateLength;
    ExactShortMatches = Long.AlternatePresent &&
                        RtlEqualUnicodeString(&CapturedShortString, &ExpectedShortString, FALSE);
    ProgramAltString.Buffer = Program.AlternateName;
    ProgramAltString.Length = ProgramAltString.MaximumLength = (USHORT)Program.AlternateLength;
    RtlInitUnicodeString(&ProgramExpectedString, L"PROGRA~1");
    if (NT_SUCCESS(ProgramShort.OpenStatus))
    {
        ProgramInvariant = NT_SUCCESS(Program.AlternateStatus) &&
                           RtlEqualUnicodeString(&ProgramAltString, &ProgramExpectedString, FALSE);
    }
    else
    {
        ProgramInvariant = Program.AlternateStatus == STATUS_OBJECT_NAME_NOT_FOUND;
    }

    ReportCheck(Report, "fixture-created", FixtureCreated, LongStatus);
    ReportCheck(Report, "lower-open-succeeds", NT_SUCCESS(Lower.OpenStatus), Lower.OpenStatus);
    ReportCheck(Report, "fileobject-on-disk-case", Lower.FileObjectMatch, Lower.OpenStatus);
    ReportCheck(Report, "filename-info-on-disk-case", Lower.FileNameInfoMatch, Lower.OpenStatus);
    ReportCheck(Report, "objectname-on-disk-case", Lower.ObjectNameMatch, Lower.OpenStatus);
    ReportCheck(Report, "flt-opened-on-disk-case", Lower.FltOpenedMatch, Lower.OpenStatus);
    ReportCheck(Report, "flt-normalized-on-disk-case", Lower.FltNormalizedMatch, Lower.OpenStatus);
    ReportCheck(Report, "self-short-alternate", NT_SUCCESS(Exact.AlternateStatus) &&
                Exact.AlternateLength == 22 && RtlEqualMemory(Exact.AlternateName, L"FooBarQ.TXT", 22),
                Exact.AlternateStatus);
    ReportCheck(Report, "long-alternate-created", ExactShortMatches, Long.AlternateStatus);
    ReportCheck(Report, "generated-short-open", NT_SUCCESS(LongShortOpen.OpenStatus), LongShortOpen.OpenStatus);
    ReportCheck(Report, "flt-short-default", NT_SUCCESS(Exact.FltShortStatus), Exact.FltShortStatus);
    ReportCheck(Report, "flt-short-filesystem", NT_SUCCESS(Exact.FltShortFilesystemStatus), Exact.FltShortFilesystemStatus);
    ReportCheck(Report, "program-files-alternate-state", ProgramInvariant, Program.AlternateStatus);
    ReportCheck(Report, "exact-open-control", NT_SUCCESS(Exact.OpenStatus) && Exact.FileObjectMatch &&
                Exact.FileNameInfoMatch && Exact.FltOpenedMatch, Exact.OpenStatus);
    ReportText(Report, "NTFSCASE-END\n");
}

static
VOID
NTAPI
NtfsCaseDriverUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (NtfsCaseFilter != NULL)
    {
        FltUnregisterFilter(NtfsCaseFilter);
        NtfsCaseFilter = NULL;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    PNTFSCASE_REPORT Report;
    NTSTATUS RegistryStatus;
    NTSTATUS RegisterStatus = STATUS_SUCCESS;
    NTSTATUS StartStatus = STATUS_SUCCESS;
    NTSTATUS WriteStatus;

    PAGED_CODE();

    RegistryStatus = WriteInstanceRegistry(RegistryPath);
    if (NT_SUCCESS(RegistryStatus))
    {
        RegisterStatus = FltRegisterFilter(DriverObject, &NtfsCaseRegistration, &NtfsCaseFilter);
        if (NT_SUCCESS(RegisterStatus))
        {
            StartStatus = FltStartFiltering(NtfsCaseFilter);
            if (!NT_SUCCESS(StartStatus))
            {
                FltUnregisterFilter(NtfsCaseFilter);
                NtfsCaseFilter = NULL;
            }
        }
        else
        {
            NtfsCaseFilter = NULL;
        }
    }

    Report = ExAllocatePoolZero(PagedPool, sizeof(*Report), NTFSCASE_TAG);
    if (Report != NULL)
    {
        RunProbes(Report, RegistryStatus, RegisterStatus, StartStatus);
        WriteStatus = WriteReport(Report);
        ExFreePoolWithTag(Report, NTFSCASE_TAG);
    }
    else
    {
        WriteStatus = STATUS_INSUFFICIENT_RESOURCES;
    }

    DbgPrint("ntfscase: registry=%lx register=%lx start=%lx report=%lx\n",
             RegistryStatus,
             RegisterStatus,
             StartStatus,
             WriteStatus);

    DriverObject->DriverUnload = NtfsCaseDriverUnload;
    if (!NT_SUCCESS(RegistryStatus))
    {
        return RegistryStatus;
    }
    if (!NT_SUCCESS(RegisterStatus))
    {
        return RegisterStatus;
    }
    return StartStatus;
}
