/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 boot processor startup into the executive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

static KPCR KiLaBootPcr;
static DECLSPEC_ALIGN(16) UCHAR KiLaBootDpcStack[KERNEL_STACK_SIZE];
static KLDR_DATA_TABLE_ENTRY KiLaBootModules[3];

C_ASSERT(sizeof(KPROCESS) <= PAGE_SIZE);
C_ASSERT(sizeof(KTHREAD) <= PAGE_SIZE);

VOID
NTAPI
KiLaInitializeTrapVector(VOID)
{
    ULONG_PTR Value = (ULONG_PTR)KiLaTrapEntry;
    ULONG_PTR Readback;

    ASSERT(!(Value & 0xFFF));
    __asm__ __volatile__("csrwr %0, 0xC" : "+r"(Value) :: "memory");
    Value = 0;
    __asm__ __volatile__("csrwr %0, 0x4" : "+r"(Value) :: "memory");
    __asm__ __volatile__("csrrd %0, 0xC" : "=r"(Readback));
    if (Readback != (ULONG_PTR)KiLaTrapEntry)
        KiLaUnimplemented("EENTRY");
}

static
VOID
KiLaSeedLoadedModules(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLIST_ENTRY Entry;
    ULONG Index = 0;

    InitializeListHead(&PsLoadedModuleList);
    for (Entry = LoaderBlock->LoadOrderListHead.Flink;
         (Entry != &LoaderBlock->LoadOrderListHead) && (Index < RTL_NUMBER_OF(KiLaBootModules));
         Entry = Entry->Flink, ++Index)
    {
        KiLaBootModules[Index] = *CONTAINING_RECORD(Entry, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        InsertTailList(&PsLoadedModuleList, &KiLaBootModules[Index].InLoadOrderLinks);
    }
}

VOID
NTAPI
KiLaInitializePcr(
    _Out_ PKPCR Pcr,
    _In_ PKTHREAD Thread,
    _In_ ULONG Number,
    _In_ PVOID DpcStack)
{
    PKPRCB Prcb = &Pcr->Prcb;

    RtlZeroMemory(Pcr, sizeof(*Pcr));
    Pcr->Self = Pcr;
    Pcr->CurrentPrcb = Prcb;
    Pcr->CurrentIrql = HIGH_LEVEL;
    Pcr->MaskIrql = PASSIVE_LEVEL;
    Prcb->Number = (USHORT)Number;
    Prcb->CurrentThread = Thread;
    Prcb->IdleThread = Thread;
    Prcb->DpcStack = DpcStack;
    Prcb->Context = &Prcb->ProcessorState.ContextFrame;
    Prcb->SetMember = AFFINITY_MASK(Number);
    Prcb->MultiThreadProcessorSet = Prcb->SetMember;
    Prcb->ParentNode = &KiNode0;
    KiInitSpinLocks(Prcb, (CCHAR)Number);
}

DECLSPEC_NORETURN
VOID
NTAPI
KiSystemStartup(_Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PKPCR Pcr = &KiLaBootPcr;
    PKPROCESS InitialProcess = &KiInitialProcess.Pcb;
    PKTHREAD InitialThread = &KiInitialThread.Tcb;
    ULONG_PTR DirectoryTableBase[2];
    ULONG_PTR Value;
    PKPRCB Prcb;

    Value = 0;
    __asm__ __volatile__("csrxchg %0, %1, 0x0" : "+r"(Value) : "r"((ULONG_PTR)KI_LA_CRMD_IE) : "memory");

    KiLaInitializePcr(Pcr, InitialThread, 0, KiLaBootDpcStack + sizeof(KiLaBootDpcStack));
    Value = (ULONG_PTR)Pcr;
    __asm__ __volatile__("csrwr %0, 0x30\n\t"
                         "move $r21, %1"
                         : "+r"(Value)
                         : "r"(Pcr)
                         : "memory");
    KiLaInitializeTrapVector();
    KiLaSeedLoadedModules(LoaderBlock);
    Value = KI_LA_EUEN_FPE;
    __asm__ __volatile__("csrwr %0, 0x2" : "+r"(Value) :: "memory");

    InitialThread->ApcState.Process = InitialProcess;
    LoaderBlock->Thread = (ULONG_PTR)InitialThread;
    LoaderBlock->Process = (ULONG_PTR)InitialProcess;
    LoaderBlock->Prcb = (ULONG_PTR)&Pcr->Prcb;
    KeLoaderBlock = LoaderBlock;

    Prcb = &Pcr->Prcb;
    KiProcessorBlock[0] = Prcb;
    KeActiveProcessors.Bitmap[0] = 1;
    KeMemoryBarrier();
    KiSetProcessorCount(1);

    /* TODO: report a LoongArch64 architecture identifier once one is assigned */
    KeProcessorArchitecture = PROCESSOR_ARCHITECTURE_UNKNOWN;
    KeProcessorLevel = 0;
    KeProcessorRevision = 0;
    KeFeatureBits = 0;
    KeSetDmaIoCoherency(0);

    KiNode0.ProcessorMask |= Prcb->SetMember;
    PoInitializePrcb(Prcb);
    KiSaveProcessorControlState(&Prcb->ProcessorState);
    ExInitPoolLookasidePointers();

    KfLowerIrql(APC_LEVEL);
    MiInitializeKernelVaLayout(LoaderBlock);
    KiInitSystem();

    __asm__ __volatile__("csrrd %0, 0x1A" : "=r"(Value));
    DirectoryTableBase[0] = Value;
    DirectoryTableBase[1] = 0;
    KeInitializeProcess(InitialProcess, 0, NULL, DirectoryTableBase, FALSE);
    InitialProcess->QuantumReset = MAXCHAR;

    KeInitializeThread(InitialProcess,
                       InitialThread,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       (PVOID)(ULONG_PTR)LoaderBlock->KernelStack);
    InitialThread->NextProcessor = 0;
    InitialThread->IdealProcessor = 0;
    InitialThread->Priority = HIGH_PRIORITY;
    InitialThread->State = Running;
    InitialThread->Running = TRUE;
    RtlZeroMemory(&InitialThread->Affinity, sizeof(InitialThread->Affinity));
    KiThreadAffinityMask(InitialThread) = 1;
    InitialThread->WaitIrql = DISPATCH_LEVEL;
    InitialProcess->ActiveProcessors = 1;
    Prcb->CurrentThread = InitialThread;
    Prcb->NextThread = NULL;
    Prcb->IdleThread = InitialThread;

    KdInitSystem(0, LoaderBlock);
    ExpInitializeExecutive(0, LoaderBlock);

    KfRaiseIrql(DISPATCH_LEVEL);
    KeSetPriorityThread(InitialThread, 0);
    KiAcquirePrcbLock(Prcb);
    if (Prcb->NextThread == NULL)
        InterlockedOr64((PLONG64)&KiIdleSummary[0], Prcb->SetMember);
    KiReleasePrcbLock(Prcb);

    KfRaiseIrql(HIGH_LEVEL);
    LoaderBlock->Prcb = 0;
    InitialThread->Priority = 0;
    KfLowerIrql(DISPATCH_LEVEL);
    InitialThread->WaitIrql = DISPATCH_LEVEL;
    KiIdleLoop();
}

VOID
NTAPI
KiInitMachineDependent(VOID)
{
    ULONG_PTR Vector;
    PKPCR Pcr = KeGetPcr();
    LARGE_INTEGER Frequency;

    __asm__ __volatile__("csrrd %0, 0xC" : "=r"(Vector));
    if ((Pcr->Prcb.Number >= (ULONG)(UCHAR)KeNumberProcessors) ||
        (KiProcessorBlock[Pcr->Prcb.Number] != &Pcr->Prcb) ||
        (Vector != (ULONG_PTR)KiLaTrapEntry))
    {
        KeBugCheckEx(PHASE1_INITIALIZATION_FAILED, STATUS_INVALID_DEVICE_STATE, Vector, (ULONG_PTR)Pcr, 0);
    }

    Frequency.QuadPart = 0;
    KeQueryPerformanceCounter(&Frequency);
    if (Frequency.QuadPart != 0)
    {
        MmWriteableSharedUserData->QpcFrequency = Frequency.QuadPart;
        MmWriteableSharedUserData->QpcBias = 0;
    }
}
