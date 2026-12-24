/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Partitions and the device user mode reaches the hypervisor through
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "hvrun.h"
#include <libernt/hvdevice.h>

#define TAG_PARTITION 'pPyH'
#define HV_MAXIMUM_REGISTERS 128

C_ASSERT(FIELD_OFFSET(HV_REGISTER_REQUEST, Index) == 0);

#define HV_MAXIMUM_CPUID 1024

typedef struct _HV_PARTITION
{
    struct vm Vm;
    EX_PUSH_LOCK Lock;
    BOOLEAN MemoryReady;
    BOOLEAN SetUp;
    ULONG LocalApicMode;
    ULONG RetiredCount;
} HV_PARTITION, *PHV_PARTITION;

/* Reads what the administrator set; a missing value counts as 0 */
ULONG
HvpReadSetting(
    PCWSTR Name)
{
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Hypervisor");
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING ValueName;
    ULONG Length, Value = 0;
    NTSTATUS Status;
    HANDLE Key;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return 0;
    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Information, sizeof(Buffer), &Length);
    if (NT_SUCCESS(Status) && Information->Type == REG_DWORD && Information->DataLength == sizeof(ULONG))
        Value = *(ULONG UNALIGNED *)Information->Data;
    ZwClose(Key);
    return Value;
}

static
VOID
HvpFillProcessorFeatures(
    _Out_ WHV_PROCESSOR_FEATURES *Features)
{
    uint32_t Regs[4];

    RtlZeroMemory(Features, sizeof(*Features));
    Features->Sse3Support = (cpu_feature2 & CPUID2_SSE3) != 0;
    Features->Ssse3Support = (cpu_feature2 & CPUID2_SSSE3) != 0;
    Features->Sse4_1Support = (cpu_feature2 & CPUID2_SSE41) != 0;
    Features->Sse4_2Support = (cpu_feature2 & CPUID2_SSE42) != 0;
    Features->PopCntSupport = (cpu_feature2 & CPUID2_POPCNT) != 0;
    Features->Cmpxchg16bSupport = (cpu_feature2 & CPUID2_CX16) != 0;
    Features->PclmulqdqSupport = (cpu_feature2 & CPUID2_PCLMULQDQ) != 0;
    Features->PcidSupport = (cpu_feature2 & CPUID2_PCID) != 0;
    Features->Fma4Support = (amd_feature2 & AMDID2_FMA4) != 0;
    Features->F16CSupport = (cpu_feature2 & CPUID2_F16C) != 0;
    Features->RdRandSupport = (cpu_feature2 & CPUID2_RDRAND) != 0;
    Features->MovbeSupport = (cpu_feature2 & CPUID2_MOVBE) != 0;
    Features->AesSupport = (cpu_feature2 & CPUID2_AESNI) != 0;
    Features->LahfSahfSupport = (amd_feature2 & AMDID2_LAHF) != 0;
    Features->LzcntSupport = (amd_feature2 & AMDID2_ABM) != 0;
    Features->Page1GbSupport = (amd_feature & AMDID_PAGE1GB) != 0;
    Features->RdtscpSupport = (amd_feature & AMDID_RDTSCP) != 0;
    Features->RdWrFsGsSupport = (cpu_stdext_feature & CPUID_STDEXT_FSGSBASE) != 0;
    Features->SmepSupport = (cpu_stdext_feature & CPUID_STDEXT_SMEP) != 0;
    Features->SmapSupport = (cpu_stdext_feature & CPUID_STDEXT_SMAP) != 0;
    Features->EnhancedFastStringSupport = (cpu_stdext_feature & CPUID_STDEXT_ERMS) != 0;
    Features->Bmi1Support = (cpu_stdext_feature & CPUID_STDEXT_BMI1) != 0;
    Features->Bmi2Support = (cpu_stdext_feature & CPUID_STDEXT_BMI2) != 0;
    Features->InvpcidSupport = (cpu_stdext_feature & CPUID_STDEXT_INVPCID) != 0;
    Features->RdSeedSupport = (cpu_stdext_feature & CPUID_STDEXT_RDSEED) != 0;
    Features->AdxSupport = (cpu_stdext_feature & CPUID_STDEXT_ADX) != 0;
    Features->ShaSupport = (cpu_stdext_feature & CPUID_STDEXT_SHA) != 0;
    do_cpuid(1, Regs);
    Features->MmxExtSupport = (amd_feature & AMDID_EXT_MMX) != 0;
}

/* Fills in the data of a capability. Returns its size, or 0 for a code that does not exist here. */
static
ULONG
HvpQueryCapability(
    _In_ ULONG Code,
    _Out_ WHV_CAPABILITY *Capability)
{
    RtlZeroMemory(Capability, sizeof(*Capability));
    switch (Code)
    {
        case WHvCapabilityCodeHypervisorPresent:
            Capability->HypervisorPresent = HvpReadSetting(L"Enabled") != 0 && NT_SUCCESS(HvpStartEngine());
            return sizeof(Capability->HypervisorPresent);

        case WHvCapabilityCodeFeatures:
            Capability->Features.LocalApicEmulation = 1;
            Capability->Features.Xsave = 1;
            return sizeof(Capability->Features);

        case WHvCapabilityCodeExtendedVmExits:
            Capability->ExtendedVmExits.X64CpuidExit = 1;
            Capability->ExtendedVmExits.X64MsrExit = 1;
            Capability->ExtendedVmExits.ExceptionExit = 1;
            return sizeof(Capability->ExtendedVmExits);

        case WHvCapabilityCodeExceptionExitBitmap:
            Capability->ExceptionExitBitmap = MAXULONG;
            return sizeof(Capability->ExceptionExitBitmap);

        case WHvCapabilityCodeX64MsrExitBitmap:
            Capability->X64MsrExitBitmap.UnhandledMsrs = 1;
            Capability->X64MsrExitBitmap.ApicBaseMsrWrite = 1;
            return sizeof(Capability->X64MsrExitBitmap);

        case WHvCapabilityCodeProcessorVendor:
            Capability->ProcessorVendor = HvpCpuVendor == 1 ? WHvProcessorVendorIntel : WHvProcessorVendorAmd;
            return sizeof(Capability->ProcessorVendor);

        case WHvCapabilityCodeProcessorFeatures:
            HvpFillProcessorFeatures(&Capability->ProcessorFeatures);
            return sizeof(Capability->ProcessorFeatures);

        case WHvCapabilityCodeProcessorFeaturesBanks:
            Capability->ProcessorFeaturesBanks.BanksCount = WHV_PROCESSOR_FEATURES_BANKS_COUNT;
            HvpFillProcessorFeatures(&Capability->ProcessorFeaturesBanks.Bank0);
            return sizeof(Capability->ProcessorFeaturesBanks);

        case WHvCapabilityCodeProcessorClFlushSize:
            Capability->ProcessorClFlushSize = 6;
            return sizeof(Capability->ProcessorClFlushSize);

        case WHvCapabilityCodeProcessorXsaveFeatures:
            Capability->ProcessorXsaveFeatures.XsaveSupport = (cpu_feature2 & CPUID2_XSAVE) != 0;
            Capability->ProcessorXsaveFeatures.AvxSupport = (cpu_feature2 & CPUID2_AVX) != 0;
            Capability->ProcessorXsaveFeatures.Avx2Support = (cpu_stdext_feature & CPUID_STDEXT_AVX2) != 0;
            Capability->ProcessorXsaveFeatures.FmaSupport = (cpu_feature2 & CPUID2_FMA) != 0;
            return sizeof(Capability->ProcessorXsaveFeatures);

        case WHvCapabilityCodeProcessorClockFrequency:
            Capability->ProcessorClockFrequency = tsc_freq;
            return sizeof(Capability->ProcessorClockFrequency);

        case WHvCapabilityCodeInterruptClockFrequency:
            Capability->InterruptClockFrequency = HV_APIC_TIMER_FREQUENCY;
            return sizeof(Capability->InterruptClockFrequency);

        case WHvCapabilityCodeProcessorPerfmonFeatures:
            return sizeof(WHV_PROCESSOR_PERFMON_FEATURES);

        case WHvCapabilityCodeSyntheticProcessorFeaturesBanks:
            Capability->SyntheticProcessorFeaturesBanks.BanksCount = WHV_SYNTHETIC_PROCESSOR_FEATURES_BANKS_COUNT;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.HypervisorPresent = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.Hv1 = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.AccessVpRunTimeReg = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.AccessPartitionReferenceCounter = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.AccessHypercallRegs = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.AccessVpIndex = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.AccessPartitionReferenceTsc = 1;
            Capability->SyntheticProcessorFeaturesBanks.Bank0.AccessFrequencyRegs = 1;
            return sizeof(Capability->SyntheticProcessorFeaturesBanks);

        case WHvCapabilityCodePhysicalAddressWidth:
            Capability->PhysicalAddressWidth = 48;
            return sizeof(Capability->PhysicalAddressWidth);

        default:
            return 0;
    }
}

static
NTSTATUS
HvpCopyOut(
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size,
    _Out_ PULONG_PTR Written)
{
    NTSTATUS Status = STATUS_SUCCESS;

    /* A warning, because the I/O manager does not pass the size on with an error */
    *Written = Size;
    if (Length < Size)
        return STATUS_BUFFER_OVERFLOW;
    _SEH2_TRY
    {
        ProbeForWrite(Buffer, Size, 1);
        RtlCopyMemory(Buffer, Data, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
HvpCopyIn(
    _Out_writes_bytes_(Size) PVOID Data,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ ULONG Length,
    _In_ ULONG Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Length < Size)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)Buffer, Size, 1);
        RtlCopyMemory(Data, Buffer, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
HvpCaptureArray(
    _In_ ULONG64 Buffer,
    _In_ ULONG Length,
    _Out_ PVOID *Captured)
{
    NTSTATUS Status;
    PVOID Pool;

    *Captured = NULL;
    if (Length == 0)
        return STATUS_SUCCESS;
    Pool = ExAllocatePoolWithTag(NonPagedPoolNx, Length, TAG_PARTITION);
    if (Pool == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = HvpCopyIn(Pool, (PVOID)(ULONG_PTR)Buffer, Length, Length);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Pool, TAG_PARTITION);
        return Status;
    }
    *Captured = Pool;
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpSetCpuidResults(
    _In_ PHV_PARTITION Partition,
    _In_ const HV_ITEM *Item)
{
    ULONG Count = Item->Length / sizeof(WHV_X64_CPUID_RESULT), Index;
    const WHV_X64_CPUID_RESULT *Source;
    PHV_CPUID_RESULT Results = NULL;
    PVOID Captured;
    NTSTATUS Status;

    if (Item->Length % sizeof(WHV_X64_CPUID_RESULT) != 0 || Count > HV_MAXIMUM_CPUID)
        return STATUS_INVALID_PARAMETER;
    Status = HvpCaptureArray(Item->Buffer, Item->Length, &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Count != 0)
    {
        Results = ExAllocatePoolWithTag(NonPagedPoolNx, Count * sizeof(*Results), TAG_PARTITION);
        if (Results == NULL)
        {
            ExFreePoolWithTag(Captured, TAG_PARTITION);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Source = Captured;
        for (Index = 0; Index < Count; Index++)
        {
            Results[Index].Function = Source[Index].Function;
            Results[Index].Index = 0;
            Results[Index].Registers[0] = Source[Index].Eax;
            Results[Index].Registers[1] = Source[Index].Ebx;
            Results[Index].Registers[2] = Source[Index].Ecx;
            Results[Index].Registers[3] = Source[Index].Edx;
            RtlFillMemory(Results[Index].Mask, sizeof(Results[Index].Mask), 0xFF);
        }
        ExFreePoolWithTag(Captured, TAG_PARTITION);
    }
    if (Partition->Vm.CpuidResults != NULL)
        ExFreePoolWithTag(Partition->Vm.CpuidResults, TAG_PARTITION);
    Partition->Vm.CpuidResults = Results;
    Partition->Vm.CpuidResultCount = Count;
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpSetProperty(
    _In_ PHV_PARTITION Partition,
    _In_ const HV_ITEM *Item)
{
    struct vm *vm = &Partition->Vm;
    ULONG64 Value = 0;
    NTSTATUS Status;
    PVOID Captured;

    /* Only these two can change while the virtual machine runs */
    if (Partition->SetUp &&
        Item->Code != WHvPartitionPropertyCodeExtendedVmExits &&
        Item->Code != WHvPartitionPropertyCodeExceptionExitBitmap)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }

    if (Item->Code != WHvPartitionPropertyCodeCpuidExitList &&
        Item->Code != WHvPartitionPropertyCodeCpuidResultList &&
        Item->Code != WHvPartitionPropertyCodeCpuidResultList2)
    {
        Status = HvpCopyIn(&Value, (PVOID)(ULONG_PTR)Item->Buffer, Item->Length, min(Item->Length, sizeof(Value)));
        if (!NT_SUCCESS(Status))
            return Status;
        if (Item->Length < sizeof(ULONG))
            return STATUS_INVALID_PARAMETER;
    }

    switch (Item->Code)
    {
        case WHvPartitionPropertyCodeProcessorCount:
            if ((ULONG)Value == 0 || (ULONG)Value > HV_MAXIMUM_VPS)
                return STATUS_INVALID_PARAMETER;
            vm->ProcessorCount = (ULONG)Value;
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeExtendedVmExits:
            if (Value & ~7ULL)
                return STATUS_NOT_SUPPORTED;
            vm->ExtendedVmExits = Value;
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeExceptionExitBitmap:
            if (Value > MAXULONG)
                return STATUS_INVALID_PARAMETER;
            vm->ExceptionExitBitmap = Value & ~((1ULL << IDT_NMI) | (1ULL << IDT_MC));
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeX64MsrExitBitmap:
            if (Value & ~9ULL)
                return STATUS_NOT_SUPPORTED;
            vm->MsrExitBitmap = Value;
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeLocalApicEmulationMode:
            if ((ULONG)Value > WHvX64LocalApicEmulationModeX2Apic)
                return STATUS_INVALID_PARAMETER;
            Partition->LocalApicMode = (ULONG)Value;
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeCpuidExitList:
            if (Item->Length % sizeof(ULONG) != 0 || Item->Length / sizeof(ULONG) > HV_MAXIMUM_CPUID)
                return STATUS_INVALID_PARAMETER;
            Status = HvpCaptureArray(Item->Buffer, Item->Length, &Captured);
            if (!NT_SUCCESS(Status))
                return Status;
            if (vm->CpuidExits != NULL)
                ExFreePoolWithTag(vm->CpuidExits, TAG_PARTITION);
            vm->CpuidExits = Captured;
            vm->CpuidExitCount = Item->Length / sizeof(ULONG);
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeCpuidResultList:
            return HvpSetCpuidResults(Partition, Item);

        case WHvPartitionPropertyCodeSyntheticProcessorFeaturesBanks:
        {
            WHV_SYNTHETIC_PROCESSOR_FEATURES_BANKS Banks;

            Status = HvpCopyIn(&Banks, (PVOID)(ULONG_PTR)Item->Buffer, Item->Length, sizeof(Banks));
            if (!NT_SUCCESS(Status))
                return Status;
            /* TODO: the guest gets all the features there are, or none */
            vm->Enlightened = Banks.BanksCount != 0 && Banks.Bank0.HypervisorPresent && Banks.Bank0.Hv1;
            return STATUS_SUCCESS;
        }

        case WHvPartitionPropertyCodeSeparateSecurityDomain:
        case WHvPartitionPropertyCodeProcessorFeatures:
        case WHvPartitionPropertyCodeProcessorFeaturesBanks:
        case WHvPartitionPropertyCodeProcessorPerfmonFeatures:
        case WHvPartitionPropertyCodeProcessorXsaveFeatures:
        case WHvPartitionPropertyCodeProcessorClFlushSize:
            /* TODO: the features are accepted but do not restrict what the guest sees */
            return STATUS_SUCCESS;

        case WHvPartitionPropertyCodeNestedVirtualization:
            return (ULONG)Value == 0 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;

        default:
            return STATUS_NOT_IMPLEMENTED;
    }
}

static
NTSTATUS
HvpQueryProperty(
    _In_ PHV_PARTITION Partition,
    _In_ ULONG Code,
    _Out_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Written)
{
    struct vm *vm = &Partition->Vm;
    WHV_CAPABILITY Capability;
    ULONG Size;

    RtlZeroMemory(&Capability, sizeof(Capability));
    switch (Code)
    {
        case WHvPartitionPropertyCodeProcessorCount:
            return HvpCopyOut(Buffer, Length, &vm->ProcessorCount, sizeof(vm->ProcessorCount), Written);
        case WHvPartitionPropertyCodeExtendedVmExits:
            return HvpCopyOut(Buffer, Length, &vm->ExtendedVmExits, sizeof(vm->ExtendedVmExits), Written);
        case WHvPartitionPropertyCodeExceptionExitBitmap:
            return HvpCopyOut(Buffer, Length, &vm->ExceptionExitBitmap, sizeof(vm->ExceptionExitBitmap), Written);
        case WHvPartitionPropertyCodeX64MsrExitBitmap:
            return HvpCopyOut(Buffer, Length, &vm->MsrExitBitmap, sizeof(vm->MsrExitBitmap), Written);
        case WHvPartitionPropertyCodeLocalApicEmulationMode:
            return HvpCopyOut(Buffer, Length, &Partition->LocalApicMode, sizeof(Partition->LocalApicMode), Written);
        case WHvPartitionPropertyCodeProcessorXsaveFeatures:
            Size = HvpQueryCapability(WHvCapabilityCodeProcessorXsaveFeatures, &Capability);
            break;
        case WHvPartitionPropertyCodeProcessorFeatures:
            Size = HvpQueryCapability(WHvCapabilityCodeProcessorFeatures, &Capability);
            break;
        case WHvPartitionPropertyCodeProcessorFeaturesBanks:
            Size = HvpQueryCapability(WHvCapabilityCodeProcessorFeaturesBanks, &Capability);
            break;
        case WHvPartitionPropertyCodeProcessorClockFrequency:
            Size = HvpQueryCapability(WHvCapabilityCodeProcessorClockFrequency, &Capability);
            break;
        case WHvPartitionPropertyCodeInterruptClockFrequency:
            Size = HvpQueryCapability(WHvCapabilityCodeInterruptClockFrequency, &Capability);
            break;
        default:
            return STATUS_NOT_IMPLEMENTED;
    }
    return HvpCopyOut(Buffer, Length, &Capability, Size, Written);
}

static
NTSTATUS
HvpSetUpPartition(
    _In_ PHV_PARTITION Partition)
{
    NTSTATUS Status;

    if (Partition->SetUp || Partition->Vm.ProcessorCount == 0)
        return STATUS_INVALID_DEVICE_STATE;
    if (HvpReadSetting(L"Enabled") == 0)
        return STATUS_HV_FEATURE_UNAVAILABLE;
    Status = HvpStartEngine();
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Partition->MemoryReady)
    {
        Status = HvpInitializeGuestMemory(&Partition->Vm);
        if (!NT_SUCCESS(Status))
            return Status;
        Partition->MemoryReady = TRUE;
    }
    Partition->Vm.LocalApic = Partition->LocalApicMode != WHvX64LocalApicEmulationModeNone;
    HvpStartReferenceTime(&Partition->Vm);
    Status = HvpCreateVm(&Partition->Vm);
    if (NT_SUCCESS(Status))
        Partition->SetUp = TRUE;
    return Status;
}

static
VOID
HvpDestroyPartition(
    _In_ PHV_PARTITION Partition)
{
    struct vm *vm = &Partition->Vm;
    ULONG Index;

    HvpPciDeleteAll(vm);
    for (Index = 0; Index < HV_MAXIMUM_VPS; Index++)
    {
        if (vm->vcpu[Index] != NULL)
            HvpDeleteVp(vm, Index);
    }
    if (Partition->SetUp)
        HvpDestroyVm(vm);
    if (Partition->MemoryReady)
        HvpFreeGuestMemory(vm);
    if (vm->CpuidExits != NULL)
        ExFreePoolWithTag(vm->CpuidExits, TAG_PARTITION);
    if (vm->CpuidResults != NULL)
        ExFreePoolWithTag(vm->CpuidResults, TAG_PARTITION);
    ExFreePoolWithTag(Partition, TAG_PARTITION);
}

/* Virtual processors live as long as their partition, so no lock is needed once one was found */
static
struct vcpu *
HvpLookupVp(
    _In_ PHV_PARTITION Partition,
    _In_ ULONG Index)
{
    return Index < HV_MAXIMUM_VPS ? ReadPointerAcquire((PVOID *)&Partition->Vm.vcpu[Index]) : NULL;
}

static
NTSTATUS
HvpCaptureRegisterNames(
    _In_ const HV_REGISTER_REQUEST *Request,
    _Out_writes_(HV_MAXIMUM_REGISTERS) WHV_REGISTER_NAME *Names)
{
    if (Request->Count == 0 || Request->Count > HV_MAXIMUM_REGISTERS)
        return STATUS_INVALID_PARAMETER;
    return HvpCopyIn(Names,
                     (PVOID)(ULONG_PTR)Request->Names,
                     Request->Count * sizeof(Names[0]),
                     Request->Count * sizeof(Names[0]));
}

/* The caller has claimed the processor */
static
NTSTATUS
HvpTransferRegisters(
    _In_ struct vcpu *vcpu,
    _In_ const HV_REGISTER_REQUEST *Request,
    _In_reads_(Request->Count) const WHV_REGISTER_NAME *Names,
    _In_ BOOLEAN Set)
{
    WHV_REGISTER_VALUE Value;
    WHV_REGISTER_VALUE *Values = (WHV_REGISTER_VALUE *)(ULONG_PTR)Request->Values;
    ULONG_PTR Written;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    ASSERT(Request->Count != 0 && Request->Count <= HV_MAXIMUM_REGISTERS);

    for (Index = 0; NT_SUCCESS(Status) && Index < Request->Count; Index++)
    {
        if (Set)
        {
            Status = HvpCopyIn(&Value, &Values[Index], sizeof(Value), sizeof(Value));
            if (NT_SUCCESS(Status))
                Status = HvpSetRegister(vcpu, Names[Index], &Value);
        }
        else
        {
            Status = HvpGetRegister(vcpu, Names[Index], &Value);
            if (NT_SUCCESS(Status))
                Status = HvpCopyOut(&Values[Index], sizeof(Value), &Value, sizeof(Value), &Written);
        }
        if (!NT_SUCCESS(Status))
            DPRINT1("Hypervisor: register 0x%x cannot be %s, status 0x%08lx\n", Names[Index], Set ? "set" : "read", Status);
    }
    return Status;
}

static
NTSTATUS
HvpRegisterRequest(
    _In_ struct vcpu *vcpu,
    _In_ const HV_REGISTER_REQUEST *Request,
    _In_ BOOLEAN Set)
{
    WHV_REGISTER_NAME Names[HV_MAXIMUM_REGISTERS];
    NTSTATUS Status;

    Status = HvpCaptureRegisterNames(Request, Names);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!HvpClaimVp(vcpu))
        return STATUS_DEVICE_BUSY;
    Status = HvpTransferRegisters(vcpu, Request, Names, Set);
    HvpReleaseVp(vcpu);
    return Status;
}

/* Register writes that come with the run are applied first; a run that finds the processor busy applies none */
static
NTSTATUS
HvpRunRequest(
    _In_ struct vcpu *vcpu,
    _In_opt_ const HV_REGISTER_REQUEST *Writes,
    _Out_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Written)
{
    WHV_REGISTER_NAME Names[HV_MAXIMUM_REGISTERS];
    WHV_RUN_VP_EXIT_CONTEXT Exit;
    NTSTATUS Status;

    if (Writes != NULL)
    {
        Status = HvpCaptureRegisterNames(Writes, Names);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (!HvpClaimVp(vcpu))
        return STATUS_DEVICE_BUSY;
    Status = Writes != NULL ? HvpTransferRegisters(vcpu, Writes, Names, TRUE) : STATUS_SUCCESS;
    if (NT_SUCCESS(Status))
        Status = HvpRunVp(vcpu, &Exit);
    HvpReleaseVp(vcpu);
    if (!NT_SUCCESS(Status))
        return Status;
    return HvpCopyOut(Buffer, Length, &Exit, min(Length, sizeof(Exit)), Written);
}

static
NTSTATUS
HvpStateRequest(
    _In_ struct vcpu *vcpu,
    _In_ const HV_ITEM *Item,
    _In_ BOOLEAN Set,
    _Out_opt_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Written)
{
    ULONG Size = max(HvpXsaveSize(), PAGE_SIZE), Used = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID State;

    if (Set && (Item->Length == 0 || Item->Length > Size))
        return STATUS_INVALID_PARAMETER;
    State = ExAllocatePoolWithTag(NonPagedPoolNx, Size, TAG_PARTITION);
    if (State == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Set)
        Status = HvpCopyIn(State, (PVOID)(ULONG_PTR)Item->Buffer, Item->Length, Item->Length);
    if (NT_SUCCESS(Status))
        Status = HvpClaimVp(vcpu) ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
    if (NT_SUCCESS(Status))
    {
        if (Set)
            Status = HvpSetState2(vcpu, Item->Code, State, Item->Length);
        else
            Status = HvpGetState(vcpu, Item->Code, State, Size, &Used);
        HvpReleaseVp(vcpu);
    }
    if (NT_SUCCESS(Status) && !Set)
        Status = HvpCopyOut(Buffer, Length, State, Used, Written);
    ExFreePoolWithTag(State, TAG_PARTITION);
    return Status;
}

static
NTSTATUS
HvpPciRequest(
    _In_ PHV_PARTITION Partition,
    _In_ ULONG ControlCode,
    _In_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    HV_PCI_REQUEST Request;
    NTSTATUS Status;

    if (!Partition->SetUp)
        return STATUS_INVALID_DEVICE_STATE;
    Status = HvpCopyIn(&Request, Input, InputLength, sizeof(Request));
    if (NT_SUCCESS(Status))
        Status = HvpPciControl(&Partition->Vm, ControlCode, &Request);
    if (NT_SUCCESS(Status) && OutputLength != 0)
        Status = HvpCopyOut(Output, OutputLength, &Request, sizeof(Request), Information);
    return Status;
}

static
NTSTATUS
HvpControl(
    _In_ PHV_PARTITION Partition,
    _In_ ULONG ControlCode,
    _In_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    union
    {
        HV_ITEM Item;
        HV_GPA_REQUEST Gpa;
        HV_REGISTER_REQUEST Register;
        HV_TRANSLATE_REQUEST Translate;
        HV_CPUID_REQUEST Cpuid;
        WHV_INTERRUPT_CONTROL Interrupt;
        ULONG Index;
    } Request;
    WHV_CAPABILITY Capability;
    struct vcpu *vcpu;
    ULONG RequestSize, Size;
    NTSTATUS Status;

    PAGED_CODE();

    *Information = 0;
    if (ControlCode >= IOCTL_HV_PCI_CREATE && ControlCode <= IOCTL_HV_PCI_RAISE_INTERRUPT)
        return HvpPciRequest(Partition, ControlCode, Input, InputLength, Output, OutputLength, Information);

    switch (ControlCode)
    {
        case IOCTL_HV_GET_CAPABILITY:
        case IOCTL_HV_GET_PROPERTY:
        case IOCTL_HV_SET_PROPERTY:
        case IOCTL_HV_GET_STATE:
        case IOCTL_HV_SET_STATE:
            RequestSize = sizeof(Request.Item);
            break;
        case IOCTL_HV_MAP_GPA:
        case IOCTL_HV_UNMAP_GPA:
            RequestSize = sizeof(Request.Gpa);
            break;
        case IOCTL_HV_GET_REGISTERS:
        case IOCTL_HV_SET_REGISTERS:
            RequestSize = sizeof(Request.Register);
            break;
        case IOCTL_HV_TRANSLATE_GVA:
            RequestSize = sizeof(Request.Translate);
            break;
        case IOCTL_HV_GET_CPUID:
            RequestSize = sizeof(Request.Cpuid);
            break;
        case IOCTL_HV_REQUEST_INTERRUPT:
            RequestSize = sizeof(Request.Interrupt);
            break;
        case IOCTL_HV_RUN_VP:
            RequestSize = InputLength >= sizeof(Request.Register) ? sizeof(Request.Register) : sizeof(Request.Index);
            break;
        case IOCTL_HV_CREATE_VP:
        case IOCTL_HV_DELETE_VP:
        case IOCTL_HV_CANCEL_VP:
            RequestSize = sizeof(Request.Index);
            break;
        case IOCTL_HV_SETUP:
        case IOCTL_HV_RESET:
        case IOCTL_HV_SUSPEND_TIME:
        case IOCTL_HV_RESUME_TIME:
            RequestSize = 0;
            break;
        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }

    if (RequestSize != 0)
    {
        Status = HvpCopyIn(&Request, Input, InputLength, RequestSize);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    switch (ControlCode)
    {
        case IOCTL_HV_GET_CAPABILITY:
            Size = HvpQueryCapability(Request.Item.Code, &Capability);
            if (Size == 0)
                return STATUS_NOT_IMPLEMENTED;
            return HvpCopyOut(Output, OutputLength, &Capability, Size, Information);

        case IOCTL_HV_GET_PROPERTY:
            return HvpQueryProperty(Partition, Request.Item.Code, Output, OutputLength, Information);

        case IOCTL_HV_SET_PROPERTY:
        case IOCTL_HV_SETUP:
        case IOCTL_HV_CREATE_VP:
            KeEnterCriticalRegion();
            ExAcquirePushLockExclusive(&Partition->Lock);
            if (ControlCode == IOCTL_HV_SET_PROPERTY)
                Status = HvpSetProperty(Partition, &Request.Item);
            else if (ControlCode == IOCTL_HV_SETUP)
                Status = HvpSetUpPartition(Partition);
            else if (!Partition->SetUp)
                Status = STATUS_INVALID_DEVICE_STATE;
            else if (Request.Index >= Partition->Vm.ProcessorCount)
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = HvpCreateVp(&Partition->Vm, Request.Index);
            ExReleasePushLockExclusive(&Partition->Lock);
            KeLeaveCriticalRegion();
            return Status;

        case IOCTL_HV_MAP_GPA:
            if (!Partition->SetUp)
                return STATUS_INVALID_DEVICE_STATE;
            /* TODO: dirty page tracking */
            if (Request.Gpa.Flags & ~(ULONG)(HV_ACCESS_READ | HV_ACCESS_WRITE | HV_ACCESS_EXECUTE))
                return STATUS_NOT_SUPPORTED;
            return HvpMapGpaRange(&Partition->Vm,
                                  (ULONG_PTR)Request.Gpa.Address,
                                  Request.Gpa.Gpa,
                                  Request.Gpa.Size,
                                  Request.Gpa.Flags);

        case IOCTL_HV_UNMAP_GPA:
            if (!Partition->SetUp)
                return STATUS_INVALID_DEVICE_STATE;
            return HvpUnmapGpaRange(&Partition->Vm, Request.Gpa.Gpa, Request.Gpa.Size);

        case IOCTL_HV_REQUEST_INTERRUPT:
            if (!Partition->SetUp)
                return STATUS_INVALID_DEVICE_STATE;
            return HvpRequestInterrupt(&Partition->Vm, &Request.Interrupt);

        case IOCTL_HV_RESET:
            Partition->Vm.suspend = VM_SUSPEND_NONE;
            Status = STATUS_SUCCESS;
            for (Size = 0; NT_SUCCESS(Status) && Size < HV_MAXIMUM_VPS; Size++)
            {
                vcpu = HvpLookupVp(Partition, Size);
                if (vcpu != NULL)
                    Status = HvpResetVp(vcpu);
            }
            return Status;

        case IOCTL_HV_SUSPEND_TIME:
            HvpSuspendTime(&Partition->Vm);
            return STATUS_SUCCESS;

        case IOCTL_HV_RESUME_TIME:
            HvpResumeTime(&Partition->Vm);
            return STATUS_SUCCESS;

        default:
            break;
    }

    /* Everything else is about one virtual processor */
    vcpu = HvpLookupVp(Partition,
                       ControlCode == IOCTL_HV_GET_STATE || ControlCode == IOCTL_HV_SET_STATE ? Request.Item.Index :
                       ControlCode == IOCTL_HV_GET_REGISTERS || ControlCode == IOCTL_HV_SET_REGISTERS ? Request.Register.Index :
                       ControlCode == IOCTL_HV_TRANSLATE_GVA ? Request.Translate.Index :
                       ControlCode == IOCTL_HV_GET_CPUID ? Request.Cpuid.Index : Request.Index);
    if (vcpu == NULL || vcpu->Deleted)
        return STATUS_INVALID_PARAMETER;

    switch (ControlCode)
    {
        case IOCTL_HV_RUN_VP:
            return HvpRunRequest(vcpu,
                                 RequestSize == sizeof(Request.Register) ? &Request.Register : NULL,
                                 Output,
                                 OutputLength,
                                 Information);

        case IOCTL_HV_CANCEL_VP:
            HvpQueueEvent(vcpu, HV_EVENT_CANCEL);
            return STATUS_SUCCESS;

        case IOCTL_HV_DELETE_VP:
            KeEnterCriticalRegion();
            ExAcquirePushLockExclusive(&Partition->Lock);
            Status = vcpu->Deleted ? STATUS_INVALID_PARAMETER : HvpRetireVp(vcpu);
            ExReleasePushLockExclusive(&Partition->Lock);
            KeLeaveCriticalRegion();
            return Status;

        case IOCTL_HV_GET_REGISTERS:
        case IOCTL_HV_SET_REGISTERS:
            return HvpRegisterRequest(vcpu, &Request.Register, ControlCode == IOCTL_HV_SET_REGISTERS);

        case IOCTL_HV_GET_STATE:
        case IOCTL_HV_SET_STATE:
            return HvpStateRequest(vcpu,
                                   &Request.Item,
                                   ControlCode == IOCTL_HV_SET_STATE,
                                   Output,
                                   OutputLength,
                                   Information);

        case IOCTL_HV_TRANSLATE_GVA:
        {
            WHV_TRANSLATE_GVA_RESULT Translation;
            HV_TRANSLATE_RESULT Result = { 0 };

            if (!HvpClaimVp(vcpu))
                return STATUS_DEVICE_BUSY;
            Status = HvpTranslateGva(vcpu, Request.Translate.Gva, Request.Translate.Flags, &Translation, &Result.Gpa);
            HvpReleaseVp(vcpu);
            if (!NT_SUCCESS(Status))
                return Status;
            Result.ResultCode = Translation.ResultCode;
            return HvpCopyOut(Output, OutputLength, &Result, sizeof(Result), Information);
        }

        case IOCTL_HV_GET_CPUID:
        {
            uint32_t Regs[4];

            if (!HvpClaimVp(vcpu))
                return STATUS_DEVICE_BUSY;
            HvpDefaultCpuid(vcpu, Request.Cpuid.Function, Request.Cpuid.SubFunction, Regs);
            HvpReleaseVp(vcpu);
            return HvpCopyOut(Output, OutputLength, Regs, sizeof(Regs), Information);
        }

        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static FAST_IO_DEVICE_CONTROL HvpFastDeviceControl;

static
BOOLEAN
NTAPI
HvpFastDeviceControl(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Wait,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ ULONG IoControlCode,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(Wait);
    UNREFERENCED_PARAMETER(DeviceObject);

    /* The buffers are checked as user mode's, which a kernel caller's would not pass */
    if (ExGetPreviousMode() != UserMode || IoIs32bitProcess(NULL))
        return FALSE;
    IoStatus->Information = 0;
    IoStatus->Status = HvpControl(FileObject->FsContext,
                                  IoControlCode,
                                  InputBuffer,
                                  InputBufferLength,
                                  OutputBuffer,
                                  OutputBufferLength,
                                  &IoStatus->Information);
    return TRUE;
}

static FAST_IO_DISPATCH HvpFastIo =
{
    .SizeOfFastIoDispatch = sizeof(FAST_IO_DISPATCH),
    .FastIoDeviceControl = HvpFastDeviceControl
};

static DRIVER_DISPATCH HvpDispatch;

static
NTSTATUS
NTAPI
HvpDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;
    PHV_PARTITION Partition;

    UNREFERENCED_PARAMETER(DeviceObject);
    PAGED_CODE();

    Irp->IoStatus.Information = 0;
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
            if (!SeTokenIsAdmin(SeQuerySubjectContextToken(&Stack->Parameters.Create.SecurityContext->AccessState->SubjectSecurityContext)))
            {
                Status = STATUS_ACCESS_DENIED;
                break;
            }
            Partition = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Partition), TAG_PARTITION);
            if (Partition == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            RtlZeroMemory(Partition, sizeof(*Partition));
            ExInitializePushLock(&Partition->Lock);
            Stack->FileObject->FsContext = Partition;
            break;

        case IRP_MJ_CLOSE:
            HvpDestroyPartition(Stack->FileObject->FsContext);
            Stack->FileObject->FsContext = NULL;
            break;

        case IRP_MJ_CLEANUP:
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
HvpDriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(HV_DEVICE_NAME);
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->MajorFunction[IRP_MJ_CREATE] = HvpDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = HvpDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = HvpDispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = HvpDispatch;
    DriverObject->FastIoDispatch = &HvpFastIo;

    Status = IoCreateDevice(DriverObject, 0, &DeviceName, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (NT_SUCCESS(Status))
        DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return Status;
}

NTSTATUS
NTAPI
HvInitializeSystem(VOID)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\LntHypervisor");

    PAGED_CODE();
    HvpStartClockCalibration();
    IopInitializeDmaRemapping();
    return IoCreateDriver(&DriverName, HvpDriverEntry);
}
