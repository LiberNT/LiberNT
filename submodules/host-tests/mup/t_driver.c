/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What redirectors and the file system runtime rely on in MUP, driven through its driver object only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/mup/mup.c"
#include "drivers/filesystems/mup/provider.c"
#include "drivers/filesystems/mup/forward.c"
#include "drivers/filesystems/mup/redirect.c"
#include <hostrt.h>

#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE)
#define NAME_CHARS 96

typedef struct _REDIRECTOR
{
    DEVICE_OBJECT Device;
    PCSTR Name;
    BOOLEAN Named;
    FILE_OBJECT File;
    ULONG Queries, Creates, Cleanups, Closes, Others;
    UCHAR LastMajor;
    NTSTATUS QueryStatus, CreateStatus;
    PFILE_OBJECT CreateFile, LastFile;
    CHAR CreateName[NAME_CHARS];
} REDIRECTOR, *PREDIRECTOR;

typedef struct _LINK
{
    CHAR Name[NAME_CHARS];
    CHAR Target[NAME_CHARS];
} LINK;

typedef struct _VALUE
{
    PCSTR Key;
    PCSTR Name;
    ULONG Type;
    PCWSTR Data;
} VALUE;

typedef struct _REGISTRATION
{
    MUP_PROVIDER_REGISTRATION Message;
    WCHAR Name[NAME_CHARS];
} REGISTRATION;

static DRIVER_OBJECT MupDriver, RedirectorDriver;
static PDEVICE_OBJECT Mup;
static CHAR MupName[NAME_CHARS];
static REDIRECTOR Alpha, Beta, Gamma;
static PREDIRECTOR const Redirectors[] = { &Alpha, &Beta, &Gamma };
static LINK Links[8];
static PUNICODE_PREFIX_TABLE_ENTRY Prefixes[8];
static FSRTL_UNC_PROVIDER_REGISTRATION Registration;
static PCSTR Asked[16];
static ULONG AskedCount;

#define SERVICES "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define CONTROL  "\\Registry\\Machine\\System\\CurrentControlSet\\Control\\"

static const VALUE Values[] =
{
    { CONTROL "NetworkProvider\\Order", "ProviderOrder", REG_SZ, L"NoDevice, BetaService\t,Missing,,AlphaService" },
    { SERVICES "NoDevice\\NetworkProvider", "Name", REG_SZ, L"No device" },
    { SERVICES "AlphaService\\NetworkProvider", "DeviceName", REG_SZ, L"\\Device\\Alpha" },
    { SERVICES "BetaService\\NetworkProvider", "DeviceName", REG_SZ, L"\\device\\BETA" },
};

/* ---- names ---- */

static VOID ToAnsi(PCUNICODE_STRING Name, PCHAR Ansi)
{
    USHORT i, Count = Name->Length / sizeof(WCHAR);

    HOST_CHECK(Count < NAME_CHARS);
    for (i = 0; i < Count; i++)
        Ansi[i] = (CHAR)Name->Buffer[i];
    Ansi[Count] = 0;
}

static PREDIRECTOR FindRedirector(PCSTR Name)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Redirectors); i++)
    {
        if (Redirectors[i]->Named && !strcasecmp(Redirectors[i]->Name, Name))
            return Redirectors[i];
    }
    return NULL;
}

static LINK *FindLink(PCSTR Name)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Links); i++)
    {
        if (!strcasecmp(Links[i].Name, Name))
            return &Links[i];
    }
    return NULL;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Target)
{
    CHAR Ansi[NAME_CHARS];
    LINK *Link;

    ToAnsi(Name, Ansi);
    if (FindRedirector(Ansi))
        return STATUS_OBJECT_TYPE_MISMATCH;
    if (FindLink(Ansi))
        return STATUS_OBJECT_NAME_COLLISION;
    Link = FindLink("");
    HOST_CHECK(Link != NULL);
    strcpy(Link->Name, Ansi);
    ToAnsi(Target, Link->Target);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING Name)
{
    CHAR Ansi[NAME_CHARS];
    LINK *Link;

    ToAnsi(Name, Ansi);
    if (FindRedirector(Ansi))
        return STATUS_OBJECT_TYPE_MISMATCH;
    Link = FindLink(Ansi);
    if (!Link)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    memset(Link, 0, sizeof(*Link));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, ULONG DeviceType,
                              ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    HOST_CHECK(Mup == NULL && !Exclusive);
    ToAnsi(DeviceName, MupName);
    Mup = calloc(1, sizeof(DEVICE_OBJECT) + DeviceExtensionSize);
    Mup->DriverObject = DriverObject;
    Mup->DeviceExtension = Mup + 1;
    Mup->DeviceType = DeviceType;
    Mup->Characteristics = DeviceCharacteristics;
    Mup->StackSize = 1;
    *DeviceObject = Mup;
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject)
{
    return FileObject->DeviceObject;
}

/* ---- the device of a redirector opened by its name ---- */

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *FileObject, PDEVICE_OBJECT *DeviceObject)
{
    CHAR Ansi[NAME_CHARS];
    PREDIRECTOR Redirector;

    ToAnsi(Name, Ansi);
    Redirector = FindRedirector(Ansi);
    if (!Redirector)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    ObReferenceObject(&Redirector->File);
    *FileObject = &Redirector->File;
    *DeviceObject = &Redirector->Device;
    return STATUS_SUCCESS;
}

/* ---- registry ---- */

static const VALUE *FindValue(PCSTR Key, PCSTR Name)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
    {
        if (!strcasecmp(Values[i].Key, Key) && (!Name || !strcasecmp(Values[i].Name, Name)))
            return &Values[i];
    }
    return NULL;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    PUNICODE_STRING String = Table->EntryContext;
    UNICODE_STRING Unicode;
    CHAR Key[2 * NAME_CHARS], Ansi[NAME_CHARS];
    const VALUE *Value;
    USHORT Bytes;

    HOST_CHECK(RelativeTo == RTL_REGISTRY_SERVICES || RelativeTo == RTL_REGISTRY_CONTROL);
    HOST_CHECK(Table->Flags == (RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK) &&
               !Table[1].Name && !Table[1].QueryRoutine);
    RtlInitUnicodeString(&Unicode, Path);
    ToAnsi(&Unicode, Ansi);
    snprintf(Key, sizeof(Key), "%s%s", RelativeTo == RTL_REGISTRY_SERVICES ? SERVICES : CONTROL, Ansi);
    RtlInitUnicodeString(&Unicode, Table->Name);
    ToAnsi(&Unicode, Ansi);
    Value = FindValue(Key, Ansi);
    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Value->Type != Table->DefaultType >> RTL_QUERY_REGISTRY_TYPECHECK_SHIFT)
        return STATUS_OBJECT_TYPE_MISMATCH;
    HOST_CHECK(!String->Buffer);
    Bytes = (USHORT)((wcslen(Value->Data) + 1) * sizeof(WCHAR));
    String->Buffer = ExAllocatePoolWithTag(PagedPool, Bytes, 'grtS');
    if (!String->Buffer)
        return STATUS_NO_MEMORY;
    String->MaximumLength = Bytes;
    String->Length = Bytes - sizeof(WCHAR);
    memcpy(String->Buffer, Value->Data, Bytes);
    return STATUS_SUCCESS;
}

/* ---- known prefixes ---- */

VOID NTAPI RtlInitializeUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable)
{
}

PUNICODE_PREFIX_TABLE_ENTRY NTAPI RtlFindUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable, PUNICODE_STRING Name, ULONG Index)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Prefixes); i++)
    {
        if (Prefixes[i] && RtlPrefixUnicodeString(Prefixes[i]->Prefix, Name, TRUE))
            return Prefixes[i];
    }
    return NULL;
}

BOOLEAN NTAPI RtlInsertUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable, PUNICODE_STRING Prefix, PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Prefixes) && Prefixes[i]; i++)
        ;
    HOST_CHECK(i < RTL_NUMBER_OF(Prefixes));
    Entry->Prefix = Prefix;
    Prefixes[i] = Entry;
    return TRUE;
}

VOID NTAPI RtlRemoveUnicodePrefix(PUNICODE_PREFIX_TABLE PrefixTable, PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Prefixes); i++)
    {
        if (Prefixes[i] == Entry)
            Prefixes[i] = NULL;
    }
}

NTSTATUS NTAPI FsRtlCancellableWaitForSingleObject(PVOID Object, PLARGE_INTEGER Timeout, PIRP Irp)
{
    HOST_CHECK(((PKEVENT)Object)->Header.SignalState);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Forwarded(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    return STATUS_MORE_PROCESSING_REQUIRED;
}

BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (Irp->CurrentLocation <= 1)
        return FALSE;
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, Forwarded, NULL, TRUE, TRUE, TRUE);
    HOST_CHECK(IoCallDriver(DeviceObject, Irp) != STATUS_PENDING);
    return TRUE;
}

/* ---- the redirectors ---- */

static NTSTATUS NTAPI RedirectorRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PREDIRECTOR Redirector = CONTAINING_RECORD(DeviceObject, REDIRECTOR, Device);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_DEVICE_CONTROL:
            HOST_CHECK(AskedCount < RTL_NUMBER_OF(Asked));
            Asked[AskedCount++] = Redirector->Name;
            Redirector->Queries++;
            Status = Redirector->QueryStatus;
            ((PQUERY_PATH_RESPONSE)Irp->UserBuffer)->LengthAccepted = NT_SUCCESS(Status) ? 10 * sizeof(WCHAR) : 0;
            break;

        case IRP_MJ_CREATE:
        case IRP_MJ_CREATE_NAMED_PIPE:
        case IRP_MJ_CREATE_MAILSLOT:
            Redirector->Creates++;
            Redirector->CreateFile = Stack->FileObject;
            ToAnsi(&Stack->FileObject->FileName, Redirector->CreateName);
            Status = Redirector->CreateStatus;
            Irp->IoStatus.Information = (Status == STATUS_REPARSE) ? IO_REPARSE : FILE_OPENED;
            if (NT_SUCCESS(Status) && Status != STATUS_REPARSE)
                Stack->FileObject->FsContext = Redirector;
            break;

        case IRP_MJ_CLEANUP:
            Redirector->Cleanups++;
            break;

        case IRP_MJ_CLOSE:
            Redirector->Closes++;
            break;

        default:
            Redirector->Others++;
            Irp->IoStatus.Information = 0x1234;
            break;
    }
    Redirector->LastMajor = Stack->MajorFunction;
    Redirector->LastFile = Stack->FileObject;
    Irp->IoStatus.Status = Status;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* ---- requests to MUP ---- */

static NTSTATUS Send(PIRP Irp, PIO_STATUS_BLOCK IoStatus)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    UCHAR Major = Stack->MajorFunction;
    NTSTATUS Status;

    Irp->UserIosb = IoStatus;
    memset(IoStatus, 0x55, sizeof(*IoStatus));
    Stack->DeviceObject = Mup;
    Status = MupDriver.MajorFunction[Major](Mup, Irp);
    HOST_CHECK_MSG(Irp->Type != IO_TYPE_IRP, "request %u is not completed", Major);
    HOST_CHECK_MSG(Status == IoStatus->Status, "request %u returns %#x and completes with %#x", Major, (unsigned)Status,
                   (unsigned)IoStatus->Status);
    if (Irp->Type != IO_TYPE_IRP)
        free(Irp);
    return IoStatus->Status;
}

static PIRP Request(UCHAR Major, PFILE_OBJECT File)
{
    PIRP Irp = HostAllocateIrp(Mup->StackSize);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Irp->RequestorMode = KernelMode;
    Stack->MajorFunction = Major;
    Stack->FileObject = File;
    return Irp;
}

static NTSTATUS Simple(UCHAR Major, PFILE_OBJECT File, PIO_STATUS_BLOCK IoStatus)
{
    return Send(Request(Major, File), IoStatus);
}

static NTSTATUS OpenAs(UCHAR Major, PFILE_OBJECT File, PFILE_OBJECT Related, PCSTR Name, ACCESS_MASK Access, USHORT Share,
                       PIO_STATUS_BLOCK IoStatus)
{
    static IO_SECURITY_CONTEXT Security;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;
    USHORT i;

    memset(File, 0, sizeof(*File));
    File->Type = IO_TYPE_FILE;
    File->DeviceObject = Mup;
    File->RelatedFileObject = Related;
    if (Name[0])
    {
        File->FileName.Length = File->FileName.MaximumLength = (USHORT)(strlen(Name) * sizeof(WCHAR));
        File->FileName.Buffer = ExAllocatePoolWithTag(PagedPool, File->FileName.Length, 'eliF');
        for (i = 0; Name[i]; i++)
            File->FileName.Buffer[i] = Name[i];
    }
    Irp = Request(Major, File);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Security.DesiredAccess = Access;
    Stack->Parameters.Create.SecurityContext = &Security;
    Stack->Parameters.Create.ShareAccess = Share;
    Stack->Parameters.Create.Options = FILE_OPEN << 24;
    return Send(Irp, IoStatus);
}

static NTSTATUS Open(PFILE_OBJECT File, PFILE_OBJECT Related, PCSTR Name)
{
    IO_STATUS_BLOCK IoStatus;

    return OpenAs(IRP_MJ_CREATE, File, Related, Name, FILE_READ_DATA, SHARE_ALL, &IoStatus);
}

static VOID Forget(PFILE_OBJECT File)
{
    if (File->FileName.Buffer)
        ExFreePoolWithTag(File->FileName.Buffer, 0);
    File->FileName.Buffer = NULL;
}

static VOID CloseFile(PFILE_OBJECT File)
{
    IO_STATUS_BLOCK IoStatus;

    HOST_CHECK(Simple(IRP_MJ_CLEANUP, File, &IoStatus) == STATUS_SUCCESS);
    HOST_CHECK(Simple(IRP_MJ_CLOSE, File, &IoStatus) == STATUS_SUCCESS);
    Forget(File);
}

/* As the file system runtime opens MUP for a registration */
static VOID OpenVolume(PFILE_OBJECT File)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status = OpenAs(IRP_MJ_CREATE, File, NULL, "", GENERIC_WRITE, SHARE_ALL, &IoStatus);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS && IoStatus.Information == FILE_OPENED, "opening MUP gives %#x", (unsigned)Status);
}

static PIRP Control(PFILE_OBJECT File, ULONG Code, KPROCESSOR_MODE Mode, PVOID Buffer, ULONG Length)
{
    PIRP Irp = Request(IRP_MJ_FILE_SYSTEM_CONTROL, File);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Irp->RequestorMode = Mode;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Stack->Parameters.FileSystemControl.FsControlCode = Code;
    Stack->Parameters.FileSystemControl.InputBufferLength = Length;
    return Irp;
}

static ULONG Fill(REGISTRATION *Buffer, PREDIRECTOR Redirector, BOOLEAN WithDevice)
{
    USHORT i;

    memset(Buffer, 0, sizeof(*Buffer));
    for (i = 0; Redirector->Name[i]; i++)
        Buffer->Name[i] = Redirector->Name[i];
    Buffer->Message.RedirectorDeviceName.Buffer = Buffer->Name;
    Buffer->Message.RedirectorDeviceName.Length = Buffer->Message.RedirectorDeviceName.MaximumLength = i * sizeof(WCHAR);
    Buffer->Message.DeviceObject = WithDevice ? &Redirector->Device : NULL;
    Buffer->Message.Registration = &Registration;
    Registration.Size = sizeof(Registration);
    Registration.Version = WithDevice ? MUP_REGISTRATION_VERSION_EX : MUP_REGISTRATION_VERSION_LEGACY;
    return sizeof(Buffer->Message) + i * sizeof(WCHAR);
}

static NTSTATUS Register(PFILE_OBJECT Volume, PREDIRECTOR Redirector, BOOLEAN WithDevice, ULONG Flags)
{
    IO_STATUS_BLOCK IoStatus;
    REGISTRATION Buffer;
    ULONG Length;

    OpenVolume(Volume);
    Length = Fill(&Buffer, Redirector, WithDevice);
    Registration.ProviderFlags = Flags;
    return Send(Control(Volume, FSCTL_MUP_REGISTER_PROVIDER, KernelMode, &Buffer, Length), &IoStatus);
}

static VOID CheckIdle(PCSTR What)
{
    ULONG i;

    HOST_CHECK_MSG(HostObjectReferences == 0, "%s: %d object references are left", What, (int)HostObjectReferences);
    for (i = 0; i < RTL_NUMBER_OF(Redirectors); i++)
        HOST_CHECK_MSG(!FindLink(Redirectors[i]->Name), "%s: the link of %s is left", What, Redirectors[i]->Name);
    HOST_CHECK_MSG(HostIrql == PASSIVE_LEVEL, "%s: IRQL %u", What, (unsigned)HostIrql);
}

static VOID ResetRedirector(PREDIRECTOR Redirector, PCSTR Name, BOOLEAN Named)
{
    memset(Redirector, 0, sizeof(*Redirector));
    Redirector->Name = Name;
    Redirector->Named = Named;
    Redirector->Device.DriverObject = &RedirectorDriver;
    Redirector->Device.StackSize = 1;
    Redirector->File.DeviceObject = &Redirector->Device;
    Redirector->QueryStatus = STATUS_BAD_NETWORK_PATH;
}

static VOID Reset(VOID)
{
    ResetRedirector(&Alpha, "\\Device\\Alpha", FALSE);
    ResetRedirector(&Beta, "\\Device\\Beta", FALSE);
    ResetRedirector(&Gamma, "\\Device\\Gamma", TRUE);
    AskedCount = 0;
}

static VOID CheckName(PCSTR What, PFILE_OBJECT File, PCSTR Name)
{
    CHAR Ansi[NAME_CHARS];

    ToAnsi(&File->FileName, Ansi);
    HOST_CHECK_MSG(!strcmp(Ansi, Name), "%s: the name is %s, not %s", What, Ansi, Name);
}

static VOID CheckOpen(PCSTR What, PCSTR Name, NTSTATUS Expected, PCSTR NewName)
{
    FILE_OBJECT File;
    NTSTATUS Status = Open(&File, NULL, Name);

    HOST_CHECK_MSG(Status == Expected, "%s: %#x, not %#x", What, (unsigned)Status, (unsigned)Expected);
    if (NewName && Status == Expected)
        CheckName(What, &File, NewName);
    if (Status == STATUS_SUCCESS)
        CloseFile(&File);
    else
        Forget(&File);
}

/* ---- tests ---- */

static VOID TestStart(VOID)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Mup");
    LINK *Link;
    ULONG i;

    HOST_CHECK(DriverEntry(&MupDriver, &Path) == STATUS_SUCCESS);
    HOST_CHECK(Mup != NULL && !strcmp(MupName, "\\Device\\Mup"));
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        HOST_CHECK(MupDriver.MajorFunction[i] != NULL);
    Link = FindLink("\\DosDevices\\UNC");
    HOST_CHECK(Link && !strcmp(Link->Target, "\\Device\\Mup"));
    HOST_CHECK_MSG(Mup->DeviceType == FILE_DEVICE_NETWORK_FILE_SYSTEM, "device type %#x", (unsigned)Mup->DeviceType);
    HOST_CHECK_MSG(Mup->Characteristics & FILE_REMOTE_DEVICE, "characteristics %#x", (unsigned)Mup->Characteristics);
}

static VOID TestVolume(VOID)
{
    static const UCHAR Refused[] = { IRP_MJ_READ, IRP_MJ_WRITE, IRP_MJ_QUERY_INFORMATION, IRP_MJ_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS };
    FILE_OBJECT First, Second, Relative;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    ULONG i;

    OpenVolume(&First);
    OpenVolume(&Second);
    HOST_CHECK(Open(&Relative, &First, "") == STATUS_SUCCESS);
    CloseFile(&Relative);
    CloseFile(&Second);
    for (i = 0; i < RTL_NUMBER_OF(Refused); i++)
    {
        Status = Simple(Refused[i], &First, &IoStatus);
        HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "request %u on MUP: %#x", Refused[i], (unsigned)Status);
    }
    Status = Send(Control(&First, FSCTL_GET_REPARSE_POINT, KernelMode, NULL, 0), &IoStatus);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "unknown control code on MUP: %#x", (unsigned)Status);
    Status = Open(&Relative, &First, "srv\\share");
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "open relative to MUP: %#x", (unsigned)Status);
    Forget(&Relative);
    CloseFile(&First);
}

/* A program that opens MUP and shares nothing keeps nobody else out */
static VOID TestShare(VOID)
{
    FILE_OBJECT Alone, Volume;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    HOST_CHECK(OpenAs(IRP_MJ_CREATE, &Alone, NULL, "", GENERIC_READ | FILE_READ_DATA, 0, &IoStatus) == STATUS_SUCCESS);
    Status = OpenAs(IRP_MJ_CREATE, &Volume, NULL, "", FILE_WRITE_DATA, SHARE_ALL, &IoStatus);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a second open of MUP gives %#x", (unsigned)Status);
    if (NT_SUCCESS(Status))
        CloseFile(&Volume);
    CloseFile(&Alone);
}

static VOID TestRegisterDevice(VOID)
{
    FILE_OBJECT Volume, Again;
    NTSTATUS Status;
    LINK *Link;

    Reset();
    Alpha.Device.StackSize = 5;
    CheckOpen("before the registration", "\\srv\\share\\a", STATUS_BAD_NETWORK_PATH, NULL);
    HOST_CHECK(Register(&Volume, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    Link = FindLink("\\Device\\Alpha");
    HOST_CHECK(Link && !strcmp(Link->Target, "\\Device\\Mup\\;Alpha"));
    HOST_CHECK(HostObjectReferences == 1);
    HOST_CHECK_MSG(Mup->StackSize > 5, "stack size %d", Mup->StackSize);

    CheckOpen("refused path", "\\srv\\share\\a", STATUS_BAD_NETWORK_PATH, NULL);
    HOST_CHECK(Alpha.Queries == 1);
    Alpha.QueryStatus = STATUS_SUCCESS;
    CheckOpen("accepted path", "\\srv\\share\\a", STATUS_REPARSE, "\\Device\\Alpha\\srv\\share\\a");
    HOST_CHECK(Alpha.Queries == 2);
    CheckOpen("known prefix", "\\srv\\share\\b", STATUS_REPARSE, "\\Device\\Alpha\\srv\\share\\b");
    HOST_CHECK(Alpha.Queries == 2);

    Status = Register(&Again, &Alpha, TRUE, 0);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "second registration: %#x", (unsigned)Status);
    CloseFile(&Again);
    HOST_CHECK(FindLink("\\Device\\Alpha") != NULL);

    CloseFile(&Volume);
    CheckIdle("deregistered");
    CheckOpen("after the registration", "\\srv\\share\\c", STATUS_BAD_NETWORK_PATH, NULL);
    CheckOpen("link name after the registration", "\\;Alpha\\srv\\share\\c", STATUS_OBJECT_PATH_INVALID, NULL);
    HOST_CHECK(Alpha.Queries == 2 && Alpha.Creates == 0);

    HOST_CHECK(Register(&Volume, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    CheckOpen("registered again", "\\srv\\share\\d", STATUS_REPARSE, "\\Device\\Alpha\\srv\\share\\d");
    HOST_CHECK(Alpha.Queries == 3);
    CloseFile(&Volume);
    CheckIdle("deregistered again");
}

static VOID TestRegisterName(VOID)
{
    FILE_OBJECT Volume;
    NTSTATUS Status;

    Reset();
    Gamma.QueryStatus = STATUS_SUCCESS;
    HOST_CHECK(Register(&Volume, &Gamma, FALSE, 0) == STATUS_SUCCESS);
    HOST_CHECK(HostObjectReferences == 1 && !FindLink("\\Device\\Gamma"));
    CheckOpen("provider with a name", "\\srv\\share\\a", STATUS_REPARSE, "\\Device\\Gamma\\srv\\share\\a");
    HOST_CHECK(Gamma.Queries == 1 && Gamma.LastFile == &Gamma.File);
    CheckOpen("link name of a provider without link", "\\;Gamma\\srv\\share\\a", STATUS_OBJECT_PATH_INVALID, NULL);
    CloseFile(&Volume);
    CheckIdle("name deregistered");
    CheckOpen("name deregistered", "\\srv\\share\\a", STATUS_BAD_NETWORK_PATH, NULL);

    Status = Register(&Volume, &Beta, FALSE, 0);
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "no device: %#x", (unsigned)Status);
    CloseFile(&Volume);
    CheckIdle("no device");
}

static VOID CheckRegister(PCSTR What, PREDIRECTOR Redirector, ULONG Length, USHORT NameLength, USHORT Version, KPROCESSOR_MODE Mode,
                          NTSTATUS Expected)
{
    IO_STATUS_BLOCK IoStatus;
    REGISTRATION Buffer;
    FILE_OBJECT Volume;
    NTSTATUS Status;
    ULONG Full;

    OpenVolume(&Volume);
    Full = Fill(&Buffer, Redirector, TRUE);
    Registration.ProviderFlags = 0;
    if (NameLength != MAXUSHORT)
        Buffer.Message.RedirectorDeviceName.Length = NameLength;
    if (Version)
        Registration.Version = Version;
    Status = Send(Control(&Volume, FSCTL_MUP_REGISTER_PROVIDER, Mode, &Buffer, Length ? Length : Full), &IoStatus);
    HOST_CHECK_MSG(Status == Expected, "%s: %#x, not %#x", What, (unsigned)Status, (unsigned)Expected);
    CloseFile(&Volume);
    CheckIdle(What);
}

static VOID TestRegisterErrors(VOID)
{
    Reset();
    CheckRegister("from user mode", &Alpha, 0, MAXUSHORT, 0, UserMode, STATUS_ACCESS_DENIED);
    CheckRegister("short buffer", &Alpha, sizeof(MUP_PROVIDER_REGISTRATION) - 1, MAXUSHORT, 0, KernelMode, STATUS_INVALID_PARAMETER);
    CheckRegister("no name", &Alpha, 0, 0, 0, KernelMode, STATUS_INVALID_PARAMETER);
    CheckRegister("name past the buffer", &Alpha, 0, 28, 0, KernelMode, STATUS_INVALID_PARAMETER);
    CheckRegister("the name is a device", &Gamma, 0, MAXUSHORT, 0, KernelMode, STATUS_OBJECT_TYPE_MISMATCH);
    CheckRegister("later version", &Alpha, 0, MAXUSHORT, 0x0201, KernelMode, STATUS_SUCCESS);
    CheckRegister("unknown version", &Alpha, 0, MAXUSHORT, 0x0300, KernelMode, STATUS_NOT_SUPPORTED);
}

/* A redirector that went away without its link being removed does not stop the next one */
static VOID TestOldLink(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Alpha"), Target = RTL_CONSTANT_STRING(L"\\Device\\Other");
    FILE_OBJECT Volume;
    NTSTATUS Status;
    LINK *Link;

    Reset();
    HOST_CHECK(IoCreateSymbolicLink(&Name, &Target) == STATUS_SUCCESS);
    Status = Register(&Volume, &Alpha, TRUE, 0);
    Link = FindLink("\\Device\\Alpha");
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Link && !strcmp(Link->Target, "\\Device\\Mup\\;Alpha"),
                   "registration over an old link: %#x", (unsigned)Status);
    CloseFile(&Volume);
    IoDeleteSymbolicLink(&Name);
    CheckIdle("old link");
}

/* Every allocation of a registration fails once; the next registration works and keeps the order of the providers */
static ULONG CheckRegisterMemory(PREDIRECTOR Redirector, PCSTR Name)
{
    FILE_OBJECT Volume;
    NTSTATUS Status;
    LONG Fail;

    ResetRedirector(Redirector, Name, FALSE);
    for (Fail = 0; Fail < 32; Fail++)
    {
        HostPoolFailAfter = Fail;
        Status = Register(&Volume, Redirector, TRUE, 0);
        if (HostPoolFailAfter >= 0)
        {
            HostPoolFailAfter = -1;
            HOST_CHECK(Status == STATUS_SUCCESS);
            HOST_CHECK(FindLink(Name) != NULL);
            CloseFile(&Volume);
            CheckIdle("no allocation failed");
            break;
        }
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "%s, allocation %d fails: %#x", Name, (int)Fail, (unsigned)Status);
        CloseFile(&Volume);
        CheckIdle("allocation failed");
    }
    return Fail;
}

static VOID TestRegisterMemory(VOID)
{
    static REDIRECTOR First, Second;

    Reset();
    HOST_CHECK(CheckRegisterMemory(&First, "\\Device\\First") >= 2);
    HOST_CHECK(CheckRegisterMemory(&Second, "\\Device\\Second") == 2);
}

/* BetaService before AlphaService: Beta before Alpha, and one that is not listed last */
static VOID TestOrder(VOID)
{
    FILE_OBJECT First, Second, Third;

    Reset();
    HOST_CHECK(Register(&Third, &Gamma, FALSE, 0) == STATUS_SUCCESS);
    HOST_CHECK(Register(&First, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    HOST_CHECK(Register(&Second, &Beta, TRUE, 0) == STATUS_SUCCESS);
    CheckOpen("nobody accepts", "\\srv\\share\\a", STATUS_BAD_NETWORK_PATH, NULL);
    HOST_CHECK_MSG(AskedCount == 3 && Asked[0] == Beta.Name && Asked[1] == Alpha.Name && Asked[2] == Gamma.Name,
                   "%u providers asked: %s %s %s", (unsigned)AskedCount, Asked[0], Asked[1], Asked[2]);
    CloseFile(&First);
    CloseFile(&Second);
    CloseFile(&Third);
    CheckIdle("order");
}

static VOID TestForward(VOID)
{
    static const UCHAR Majors[] = { IRP_MJ_READ, IRP_MJ_WRITE, IRP_MJ_QUERY_INFORMATION, IRP_MJ_DIRECTORY_CONTROL,
                                    IRP_MJ_FILE_SYSTEM_CONTROL, IRP_MJ_DEVICE_CONTROL + 1 };
    FILE_OBJECT Volume, File, Child, Same;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    ULONG i;

    Reset();
    Alpha.Device.StackSize = 3;
    HOST_CHECK(Register(&Volume, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    Status = OpenAs(IRP_MJ_CREATE, &File, NULL, "\\;ALPHA\\srv\\share\\a", FILE_READ_DATA, 0, &IoStatus);
    HOST_CHECK(Status == STATUS_SUCCESS && IoStatus.Information == FILE_OPENED);
    HOST_CHECK(Alpha.Creates == 1 && Alpha.CreateFile == &File && !strcmp(Alpha.CreateName, "\\srv\\share\\a"));
    HOST_CHECK(Alpha.Queries == 0 && File.FsContext == &Alpha && File.DeviceObject == Mup);
    CheckName("opened file", &File, "\\srv\\share\\a");

    for (i = 0; i < RTL_NUMBER_OF(Majors); i++)
    {
        KIRQL OldIrql;

        KeRaiseIrql(Majors[i] == IRP_MJ_READ || Majors[i] == IRP_MJ_WRITE ? DISPATCH_LEVEL : PASSIVE_LEVEL, &OldIrql);
        Status = Simple(Majors[i], &File, &IoStatus);
        KeLowerIrql(OldIrql);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && IoStatus.Information == 0x1234 && Alpha.LastMajor == Majors[i] &&
                       Alpha.LastFile == &File && Alpha.Others == i + 1, "request %u is not forwarded", Majors[i]);
    }

    HOST_CHECK(Open(&Child, &File, "b") == STATUS_SUCCESS && Alpha.CreateFile == &Child && !strcmp(Alpha.CreateName, "b"));
    HOST_CHECK(Open(&Same, &File, "") == STATUS_SUCCESS && Alpha.CreateFile == &Same && Alpha.CreateName[0] == 0);
    HOST_CHECK(Alpha.Creates == 3);
    CloseFile(&Child);
    CloseFile(&File);
    HOST_CHECK(Alpha.Cleanups == 2 && Alpha.Closes == 2 && Alpha.LastFile == &File);

    Status = Open(&Child, &Same, "\\srv\\share\\c");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "full name with a related file: %#x", (unsigned)Status);
    if (NT_SUCCESS(Status))
        CloseFile(&Child);
    else
        Forget(&Child);
    CloseFile(&Same);

    Alpha.CreateStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Status = Open(&File, NULL, "\\;Alpha\\srv\\share\\none");
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND);
    Forget(&File);
    Alpha.CreateStatus = STATUS_REPARSE;
    Status = OpenAs(IRP_MJ_CREATE, &File, NULL, "\\;Alpha\\srv\\share\\link", FILE_READ_DATA, 0, &IoStatus);
    HOST_CHECK(Status == STATUS_REPARSE && IoStatus.Information == IO_REPARSE);
    Forget(&File);
    Alpha.CreateStatus = STATUS_SUCCESS;
    HOST_CHECK(HostObjectReferences == 1);

    HOST_CHECK(OpenAs(IRP_MJ_CREATE_NAMED_PIPE, &File, NULL, "\\;Alpha\\srv\\pipe\\p", 0, 0, &IoStatus) == STATUS_SUCCESS);
    HOST_CHECK(Alpha.LastMajor == IRP_MJ_CREATE_NAMED_PIPE);
    CloseFile(&File);
    HOST_CHECK(Open(&File, NULL, "\\;Alpha") == STATUS_SUCCESS && Alpha.CreateName[0] == 0);
    CloseFile(&File);

    CheckOpen("unknown provider", "\\;Beta\\srv\\share\\a", STATUS_OBJECT_PATH_INVALID, NULL);
    CheckOpen("no provider name", "\\;\\srv\\share\\a", STATUS_OBJECT_PATH_INVALID, NULL);
    CloseFile(&Volume);
    CheckIdle("forward");
}

static VOID TestForwardMemory(VOID)
{
    FILE_OBJECT Volume, File;
    NTSTATUS Status;

    Reset();
    HOST_CHECK(Register(&Volume, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    HostPoolFailAfter = 1;
    Status = Open(&File, NULL, "\\;Alpha\\srv\\share\\a");
    HOST_CHECK(HostPoolFailAfter == -1 && Status == STATUS_INSUFFICIENT_RESOURCES && Alpha.Creates == 0);
    Forget(&File);
    CloseFile(&Volume);
    CheckIdle("no memory for a forwarded file");
}

/* A file stays usable until it is closed, even when its redirector has deregistered */
static VOID TestDeregisterWithFile(VOID)
{
    FILE_OBJECT Volume, File, Child, Again;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Reset();
    HOST_CHECK(Register(&Volume, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    HOST_CHECK(Open(&File, NULL, "\\;Alpha\\srv\\share\\a") == STATUS_SUCCESS);
    CloseFile(&Volume);
    HOST_CHECK(HostObjectReferences == 1);
    HOST_CHECK(Simple(IRP_MJ_READ, &File, &IoStatus) == STATUS_SUCCESS && Alpha.Others == 1);
    HOST_CHECK(Open(&Child, &File, "b") == STATUS_SUCCESS && Alpha.CreateFile == &Child);
    CheckOpen("link name of a provider that left", "\\;Alpha\\srv\\share\\c", STATUS_OBJECT_PATH_INVALID, NULL);
    CheckOpen("path after the provider left", "\\srv\\share\\c", STATUS_BAD_NETWORK_PATH, NULL);

    Status = Register(&Again, &Alpha, TRUE, 0);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "registration while files are open: %#x", (unsigned)Status);
    CloseFile(&Again);
    CloseFile(&File);
    HOST_CHECK(Simple(IRP_MJ_READ, &Child, &IoStatus) == STATUS_SUCCESS && Alpha.Others == 2);
    CloseFile(&Child);
    HOST_CHECK(Alpha.Closes == 2);
    CheckIdle("last file closed");
    HOST_CHECK(Register(&Again, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    CloseFile(&Again);
    CheckIdle("registered after the last file");
}

/* A client of a mailslot opens it like a file; the first provider that takes mailslots gets it without being asked */
static VOID TestMailslot(VOID)
{
    FILE_OBJECT First, Second, Third, File;
    IO_STATUS_BLOCK IoStatus;

    Reset();
    Alpha.QueryStatus = Beta.QueryStatus = STATUS_SUCCESS;
    HOST_CHECK(Register(&First, &Beta, TRUE, 0) == STATUS_SUCCESS);
    CheckOpen("no mailslot provider", "\\srv\\mailslot\\m", STATUS_UNSUCCESSFUL, NULL);
    HOST_CHECK(Register(&Second, &Gamma, FALSE, FSRTL_UNC_PROVIDER_FLAGS_MAILSLOTS_SUPPORTED) == STATUS_SUCCESS);
    CheckOpen("mailslot of the second provider", "\\*\\Mailslot\\m", STATUS_REPARSE, "\\Device\\Gamma\\*\\Mailslot\\m");
    HOST_CHECK(Register(&Third, &Alpha, TRUE, FSRTL_UNC_PROVIDER_FLAGS_MAILSLOTS_SUPPORTED) == STATUS_SUCCESS);
    CheckOpen("mailslot of the first provider", "\\srv\\MAILSLOT\\m", STATUS_REPARSE, "\\Device\\Alpha\\srv\\MAILSLOT\\m");
    HOST_CHECK(AskedCount == 0);
    HOST_CHECK(OpenAs(IRP_MJ_CREATE_NAMED_PIPE, &File, NULL, "\\pip\\mailslot\\p", 0, 0, &IoStatus) == STATUS_REPARSE);
    CheckName("a pipe is no mailslot", &File, "\\device\\BETA\\pip\\mailslot\\p");
    Forget(&File);
    HOST_CHECK(AskedCount == 1 && Asked[0] == Beta.Name);
    AskedCount = 0;
    CheckOpen("mailslot share", "\\srv\\mailslot", STATUS_REPARSE, "\\Device\\Alpha\\srv\\mailslot");
    HOST_CHECK_MSG(AskedCount == 0, "%u providers asked for a mailslot", (unsigned)AskedCount);
    CheckOpen("share that starts like it", "\\srv\\mailslots\\m", STATUS_REPARSE, "\\device\\BETA\\srv\\mailslots\\m");
    HOST_CHECK(AskedCount == 1 && Asked[0] == Beta.Name);
    CloseFile(&First);
    CloseFile(&Second);
    CloseFile(&Third);
    CheckIdle("mailslot");
}

/* A handle stands for one provider */
static VOID TestTwoProviders(VOID)
{
    IO_STATUS_BLOCK IoStatus;
    REGISTRATION Buffer;
    FILE_OBJECT Volume;
    NTSTATUS Status;
    ULONG Length;

    Reset();
    HOST_CHECK(Register(&Volume, &Alpha, TRUE, 0) == STATUS_SUCCESS);
    Length = Fill(&Buffer, &Beta, TRUE);
    Status = Send(Control(&Volume, FSCTL_MUP_REGISTER_PROVIDER, KernelMode, &Buffer, Length), &IoStatus);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "second provider on one handle: %#x", (unsigned)Status);
    CloseFile(&Volume);
    CheckIdle("two providers");
}

static LONG TestAll(VOID)
{
    TestVolume();
    TestShare();
    TestRegisterDevice();
    TestRegisterName();
    TestRegisterErrors();
    TestOldLink();
    TestOrder();
    TestForward();
    TestForwardMemory();
    TestDeregisterWithFile();
    TestMailslot();
    return HostPoolAllocations - HostPoolFrees;
}

int main(void)
{
    LONG Blocks;
    ULONG i;

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        RedirectorDriver.MajorFunction[i] = RedirectorRequest;
    HostSetInterruptTime(600000000);
    HostSetSystemTime(600000000);
    Reset();

    TestStart();
    TestRegisterMemory();
    Blocks = TestAll();
    Blocks = TestAll() - Blocks;
    HOST_CHECK_MSG(Blocks == 0, "a round of requests leaves %d blocks of pool", (int)Blocks);
    TestTwoProviders();
    return HOST_CHECK_DONE();
}
