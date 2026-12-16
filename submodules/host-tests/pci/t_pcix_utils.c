/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCI utility routines release what they take, and the critical routine waits for its function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/pcix/utils.c"
#include <hostrt.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

static int Allocations, BuildFails;
static ULONG PropertySize = 40;
static NTSTATUS SecondQueryStatus = STATUS_SUCCESS;
static NTSTATUS CompletionStatus = (NTSTATUS)0xC0000010;
static DEVICE_OBJECT Pdo, Acpi;
static LONG AcpiReferences;
static IRP TheIrp;
static PIO_STATUS_BLOCK PendingIosb;
static PCI_IPI_CONTEXT Ipi;
static volatile LONG Spinning, SpinnerReturned, FunctionDone;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    Allocations++;
    return malloc(NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    Allocations--;
    free(P);
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty,
                                   ULONG BufferLength, PVOID PropertyBuffer, PULONG ResultLength)
{
    *ResultLength = PropertySize;
    if (BufferLength < PropertySize)
        return STATUS_BUFFER_TOO_SMALL;
    if (!NT_SUCCESS(SecondQueryStatus))
        return SecondQueryStatus;
    memset(PropertyBuffer, 0x5A, PropertySize);
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoGetAttachedDeviceReference(PDEVICE_OBJECT DeviceObject)
{
    AcpiReferences++;
    return &Acpi;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    if (Object == &Acpi)
        AcpiReferences--;
    return 0;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    if (BuildFails)
        return NULL;
    RtlZeroMemory(&TheIrp, sizeof(TheIrp));
    PendingIosb = IoStatusBlock;
    return &TheIrp;
}

/* The request completes at once and its IRP is freed, so only the status block holds the result */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PendingIosb->Status = CompletionStatus;
    PendingIosb->Information = 0;
    Irp->IoStatus.Status = (NTSTATUS)0xDEADBEEF;
    return STATUS_PENDING;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    return STATUS_SUCCESS;
}

/* A processor that waits for the critical function says so on its first pause */
void _mm_pause(void)
{
    __atomic_store_n(&Spinning, 1, __ATOMIC_SEQ_CST);
}

static VOID NTAPI CriticalFunction(PVOID DeviceExtension, PVOID Context)
{
    while (__atomic_load_n(&Ipi.RunCount, __ATOMIC_SEQ_CST) != -1)
        ;
    while (!__atomic_load_n(&Spinning, __ATOMIC_SEQ_CST) && !__atomic_load_n(&SpinnerReturned, __ATOMIC_SEQ_CST))
        ;
    __atomic_store_n(&FunctionDone, 1, __ATOMIC_SEQ_CST);
}

static void *Runner(void *Parameter)
{
    PciExecuteCriticalSystemRoutine((ULONG_PTR)&Ipi);
    return NULL;
}

int main(void)
{
    PVOID Property = NULL;
    pthread_t First;
    LONG SawDone;
    IO_RESOURCE_DESCRIPTOR BarLimit;
    ULONG Valid64BitBar[2] = { 0xFFFFF000 | PCI_TYPE_64BIT, MAXULONG };
    PUCHAR BarPages;
    PULONG LastBar;
    long PageSize;

    SecondQueryStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(PciGetDeviceProperty(&Pdo, DevicePropertyBusNumber, &Property) == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(Allocations == 0, "a property query that failed the second time kept its buffer");
    SecondQueryStatus = STATUS_SUCCESS;
    HOST_CHECK(PciGetDeviceProperty(&Pdo, DevicePropertyBusNumber, &Property) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Property != NULL && Allocations == 1, "a property query did not return its buffer");
    ExFreePoolWithTag(Property, 0);

    BuildFails = 1;
    HOST_CHECK(PciSendIoctl(&Pdo, 1, NULL, 0, NULL, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(AcpiReferences == 0, "a request that could not be built kept its device reference");
    BuildFails = 0;
    HOST_CHECK_MSG(PciSendIoctl(&Pdo, 1, NULL, 0, NULL, 0) == CompletionStatus,
                   "a pending request did not return the status it completed with");
    HOST_CHECK_MSG(AcpiReferences == 0, "a pending request kept its device reference");

    Ipi.RunCount = 1;
    Ipi.Barrier = 1;
    Ipi.Function = CriticalFunction;
    pthread_create(&First, NULL, Runner, NULL);
    while (__atomic_load_n(&Ipi.RunCount, __ATOMIC_SEQ_CST) != 0)
        ;
    PciExecuteCriticalSystemRoutine((ULONG_PTR)&Ipi);
    SawDone = __atomic_load_n(&FunctionDone, __ATOMIC_SEQ_CST);
    __atomic_store_n(&SpinnerReturned, 1, __ATOMIC_SEQ_CST);
    pthread_join(First, NULL);
    HOST_CHECK_MSG(SawDone, "a processor returned before the critical function had finished");

    RtlZeroMemory(&BarLimit, sizeof(BarLimit));
    HOST_CHECK(PciCreateIoDescriptorFromBarLimit(&BarLimit, Valid64BitBar, FALSE, TRUE) == TRUE);
    HOST_CHECK_MSG(BarLimit.u.Memory.MaximumAddress.QuadPart == MAXULONGLONG,
                   "a 64-bit memory BAR keeps its full 64-bit maximum address");

    PageSize = sysconf(_SC_PAGESIZE);
    BarPages = mmap(NULL, PageSize * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK_MSG(BarPages != MAP_FAILED, "could not map the BAR guard pages");
    HOST_CHECK(mprotect(BarPages + PageSize, PageSize, PROT_NONE) == 0);
    LastBar = (PULONG)(BarPages + PageSize - sizeof(ULONG));
    *LastBar = 0x1000 | PCI_TYPE_64BIT;
    RtlZeroMemory(&BarLimit, sizeof(BarLimit));
    HOST_CHECK(PciCreateIoDescriptorFromBarLimit(&BarLimit, LastBar, FALSE, FALSE) == FALSE);
    HOST_CHECK_MSG(BarLimit.Type == CmResourceTypeNull,
                   "a 64-bit BAR in the last slot read or accepted a nonexistent high half");
    munmap(BarPages, PageSize * 2);
    return HOST_CHECK_DONE();
}
