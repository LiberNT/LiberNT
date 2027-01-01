/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two threads that set the I2C connection settings of one file get one connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/rhproxy/rhproxy.c"
#include <hostrt.h>
#include <hostcheck.h>
#include <setjmp.h>

#define TEST_ADDRESS 0x50

static RHP_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT ProxyDevice, HubDevice, ConnectionDevice;
static FILE_OBJECT File, HubFile, ConnectionFiles[4];
static RHP_I2C_BUS Bus;
static ULONG Allocated, Freed, Opened, Closed;
static LONGLONG LastFreed;
static BOOLEAN RaceOnAllocate, FailAllocate, SecondRan, SecondWaits;
static RHPROXY_I2C_CONNECTION_SETTINGS SecondSettings;
static ULONG SecondLength, SecondCode;
static NTSTATUS SecondStatus;
static jmp_buf SecondBlocked;
static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;
static BOOLEAN InSecond;

static NTSTATUS Control(ULONG Code, PVOID Buffer, ULONG InputLength, ULONG OutputLength)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;

    memset(&Request, 0, sizeof(Request));
    Request.Irp.StackCount = 1;
    Request.Irp.CurrentLocation = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[0];
    Request.Stack[0].MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Request.Stack[0].FileObject = &File;
    Request.Stack[0].Parameters.DeviceIoControl.IoControlCode = Code;
    Request.Stack[0].Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Request.Stack[0].Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Request.Irp.AssociatedIrp.SystemBuffer = Buffer;
    return RhpDispatchIo(&ProxyDevice, &Request.Irp);
}

/* The other thread: it stops at the first lock the first thread holds and goes on when that one is done */
static VOID RunSecond(VOID)
{
    InSecond = TRUE;
    if (setjmp(SecondBlocked) == 0)
    {
        SecondStatus = Control(SecondCode, &SecondSettings, SecondLength, SecondLength);
        SecondRan = TRUE;
    }
    else
    {
        SecondWaits = TRUE;
    }
    InSecond = FALSE;
}

static VOID FinishSecond(VOID)
{
    if (SecondWaits)
    {
        SecondStatus = Control(SecondCode, &SecondSettings, SecondLength, SecondLength);
        SecondRan = TRUE;
    }
}

VOID ExAcquirePushLockExclusiveEx(PEX_PUSH_LOCK PushLock, ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    if (*PushLock)
    {
        HOST_CHECK(InSecond);
        KeLeaveCriticalRegion();
        longjmp(SecondBlocked, 1);
    }
    *PushLock = 1;
}

VOID ExAcquirePushLockSharedEx(PEX_PUSH_LOCK PushLock, ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    if (*PushLock & 1)
    {
        HOST_CHECK(InSecond);
        KeLeaveCriticalRegion();
        longjmp(SecondBlocked, 1);
    }
    *PushLock += 0x10;
}

VOID IofCompleteRequest(PIRP Irp, CCHAR Boost)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Boost);
}

NTSTATUS ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK IoStatus,
                      PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    UNREFERENCED_PARAMETER(Access);
    UNREFERENCED_PARAMETER(IoStatus);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(FileAttributes);
    UNREFERENCED_PARAMETER(Share);
    UNREFERENCED_PARAMETER(Disposition);
    UNREFERENCED_PARAMETER(Options);
    UNREFERENCED_PARAMETER(Ea);
    UNREFERENCED_PARAMETER(EaLength);
    if (Attributes->ObjectName->Length == sizeof(RESOURCE_HUB_DEVICE_NAME) - sizeof(WCHAR))
    {
        *Handle = &HubFile;
    }
    else
    {
        HOST_CHECK(Opened < RTL_NUMBER_OF(ConnectionFiles));
        *Handle = &ConnectionFiles[Opened++];
    }
    return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                   POBJECT_HANDLE_INFORMATION Information)
{
    UNREFERENCED_PARAMETER(Access);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Mode);
    UNREFERENCED_PARAMETER(Information);
    *Object = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS ZwClose(HANDLE Handle)
{
    UNREFERENCED_PARAMETER(Handle);
    return STATUS_SUCCESS;
}

LONG_PTR ObfDereferenceObject(PVOID Object)
{
    if (Object != &HubFile)
        Closed++;
    return 0;
}

PDEVICE_OBJECT IoGetRelatedDeviceObject(PFILE_OBJECT FileObject)
{
    return FileObject == &HubFile ? &HubDevice : &ConnectionDevice;
}

NTSTATUS IoAdjustStackSizeForRedirection(PDEVICE_OBJECT Source, PDEVICE_OBJECT Target, PCHAR Increment)
{
    UNREFERENCED_PARAMETER(Source);
    UNREFERENCED_PARAMETER(Target);
    UNREFERENCED_PARAMETER(Increment);
    return STATUS_SUCCESS;
}

typedef struct { IRP Irp; IO_STACK_LOCATION Stack[2]; ULONG Code; PVOID Input, Output; PIO_STATUS_BLOCK IoStatus; } HUB_REQUEST;

PIRP IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT DeviceObject, PVOID Input, ULONG InputLength, PVOID Output,
                                   ULONG OutputLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    HUB_REQUEST *Request = calloc(1, sizeof(*Request));

    UNREFERENCED_PARAMETER(InputLength);
    UNREFERENCED_PARAMETER(OutputLength);
    UNREFERENCED_PARAMETER(Internal);
    UNREFERENCED_PARAMETER(Event);
    HOST_CHECK(DeviceObject == &HubDevice);
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 2;
    Request->Irp.Tail.Overlay.CurrentStackLocation = &Request->Stack[1];
    Request->Code = Code;
    Request->Input = Input;
    Request->Output = Output;
    Request->IoStatus = IoStatus;
    return &Request->Irp;
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HUB_REQUEST *Request = CONTAINING_RECORD(Irp, HUB_REQUEST, Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(DeviceObject == &HubDevice);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Request->IoStatus->Information = 0;
    if (Request->Code == IOCTL_RH_ALLOCATE_CONNECTION)
    {
        if (RaceOnAllocate)
        {
            RaceOnAllocate = FALSE;
            RunSecond();
        }
        if (FailAllocate)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
            ((PRH_ALLOCATE_CONNECTION_OUTPUT_BUFFER)Request->Output)->ConnectionId.QuadPart = ++Allocated;
    }
    else
    {
        HOST_CHECK(Request->Code == IOCTL_RH_FREE_CONNECTION);
        LastFreed = ((PRH_FREE_CONNECTION_INPUT_BUFFER)Request->Input)->ConnectionId.QuadPart;
        Freed++;
    }
    Request->IoStatus->Status = Status;
    free(Request);
    return Status;
}

static VOID Open(VOID)
{
    PRHP_FILE_CONTEXT Context = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Context), RHP_TAG);

    Context->Kind = RhpFileI2c;
    Context->Bus = &Bus;
    File.FsContext = Context;
    HOST_CHECK(NT_SUCCESS(IoAcquireRemoveLock(&Extension.RemoveLock, &File)));
    Allocated = Freed = Opened = Closed = 0;
    RaceOnAllocate = FailAllocate = SecondRan = SecondWaits = FALSE;
    SecondStatus = STATUS_PENDING;
    SecondCode = IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS;
    SecondLength = sizeof(SecondSettings);
}

static VOID Close(VOID)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;

    memset(&Request, 0, sizeof(Request));
    Request.Irp.StackCount = 1;
    Request.Irp.CurrentLocation = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[0];
    Request.Stack[0].MajorFunction = IRP_MJ_CLOSE;
    Request.Stack[0].FileObject = &File;
    HOST_CHECK(RhpClose(&ProxyDevice, &Request.Irp) == STATUS_SUCCESS);
}

static RHPROXY_I2C_CONNECTION_SETTINGS Settings(ULONG Sharing)
{
    RHPROXY_I2C_CONNECTION_SETTINGS Result = { TEST_ADDRESS, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_FAST, Sharing };

    return Result;
}

static VOID TestTwoSetters(VOID)
{
    RHPROXY_I2C_CONNECTION_SETTINGS First = Settings(RHPROXY_I2C_SHARING_MODE_SHARED);

    Open();
    SecondSettings = First;
    RaceOnAllocate = TRUE;
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &First, sizeof(First), 0) == STATUS_SUCCESS);
    FinishSecond();
    HOST_CHECK(SecondRan);
    HOST_CHECK_MSG(SecondStatus == STATUS_INVALID_DEVICE_STATE, "second set returned %#x", SecondStatus);
    HOST_CHECK_MSG(Allocated == 1, "%u connections allocated", Allocated);
    HOST_CHECK_MSG(Bus.AddressUsers[TEST_ADDRESS] == 1, "%u users of the address", Bus.AddressUsers[TEST_ADDRESS]);
    Close();
    HOST_CHECK_MSG(Freed == Allocated, "%u of %u connections freed", Freed, Allocated);
    HOST_CHECK_MSG(Closed == Opened, "%u of %u targets closed", Closed, Opened);
    HOST_CHECK_MSG(Bus.AddressUsers[TEST_ADDRESS] == 0, "%u users of the address after the close", Bus.AddressUsers[TEST_ADDRESS]);
    Bus.AddressUsers[TEST_ADDRESS] = 0;
}

static VOID TestSetterAfterFailure(VOID)
{
    RHPROXY_I2C_CONNECTION_SETTINGS First = Settings(RHPROXY_I2C_SHARING_MODE_EXCLUSIVE);

    Open();
    FailAllocate = TRUE;
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &First, sizeof(First), 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Bus.AddressUsers[TEST_ADDRESS] == 0);
    FailAllocate = FALSE;
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &First, sizeof(First), 0) == STATUS_SUCCESS);
    HOST_CHECK(Bus.AddressUsers[TEST_ADDRESS] == RHP_I2C_SLOT_EXCLUSIVE);
    Close();
    HOST_CHECK(Freed == 1 && LastFreed == 1 && Closed == Opened);
    HOST_CHECK(Bus.AddressUsers[TEST_ADDRESS] == 0);
}

static VOID TestStateBeforeBuffer(VOID)
{
    RHPROXY_I2C_CONNECTION_SETTINGS First = Settings(RHPROXY_I2C_SHARING_MODE_SHARED), Read = { 0 };

    Open();
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_GET_CONNECTION_SETTINGS, &Read, 0, sizeof(Read)) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &First, sizeof(First) - 1, 0) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &First, sizeof(First), 0) == STATUS_SUCCESS);
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &First, sizeof(First) - 1, 0) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_GET_CONNECTION_SETTINGS, &Read, 0, sizeof(Read) - 1) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(IOCTL_RHPROXY_I2C_GET_CONNECTION_SETTINGS, &Read, 0, sizeof(Read)) == STATUS_SUCCESS);
    HOST_CHECK(!memcmp(&Read, &First, sizeof(Read)));
    Close();
    HOST_CHECK(Bus.AddressUsers[TEST_ADDRESS] == 0);
}

int main(void)
{
    ProxyDevice.DeviceExtension = &Extension;
    Extension.Self = &ProxyDevice;
    IoInitializeRemoveLock(&Extension.RemoveLock, RHP_TAG, 0, 0);
    ExInitializeFastMutex(&Bus.Lock);
    TestTwoSetters();
    TestSetterAfterFailure();
    TestStateBeforeBuffer();
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(!KeAreApcsDisabled());
    return HOST_CHECK_DONE();
}
