/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel and HAL shims for the ARM64 AP-start ownership test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdarg.h>

typedef unsigned long ULONG;
typedef unsigned long long ULONGLONG;
typedef unsigned long long UINT64;
typedef long LONG;
typedef int BOOLEAN;
typedef void VOID;
typedef void *PVOID;
typedef unsigned long long DWORD64;
typedef struct _LOADER_PARAMETER_BLOCK *PLOADER_PARAMETER_BLOCK;
typedef struct _KPROCESSOR_STATE *PKPROCESSOR_STATE;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define TAG_KERNEL 0x4b454b45U
#define PSCI_SUCCESS 0
#define PSCI_E_ALREADY_ON (-4)
#define ARM64_DSB(x) ((void)0)
#define ARM64_ISB() ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)

struct _LOADER_PARAMETER_BLOCK
{
    unsigned long long Prcb;
};

struct _KPROCESSOR_STATE
{
    struct
    {
        DWORD64 Pc;
        DWORD64 Sp;
    } ContextFrame;
};

static struct
{
    ULONG GiccEntryCount;
    struct
    {
        ULONGLONG Mpidr;
        ULONG Flags;
    } GiccEntries[64];
} HalpArm64GicInfo;

static struct
{
    int Present;
} HalpArm64PsciInfo;

static ULONG HalpStartedProcessorCount;
static struct _LOADER_PARAMETER_BLOCK LoaderBlockObject;
static struct _LOADER_PARAMETER_BLOCK *KeLoaderBlock = &LoaderBlockObject;

static int ScenarioSpinRelease;
static int ScenarioParkingWake;
static int ScenarioSync;
static LONG ScenarioPsciResult;
static int SpinReleaseCalls;
static int ParkingWakeCalls;
static int PsciCalls;
static int WaitCalls;
static int SawWakeIssued;

static BOOLEAN HalpArm64IsTrampolineInitialized(VOID)
{
    return TRUE;
}

static UINT64 HalpArm64GetTrampolinePhysicalAddress(VOID)
{
    return 0x100000;
}

static VOID HalpArm64PrepareApData(ULONG ProcessorNumber, UINT64 EntryPoint, UINT64 StackPointer, UINT64 Arg0)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    UNREFERENCED_PARAMETER(EntryPoint);
    UNREFERENCED_PARAMETER(StackPointer);
    UNREFERENCED_PARAMETER(Arg0);
}

static BOOLEAN HalpArm64ReleaseSpinTableCpu(ULONG ProcessorNumber, UINT64 EntryPoint)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    UNREFERENCED_PARAMETER(EntryPoint);
    SpinReleaseCalls++;
    if (ScenarioSpinRelease)
        SawWakeIssued = 1;
    return ScenarioSpinRelease;
}

static BOOLEAN HalpArm64WaitForApSync(ULONG TimeoutMs)
{
    UNREFERENCED_PARAMETER(TimeoutMs);
    WaitCalls++;
    return ScenarioSync;
}

static BOOLEAN HalpArm64WakeParkedCpu(ULONG ProcessorNumber, UINT64 EntryPoint, UINT64 ContextId)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    UNREFERENCED_PARAMETER(EntryPoint);
    UNREFERENCED_PARAMETER(ContextId);
    ParkingWakeCalls++;
    if (ScenarioParkingWake)
        SawWakeIssued = 1;
    return ScenarioParkingWake;
}

static LONG HalpPsciCpuOn(ULONGLONG TargetMpidr, ULONGLONG EntryPoint, ULONGLONG ContextId)
{
    UNREFERENCED_PARAMETER(TargetMpidr);
    UNREFERENCED_PARAMETER(EntryPoint);
    UNREFERENCED_PARAMETER(ContextId);
    PsciCalls++;
    if (ScenarioPsciResult == PSCI_SUCCESS || ScenarioPsciResult == PSCI_E_ALREADY_ON)
        SawWakeIssued = 1;
    return ScenarioPsciResult;
}

static ULONG FreedMask;
static const ULONG FREE_APINFO = 1;
static const ULONG FREE_KERNEL = 2;
static const ULONG FREE_DPC = 4;
static const ULONG FREE_INTERRUPT = 8;
static const ULONG FREE_PANIC = 16;

static VOID ExFreePoolWithTag(PVOID Pointer, ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    if (Pointer == (PVOID)0x1000) FreedMask |= FREE_APINFO;
}

static VOID MmDeleteKernelStack(PVOID Pointer, BOOLEAN Large)
{
    UNREFERENCED_PARAMETER(Large);
    if (Pointer == (PVOID)0x2000) FreedMask |= FREE_KERNEL;
    if (Pointer == (PVOID)0x3000) FreedMask |= FREE_DPC;
    if (Pointer == (PVOID)0x4000) FreedMask |= FREE_INTERRUPT;
    if (Pointer == (PVOID)0x5000) FreedMask |= FREE_PANIC;
}
