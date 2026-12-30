/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Class driver reads take input in order, complete once, and end when cancelled, cleaned up or disconnected
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#ifdef CLASS_MOUSE
#include "drivers/input/mouclass/mouclass.c"
typedef MOUSE_INPUT_DATA CLASS_INPUT;
#else
#include "drivers/input/kbdclass/kbdclass.c"
typedef KEYBOARD_INPUT_DATA CLASS_INPUT;
#endif
#include <hostrt.h>

/* A read request with the buffer its MDL describes */
typedef struct _TEST_IRP
{
    union { IRP Irp; UCHAR Space[sizeof(IRP) + sizeof(IO_STACK_LOCATION)]; };
    MDL Mdl;
    CLASS_INPUT Output[2];
    int Completed;
} TEST_IRP;

static int Locked, CancelLocked, FillFails;
static DEVICE_OBJECT Device;

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    (void)SpinLock;
    HOST_CHECK(!Locked);
    Locked = 1;
    return PASSIVE_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    (void)SpinLock;
    (void)NewIrql;
    HOST_CHECK(Locked);
    Locked = 0;
}

VOID IoAcquireCancelSpinLock(PKIRQL Irql)
{
    HOST_CHECK(Locked && !CancelLocked);
    CancelLocked = 1;
    *Irql = DISPATCH_LEVEL;
}

VOID IoReleaseCancelSpinLock(KIRQL Irql)
{
    HOST_CHECK(Irql == DISPATCH_LEVEL && CancelLocked);
    CancelLocked = 0;
}

LONG_PTR ObfReferenceObject(PVOID Object)
{
    return ++((PDEVICE_OBJECT)Object)->ReferenceCount;
}

LONG_PTR ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(((PDEVICE_OBJECT)Object)->ReferenceCount > 0);
    return --((PDEVICE_OBJECT)Object)->ReferenceCount;
}

NTSTATUS NTAPI ForwardIrpAndForget(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    (void)Irp;
    HostFail("a read to the class device is forwarded");
    return STATUS_UNSUCCESSFUL;
}

VOID IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    TEST_IRP *Request = CONTAINING_RECORD(Irp, TEST_IRP, Irp);
    (void)PriorityBoost;
    HOST_CHECK(!Locked && !CancelLocked && !Request->Completed);
    Request->Completed++;
}

/* The output buffer cannot be mapped when the test says so */
PVOID MmMapLockedPagesSpecifyCache(PMDL MemoryDescriptorList, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress,
                                   ULONG BugCheckOnFailure, ULONG Priority)
{
    (void)AccessMode;
    (void)CacheType;
    (void)RequestedAddress;
    (void)BugCheckOnFailure;
    (void)Priority;
    return FillFails ? NULL : MmGetMdlVirtualAddress(MemoryDescriptorList);
}

static void NewIrp(TEST_IRP *Request, PFILE_OBJECT File)
{
    PIO_STACK_LOCATION Stack;
    memset(Request, 0, sizeof(*Request));
    HostInitializeIrp(&Request->Irp, sizeof(Request->Space), 1);
    Stack = IoGetCurrentIrpStackLocation(&Request->Irp);
    Stack->MajorFunction = IRP_MJ_READ;
    Stack->DeviceObject = &Device;
    Stack->FileObject = File;
    Stack->Parameters.Read.Length = sizeof(CLASS_INPUT);
    MmInitializeMdl(&Request->Mdl, Request->Output, sizeof(Request->Output));
    Request->Irp.MdlAddress = &Request->Mdl;
    Request->Irp.IoStatus.Information = 42;
}

static ULONG Value(TEST_IRP *Request)
{
    return Request->Output[0].ExtraInformation;
}

static void SimulateCancellation(TEST_IRP *Request)
{
    HOST_CHECK(!Request->Completed && Request->Irp.CancelRoutine == ClassCancelRoutine);
    Request->Irp.Cancel = TRUE;
    Request->Irp.CancelRoutine = NULL;
    Request->Irp.CancelIrql = DISPATCH_LEVEL;
    CancelLocked = 1;
    ClassCancelRoutine(NULL, &Request->Irp);
    HOST_CHECK(Request->Completed == 1 && Request->Irp.IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(!CancelLocked && !Request->Irp.IoStatus.Information && !Request->Irp.Tail.Overlay.DriverContext[0]);
}

int main(void)
{
    static CLASS_DEVICE_EXTENSION Extension;
    static CLASS_DRIVER_EXTENSION Driver;
    static CLASS_INPUT Queue[4];
    static FILE_OBJECT File1, File2;
    static TEST_IRP First, Second, Third, Cancelled, Cleanup;
    CLASS_INPUT Events[3] = { { .ExtraInformation = 123 }, { .ExtraInformation = 456 }, { .ExtraInformation = 789 } };
    ULONG Consumed = 0;

    Device.DeviceExtension = &Extension;
    Device.Flags = DO_DIRECT_IO;
    Driver.DataQueueSize = 4;
    Extension.Common.IsClassDO = TRUE;
    Extension.PortData = Queue;
    Extension.DriverExtension = &Driver;
    InitializeListHead(&Extension.PendingReads);

    /* Reads wait in order and take input first come, first served */
    NewIrp(&First, &File1);
    NewIrp(&Second, &File2);
    NewIrp(&Third, &File1);
    NewIrp(&Cancelled, &File2);
    NewIrp(&Cleanup, &File1);
    HOST_CHECK(ClassRead(&Device, &First.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Second.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Third.Irp) == STATUS_PENDING);
    HOST_CHECK((IoGetCurrentIrpStackLocation(&First.Irp)->Control & SL_PENDING_RETURNED) &&
               (IoGetCurrentIrpStackLocation(&Second.Irp)->Control & SL_PENDING_RETURNED) &&
               (IoGetCurrentIrpStackLocation(&Third.Irp)->Control & SL_PENDING_RETURNED));
    HOST_CHECK(Device.ReferenceCount == 3);
    Cancelled.Irp.Cancel = TRUE;
    HOST_CHECK(ClassRead(&Device, &Cancelled.Irp) == STATUS_CANCELLED);
    HOST_CHECK(Cancelled.Completed == 1 && !Cancelled.Irp.IoStatus.Information);
    HOST_CHECK(ClassCallback(&Device, Events, Events + 2, &Consumed));
    HOST_CHECK_MSG(First.Completed == 1 && Second.Completed == 1 && !Third.Completed && Value(&First) == 123 && Value(&Second) == 456,
                   "pending reads lost FIFO input or failed to complete");
    HOST_CHECK(Consumed == 2 && !Extension.InputCount && Device.ReferenceCount == 1);

    /* Cleanup cancels the reads of its file */
    HOST_CHECK(ClassCleanup(&Device, &Cleanup.Irp) == STATUS_SUCCESS && Cleanup.Completed == 1);
    HOST_CHECK(Third.Completed == 1 && Third.Irp.IoStatus.Status == STATUS_CANCELLED && !Third.Irp.IoStatus.Information);
    HOST_CHECK(IsListEmpty(&Extension.PendingReads) && !Device.ReferenceCount);

    /* A read cancelled between two inputs takes none of them */
    NewIrp(&First, &File1);
    NewIrp(&Second, &File2);
    NewIrp(&Third, &File1);
    HOST_CHECK(ClassRead(&Device, &First.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Second.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Third.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassCallback(&Device, Events, Events + 1, &Consumed));
    HOST_CHECK(First.Completed == 1 && First.Irp.IoStatus.Information == sizeof(CLASS_INPUT));
    HOST_CHECK(Value(&First) == 123);
    SimulateCancellation(&Second);
    HOST_CHECK(ClassCallback(&Device, Events + 2, Events + 3, &Consumed));
    HOST_CHECK(Third.Completed == 1 && Value(&Third) == 789);
    HOST_CHECK(IsListEmpty(&Extension.PendingReads) && !Device.ReferenceCount);

    /* A read whose cancellation has begun is skipped, and its cancel routine completes it */
    NewIrp(&First, &File1);
    NewIrp(&Second, &File2);
    HOST_CHECK(ClassRead(&Device, &First.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Second.Irp) == STATUS_PENDING);
    HOST_CHECK(IoSetCancelRoutine(&First.Irp, NULL) == ClassCancelRoutine);
    HOST_CHECK(ClassCallback(&Device, Events, Events + 2, &Consumed));
    HOST_CHECK(!First.Completed && Second.Completed == 1 && Value(&Second) == 123);
    HOST_CHECK(Extension.InputCount == 1 && Queue[0].ExtraInformation == 456);
    First.Irp.Cancel = TRUE;
    First.Irp.CancelIrql = DISPATCH_LEVEL;
    CancelLocked = 1;
    ClassCancelRoutine(NULL, &First.Irp);
    HOST_CHECK(First.Completed == 1 && First.Irp.IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(IsListEmpty(&Extension.PendingReads) && !Device.ReferenceCount);

    /* A buffer that cannot be filled fails the read and keeps the input */
    NewIrp(&First, &File1);
    FillFails = 1;
    HOST_CHECK(ClassRead(&Device, &First.Irp) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(First.Completed == 1 && !First.Irp.IoStatus.Information && Extension.InputCount == 1);
    FillFails = 0;
    NewIrp(&First, &File1);
    ClassStartIo(&Device, &First.Irp);
    HOST_CHECK(First.Completed == 1 && Value(&First) == 456 && !Extension.InputCount);

    /* Cleanup leaves the reads of the other file, a disconnect ends them, and no read waits afterwards */
    NewIrp(&First, &File1);
    NewIrp(&Second, &File2);
    NewIrp(&Third, &File1);
    HOST_CHECK(ClassRead(&Device, &First.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Second.Irp) == STATUS_PENDING);
    HOST_CHECK(ClassRead(&Device, &Third.Irp) == STATUS_PENDING);
    NewIrp(&Cleanup, &File1);
    HOST_CHECK(ClassCleanup(&Device, &Cleanup.Irp) == STATUS_SUCCESS);
    HOST_CHECK(First.Completed == 1 && Third.Completed == 1 && !Second.Completed);
    HOST_CHECK(First.Irp.IoStatus.Status == STATUS_CANCELLED && Third.Irp.IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(Device.ReferenceCount == 1);
    ClassCompletePendingRead(&Device, NULL, STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(Second.Completed == 1 && Second.Irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(IsListEmpty(&Extension.PendingReads) && !Device.ReferenceCount);
    NewIrp(&First, &File1);
    HOST_CHECK(ClassRead(&Device, &First.Irp) == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(First.Completed == 1 && !First.Irp.IoStatus.Information);
    Consumed = 0;
    HOST_CHECK(ClassCallback(&Device, Events, Events + 2, &Consumed));
    HOST_CHECK(!Consumed && !Extension.InputCount);
    return HOST_CHECK_DONE();
}
