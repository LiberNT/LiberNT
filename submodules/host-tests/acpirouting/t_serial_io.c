/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the ACPI controller connection lifetime through the real Resource Hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <psdk/guiddef.h>

typedef void VOID, *PVOID;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef uint16_t USHORT;
typedef wchar_t WCHAR, *PWCHAR;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS, LONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { USHORT Length, MaximumLength; PWCHAR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LINK { struct _LINK *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int References; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { UNICODE_STRING FileName; PVOID FsContext, FsContext2; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct
{
    PFILE_OBJECT FileObject;
    ULONG MajorFunction;
    struct { struct { ULONG InputBufferLength, OutputBufferLength; } DeviceIoControl; } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { NTSTATUS Status; size_t Information; } IO_STATUS_BLOCK;
typedef struct
{
    IO_STACK_LOCATION Stack;
    struct { PVOID SystemBuffer; } AssociatedIrp;
    IO_STATUS_BLOCK IoStatus;
    int RequestorMode;
} IRP, *PIRP;
typedef int FAST_MUTEX;

enum { FALSE, TRUE, PASSIVE_LEVEL = 0, APC_LEVEL, KernelMode = 0, UserMode, IRP_MJ_CREATE, IRP_MJ_CLOSE,
       IO_REPARSE, CM_RESOURCE_CONNECTION_CLASS_GPIO = 1, CM_RESOURCE_CONNECTION_CLASS_SERIAL = 2,
       CM_RESOURCE_CONNECTION_TYPE_GPIO_IO = 2, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C = 1,
       CM_RESOURCE_CONNECTION_TYPE_SERIAL_SPI = 2, CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART = 3,
       INTELI2C_ADDRESS_MODE_7BIT = 0, INTELI2C_ADDRESS_MODE_10BIT = 1 };
typedef USHORT *PUSHORT;
typedef ULONG *PULONG;
#define _In_reads_bytes_(n)
#define _Inout_updates_bytes_(n)
#define RtlUpcaseUnicodeChar(w) (w)
#define RhQueryI2cControllerIndex(p,i) STATUS_NOT_FOUND
#define _In_
#define _Out_
#define _Inout_
#define _In_reads_(n)
#define _Inout_updates_bytes_(n)
#define _Out_writes_bytes_(n)
#define NTAPI
#define ANYSIZE_ARRAY 1
#define FORCEINLINE static inline
#define CTL_CODE(t,f,m,a) (f)
#define ASSERT HOST_CHECK
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((s) >= 0)
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define MAXULONG UINT32_MAX
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlCompareMemory(a,b,n) (memcmp(a,b,n) ? 0 : (n))
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoCompleteRequest(i,p) ((void)(i))
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
#define KeGetCurrentIrql() (RhConnectionLock ? APC_LEVEL : PASSIVE_LEVEL)
#define ExAcquireFastMutex(m) do { HOST_CHECK(!*(m)); *(m) = 1; } while (0)
#define ExReleaseFastMutex(m) do { HOST_CHECK(*(m)); *(m) = 0; } while (0)
#define ObReferenceObject(o) (++((PDEVICE_OBJECT)(o))->References)
#define ObDereferenceObject(o) do { HOST_CHECK(!RhConnectionLock); --((PDEVICE_OBJECT)(o))->References; } while (0)
#define ExAllocatePoolWithTag(p,n,t) (FailAllocation ? NULL : (++Blocks, malloc(n)))
#define ExFreePoolWithTag(p,t) do { HOST_CHECK(Blocks > 0); --Blocks; free(p); } while (0)
#define RhReleaseAllI2cLocks(c) HOST_CHECK(!(c)->LockDepth)
#define RhShouldReparse(e) (Reparse)
#define RhReparseToController(f,e) STATUS_REPARSE

#include <psdk/ntstatus.h>
#include <psdk/reshub.h>
#include <psdk/spb.h>
#include "rh_types.h"

unsigned int HostChecks, HostCheckFailures;
static unsigned Blocks, FailAllocation, Reparse;
static DEVICE_OBJECT Pdo;
static FILE_OBJECT Hub, Target;

static void
InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Link)
{
    Link->Blink = Head->Blink;
    Link->Flink = Head;
    Head->Blink->Flink = Link;
    Head->Blink = Link;
}

static void
RemoveEntryList(PLIST_ENTRY Link)
{
    Link->Blink->Flink = Link->Flink;
    Link->Flink->Blink = Link->Blink;
}

#include "rh_io.h"

static const uint8_t I2c[] = {
    0x8e,25,0,2,0,1,2,0,0,1,6,0,0x80,0x1a,6,0,0x4a,0,'\\','_','S','B','.','I','2','C','1',0
};

static BOOLEAN Unbound;

static NTSTATUS
RegisterVersion(LARGE_INTEGER *Id, int Mode, unsigned OutputSize, ULONG Version)
{
    uint64_t Storage[16] = {0};
    PRH_REGISTER_CONNECTION_INPUT Input = (PVOID)Storage;
    PRH_ALLOCATE_CONNECTION_OUTPUT_BUFFER Output = (PVOID)Storage;
    IRP Irp = {0};
    NTSTATUS Status;

    Input->Version = Version;
    Input->ConnectionId = *Id;
    Input->ControllerDevice = Unbound ? NULL : &Pdo;
    Input->Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
    Input->Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;
    Input->PropertiesLength = sizeof(I2c);
    if (Version == RH_REGISTER_FIRMWARE_VERSION)
        memcpy(Input->Firmware.Properties, I2c, sizeof(I2c));
    else
        memcpy(Input->Properties, I2c, sizeof(I2c));
    Irp.RequestorMode = Mode;
    Irp.Stack.FileObject = &Hub;
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(I2c) + (Version == RH_REGISTER_FIRMWARE_VERSION ?
        FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties) : FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties));
    Irp.Stack.Parameters.DeviceIoControl.OutputBufferLength = OutputSize;
    Irp.AssociatedIrp.SystemBuffer = Storage;
    Status = RhRegisterConnection(&Irp, &Irp.Stack);
    if (NT_SUCCESS(Status) && !Id->QuadPart)
    {
        HOST_CHECK(Irp.IoStatus.Information == sizeof(*Output) && Output->Version == RH_ALLOCATE_CONNECTION_OUTPUT_VERSION);
        *Id = Output->ConnectionId;
    }
    return Status;
}

static NTSTATUS
Register(LARGE_INTEGER *Id, int Mode, unsigned OutputSize)
{
    return RegisterVersion(Id, Mode, OutputSize, RH_REGISTER_CONNECTION_VERSION);
}

static NTSTATUS
Query(LARGE_INTEGER Id, int Mode)
{
    uint64_t Storage[16] = {0};
    PRH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER Input = (PVOID)Storage;
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Output = (PVOID)Storage;
    IRP Irp = {0};
    NTSTATUS Status;

    Input->Version = RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION;
    Input->QueryType = ConnectionIdType;
    Input->u.ConnectionId = Id;
    Irp.RequestorMode = Mode;
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(*Input);
    Irp.Stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(Storage);
    Irp.AssociatedIrp.SystemBuffer = Storage;
    Status = RhQueryConnection(&Irp, &Irp.Stack);
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(Output->PropertiesLength == sizeof(I2c));
        HOST_CHECK(!memcmp(Output->ConnectionProperties, I2c, sizeof(I2c)));
    }
    return Status;
}

static NTSTATUS
Open(LARGE_INTEGER Id, int Mode)
{
    IRP Irp = {0};
    WCHAR Name[18];
    int Length = swprintf(Name, 18, L"\\%016llx", (unsigned long long)Id.QuadPart);

    HOST_CHECK(Length == 17);
    Target.FileName.Buffer = Name;
    Target.FileName.Length = Length * sizeof(WCHAR);
    Irp.RequestorMode = Mode;
    Irp.Stack.FileObject = &Target;
    Irp.Stack.MajorFunction = IRP_MJ_CREATE;
    NTSTATUS Status = RhCreateClose(NULL, &Irp);
    Target.FileName.Buffer = NULL;
    return Status;
}

static void
Close(PFILE_OBJECT File)
{
    IRP Irp = {0};
    Irp.Stack.FileObject = File;
    Irp.Stack.MajorFunction = IRP_MJ_CLOSE;
    HOST_CHECK(RhCreateClose(NULL, &Irp) == STATUS_SUCCESS);
    HOST_CHECK(!File->FsContext && !File->FsContext2 && !RhConnectionLock);
}

static void
TestFirmware(void)
{
    LARGE_INTEGER Id = {.QuadPart = 12};
    NTSTATUS Status;

    Unbound = TRUE;
    Status = RegisterVersion(&Id, KernelMode, 0, RH_REGISTER_FIRMWARE_VERSION);
    HOST_CHECK(Status == STATUS_SUCCESS && !Pdo.References);
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(Query(Id, KernelMode) == STATUS_SUCCESS);
        HOST_CHECK(Open(Id, KernelMode) == STATUS_DEVICE_NOT_CONNECTED);
        Close(&Hub);
        HOST_CHECK(Query(Id, KernelMode) == STATUS_OBJECT_NAME_NOT_FOUND && !Blocks);
    }
    Unbound = FALSE;
    Status = RegisterVersion(&Id, KernelMode, 0, RH_REGISTER_FIRMWARE_VERSION);

    HOST_CHECK(Status == STATUS_SUCCESS && Pdo.References == 1);
    if (!NT_SUCCESS(Status))
        return;
    LARGE_INTEGER Second = {0};
    ULONG Index = 0, Speed = 0;
    USHORT Address = 0, Mode = 0;
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Input = {0};
    IRP Irp = {0};

    HOST_CHECK(Register(&Second, KernelMode, sizeof(RH_ALLOCATE_CONNECTION_OUTPUT_BUFFER)) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Register(&Id, KernelMode, 0) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(Query(Id, UserMode) == STATUS_SUCCESS);
    HOST_CHECK(Open(Id, KernelMode) == STATUS_SUCCESS);
    if (Target.FsContext)
    {
        PRH_FILE_CONTEXT Context = Target.FsContext;

        HOST_CHECK(RhParseI2cConnection(Context->Connection, &Index, &Speed, &Address, &Mode) == STATUS_DEVICE_NOT_CONNECTED);
        HOST_CHECK(Speed == 400000 && Address == 0x4a && Mode == INTELI2C_ADDRESS_MODE_7BIT);
    }
    Input.Version = RH_UPDATE_CONNECTION_PROPERTIES_INPUT_VERSION;
    Input.ConnectionType = I2cConnectionType;
    Input.u.I2cConnection.ConnectionId = Id;
    Input.u.I2cConnection.ConnectionSpeed = 400000;
    Input.u.I2cConnection.SlaveAddress = 0x4a;
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(Input);
    Irp.AssociatedIrp.SystemBuffer = &Input;
    HOST_CHECK(RhAllocateUpdateConnection(&Irp, &Irp.Stack, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Query(Id, KernelMode) == STATUS_SUCCESS);
    HOST_CHECK(Pdo.References == 2 && Blocks == 3);
    Close(&Hub);
    HOST_CHECK(Query(Id, KernelMode) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Pdo.References == 1 && Blocks == 2);
    Close(&Target);
    HOST_CHECK(!Blocks && !Pdo.References);
}

static void
TestLifetime(void)
{
    LARGE_INTEGER Id = {0}, Second = {0};
    unsigned Size = sizeof(RH_ALLOCATE_CONNECTION_OUTPUT_BUFFER);
    RH_FREE_CONNECTION_INPUT_BUFFER Free = {0};
    IRP Irp = {0};
    NTSTATUS Status;

    HOST_CHECK(Register(&Id, UserMode, Size) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Register(&Id, KernelMode, 0) == STATUS_BUFFER_TOO_SMALL);
    FailAllocation = 1;
    HOST_CHECK(Register(&Id, KernelMode, Size) == STATUS_INSUFFICIENT_RESOURCES);
    FailAllocation = 0;
    HOST_CHECK(!Pdo.References && !Blocks);
    Status = Register(&Id, KernelMode, Size);
    HOST_CHECK(Status == STATUS_SUCCESS && Id.QuadPart != 0 && Pdo.References == 1);
    if (!NT_SUCCESS(Status))
        return;
    HOST_CHECK(Register(&Id, KernelMode, Size) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(Register(&Second, KernelMode, Size) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Query(Id, UserMode) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Query(Id, KernelMode) == STATUS_SUCCESS);
    Free.Version = RH_FREE_CONNECTION_INPUT_VERSION;
    Free.ConnectionId = Id;
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(Free);
    Irp.AssociatedIrp.SystemBuffer = &Free;
    HOST_CHECK(RhFreeConnection(&Irp, &Irp.Stack) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Open(Id, UserMode) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Open(Id, KernelMode) == STATUS_SUCCESS);
    HOST_CHECK(Pdo.References == 1 && Blocks == 2);
    Close(&Hub);
    HOST_CHECK(Query(Id, KernelMode) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(Pdo.References == 1 && Blocks == 2);
    Close(&Target);
    HOST_CHECK(!Pdo.References && !Blocks);
    HOST_CHECK(Register(&Second, KernelMode, Size) == STATUS_SUCCESS);
    HOST_CHECK(Second.QuadPart && Id.QuadPart != Second.QuadPart);
    Reparse = 1;
    HOST_CHECK(Open(Second, KernelMode) == STATUS_REPARSE);
    HOST_CHECK(Pdo.References == 1 && Blocks == 1);
    Close(&Hub);
    HOST_CHECK(!Pdo.References && !Blocks);
    Reparse = 0;
}

typedef PFILE_OBJECT HANDLE;
typedef struct { PUNICODE_STRING Name; unsigned Flags; } OBJECT_ATTRIBUTES;
enum { OBJ_CASE_INSENSITIVE = 1, OBJ_KERNEL_HANDLE = 2, SYNCHRONIZE = 4,
       FILE_READ_DATA = 8, FILE_WRITE_DATA = 16, FILE_SYNCHRONOUS_IO_NONALERT = 32,
       FILE_SHARE_READ = 64, FILE_SHARE_WRITE = 128 };
#define UNICODE_NULL L'\0'
#define PAGED_CODE() HOST_CHECK(!RhConnectionLock)
#define RTL_CONSTANT_STRING(w) {sizeof(w) - sizeof(WCHAR), sizeof(w), w}
#define InitializeObjectAttributes(p,n,f,r,s) do { (p)->Name = (n); (p)->Flags = (f); } while (0)
#define ZwClose(f) Close(f)
#define ZwDeviceIoControlFile(f,e,a,c,i,k,d,n,o,m) Submit(f,i,k,d,n,o,m)
#define KeAreAllApcsDisabled() FALSE

static enum { Succeed, FailHubOpen, FailRegister, ShortRegister, InvalidVersion, InvalidId, FailTargetOpen,
              FailSequence, ShortSequence } Stage;
static LARGE_INTEGER Connection;
static unsigned ExpectedOut, ExpectedIn, Sequences;

static NTSTATUS
RESOURCE_HUB_CREATE_PATH_FROM_ID(PUNICODE_STRING Path, ULONG Low, ULONG High)
{
    int Length;
    HOST_CHECK(Connection.LowPart == Low && Connection.HighPart == (LONG)High);
    Length = swprintf(Path->Buffer, Path->MaximumLength / sizeof(WCHAR), RESOURCE_HUB_DEVICE_NAME_PREFIX L"%08x%08x", High, Low);
    if (Length < 0)
        return STATUS_BUFFER_TOO_SMALL;
    Path->Length = (USHORT)(Length * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static NTSTATUS
ZwOpenFile(HANDLE *Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, IO_STATUS_BLOCK *Io, ULONG Share, ULONG Options)
{
    HOST_CHECK(!RhConnectionLock && (Attributes->Flags & OBJ_KERNEL_HANDLE));
    HOST_CHECK(Access == (FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE));
    HOST_CHECK(Options == FILE_SYNCHRONOUS_IO_NONALERT);
    HOST_CHECK(Attributes->Name->Length == wcslen(Attributes->Name->Buffer) * sizeof(WCHAR));
    Io->Information = 0;
    if (!wcscmp(Attributes->Name->Buffer, RESOURCE_HUB_DEVICE_NAME))
    {
        HOST_CHECK(Share == (FILE_SHARE_READ | FILE_SHARE_WRITE));
        if (Stage == FailHubOpen)
            return STATUS_NO_SUCH_DEVICE;
        *Handle = &Hub;
    }
    else
    {
        HOST_CHECK(!Share && Connection.QuadPart);
        HOST_CHECK(Query(Connection, KernelMode) == STATUS_SUCCESS);
        if (Stage == FailTargetOpen)
            return STATUS_DEVICE_BUSY;
        *Handle = &Target;
        return Open(Connection, KernelMode);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
Submit(HANDLE Handle, IO_STATUS_BLOCK *Io, ULONG Code, PVOID Input, ULONG In, PVOID Output, ULONG Out)
{
    HOST_CHECK(!RhConnectionLock);
    if (Handle == &Hub)
    {
        IRP Irp = {0};
        PRH_REGISTER_CONNECTION_INPUT Request = Input;
        PRH_ALLOCATE_CONNECTION_OUTPUT_BUFFER Result = Output;
        NTSTATUS Status;

        HOST_CHECK(Code == IOCTL_RH_REGISTER_CONNECTION && Out == sizeof(*Result));
        HOST_CHECK(In == FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + sizeof(I2c));
        HOST_CHECK(Request->Version == RH_REGISTER_CONNECTION_VERSION && !Request->Reserved);
        HOST_CHECK(Request->Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL && Request->Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
        HOST_CHECK(!Request->ConnectionId.QuadPart && Request->ControllerDevice == &Pdo);
        HOST_CHECK(Request->PropertiesLength == sizeof(I2c) && !memcmp(Request->Properties, I2c, sizeof(I2c)));
        if (Stage == FailRegister)
            return STATUS_INSUFFICIENT_RESOURCES;
        Irp.RequestorMode = KernelMode;
        Irp.Stack.FileObject = &Hub;
        Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = In;
        Irp.Stack.Parameters.DeviceIoControl.OutputBufferLength = Out;
        Irp.AssociatedIrp.SystemBuffer = Input;
        Status = RhRegisterConnection(&Irp, &Irp.Stack);
        if (!NT_SUCCESS(Status))
            return Status;
        memcpy(Output, Input, Out);
        Connection = Result->ConnectionId;
        if (Stage == InvalidVersion)
            ++Result->Version;
        if (Stage == InvalidId)
            Result->ConnectionId.QuadPart = 0;
        Io->Information = Stage == ShortRegister ? 1 : Irp.IoStatus.Information;
    }
    else
    {
        PSPB_TRANSFER_LIST List = Input;
        PSPB_TRANSFER_LIST_ENTRY Entries = List->Transfers;
        unsigned Count = !!ExpectedOut + !!ExpectedIn;

        HOST_CHECK(Handle == &Target && Target.FsContext);
        HOST_CHECK(Code == IOCTL_SPB_EXECUTE_SEQUENCE && !Output && !Out);
        HOST_CHECK(In == sizeof(*List) + (Count - 1) * sizeof(*Entries));
        HOST_CHECK(List->TransferCount == Count && List->Size == sizeof(*List) && !List->Reserved);
        if (ExpectedOut)
        {
            HOST_CHECK(Entries[0].Direction == SpbTransferDirectionToDevice);
            HOST_CHECK(Entries[0].Buffer.Simple.BufferCb == ExpectedOut && !Entries[0].DelayInUs);
            HOST_CHECK(!memcmp(Entries[0].Buffer.Simple.Buffer, "ABC", ExpectedOut));
        }
        if (ExpectedIn)
        {
            PSPB_TRANSFER_LIST_ENTRY Read = Entries + (Count - 1);
            HOST_CHECK(Read->Direction == SpbTransferDirectionFromDevice && !Read->DelayInUs);
            HOST_CHECK(Read->Buffer.Simple.BufferCb == ExpectedIn);
            memcpy(Read->Buffer.Simple.Buffer, "xyz", ExpectedIn);
        }
        ++Sequences;
        if (Stage == FailSequence)
            return STATUS_IO_TIMEOUT;
        Io->Information = ExpectedOut + ExpectedIn - (Stage == ShortSequence);
    }
    return STATUS_SUCCESS;
}

#include "serial_io.h"

static void
TestTransport(void)
{
    static const NTSTATUS Expected[] = {
        STATUS_SUCCESS, STATUS_NO_SUCH_DEVICE, STATUS_INSUFFICIENT_RESOURCES,
        STATUS_DEVICE_PROTOCOL_ERROR, STATUS_DEVICE_PROTOCOL_ERROR, STATUS_DEVICE_PROTOCOL_ERROR, STATUS_DEVICE_BUSY,
        STATUS_IO_TIMEOUT, STATUS_DEVICE_PROTOCOL_ERROR
    };
    uint8_t Read[4];
    NTSTATUS Status;
    unsigned Direction;
    unsigned TooLarge = MAXULONG - FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + 1;

    for (Direction = 1; Direction <= 3; ++Direction)
    {
        ExpectedOut = Direction & 1 ? 3 : 0;
        ExpectedIn = Direction & 2 ? 2 : 0;
        for (Stage = Succeed; Stage <= ShortSequence; ++Stage)
        {
            Sequences = 0;
            memset(Read, 0xcc, sizeof(Read));
            Status = LbpTransferSerial(&Pdo, I2c, sizeof(I2c), (const uint8_t *)"ABC", ExpectedOut, Read, ExpectedIn);
            HOST_CHECK(Status == Expected[Stage]);
            HOST_CHECK(Sequences == (Stage == Succeed || Stage >= FailSequence));
            HOST_CHECK(!Blocks && !Pdo.References && !RhConnectionLock);
            HOST_CHECK(RhConnectionList.Flink == &RhConnectionList && !Hub.FsContext2 && !Target.FsContext);
            HOST_CHECK(Read[2] == 0xcc && Read[3] == 0xcc);
            if (ExpectedIn && Stage == Succeed)
                HOST_CHECK(!memcmp(Read, "xy", 2));
        }
    }
    Stage = Succeed;
    FailAllocation = 1;
    HOST_CHECK(LbpTransferSerial(&Pdo, I2c, TooLarge, NULL, 0, Read, 1) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(LbpTransferSerial(&Pdo, I2c, sizeof(I2c), NULL, 0, Read, 1) == STATUS_INSUFFICIENT_RESOURCES);
    FailAllocation = 0;
    HOST_CHECK(!Blocks && !Pdo.References && !RhConnectionLock);
}

int main(void)
{
    RhConnectionList.Flink = RhConnectionList.Blink = &RhConnectionList;
    TestFirmware();
    TestLifetime();
    TestTransport();
    HOST_CHECK(!Blocks && !Pdo.References && !RhConnectionLock && RhConnectionList.Flink == &RhConnectionList);
    return HOST_CHECK_DONE();
}
