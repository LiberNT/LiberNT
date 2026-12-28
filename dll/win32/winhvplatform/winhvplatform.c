/*
 * PROJECT:     LiberNT Windows Hypervisor Platform
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User mode interface to the hypervisor of the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <winhvplatform.h>
#include <libernt/hvdevice.h>

/* TODO: WinHvEmulation.dll (WHvEmulatorCreateEmulator and the rest) is not provided; a VMM needs its own instruction emulator */

static
HRESULT
HvpResult(
    _In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_SUCCESS:
            return S_OK;
        case STATUS_INVALID_PARAMETER:
            return E_INVALIDARG;
        case STATUS_ACCESS_DENIED:
            return E_ACCESSDENIED;
        case STATUS_INSUFFICIENT_RESOURCES:
            return E_OUTOFMEMORY;
        case STATUS_NOT_SUPPORTED:
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        case STATUS_BUFFER_OVERFLOW:
        case STATUS_BUFFER_TOO_SMALL:
            return WHV_E_INSUFFICIENT_BUFFER;
        case STATUS_HV_FEATURE_UNAVAILABLE:
            return WHV_E_UNSUPPORTED_HYPERVISOR_CONFIG;
        case STATUS_OBJECT_NAME_COLLISION:
            return WHV_E_VP_ALREADY_EXISTS;
        case STATUS_DEVICE_BUSY:
        case STATUS_HV_INVALID_VP_STATE:
            return WHV_E_INVALID_VP_STATE;
        default:
            return HRESULT_FROM_NT(Status);
    }
}

static
NTSTATUS
HvpOpen(
    _Out_ PHANDLE Handle)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(HV_DEVICE_NAME);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;

    /* Not synchronous: virtual processors run at the same time through one handle */
    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    return NtOpenFile(Handle, GENERIC_READ | GENERIC_WRITE, &Attributes, &IoStatus, 0, 0);
}

static
NTSTATUS
HvpCall(
    _In_ HANDLE Handle,
    _In_ ULONG Code,
    _In_opt_ const VOID *Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG Written)
{
    IO_STATUS_BLOCK IoStatus = { { 0 } };
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(Handle,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &IoStatus,
                                   Code,
                                   (PVOID)Input,
                                   InputLength,
                                   Output,
                                   OutputLength);
    if (Written != NULL)
        *Written = (ULONG)IoStatus.Information;
    return Status;
}

static
NTSTATUS
HvpCallVp(
    _In_ HANDLE Handle,
    _In_ ULONG Code,
    _In_ UINT32 Index)
{
    return HvpCall(Handle, Code, &Index, sizeof(Index), NULL, 0, NULL);
}

/*
 * A write of a general register or RIP cannot fail on a processor that exists and is not running,
 * so it waits in the process and goes to the kernel with the next run, or before any request that
 * reads or replaces the processor's state.
 */
#define HV_DEFERRED_REGISTERS (WHvX64RegisterRip + 1)
#define HV_DEFERRED_VPS 64

C_ASSERT(WHvX64RegisterRax == 0);
C_ASSERT(WHvX64RegisterR15 == 15);
C_ASSERT(WHvX64RegisterRip == 16);
C_ASSERT(HV_DEFERRED_REGISTERS <= sizeof(ULONG) * 8);

typedef struct _HV_VP_WRITES
{
    WHV_PARTITION_HANDLE Partition;
    UINT32 Index;
    BOOLEAN Running;
    BOOLEAN Forgotten;
    ULONG Pending;
    WHV_REGISTER_VALUE Values[HV_DEFERRED_REGISTERS];
} HV_VP_WRITES, *PHV_VP_WRITES;

static SRWLOCK HvpWritesLock = SRWLOCK_INIT;
static HV_VP_WRITES HvpWrites[HV_DEFERRED_VPS];

static
PHV_VP_WRITES
HvpFindWrites(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ UINT32 Index)
{
    ULONG Slot;

    for (Slot = 0; Slot < HV_DEFERRED_VPS; Slot++)
    {
        if (HvpWrites[Slot].Partition == Partition && HvpWrites[Slot].Index == Index && !HvpWrites[Slot].Forgotten)
            return &HvpWrites[Slot];
    }
    return NULL;
}

/* The processor's entry, made at its first run; without a free entry its writes go to the kernel at once */
static
PHV_VP_WRITES
HvpTrackWrites(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ UINT32 Index)
{
    PHV_VP_WRITES Writes = HvpFindWrites(Partition, Index);
    ULONG Slot;

    if (Writes != NULL)
        return Writes;
    for (Slot = 0; Slot < HV_DEFERRED_VPS; Slot++)
    {
        if (HvpWrites[Slot].Partition == NULL)
        {
            Writes = &HvpWrites[Slot];
            ASSERT(!Writes->Running && Writes->Pending == 0);
            Writes->Partition = Partition;
            Writes->Index = Index;
            Writes->Forgotten = FALSE;
            return Writes;
        }
    }
    return NULL;
}

static
VOID
HvpReleaseWrites(
    _Inout_ PHV_VP_WRITES Writes)
{
    ASSERT(Writes->Partition != NULL);

    if (Writes->Running)
    {
        Writes->Forgotten = TRUE;
        return;
    }
    RtlZeroMemory(Writes, sizeof(*Writes));
}

static
UINT32
HvpTakeWrites(
    _Inout_ PHV_VP_WRITES Writes,
    _Out_writes_(HV_DEFERRED_REGISTERS) WHV_REGISTER_NAME *Names,
    _Out_writes_(HV_DEFERRED_REGISTERS) WHV_REGISTER_VALUE *Values)
{
    UINT32 Count = 0;
    ULONG Slot;

    for (Slot = 0; Slot < HV_DEFERRED_REGISTERS; Slot++)
    {
        if (Writes->Pending & (1UL << Slot))
        {
            Names[Count] = (WHV_REGISTER_NAME)Slot;
            Values[Count] = Writes->Values[Slot];
            Count++;
        }
    }
    Writes->Pending = 0;
    return Count;
}

/* Sends the writes that wait for the processor; the lock stays held so that no run can overtake them */
static
NTSTATUS
HvpSendWritesLocked(
    _Inout_ PHV_VP_WRITES Writes)
{
    WHV_REGISTER_NAME Names[HV_DEFERRED_REGISTERS];
    WHV_REGISTER_VALUE Values[HV_DEFERRED_REGISTERS];
    HV_REGISTER_REQUEST Request = { .Index = Writes->Index };

    ASSERT(!Writes->Running || Writes->Pending == 0);

    Request.Count = HvpTakeWrites(Writes, Names, Values);
    if (Request.Count == 0)
        return STATUS_SUCCESS;
    Request.Names = (ULONG_PTR)Names;
    Request.Values = (ULONG_PTR)Values;
    return HvpCall(Writes->Partition, IOCTL_HV_SET_REGISTERS, &Request, sizeof(Request), NULL, 0, NULL);
}

static
NTSTATUS
HvpFlushWrites(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ UINT32 Index)
{
    PHV_VP_WRITES Writes;
    NTSTATUS Status = STATUS_SUCCESS;

    AcquireSRWLockExclusive(&HvpWritesLock);
    Writes = HvpFindWrites(Partition, Index);
    if (Writes != NULL)
        Status = HvpSendWritesLocked(Writes);
    ReleaseSRWLockExclusive(&HvpWritesLock);
    return Status;
}

static
NTSTATUS
HvpFlushPartitionWrites(
    _In_ WHV_PARTITION_HANDLE Partition)
{
    NTSTATUS Status = STATUS_SUCCESS;
    NTSTATUS SlotStatus;
    ULONG Slot;

    AcquireSRWLockExclusive(&HvpWritesLock);
    for (Slot = 0; Slot < HV_DEFERRED_VPS; Slot++)
    {
        if (HvpWrites[Slot].Partition == Partition && !HvpWrites[Slot].Forgotten)
        {
            SlotStatus = HvpSendWritesLocked(&HvpWrites[Slot]);
            if (NT_SUCCESS(Status))
                Status = SlotStatus;
        }
    }
    ReleaseSRWLockExclusive(&HvpWritesLock);
    return Status;
}

static
VOID
HvpForgetWrites(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ BOOLEAN AllProcessors,
    _In_ UINT32 Index)
{
    ULONG Slot;

    AcquireSRWLockExclusive(&HvpWritesLock);
    for (Slot = 0; Slot < HV_DEFERRED_VPS; Slot++)
    {
        if (HvpWrites[Slot].Partition == Partition && !HvpWrites[Slot].Forgotten &&
            (AllProcessors || HvpWrites[Slot].Index == Index))
        {
            HvpReleaseWrites(&HvpWrites[Slot]);
        }
    }
    ReleaseSRWLockExclusive(&HvpWritesLock);
}

static
BOOLEAN
HvpDeferWrites(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ UINT32 Index,
    _In_reads_(Count) const WHV_REGISTER_NAME *Names,
    _In_ UINT32 Count,
    _In_reads_(Count) const WHV_REGISTER_VALUE *Values)
{
    PHV_VP_WRITES Writes;
    BOOLEAN Deferred;
    UINT32 Register;

    if (Count == 0 || Names == NULL || Values == NULL)
        return FALSE;
    for (Register = 0; Register < Count; Register++)
    {
        if ((UINT32)Names[Register] >= HV_DEFERRED_REGISTERS)
            return FALSE;
    }

    AcquireSRWLockExclusive(&HvpWritesLock);
    Writes = HvpFindWrites(Partition, Index);
    Deferred = Writes != NULL && !Writes->Running;
    if (Deferred)
    {
        for (Register = 0; Register < Count; Register++)
        {
            Writes->Values[Names[Register]] = Values[Register];
            Writes->Pending |= 1UL << Names[Register];
        }
    }
    ReleaseSRWLockExclusive(&HvpWritesLock);
    return Deferred;
}

HRESULT
WINAPI
WHvGetCapability(
    WHV_CAPABILITY_CODE CapabilityCode,
    VOID *CapabilityBuffer,
    UINT32 CapabilityBufferSizeInBytes,
    UINT32 *WrittenSizeInBytes)
{
    HV_ITEM Item = { .Code = CapabilityCode };
    ULONG Written = 0;
    NTSTATUS Status;
    HANDLE Handle;

    if (CapabilityBuffer == NULL)
        return E_POINTER;
    Status = HvpOpen(&Handle);
    if (!NT_SUCCESS(Status))
    {
        /* A kernel without a hypervisor still answers whether there is one */
        if (CapabilityCode != WHvCapabilityCodeHypervisorPresent || CapabilityBufferSizeInBytes < sizeof(BOOL))
            return HvpResult(Status);
        *(BOOL *)CapabilityBuffer = FALSE;
        if (WrittenSizeInBytes != NULL)
            *WrittenSizeInBytes = sizeof(BOOL);
        return S_OK;
    }
    Status = HvpCall(Handle,
                     IOCTL_HV_GET_CAPABILITY,
                     &Item,
                     sizeof(Item),
                     CapabilityBuffer,
                     CapabilityBufferSizeInBytes,
                     &Written);
    NtClose(Handle);
    if (WrittenSizeInBytes != NULL)
        *WrittenSizeInBytes = Written;
    return Status == STATUS_NOT_IMPLEMENTED ? WHV_E_UNKNOWN_CAPABILITY : HvpResult(Status);
}

HRESULT
WINAPI
WHvCreatePartition(
    WHV_PARTITION_HANDLE *Partition)
{
    HANDLE Handle;
    NTSTATUS Status;

    if (Partition == NULL)
        return E_POINTER;
    Status = HvpOpen(&Handle);
    if (NT_SUCCESS(Status))
        *Partition = Handle;
    return HvpResult(Status);
}

HRESULT
WINAPI
WHvSetupPartition(
    WHV_PARTITION_HANDLE Partition)
{
    NTSTATUS Status = HvpCall(Partition, IOCTL_HV_SETUP, NULL, 0, NULL, 0, NULL);

    return Status == STATUS_INVALID_DEVICE_STATE ? WHV_E_INVALID_PARTITION_CONFIG : HvpResult(Status);
}

HRESULT
WINAPI
WHvResetPartition(
    WHV_PARTITION_HANDLE Partition)
{
    NTSTATUS Status = HvpFlushPartitionWrites(Partition);

    if (!NT_SUCCESS(Status))
        return HvpResult(Status);
    return HvpResult(HvpCall(Partition, IOCTL_HV_RESET, NULL, 0, NULL, 0, NULL));
}

/* TODO: partition migration (WHvStartPartitionMigration, WHvAcceptPartitionMigration, WHvCompletePartitionMigration, WHvCancelPartitionMigration) */
/* TODO: notification ports, triggers and doorbell events (WHvCreateNotificationPort, WHvCreateTrigger, WHvRegisterPartitionDoorbellEvent) */
/* TODO: WHvGetPartitionCounters and WHvGetVirtualProcessorCounters */
HRESULT
WINAPI
WHvDeletePartition(
    WHV_PARTITION_HANDLE Partition)
{
    HvpForgetWrites(Partition, TRUE, 0);
    return HvpResult(NtClose(Partition));
}

HRESULT
WINAPI
WHvGetPartitionProperty(
    WHV_PARTITION_HANDLE Partition,
    WHV_PARTITION_PROPERTY_CODE PropertyCode,
    VOID *PropertyBuffer,
    UINT32 PropertyBufferSizeInBytes,
    UINT32 *WrittenSizeInBytes)
{
    HV_ITEM Item = { .Code = PropertyCode };
    ULONG Written = 0;
    NTSTATUS Status;

    Status = HvpCall(Partition,
                     IOCTL_HV_GET_PROPERTY,
                     &Item,
                     sizeof(Item),
                     PropertyBuffer,
                     PropertyBufferSizeInBytes,
                     &Written);
    if (WrittenSizeInBytes != NULL)
        *WrittenSizeInBytes = Written;
    return Status == STATUS_NOT_IMPLEMENTED ? WHV_E_UNKNOWN_PROPERTY : HvpResult(Status);
}

HRESULT
WINAPI
WHvSetPartitionProperty(
    WHV_PARTITION_HANDLE Partition,
    WHV_PARTITION_PROPERTY_CODE PropertyCode,
    const VOID *PropertyBuffer,
    UINT32 PropertyBufferSizeInBytes)
{
    HV_ITEM Item = { .Code = PropertyCode, .Buffer = (ULONG_PTR)PropertyBuffer, .Length = PropertyBufferSizeInBytes };
    NTSTATUS Status;

    Status = HvpCall(Partition, IOCTL_HV_SET_PROPERTY, &Item, sizeof(Item), NULL, 0, NULL);
    if (Status == STATUS_NOT_IMPLEMENTED)
        return WHV_E_UNKNOWN_PROPERTY;
    return Status == STATUS_INVALID_DEVICE_STATE ? WHV_E_INVALID_PARTITION_CONFIG : HvpResult(Status);
}

HRESULT
WINAPI
WHvSuspendPartitionTime(
    WHV_PARTITION_HANDLE Partition)
{
    return HvpResult(HvpCall(Partition, IOCTL_HV_SUSPEND_TIME, NULL, 0, NULL, 0, NULL));
}

HRESULT
WINAPI
WHvResumePartitionTime(
    WHV_PARTITION_HANDLE Partition)
{
    return HvpResult(HvpCall(Partition, IOCTL_HV_RESUME_TIME, NULL, 0, NULL, 0, NULL));
}

/* TODO: WHvMapGpaRange2, WHvReadGpaRange, WHvWriteGpaRange, WHvAdviseGpaRange and WHvQueryGpaRangeDirtyBitmap */
HRESULT
WINAPI
WHvMapGpaRange(
    WHV_PARTITION_HANDLE Partition,
    VOID *SourceAddress,
    WHV_GUEST_PHYSICAL_ADDRESS GuestAddress,
    UINT64 SizeInBytes,
    WHV_MAP_GPA_RANGE_FLAGS Flags)
{
    HV_GPA_REQUEST Request =
    {
        .Address = (ULONG_PTR)SourceAddress,
        .Gpa = GuestAddress,
        .Size = SizeInBytes,
        .Flags = Flags
    };

    return HvpResult(HvpCall(Partition, IOCTL_HV_MAP_GPA, &Request, sizeof(Request), NULL, 0, NULL));
}

HRESULT
WINAPI
WHvUnmapGpaRange(
    WHV_PARTITION_HANDLE Partition,
    WHV_GUEST_PHYSICAL_ADDRESS GuestAddress,
    UINT64 SizeInBytes)
{
    HV_GPA_REQUEST Request = { .Gpa = GuestAddress, .Size = SizeInBytes };

    return HvpResult(HvpCall(Partition, IOCTL_HV_UNMAP_GPA, &Request, sizeof(Request), NULL, 0, NULL));
}

HRESULT
WINAPI
WHvTranslateGva(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    WHV_GUEST_VIRTUAL_ADDRESS Gva,
    WHV_TRANSLATE_GVA_FLAGS TranslateFlags,
    WHV_TRANSLATE_GVA_RESULT *TranslationResult,
    WHV_GUEST_PHYSICAL_ADDRESS *Gpa)
{
    HV_TRANSLATE_REQUEST Request = { .Index = VpIndex, .Flags = TranslateFlags, .Gva = Gva };
    HV_TRANSLATE_RESULT Result;
    NTSTATUS Status;

    if (TranslationResult == NULL || Gpa == NULL)
        return E_POINTER;
    Status = HvpFlushWrites(Partition, VpIndex);
    if (!NT_SUCCESS(Status))
        return HvpResult(Status);
    Status = HvpCall(Partition, IOCTL_HV_TRANSLATE_GVA, &Request, sizeof(Request), &Result, sizeof(Result), NULL);
    if (NT_SUCCESS(Status))
    {
        ZeroMemory(TranslationResult, sizeof(*TranslationResult));
        TranslationResult->ResultCode = Result.ResultCode;
        *Gpa = Result.Gpa;
    }
    return HvpResult(Status);
}

/* TODO: WHvCreateVirtualProcessor2 */
HRESULT
WINAPI
WHvCreateVirtualProcessor(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    UINT32 Flags)
{
    if (Flags != 0)
        return E_INVALIDARG;
    return HvpResult(HvpCallVp(Partition, IOCTL_HV_CREATE_VP, VpIndex));
}

HRESULT
WINAPI
WHvDeleteVirtualProcessor(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex)
{
    NTSTATUS Status = HvpCallVp(Partition, IOCTL_HV_DELETE_VP, VpIndex);

    if (NT_SUCCESS(Status))
        HvpForgetWrites(Partition, FALSE, VpIndex);
    return HvpResult(Status);
}

HRESULT
WINAPI
WHvRunVirtualProcessor(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    VOID *ExitContext,
    UINT32 ExitContextSizeInBytes)
{
    WHV_REGISTER_NAME Names[HV_DEFERRED_REGISTERS];
    WHV_REGISTER_VALUE Values[HV_DEFERRED_REGISTERS];
    HV_REGISTER_REQUEST Request = { .Index = VpIndex, .Names = (ULONG_PTR)Names, .Values = (ULONG_PTR)Values };
    PHV_VP_WRITES Writes;
    BOOLEAN Claimed = FALSE;
    NTSTATUS Status;
    UINT32 Register;

    AcquireSRWLockExclusive(&HvpWritesLock);
    Writes = HvpTrackWrites(Partition, VpIndex);
    if (Writes != NULL && !Writes->Running)
    {
        Writes->Running = TRUE;
        Claimed = TRUE;
        Request.Count = HvpTakeWrites(Writes, Names, Values);
    }
    ReleaseSRWLockExclusive(&HvpWritesLock);

    /* The waiting writes ride on the run, which applies them before the processor starts */
    if (Request.Count != 0)
        Status = HvpCall(Partition, IOCTL_HV_RUN_VP, &Request, sizeof(Request), ExitContext, ExitContextSizeInBytes, NULL);
    else
        Status = HvpCall(Partition, IOCTL_HV_RUN_VP, &VpIndex, sizeof(VpIndex), ExitContext, ExitContextSizeInBytes, NULL);

    if (Claimed)
    {
        AcquireSRWLockExclusive(&HvpWritesLock);
        ASSERT(Writes->Running);
        Writes->Running = FALSE;
        if (Writes->Forgotten)
        {
            HvpReleaseWrites(Writes);
        }
        else if (Status == STATUS_INVALID_PARAMETER)
        {
            /* No such processor */
            HvpReleaseWrites(Writes);
        }
        else if (Status == STATUS_DEVICE_BUSY)
        {
            /* The processor was not claimed, so nothing was applied; the writes wait again unless written since */
            for (Register = 0; Register < Request.Count; Register++)
            {
                if (!(Writes->Pending & (1UL << Names[Register])))
                {
                    Writes->Values[Names[Register]] = Values[Register];
                    Writes->Pending |= 1UL << Names[Register];
                }
            }
        }
        ReleaseSRWLockExclusive(&HvpWritesLock);
    }
    return HvpResult(Status);
}

HRESULT
WINAPI
WHvCancelRunVirtualProcessor(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    UINT32 Flags)
{
    if (Flags != 0)
        return E_INVALIDARG;
    return HvpResult(HvpCallVp(Partition, IOCTL_HV_CANCEL_VP, VpIndex));
}

static
HRESULT
HvpRegisters(
    _In_ HANDLE Partition,
    _In_ ULONG Code,
    _In_ UINT32 VpIndex,
    _In_ const WHV_REGISTER_NAME *Names,
    _In_ UINT32 Count,
    _In_ const WHV_REGISTER_VALUE *Values)
{
    HV_REGISTER_REQUEST Request =
    {
        .Index = VpIndex,
        .Count = Count,
        .Names = (ULONG_PTR)Names,
        .Values = (ULONG_PTR)Values
    };
    NTSTATUS Status = HvpCall(Partition, Code, &Request, sizeof(Request), NULL, 0, NULL);

    return Status == STATUS_NOT_SUPPORTED ? WHV_E_INVALID_VP_REGISTER_NAME : HvpResult(Status);
}

HRESULT
WINAPI
WHvGetVirtualProcessorRegisters(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    const WHV_REGISTER_NAME *RegisterNames,
    UINT32 RegisterCount,
    WHV_REGISTER_VALUE *RegisterValues)
{
    NTSTATUS Status = HvpFlushWrites(Partition, VpIndex);

    if (!NT_SUCCESS(Status))
        return HvpResult(Status);
    return HvpRegisters(Partition, IOCTL_HV_GET_REGISTERS, VpIndex, RegisterNames, RegisterCount, RegisterValues);
}

HRESULT
WINAPI
WHvSetVirtualProcessorRegisters(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    const WHV_REGISTER_NAME *RegisterNames,
    UINT32 RegisterCount,
    const WHV_REGISTER_VALUE *RegisterValues)
{
    NTSTATUS Status;

    if (HvpDeferWrites(Partition, VpIndex, RegisterNames, RegisterCount, RegisterValues))
        return S_OK;
    Status = HvpFlushWrites(Partition, VpIndex);
    if (!NT_SUCCESS(Status))
        return HvpResult(Status);
    return HvpRegisters(Partition, IOCTL_HV_SET_REGISTERS, VpIndex, RegisterNames, RegisterCount, RegisterValues);
}

/* TODO: WHvGetInterruptTargetVpSet, and SynIC messages and events (WHvPostVirtualProcessorSynicMessage, WHvSignalVirtualProcessorSynicEvent) */
HRESULT
WINAPI
WHvRequestInterrupt(
    WHV_PARTITION_HANDLE Partition,
    const WHV_INTERRUPT_CONTROL *Interrupt,
    UINT32 InterruptControlSize)
{
    if (InterruptControlSize < sizeof(*Interrupt))
        return E_INVALIDARG;
    return HvpResult(HvpCall(Partition, IOCTL_HV_REQUEST_INTERRUPT, Interrupt, sizeof(*Interrupt), NULL, 0, NULL));
}

HRESULT
WINAPI
WHvGetVirtualProcessorState(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    WHV_VIRTUAL_PROCESSOR_STATE_TYPE StateType,
    VOID *Buffer,
    UINT32 BufferSizeInBytes,
    UINT32 *BytesWritten)
{
    HV_ITEM Item = { .Code = StateType, .Index = VpIndex };
    ULONG Written = 0;
    NTSTATUS Status;

    Status = HvpFlushWrites(Partition, VpIndex);
    if (!NT_SUCCESS(Status))
        return HvpResult(Status);
    Status = HvpCall(Partition, IOCTL_HV_GET_STATE, &Item, sizeof(Item), Buffer, BufferSizeInBytes, &Written);
    if (BytesWritten != NULL)
        *BytesWritten = Written;
    return HvpResult(Status);
}

HRESULT
WINAPI
WHvSetVirtualProcessorState(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    WHV_VIRTUAL_PROCESSOR_STATE_TYPE StateType,
    const VOID *Buffer,
    UINT32 BufferSizeInBytes)
{
    HV_ITEM Item =
    {
        .Code = StateType,
        .Index = VpIndex,
        .Buffer = (ULONG_PTR)Buffer,
        .Length = BufferSizeInBytes
    };
    NTSTATUS Status = HvpFlushWrites(Partition, VpIndex);

    if (!NT_SUCCESS(Status))
        return HvpResult(Status);
    return HvpResult(HvpCall(Partition, IOCTL_HV_SET_STATE, &Item, sizeof(Item), NULL, 0, NULL));
}

/* TODO: WHvGetVirtualProcessorInterruptControllerState and WHvSetVirtualProcessorInterruptControllerState (the first layout) */
HRESULT
WINAPI
WHvGetVirtualProcessorInterruptControllerState2(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    VOID *State,
    UINT32 StateSize,
    UINT32 *WrittenSize)
{
    return WHvGetVirtualProcessorState(Partition,
                                       VpIndex,
                                       WHvVirtualProcessorStateTypeInterruptControllerState2,
                                       State,
                                       StateSize,
                                       WrittenSize);
}

HRESULT
WINAPI
WHvSetVirtualProcessorInterruptControllerState2(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    const VOID *State,
    UINT32 StateSize)
{
    return WHvSetVirtualProcessorState(Partition,
                                       VpIndex,
                                       WHvVirtualProcessorStateTypeInterruptControllerState2,
                                       State,
                                       StateSize);
}

HRESULT
WINAPI
WHvGetVirtualProcessorXsaveState(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    VOID *Buffer,
    UINT32 BufferSizeInBytes,
    UINT32 *BytesWritten)
{
    return WHvGetVirtualProcessorState(Partition,
                                       VpIndex,
                                       WHvVirtualProcessorStateTypeXsaveState,
                                       Buffer,
                                       BufferSizeInBytes,
                                       BytesWritten);
}

HRESULT
WINAPI
WHvSetVirtualProcessorXsaveState(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    const VOID *Buffer,
    UINT32 BufferSizeInBytes)
{
    return WHvSetVirtualProcessorState(Partition,
                                       VpIndex,
                                       WHvVirtualProcessorStateTypeXsaveState,
                                       Buffer,
                                       BufferSizeInBytes);
}

HRESULT
WINAPI
WHvGetVirtualProcessorCpuidOutput(
    WHV_PARTITION_HANDLE Partition,
    UINT32 VpIndex,
    UINT32 Eax,
    UINT32 Ecx,
    WHV_CPUID_OUTPUT *CpuidOutput)
{
    HV_CPUID_REQUEST Request = { .Index = VpIndex, .Function = Eax, .SubFunction = Ecx };

    if (CpuidOutput == NULL)
        return E_POINTER;
    return HvpResult(HvpCall(Partition,
                             IOCTL_HV_GET_CPUID,
                             &Request,
                             sizeof(Request),
                             CpuidOutput,
                             sizeof(*CpuidOutput),
                             NULL));
}

/* The mappings of a device's memory, which stay valid until the caller asks for their removal */
typedef struct _HV_MMIO_LIST
{
    struct _HV_MMIO_LIST *Next;
    WHV_PARTITION_HANDLE Partition;
    UINT64 DeviceId;
    WHV_VPCI_MMIO_MAPPING Mappings[HV_PCI_REQUEST_VIEWS];
} HV_MMIO_LIST, *PHV_MMIO_LIST;

static SRWLOCK HvpMmioLock = SRWLOCK_INIT;
static PHV_MMIO_LIST HvpMmioLists;

static
HRESULT
HvpPciCall(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ ULONG Code,
    _In_ UINT64 DeviceId,
    _Inout_ PHV_PCI_REQUEST Request)
{
    NTSTATUS Status;

    Request->DeviceId = DeviceId;
    Status = HvpCall(Partition, Code, Request, sizeof(*Request), Request, sizeof(*Request), NULL);
    return Status == STATUS_DEVICE_BUSY ? HRESULT_FROM_WIN32(ERROR_BUSY) : HvpResult(Status);
}

static
VOID
HvpForgetMmio(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ UINT64 DeviceId)
{
    PHV_MMIO_LIST *Link, List;

    AcquireSRWLockExclusive(&HvpMmioLock);
    for (Link = &HvpMmioLists; (List = *Link) != NULL; Link = &List->Next)
    {
        if (List->Partition == Partition && List->DeviceId == DeviceId)
        {
            *Link = List->Next;
            HeapFree(GetProcessHeap(), 0, List);
            break;
        }
    }
    ReleaseSRWLockExclusive(&HvpMmioLock);
}

/* TODO: functions that a physical function creates (SR-IOV); the descriptor names a whole device here */
/* TODO: WHvSetVpciDevicePowerState, WHvGetVpciDeviceNotification and WHvGetVpciDeviceInterruptTarget */
HRESULT
WINAPI
WHvAllocateVpciResource(
    const GUID *ProviderId,
    WHV_ALLOCATE_VPCI_RESOURCE_FLAGS Flags,
    const VOID *ResourceDescriptor,
    UINT32 ResourceDescriptorSizeInBytes,
    HANDLE *VpciResource)
{
    static const WCHAR Suffix[] = L"#{6c7ab8d9-2f5e-4b0c-9a53-1ed0847b3c61}";
    const WHV_SRIOV_RESOURCE_DESCRIPTOR *Descriptor = ResourceDescriptor;
    WCHAR Path[4 + WHV_MAX_DEVICE_ID_SIZE_IN_CHARS + RTL_NUMBER_OF(Suffix)] = L"\\\\?\\";
    UINT32 Length;
    HANDLE Handle;

    if (VpciResource == NULL)
        return E_POINTER;
    *VpciResource = NULL;
    if (ProviderId != NULL)
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (Descriptor == NULL || ResourceDescriptorSizeInBytes != sizeof(*Descriptor))
        return E_INVALIDARG;
    if (Flags != WHvAllocateVpciResourceFlagNone || Descriptor->VirtualFunctionIndex != 0)
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);

    for (Length = 0; Length < WHV_MAX_DEVICE_ID_SIZE_IN_CHARS && Descriptor->PnpInstanceId[Length] != 0; Length++)
        Path[4 + Length] = Descriptor->PnpInstanceId[Length] == L'\\' ? L'#' : Descriptor->PnpInstanceId[Length];
    if (Length == 0 || Length == WHV_MAX_DEVICE_ID_SIZE_IN_CHARS)
        return E_INVALIDARG;
    CopyMemory(&Path[4 + Length], Suffix, sizeof(Suffix));

    Handle = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());
    *VpciResource = Handle;
    return S_OK;
}

/* TODO: the notification event, and interrupts by their logical number */
HRESULT
WINAPI
WHvCreateVpciDevice(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    HANDLE VpciResource,
    WHV_CREATE_VPCI_DEVICE_FLAGS Flags,
    HANDLE NotificationEventHandle)
{
    HV_PCI_REQUEST Request = { 0 };

    if (Flags != WHvCreateVpciDeviceFlagPhysicallyBacked)
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    Request.Create.Resource = (ULONG_PTR)VpciResource;
    Request.Create.Event = (ULONG_PTR)NotificationEventHandle;
    Request.Create.Flags = Flags;
    return HvpPciCall(Partition, IOCTL_HV_PCI_CREATE, LogicalDeviceId, &Request);
}

HRESULT
WINAPI
WHvDeleteVpciDevice(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId)
{
    HV_PCI_REQUEST Request = { 0 };

    HvpForgetMmio(Partition, LogicalDeviceId);
    return HvpPciCall(Partition, IOCTL_HV_PCI_DELETE, LogicalDeviceId, &Request);
}

HRESULT
WINAPI
WHvGetVpciDeviceProperty(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    WHV_VPCI_DEVICE_PROPERTY_CODE PropertyCode,
    VOID *PropertyBuffer,
    UINT32 PropertyBufferSizeInBytes,
    UINT32 *WrittenSizeInBytes)
{
    HV_PCI_REQUEST Request = { 0 };
    HRESULT Result;
    UINT32 Size;

    Request.Property.Code = PropertyCode;
    Result = HvpPciCall(Partition, IOCTL_HV_PCI_QUERY, LogicalDeviceId, &Request);
    if (FAILED(Result))
        return Result;
    Size = PropertyCode == WHvVpciDevicePropertyCodeHardwareIDs ? sizeof(WHV_VPCI_HARDWARE_IDS) : sizeof(WHV_VPCI_PROBED_BARS);
    if (WrittenSizeInBytes != NULL)
        *WrittenSizeInBytes = Size;
    if (PropertyBufferSizeInBytes < Size)
        return WHV_E_INSUFFICIENT_BUFFER;
    CopyMemory(PropertyBuffer, &Request.Property.Value, Size);
    return S_OK;
}

HRESULT
WINAPI
WHvMapVpciDeviceMmioRanges(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    UINT32 *MappingCount,
    WHV_VPCI_MMIO_MAPPING **Mappings)
{
    HV_PCI_REQUEST Request = { 0 };
    PHV_MMIO_LIST List;
    HRESULT Result;

    if (MappingCount == NULL || Mappings == NULL)
        return E_POINTER;
    *MappingCount = 0;
    *Mappings = NULL;
    List = HeapAlloc(GetProcessHeap(), 0, sizeof(*List));
    if (List == NULL)
        return E_OUTOFMEMORY;
    Result = HvpPciCall(Partition, IOCTL_HV_PCI_MAP_VIEWS, LogicalDeviceId, &Request);
    if (FAILED(Result))
    {
        HeapFree(GetProcessHeap(), 0, List);
        return Result;
    }
    HvpForgetMmio(Partition, LogicalDeviceId);
    List->Partition = Partition;
    List->DeviceId = LogicalDeviceId;
    CopyMemory(List->Mappings, Request.Views.Mapping, sizeof(List->Mappings));
    AcquireSRWLockExclusive(&HvpMmioLock);
    List->Next = HvpMmioLists;
    HvpMmioLists = List;
    ReleaseSRWLockExclusive(&HvpMmioLock);
    *MappingCount = Request.Views.Count;
    *Mappings = List->Mappings;
    return S_OK;
}

HRESULT
WINAPI
WHvUnmapVpciDeviceMmioRanges(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId)
{
    HV_PCI_REQUEST Request = { 0 };

    HvpForgetMmio(Partition, LogicalDeviceId);
    return HvpPciCall(Partition, IOCTL_HV_PCI_UNMAP_VIEWS, LogicalDeviceId, &Request);
}

static
HRESULT
HvpPciRegister(
    _In_ WHV_PARTITION_HANDLE Partition,
    _In_ UINT64 LogicalDeviceId,
    _In_ ULONG Code,
    _In_ const WHV_VPCI_DEVICE_REGISTER *Register,
    _Inout_ UINT64 *Data)
{
    HV_PCI_REQUEST Request = { 0 };
    HRESULT Result;

    Request.Register.Location = Register->Location;
    Request.Register.Length = Register->SizeInBytes;
    Request.Register.Offset = Register->OffsetInBytes;
    Request.Register.Data = *Data;
    Result = HvpPciCall(Partition, Code, LogicalDeviceId, &Request);
    *Data = Request.Register.Data;
    return Result;
}

HRESULT
WINAPI
WHvReadVpciDeviceRegister(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    const WHV_VPCI_DEVICE_REGISTER *Register,
    VOID *Data)
{
    UINT64 Value = 0;
    HRESULT Result;

    if (Register->SizeInBytes > sizeof(Value))
        return E_INVALIDARG;
    Result = HvpPciRegister(Partition, LogicalDeviceId, IOCTL_HV_PCI_READ, Register, &Value);
    if (SUCCEEDED(Result))
        CopyMemory(Data, &Value, Register->SizeInBytes);
    return Result;
}

HRESULT
WINAPI
WHvWriteVpciDeviceRegister(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    const WHV_VPCI_DEVICE_REGISTER *Register,
    const VOID *Data)
{
    UINT64 Value = 0;

    if (Register->SizeInBytes > sizeof(Value))
        return E_INVALIDARG;
    CopyMemory(&Value, Data, Register->SizeInBytes);
    return HvpPciRegister(Partition, LogicalDeviceId, IOCTL_HV_PCI_WRITE, Register, &Value);
}

static
HRESULT
HvpPciTarget(
    _In_ const WHV_VPCI_INTERRUPT_TARGET *Target,
    _Out_ PHV_PCI_REQUEST Request)
{
    UINT32 Index;

    if (Target == NULL || Target->ProcessorCount == 0)
        return E_INVALIDARG;
    Request->Interrupt.Vector = Target->Vector;
    Request->Interrupt.Flags = Target->Flags;
    for (Index = 0; Index < Target->ProcessorCount; Index++)
    {
        if (Target->Processors[Index] >= 64)
            return E_INVALIDARG;
        Request->Interrupt.Processors |= 1ULL << Target->Processors[Index];
    }
    return S_OK;
}

HRESULT
WINAPI
WHvMapVpciDeviceInterrupt(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    UINT32 Index,
    UINT32 MessageCount,
    const WHV_VPCI_INTERRUPT_TARGET *Target,
    UINT64 *MsiAddress,
    UINT32 *MsiData)
{
    HV_PCI_REQUEST Request = { 0 };
    HRESULT Result;

    Result = HvpPciTarget(Target, &Request);
    if (FAILED(Result))
        return Result;
    Request.Interrupt.Index = Index;
    Request.Interrupt.Count = MessageCount;
    Result = HvpPciCall(Partition, IOCTL_HV_PCI_MAP_INTERRUPT, LogicalDeviceId, &Request);
    if (FAILED(Result))
        return Result;
    if (MsiAddress != NULL)
        *MsiAddress = Request.Interrupt.Address;
    if (MsiData != NULL)
        *MsiData = Request.Interrupt.Data;
    return S_OK;
}

HRESULT
WINAPI
WHvUnmapVpciDeviceInterrupt(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    UINT32 Index)
{
    HV_PCI_REQUEST Request = { 0 };

    Request.Interrupt.Index = Index;
    return HvpPciCall(Partition, IOCTL_HV_PCI_UNMAP_INTERRUPT, LogicalDeviceId, &Request);
}

HRESULT
WINAPI
WHvRetargetVpciDeviceInterrupt(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    UINT64 MsiAddress,
    UINT32 MsiData,
    const WHV_VPCI_INTERRUPT_TARGET *Target)
{
    HV_PCI_REQUEST Request = { 0 };
    HRESULT Result;

    Result = HvpPciTarget(Target, &Request);
    if (FAILED(Result))
        return Result;
    Request.Interrupt.Address = MsiAddress;
    Request.Interrupt.Data = MsiData;
    return HvpPciCall(Partition, IOCTL_HV_PCI_RETARGET_INTERRUPT, LogicalDeviceId, &Request);
}

HRESULT
WINAPI
WHvRequestVpciDeviceInterrupt(
    WHV_PARTITION_HANDLE Partition,
    UINT64 LogicalDeviceId,
    UINT64 MsiAddress,
    UINT32 MsiData)
{
    HV_PCI_REQUEST Request = { 0 };

    Request.Interrupt.Address = MsiAddress;
    Request.Interrupt.Data = MsiData;
    return HvpPciCall(Partition, IOCTL_HV_PCI_RAISE_INTERRUPT, LogicalDeviceId, &Request);
}
