/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ATPX and ATRM evaluations fall back to the companion display adapter when the adapter's own ACPI node lacks them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

KSPIN_LOCK DxgkAdapterGlobalListLock;
LIST_ENTRY DxgkAdapterGlobalListHead;

#define COMPANION_MARKER 0x5A5A1234UL
#define OUTPUT_STORAGE_SIZE 4116

static UCHAR PrimaryDevice;
static UCHAR CompanionDevice;
static NTSTATUS PrimaryStatus;
static NTSTATUS CompanionStatus;
static ULONG PrimaryCalls;
static ULONG CompanionCalls;
static PVOID LastOutput;
static ULONG LastOutputSize;
static PIO_STATUS_BLOCK LastIoStatus;
static UCHAR FakeIrp[128];
static UCHAR OutputStorage[OUTPUT_STORAGE_SIZE];
static DXGKRNL_ADAPTER PrimaryAdapter;
static DXGKRNL_ADAPTER CompanionAdapter;
static UCHAR SecondCompanionDevice;
static NTSTATUS SecondCompanionStatus;
static ULONG SecondCompanionCalls;
static DXGKRNL_ADAPTER SecondCompanionAdapter;
static ULONG CompanionIoBuildCalls;
static BOOLEAN FailCompanionIoBuild;
static PDXGKRNL_ADAPTER UnlinkOnRundownRelease;

BOOLEAN
ExAcquireRundownProtection(
    PEX_RUNDOWN_REF RunRef)
{
    if (RunRef->Count & 1)
        return FALSE;
    RunRef->Count += 2;
    return TRUE;
}

VOID
ExReleaseRundownProtection(
    PEX_RUNDOWN_REF RunRef)
{
    if (RunRef->Count < 2)
        HostFail("rundown %p released while not acquired", (void *)RunRef);
    RunRef->Count -= 2;
    if (RunRef->Count == 0 && UnlinkOnRundownRelease != NULL &&
        RunRef == &UnlinkOnRundownRelease->ReverseCallbackRundownRef)
    {
        PDXGKRNL_ADAPTER Finished = UnlinkOnRundownRelease;
        KIRQL Irql;

        UnlinkOnRundownRelease = NULL;
        KeAcquireSpinLock(&DxgkAdapterGlobalListLock, &Irql);
        RemoveEntryList(&Finished->GlobalAdapterListEntry);
        InitializeListHead(&Finished->GlobalAdapterListEntry);
        KeReleaseSpinLock(&DxgkAdapterGlobalListLock, Irql);
    }
}

static VOID
FillCompanionOutput(VOID)
{
    PACPI_EVAL_OUTPUT_BUFFER Output = LastOutput;
    PACPI_METHOD_ARGUMENT Argument;

    if (Output == NULL || LastOutputSize < sizeof(ACPI_EVAL_OUTPUT_BUFFER) + sizeof(ACPI_METHOD_ARGUMENT))
        return;
    RtlZeroMemory(Output, LastOutputSize);
    Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
    Output->Length = sizeof(ACPI_EVAL_OUTPUT_BUFFER) + sizeof(ACPI_METHOD_ARGUMENT);
    Output->Count = 1;
    Argument = Output->Argument;
    ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, COMPANION_MARKER);
    if (LastIoStatus != NULL)
        LastIoStatus->Information = Output->Length;
}

PIRP
NTAPI
IoBuildDeviceIoControlRequest(
    ULONG IoControlCode,
    PDEVICE_OBJECT DeviceObject,
    PVOID InputBuffer,
    ULONG InputBufferLength,
    PVOID OutputBuffer,
    ULONG OutputBufferLength,
    BOOLEAN InternalDeviceIoControl,
    PKEVENT Event,
    PIO_STATUS_BLOCK IoStatusBlock)
{
    (VOID)InternalDeviceIoControl;
    (VOID)Event;
    HOST_CHECK_MSG(IoControlCode == IOCTL_ACPI_EVAL_METHOD, "the evaluation sent IOCTL %#lx", IoControlCode);
    HOST_CHECK_MSG(InputBuffer != NULL && InputBufferLength >= sizeof(ACPI_EVAL_INPUT_BUFFER_COMPLEX),
                   "the evaluation sent no input buffer");
    HOST_CHECK_MSG(DeviceObject == (PDEVICE_OBJECT)&PrimaryDevice ||
                   DeviceObject == (PDEVICE_OBJECT)&CompanionDevice ||
                   DeviceObject == (PDEVICE_OBJECT)&SecondCompanionDevice,
                   "the evaluation targeted an unknown device");
    if (DeviceObject == (PDEVICE_OBJECT)&CompanionDevice && FailCompanionIoBuild)
    {
        CompanionIoBuildCalls++;
        return NULL;
    }
    LastOutput = OutputBuffer;
    LastOutputSize = OutputBufferLength;
    LastIoStatus = IoStatusBlock;
    if (IoStatusBlock != NULL)
        IoStatusBlock->Information = 0;
    RtlZeroMemory(FakeIrp, sizeof(FakeIrp));
    return (PIRP)FakeIrp;
}

NTSTATUS
NTAPI
IoCallDriver(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    HOST_CHECK_MSG(Irp == (PIRP)FakeIrp, "IoCallDriver received an IRP that was not built for it");

    if (DeviceObject == (PDEVICE_OBJECT)&PrimaryDevice)
    {
        PrimaryCalls++;
        return PrimaryStatus;
    }
    if (DeviceObject == (PDEVICE_OBJECT)&CompanionDevice)
    {
        CompanionCalls++;
        if (NT_SUCCESS(CompanionStatus))
            FillCompanionOutput();
        return CompanionStatus;
    }
    if (DeviceObject == (PDEVICE_OBJECT)&SecondCompanionDevice)
    {
        SecondCompanionCalls++;
        if (NT_SUCCESS(SecondCompanionStatus))
            FillCompanionOutput();
        return SecondCompanionStatus;
    }
    HOST_CHECK_MSG(FALSE, "IoCallDriver received an unknown device object");
    return STATUS_INVALID_DEVICE_REQUEST;
}

static VOID
ResetRule(VOID)
{
    PrimaryStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    CompanionStatus = STATUS_SUCCESS;
    SecondCompanionStatus = STATUS_SUCCESS;
    PrimaryCalls = 0;
    CompanionCalls = 0;
    SecondCompanionCalls = 0;
    CompanionIoBuildCalls = 0;
    FailCompanionIoBuild = FALSE;
    UnlinkOnRundownRelease = NULL;
    LastOutput = NULL;
    LastOutputSize = 0;
    LastIoStatus = NULL;
    RtlZeroMemory(OutputStorage, sizeof(OutputStorage));
}

static VOID
InitializeAdapters(VOID)
{
    RtlZeroMemory(&PrimaryAdapter, sizeof(PrimaryAdapter));
    RtlZeroMemory(&CompanionAdapter, sizeof(CompanionAdapter));
    PrimaryAdapter.PhysicalDeviceObject = (PDEVICE_OBJECT)&PrimaryDevice;
    CompanionAdapter.PhysicalDeviceObject = (PDEVICE_OBJECT)&CompanionDevice;
    PrimaryAdapter.HybridDiscrete = TRUE;
    CompanionAdapter.HybridIntegrated = TRUE;
    KeInitializeSpinLock(&DxgkAdapterGlobalListLock);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &PrimaryAdapter.GlobalAdapterListEntry);
    InsertTailList(&DxgkAdapterGlobalListHead, &CompanionAdapter.GlobalAdapterListEntry);
}

static VOID
InitializeThreeAdapters(VOID)
{
    InitializeAdapters();
    RtlZeroMemory(&SecondCompanionAdapter, sizeof(SecondCompanionAdapter));
    SecondCompanionAdapter.PhysicalDeviceObject = (PDEVICE_OBJECT)&SecondCompanionDevice;
    InsertTailList(&DxgkAdapterGlobalListHead, &SecondCompanionAdapter.GlobalAdapterListEntry);
}

static NTSTATUS
Evaluate(
    ULONG Signature,
    const CHAR *Method)
{
    UCHAR InputStorage[64];
    PACPI_EVAL_INPUT_BUFFER_COMPLEX Input = (PACPI_EVAL_INPUT_BUFFER_COMPLEX)InputStorage;
    PACPI_METHOD_ARGUMENT Argument;
    ULONG Index;

    RtlZeroMemory(InputStorage, sizeof(InputStorage));
    RtlZeroMemory(OutputStorage, sizeof(OutputStorage));
    Input->Signature = Signature;
    RtlCopyMemory(Input->MethodName, Method, 4);
    Input->ArgumentCount = 2;
    Argument = Input->Argument;
    for (Index = 0; Index < Input->ArgumentCount; Index++)
    {
        ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, Index * 0x1000);
        Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    }
    Input->Size = (ULONG)((PUCHAR)Argument - InputStorage);

    return DxgkCbEvalAcpiMethod((HANDLE)&PrimaryAdapter,
                                DISPLAY_ADAPTER_HW_ID,
                                Input,
                                Input->Size,
                                (PACPI_EVAL_OUTPUT_BUFFER)OutputStorage,
                                sizeof(OutputStorage));
}

static VOID
TestAtpxFallsBackToTheCompanion(VOID)
{
    PACPI_EVAL_OUTPUT_BUFFER Output = (PACPI_EVAL_OUTPUT_BUFFER)OutputStorage;
    NTSTATUS Status;

    ResetRule();
    Status = Evaluate(DXGK_ACPI_PASS_ARGS_TO_CHILDREN, "ATPX");
    HOST_CHECK_MSG(NT_SUCCESS(Status), "ATPX did not fall back to the companion adapter: 0x%08lx", Status);
    HOST_CHECK_MSG(PrimaryCalls == 1, "ATPX was tried on the adapter %lu times instead of once", PrimaryCalls);
    HOST_CHECK_MSG(CompanionCalls == 1, "ATPX was tried on the companion adapter %lu times instead of once", CompanionCalls);
    HOST_CHECK_MSG(Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count == 1 &&
                   Output->Argument[0].Argument == COMPANION_MARKER, "the companion's answer did not come back");
}

static VOID
TestAtrmFallsBackToTheCompanion(VOID)
{
    PACPI_EVAL_OUTPUT_BUFFER Output = (PACPI_EVAL_OUTPUT_BUFFER)OutputStorage;
    NTSTATUS Status;

    ResetRule();
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(NT_SUCCESS(Status), "ATRM did not fall back to the companion adapter: 0x%08lx", Status);
    HOST_CHECK_MSG(PrimaryCalls == 1 && CompanionCalls == 1, "ATRM was not tried once on each adapter");
    HOST_CHECK_MSG(Output->Argument[0].Argument == COMPANION_MARKER, "the companion's answer did not come back");
}

static VOID
TestOtherMethodsStayOnTheAdapter(VOID)
{
    NTSTATUS Status;

    ResetRule();
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "_DOD");
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "a missing _DOD did not fail as before: 0x%08lx", Status);
    HOST_CHECK_MSG(PrimaryCalls == 1 && CompanionCalls == 0,
                   "a method other than ATPX/ATRM reached the companion adapter (%lu calls)", CompanionCalls);
}

static VOID
TestOwnNodeMethodLeavesTheCompanionAlone(VOID)
{
    NTSTATUS Status;

    ResetRule();
    PrimaryStatus = STATUS_SUCCESS;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(NT_SUCCESS(Status), "an ATRM found on the adapter's own node failed: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 0, "the companion adapter was asked although the adapter itself answered");
}

static VOID
TestOtherErrorsOnTheAdapterDoNotFallBack(VOID)
{
    NTSTATUS Status;

    ResetRule();
    PrimaryStatus = STATUS_INVALID_PARAMETER;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "the adapter's own error changed: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 0, "an error other than not-found reached the companion adapter");
}

static VOID
TestCompanionNotFoundKeepsTheOriginalFailure(VOID)
{
    NTSTATUS Status;

    ResetRule();
    CompanionStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND, "a companion without ATRM changed the result: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 1, "the companion adapter was asked %lu times", CompanionCalls);
}

static VOID
TestCompanionOverflowIsReported(VOID)
{
    NTSTATUS Status;

    ResetRule();
    CompanionStatus = STATUS_BUFFER_OVERFLOW;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "a size probe answered by the companion was not returned: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 1, "the companion adapter was asked %lu times", CompanionCalls);
}

static VOID
TestNonHybridIntegratedAdapterIsNotUsed(VOID)
{
    NTSTATUS Status;

    ResetRule();
    CompanionAdapter.HybridIntegrated = FALSE;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND,
                   "an adapter that is not hybrid integrated answered the request: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 0,
                   "a non-hybrid-integrated adapter was asked (%lu calls)", CompanionCalls);
    CompanionAdapter.HybridIntegrated = TRUE;
}

static VOID
TestNonHybridDiscreteCallerIsNotChained(VOID)
{
    NTSTATUS Status;

    ResetRule();
    PrimaryAdapter.HybridDiscrete = FALSE;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND,
                   "a caller that is not hybrid discrete reached the companion: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 0,
                   "another adapter was asked for a non-hybrid-discrete caller (%lu calls)", CompanionCalls);
    PrimaryAdapter.HybridDiscrete = TRUE;
}

static VOID
TestHybridIntegrationSelectsTheSameAdapterInBothOrders(VOID)
{
    NTSTATUS Status;

    InitializeThreeAdapters();
    ResetRule();
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(NT_SUCCESS(Status), "the hybrid integrated adapter did not answer: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 1 && SecondCompanionCalls == 0,
                   "the first order asked companion %lu, second %lu times", CompanionCalls, SecondCompanionCalls);

    InitializeThreeAdapters();
    RemoveEntryList(&SecondCompanionAdapter.GlobalAdapterListEntry);
    InsertTailList(&CompanionAdapter.GlobalAdapterListEntry, &SecondCompanionAdapter.GlobalAdapterListEntry);
    ResetRule();
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(NT_SUCCESS(Status), "the hybrid integrated adapter did not answer in the other order: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 1 && SecondCompanionCalls == 0,
                   "the other order asked companion %lu, second %lu times", CompanionCalls, SecondCompanionCalls);

    InitializeAdapters();
    ResetRule();
}

static VOID
TestAmbiguousHybridIntegratedAdaptersAreNotUsed(VOID)
{
    NTSTATUS Status;

    InitializeThreeAdapters();
    SecondCompanionAdapter.HybridIntegrated = TRUE;
    ResetRule();
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND,
                   "two hybrid integrated adapters changed the answer: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 0 && SecondCompanionCalls == 0,
                   "an ambiguous hybrid integrated list was called (%lu, %lu)", CompanionCalls, SecondCompanionCalls);

    InitializeThreeAdapters();
    SecondCompanionAdapter.HybridIntegrated = TRUE;
    RemoveEntryList(&SecondCompanionAdapter.GlobalAdapterListEntry);
    InsertTailList(&CompanionAdapter.GlobalAdapterListEntry, &SecondCompanionAdapter.GlobalAdapterListEntry);
    ResetRule();
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_NOT_FOUND,
                   "the other order of two hybrid integrated adapters changed the answer: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionCalls == 0 && SecondCompanionCalls == 0,
                   "the other ambiguous hybrid integrated list was called (%lu, %lu)", CompanionCalls, SecondCompanionCalls);

    InitializeAdapters();
    ResetRule();
}

static VOID
TestRemovedCompanionDoesNotStopTheRetry(VOID)
{
    NTSTATUS Status;

    InitializeAdapters();
    ResetRule();
    UnlinkOnRundownRelease = &CompanionAdapter;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(NT_SUCCESS(Status), "removing the companion after its reference was released changed the result: 0x%08lx", Status);
    HOST_CHECK_MSG(PrimaryCalls == 1 && CompanionCalls == 1,
                   "the adapter was asked %lu and the companion %lu times", PrimaryCalls, CompanionCalls);
    InitializeAdapters();
    ResetRule();
}

static VOID
TestCompanionIoBuildFailureIsReported(VOID)
{
    NTSTATUS Status;

    InitializeAdapters();
    ResetRule();
    FailCompanionIoBuild = TRUE;
    Status = Evaluate(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE, "ATRM");
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "a failed companion allocation was not reported: 0x%08lx", Status);
    HOST_CHECK_MSG(CompanionIoBuildCalls == 1, "the companion allocation was tried %lu times", CompanionIoBuildCalls);
    HOST_CHECK_MSG(CompanionCalls == 0, "the companion was called without an IRP");
    ResetRule();
}

int main(void)
{
    InitializeAdapters();
    TestAtpxFallsBackToTheCompanion();
    TestAtrmFallsBackToTheCompanion();
    TestOtherMethodsStayOnTheAdapter();
    TestOwnNodeMethodLeavesTheCompanionAlone();
    TestOtherErrorsOnTheAdapterDoNotFallBack();
    TestCompanionNotFoundKeepsTheOriginalFailure();
    TestCompanionOverflowIsReported();
    TestNonHybridIntegratedAdapterIsNotUsed();
    TestNonHybridDiscreteCallerIsNotChained();
    TestHybridIntegrationSelectsTheSameAdapterInBothOrders();
    TestAmbiguousHybridIntegratedAdaptersAreNotUsed();
    TestRemovedCompanionDoesNotStopTheRetry();
    TestCompanionIoBuildFailureIsReported();
    return HOST_CHECK_DONE();
}
