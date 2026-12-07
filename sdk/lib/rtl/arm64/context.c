/*
 * PROJECT:     LiberNT Run-Time Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARM64 context restoration support
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include <rtl.h>
#include <ndk/cmfuncs.h>
#include <libernt/arm64/sysreg.h>

typedef PVOID (CALLBACK *PRTL_CONSOLIDATE_CALLBACK)(
    _In_ PEXCEPTION_RECORD ExceptionRecord);

DECLSPEC_NORETURN
VOID
NTAPI
RtlpRestoreContextInternal(
    _In_ PCONTEXT ContextRecord);

DECLSPEC_NORETURN
VOID
NTAPI
RtlpArm64ConsolidateCallback(
    _In_ PCONTEXT ContextRecord,
    _In_ PRTL_CONSOLIDATE_CALLBACK Callback,
    _In_ PEXCEPTION_RECORD ExceptionRecord);

/* The ARM64 jump buffer, as laid out by _JUMP_BUFFER in <setjmp.h>. Repeated
 * here because the CRT header is not available to the kernel-mode RTL. */
typedef struct _ARM64_JUMP_BUFFER
{
    ULONG64 Frame;
    ULONG64 Reserved;
    ULONG64 GpRegs[10];
    ULONG64 Fp;
    ULONG64 Lr;
    ULONG64 Sp;
    ULONG Fpcr;
    ULONG Fpsr;
    double FpRegs[8];
} ARM64_JUMP_BUFFER, *PARM64_JUMP_BUFFER;

VOID
NTAPI
RtlRestoreContext(
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord)
{
    if ((ExceptionRecord != NULL) &&
        (ExceptionRecord->ExceptionCode == STATUS_LONGJUMP) &&
        (ExceptionRecord->NumberParameters >= 1))
    {
        PARM64_JUMP_BUFFER JumpBuffer = (PARM64_JUMP_BUFFER)ExceptionRecord->ExceptionInformation[0];
        ULONG Index;

        /* The unwind stopped in the frame that called setjmp; the buffer holds
         * the register state to return to. */
        RtlCopyMemory(&ContextRecord->X19, JumpBuffer->GpRegs, sizeof(JumpBuffer->GpRegs));
        ContextRecord->Fp = JumpBuffer->Fp;
        ContextRecord->Sp = JumpBuffer->Sp;
        ContextRecord->Pc = JumpBuffer->Lr;
        ContextRecord->Fpcr = JumpBuffer->Fpcr;
        ContextRecord->Fpsr = JumpBuffer->Fpsr;

        for (Index = 0; Index < RTL_NUMBER_OF(JumpBuffer->FpRegs); Index++)
        {
            ContextRecord->V[Index + 8].D[0] = JumpBuffer->FpRegs[Index];
            ContextRecord->V[Index + 8].D[1] = 0.0;
        }
    }

    if ((ExceptionRecord != NULL) &&
        (ExceptionRecord->ExceptionCode == STATUS_UNWIND_CONSOLIDATE) &&
        (ExceptionRecord->NumberParameters >= 1))
    {
        PRTL_CONSOLIDATE_CALLBACK Consolidate;

        Consolidate = (PRTL_CONSOLIDATE_CALLBACK)
            ExceptionRecord->ExceptionInformation[0];
        RtlpArm64ConsolidateCallback(ContextRecord,
                                     Consolidate,
                                     ExceptionRecord);
    }

    RtlpRestoreContextInternal(ContextRecord);
}

BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    ULONG64 Number;

    if (SharedUserData->ActiveGroupCount != 1)
        return FALSE;

    Number = ARM64_READ_SYSREG(TPIDRRO_EL0);
    ASSERT(Number < SharedUserData->ActiveProcessorCount);

    ProcessorNumber->Group = 0;
    ProcessorNumber->Number = (UCHAR)Number;
    ProcessorNumber->Reserved = 0;
    return TRUE;
}

#if !defined(_M_ARM64EC)

#define RTLP_ARM64_EXTENDED_FEATURES_VALID (1ULL << 63)

static volatile LONG64 RtlpArm64ExtendedFeatures;

static
BOOLEAN
RtlpIsX86ProcessorFeature(
    _In_ ULONG ProcessorFeature)
{
    switch (ProcessorFeature)
    {
        case PF_MMX_INSTRUCTIONS_AVAILABLE:
        case PF_XMMI_INSTRUCTIONS_AVAILABLE:
        case PF_3DNOW_INSTRUCTIONS_AVAILABLE:
        case PF_RDTSC_INSTRUCTION_AVAILABLE:
        case PF_PAE_ENABLED:
        case PF_XMMI64_INSTRUCTIONS_AVAILABLE:
        case PF_SSE_DAZ_MODE_AVAILABLE:
        case PF_SSE3_INSTRUCTIONS_AVAILABLE:
        case PF_COMPARE_EXCHANGE128:
        case PF_COMPARE64_EXCHANGE128:
        case PF_CHANNELS_ENABLED:
        case PF_XSAVE_ENABLED:
        case PF_RDWRFSGSBASE_AVAILABLE:
        case PF_RDRAND_INSTRUCTION_AVAILABLE:
        case PF_RDTSCP_INSTRUCTION_AVAILABLE:
        case PF_RDPID_INSTRUCTION_AVAILABLE:
        case PF_MONITORX_INSTRUCTION_AVAILABLE:
        case PF_SSSE3_INSTRUCTIONS_AVAILABLE:
        case PF_SSE4_1_INSTRUCTIONS_AVAILABLE:
        case PF_SSE4_2_INSTRUCTIONS_AVAILABLE:
        case PF_AVX_INSTRUCTIONS_AVAILABLE:
        case PF_AVX2_INSTRUCTIONS_AVAILABLE:
        case PF_AVX512F_INSTRUCTIONS_AVAILABLE:
        case PF_ERMS_AVAILABLE:
        case PF_BMI2_INSTRUCTIONS_AVAILABLE:
        case PF_MOVDIR64B_INSTRUCTION_AVAILABLE:
            return TRUE;

        default:
            return FALSE;
    }
}

static
ULONG64
RtlpArm64DecodeExtendedFeatures(
    _In_ ULONG64 Pfr0,
    _In_ ULONG64 Isar0,
    _In_ ULONG64 Isar1)
{
    ULONG64 Features = 0;
    ULONG Fp = (ULONG)((Pfr0 >> 16) & 0xF);
    ULONG Bf16 = (ULONG)((Isar1 >> 44) & 0xF);

    if (((Isar0 >> 32) & 0xF) >= 1)
        Features |= 1ULL << (PF_ARM_SHA3_INSTRUCTIONS_AVAILABLE - PROCESSOR_FEATURE_MAX);
    if (((Isar0 >> 12) & 0xF) >= 2)
        Features |= 1ULL << (PF_ARM_SHA512_INSTRUCTIONS_AVAILABLE - PROCESSOR_FEATURE_MAX);
    if (((Isar1 >> 52) & 0xF) >= 1)
        Features |= 1ULL << (PF_ARM_V82_I8MM_INSTRUCTIONS_AVAILABLE - PROCESSOR_FEATURE_MAX);
    if ((Fp >= 1) && (Fp != 0xF))
        Features |= 1ULL << (PF_ARM_V82_FP16_INSTRUCTIONS_AVAILABLE - PROCESSOR_FEATURE_MAX);
    if (Bf16 >= 1)
        Features |= 1ULL << (PF_ARM_V86_BF16_INSTRUCTIONS_AVAILABLE - PROCESSOR_FEATURE_MAX);
    if (Bf16 >= 2)
        Features |= 1ULL << (PF_ARM_V86_EBF16_INSTRUCTIONS_AVAILABLE - PROCESSOR_FEATURE_MAX);

    ASSERT((Features & RTLP_ARM64_EXTENDED_FEATURES_VALID) == 0);
    return Features;
}

static
ULONG64
RtlpArm64ReadCpuRegisterValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name)
{
    ULONG64 Buffer[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG64) + sizeof(ULONG64) - 1) / sizeof(ULONG64)];
    PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    UNICODE_STRING ValueName;
    ULONG Length;
    ULONG64 Value = 0;

    RtlInitUnicodeString(&ValueName, Name);
    if (NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Information, sizeof(Buffer), &Length)) &&
        (Information->Type == REG_QWORD) &&
        (Information->DataLength == sizeof(ULONG64)))
    {
        RtlCopyMemory(&Value, Information->Data, sizeof(Value));
    }

    return Value;
}

static
ULONG64
RtlpArm64QueryExtendedFeatures(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG64 Features = (ULONG64)RtlpArm64ExtendedFeatures;
    ULONG64 Pfr0, Isar0, Isar1;
    HANDLE Key;

    if (Features & RTLP_ARM64_EXTENDED_FEATURES_VALID)
        return Features;

    if (RtlpGetMode() == KernelMode)
    {
        Pfr0 = ARM64_READ_SYSREG(ID_AA64PFR0_EL1);
        Isar0 = ARM64_READ_SYSREG(ID_AA64ISAR0_EL1);
        Isar1 = ARM64_READ_SYSREG(ID_AA64ISAR1_EL1);
    }
    else
    {
        InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
        if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes)))
            return 0;

        Pfr0 = RtlpArm64ReadCpuRegisterValue(Key, L"CP 4020");
        Isar0 = RtlpArm64ReadCpuRegisterValue(Key, L"CP 4030");
        Isar1 = RtlpArm64ReadCpuRegisterValue(Key, L"CP 4031");
        ZwClose(Key);
    }

    Features = RtlpArm64DecodeExtendedFeatures(Pfr0, Isar0, Isar1) | RTLP_ARM64_EXTENDED_FEATURES_VALID;
    RtlpArm64ExtendedFeatures = (LONG64)Features;
    return Features;
}

#endif

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present)
{
#if defined(_M_ARM64EC)
    UNREFERENCED_PARAMETER(ProcessorFeature);
    UNREFERENCED_PARAMETER(Present);
    return FALSE;
#else
    if (ProcessorFeature < PROCESSOR_FEATURE_MAX)
    {
        if (!RtlpIsX86ProcessorFeature(ProcessorFeature))
            return FALSE;

        *Present = FALSE;
        return TRUE;
    }

    if (ProcessorFeature >= PROCESSOR_FEATURE_MAX + 63)
    {
        *Present = FALSE;
        return TRUE;
    }

    *Present = (BOOLEAN)((RtlpArm64QueryExtendedFeatures() >> (ProcessorFeature - PROCESSOR_FEATURE_MAX)) & 1);
    return TRUE;
#endif
}
