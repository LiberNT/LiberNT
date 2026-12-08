/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exact byte probe for filter manager and process image paths
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <ntifs.h>
#include <fltkernel.h>

#define PATHLEG_TAG 'gelP'
#define REPORT_CAPACITY 65536
#define PATHLEG_ALTITUDE L"370205"
#define PATHLEG_INSTANCE_NAME L"Pathleg Instance"
#define PATHLEG_REPORT_PATH L"\\??\\C:\\pathleg-report.txt"

typedef struct _PATHLEG_REPORT
{
    CHAR Bytes[REPORT_CAPACITY];
    ULONG Length;
} PATHLEG_REPORT, *PPATHLEG_REPORT;

static PFLT_FILTER PathlegFilter;
static ULONG ZeroStreamCount;
static ULONG ZeroStreamNonNullCount;
static BOOLEAN SystemImageSeen;
static NTSTATUS SystemImageStatus;
static BOOLEAN SystemImageReturned;
static BOOLEAN SystemImageBufferNull;
static USHORT SystemImageLength;

static
VOID
ReportRaw(
    _Inout_ PPATHLEG_REPORT Report,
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
    _Inout_ PPATHLEG_REPORT Report,
    _In_ PCSTR Text)
{
    ReportRaw(Report, Text, (ULONG)strlen(Text));
}

static
VOID
ReportChar(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ CHAR Char)
{
    ReportRaw(Report, &Char, sizeof(Char));
}

static
VOID
ReportHexNibble(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ UCHAR Value)
{
    static CONST CHAR Hex[] = "0123456789abcdef";

    ReportChar(Report, Hex[Value & 0xf]);
}

static
VOID
ReportHex8(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ UCHAR Value)
{
    ReportHexNibble(Report, Value >> 4);
    ReportHexNibble(Report, Value);
}

static
VOID
ReportHex16(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ USHORT Value)
{
    ReportHex8(Report, (UCHAR)(Value >> 8));
    ReportHex8(Report, (UCHAR)Value);
}

static
VOID
ReportHex32(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ ULONG Value)
{
    ReportHex16(Report, (USHORT)(Value >> 16));
    ReportHex16(Report, (USHORT)Value);
}

static
VOID
ReportHex64(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ ULONG64 Value)
{
    ReportHex32(Report, (ULONG)(Value >> 32));
    ReportHex32(Report, (ULONG)Value);
}

static
VOID
ReportDecimal(
    _Inout_ PPATHLEG_REPORT Report,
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
    _Inout_ PPATHLEG_REPORT Report,
    _In_ NTSTATUS Status)
{
    ReportText(Report, "0x");
    ReportHex32(Report, (ULONG)Status);
}

static
VOID
ReportUnicodeText(
    _Inout_ PPATHLEG_REPORT Report,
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
    _Inout_ PPATHLEG_REPORT Report,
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
    _Inout_ PPATHLEG_REPORT Report,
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
                                   PATHLEG_INSTANCE_NAME,
                                   sizeof(PATHLEG_INSTANCE_NAME));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlCopyMemory(Path, RegistryPath->Buffer, RegistryPath->Length);
    PathString.Length = RegistryPath->Length;
    Path[PathString.Length / sizeof(WCHAR)] = UNICODE_NULL;
    if (!NT_SUCCESS(RtlAppendUnicodeToString(&PathString, L"\\Instances\\" PATHLEG_INSTANCE_NAME)))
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
                                   PATHLEG_ALTITUDE,
                                   sizeof(PATHLEG_ALTITUDE));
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
PathlegInstanceSetup(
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
PathlegFilterUnload(
    _In_ FLT_FILTER_UNLOAD_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(Flags);

    if (PathlegFilter != NULL)
    {
        FltUnregisterFilter(PathlegFilter);
        PathlegFilter = NULL;
    }
    return STATUS_SUCCESS;
}

static CONST FLT_REGISTRATION PathlegRegistration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    NULL,
    NULL,
    PathlegFilterUnload,
    PathlegInstanceSetup,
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
    _Inout_ PPATHLEG_REPORT Report,
    _In_ PCSTR Tag,
    _In_ PVOID Object)
{
    POBJECT_NAME_INFORMATION NameInfo;
    ULONG Needed = 0;
    NTSTATUS Status;

    NameInfo = ExAllocatePoolWithTag(PagedPool, 2048, PATHLEG_TAG);
    if (NameInfo == NULL)
    {
        ReportText(Report, Tag);
        ReportText(Report, " status=0xc0000017\n");
        return;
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
    }
    ReportChar(Report, '\n');
    ExFreePoolWithTag(NameInfo, PATHLEG_TAG);
}

static
VOID
ReportSymbolicLink(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ PCWSTR LinkPath)
{
    WCHAR TargetBuffer[256];
    UNICODE_STRING LinkName, Target;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE LinkHandle = NULL;
    ULONG Returned = 0;
    NTSTATUS Status;

    RtlInitUnicodeString(&LinkName, LinkPath);
    InitializeObjectAttributes(&ObjectAttributes,
                               &LinkName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwOpenSymbolicLinkObject(&LinkHandle, GENERIC_READ, &ObjectAttributes);
    ReportText(Report, "LINK path=");
    ReportUnicodeText(Report, &LinkName);
    ReportText(Report, " open=");
    ReportStatus(Report, Status);
    if (NT_SUCCESS(Status))
    {
        RtlInitEmptyUnicodeString(&Target, TargetBuffer, sizeof(TargetBuffer) - sizeof(WCHAR));
        Status = ZwQuerySymbolicLinkObject(LinkHandle, &Target, &Returned);
        ReportText(Report, " query=");
        ReportStatus(Report, Status);
        ReportText(Report, " returned=");
        ReportDecimal(Report, Returned);
        ReportText(Report, " target=");
        ReportUnicodeText(Report, &Target);
        ReportText(Report, " hex=");
        ReportUnicodeHex(Report, &Target);
        ZwClose(LinkHandle);
    }
    ReportChar(Report, '\n');
}

static
VOID
ReportFileInformationClass(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ HANDLE FileHandle,
    _In_ FILE_INFORMATION_CLASS InformationClass,
    _In_ PCSTR Tag)
{
    UCHAR Storage[4096];
    PFILE_NAME_INFORMATION NameInfo = (PFILE_NAME_INFORMATION)Storage;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Name;
    NTSTATUS Status;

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
    }
    ReportChar(Report, '\n');
}

static
VOID
ReportFltName(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ PFILE_OBJECT FileObject,
    _In_ FLT_FILE_NAME_OPTIONS Options)
{
    PFLT_FILE_NAME_INFORMATION NameInfo = NULL;
    NTSTATUS Status;
    NTSTATUS ParseStatus = STATUS_UNSUCCESSFUL;

    Status = FltGetFileNameInformationUnsafe(FileObject, NULL, Options, &NameInfo);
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

        ParseStatus = FltParseFileNameInformation(NameInfo);
        ReportText(Report, "  FLTPARSE status=");
        ReportStatus(Report, ParseStatus);
        ReportText(Report, " flags=0x");
        ReportHex16(Report, NameInfo->NamesParsed);
        ReportChar(Report, '\n');
        if (NT_SUCCESS(ParseStatus))
        {
            if (NameInfo->Stream.Length == 0)
            {
                ZeroStreamCount++;
                if (NameInfo->Stream.Buffer != NULL)
                {
                    ZeroStreamNonNullCount++;
                }
            }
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
    _Inout_ PPATHLEG_REPORT Report,
    _In_ PCWSTR Path)
{
    UNICODE_STRING PathName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle = NULL;
    PFILE_OBJECT FileObject = NULL;
    NTSTATUS Status;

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

    ReportUnicodeLine(Report, "  FO filename", &FileObject->FileName);
    if (FileObject->DeviceObject != NULL)
    {
        ReportObjectName(Report, "  FO devobject", FileObject->DeviceObject);
    }
    else
    {
        ReportText(Report, "  FO devobject null\n");
    }
    ReportObjectName(Report, "  FO relateddevice", IoGetRelatedDeviceObject(FileObject));
    ReportObjectName(Report, "  FO objectname", FileObject);

    ReportFileInformationClass(Report, FileHandle, FileNameInformation, "  FSCLASS FileNameInformation");
    ReportFileInformationClass(Report, FileHandle, FileNormalizedNameInformation, "  FSCLASS FileNormalizedNameInformation");
    ReportFileInformationClass(Report, FileHandle, FileAlternateNameInformation, "  FSCLASS FileAlternateNameInformation");

    ReportFltName(Report, FileObject, 0x102);
    ReportFltName(Report, FileObject, 0x101);
    ReportFltName(Report, FileObject, 0x301);
    ReportFltName(Report, FileObject, 0x103);
    ReportFltName(Report, FileObject, 0x303);

    ObfDereferenceObject(FileObject);
    ZwClose(FileHandle);
}

static
VOID
ReportProcessImage(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ PCSTR Tag,
    _In_ PEPROCESS Process,
    _In_ ULONG ProcessId)
{
    PUNICODE_STRING ImageName = NULL;
    NTSTATUS Status;

    Status = SeLocateProcessImageName(Process, &ImageName);
    if (ProcessId == 4)
    {
        SystemImageSeen = TRUE;
        SystemImageStatus = Status;
        SystemImageReturned = ImageName != NULL;
        SystemImageBufferNull = ImageName != NULL && ImageName->Buffer == NULL;
        SystemImageLength = ImageName != NULL ? ImageName->Length : 0;
    }
    ReportText(Report, "SE ");
    ReportText(Report, Tag);
    ReportText(Report, " pid=");
    ReportDecimal(Report, ProcessId);
    ReportText(Report, " status=");
    ReportStatus(Report, Status);
    if (NT_SUCCESS(Status) && ImageName != NULL)
    {
        ReportText(Report, " text=");
        ReportUnicodeText(Report, ImageName);
        ReportText(Report, " len=");
        ReportDecimal(Report, ImageName->Length);
        ReportText(Report, " hex=");
        ReportUnicodeHex(Report, ImageName);
        ExFreePool(ImageName);
    }
    ReportChar(Report, '\n');
}

static
VOID
ReportProcesses(
    _Inout_ PPATHLEG_REPORT Report)
{
    PEPROCESS Current = PsGetCurrentProcess();
    PEPROCESS Process;
    ULONG_PTR CurrentId;
    ULONG_PTR Pid;
    ULONG Found = 0;

    CurrentId = (ULONG_PTR)PsGetProcessId(Current);
    ReportProcessImage(Report, "current", Current, (ULONG)CurrentId);

    for (Pid = 0; Pid <= 8192 && Found < 18; Pid += 4)
    {
        if (!NT_SUCCESS(PsLookupProcessByProcessId((HANDLE)Pid, &Process)))
        {
            continue;
        }
        ReportProcessImage(Report, "scan", Process, (ULONG)Pid);
        ObfDereferenceObject(Process);
        Found++;
    }
    ReportText(Report, "SE scan entries=");
    ReportDecimal(Report, Found);
    ReportChar(Report, '\n');
}

static
NTSTATUS
WriteReport(
    _In_ PPATHLEG_REPORT Report)
{
    UNICODE_STRING ReportPath;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&ReportPath, PATHLEG_REPORT_PATH);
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
VOID
RunProbes(
    _Inout_ PPATHLEG_REPORT Report,
    _In_ NTSTATUS RegistryStatus,
    _In_ NTSTATUS RegisterStatus,
    _In_ NTSTATUS StartStatus)
{
    ReportText(Report, "PATHLEG-BEGIN version=2\n");
    ReportText(Report, "DRIVER registry=");
    ReportStatus(Report, RegistryStatus);
    ReportText(Report, " register=");
    ReportStatus(Report, RegisterStatus);
    ReportText(Report, " startfilter=");
    ReportStatus(Report, StartStatus);
    ReportChar(Report, '\n');

    ReportSymbolicLink(Report, L"\\??\\C:");
    ReportPathProbe(Report, L"\\??\\C:\\Program Files");
    ReportPathProbe(Report, L"\\??\\C:\\program files");
    ReportPathProbe(Report, L"\\??\\C:\\Program Files\\Avast Software\\Avast");
    ReportPathProbe(Report, L"\\??\\C:\\program files\\avast software\\avast");
    ReportPathProbe(Report, L"\\??\\C:\\ProgramData\\Avast Software\\Avast");
    ReportPathProbe(Report, L"\\??\\C:\\programdata\\avast software\\avast");
    ReportPathProbe(Report, L"\\??\\C:\\Windows");
    ReportPathProbe(Report, L"\\??\\C:\\Windows\\System32\\kernel32.dll");
    ReportProcesses(Report);

    ReportText(Report, "CHECK zero-length-stream-null result=");
    ReportText(Report, ZeroStreamCount != 0 && ZeroStreamNonNullCount == 0 ? "pass" : "fail");
    ReportText(Report, " zero-length=");
    ReportDecimal(Report, ZeroStreamCount);
    ReportText(Report, " nonnull=");
    ReportDecimal(Report, ZeroStreamNonNullCount);
    ReportChar(Report, '\n');

    ReportText(Report, "CHECK system-image-empty result=");
    ReportText(Report,
               SystemImageSeen && NT_SUCCESS(SystemImageStatus) && SystemImageReturned &&
               SystemImageBufferNull && SystemImageLength == 0 ? "pass" : "fail");
    ReportText(Report, " seen=");
    ReportDecimal(Report, SystemImageSeen ? 1 : 0);
    ReportText(Report, " status=");
    ReportStatus(Report, SystemImageStatus);
    ReportText(Report, " object=");
    ReportText(Report, SystemImageReturned ? "nonnull" : "null");
    ReportText(Report, " buffer=");
    ReportText(Report, SystemImageBufferNull ? "null" : "nonnull");
    ReportText(Report, " len=");
    ReportDecimal(Report, SystemImageLength);
    ReportChar(Report, '\n');

    ReportText(Report, "PATHLEG-END\n");
}

static
VOID
NTAPI
PathlegDriverUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (PathlegFilter != NULL)
    {
        FltUnregisterFilter(PathlegFilter);
        PathlegFilter = NULL;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    PPATHLEG_REPORT Report;
    NTSTATUS RegistryStatus;
    NTSTATUS RegisterStatus = STATUS_SUCCESS;
    NTSTATUS StartStatus = STATUS_SUCCESS;
    NTSTATUS WriteStatus;

    PAGED_CODE();

    RegistryStatus = WriteInstanceRegistry(RegistryPath);
    if (NT_SUCCESS(RegistryStatus))
    {
        RegisterStatus = FltRegisterFilter(DriverObject, &PathlegRegistration, &PathlegFilter);
        if (NT_SUCCESS(RegisterStatus))
        {
            StartStatus = FltStartFiltering(PathlegFilter);
            if (!NT_SUCCESS(StartStatus))
            {
                FltUnregisterFilter(PathlegFilter);
                PathlegFilter = NULL;
            }
        }
        else
        {
            PathlegFilter = NULL;
        }
    }

    Report = ExAllocatePoolZero(PagedPool, sizeof(*Report), PATHLEG_TAG);
    if (Report != NULL)
    {
        RunProbes(Report, RegistryStatus, RegisterStatus, StartStatus);
        WriteStatus = WriteReport(Report);
        ExFreePoolWithTag(Report, PATHLEG_TAG);
    }
    else
    {
        WriteStatus = STATUS_INSUFFICIENT_RESOURCES;
    }

    DbgPrint("pathleg: registry=%lx register=%lx start=%lx report=%lx\n",
             RegistryStatus,
             RegisterStatus,
             StartStatus,
             WriteStatus);

    DriverObject->DriverUnload = PathlegDriverUnload;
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
