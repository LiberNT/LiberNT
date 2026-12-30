/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARMv7 boot processor startup from the loader contract
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

PCONTEXT KiProcessorContext[MAXIMUM_PROCESSORS];

#define KI_BOOT_MARK_COLUMNS 8
#define KI_BOOT_MARK_ROWS    4
#define KI_BOOT_MARK_WIDTH   40
#define KI_BOOT_MARK_HEIGHT  20
#define KI_BOOT_MARK_GAP     6
#define KI_BOOT_MARK_BELOW   112

C_ASSERT(BootMarkMaximum <= KI_BOOT_MARK_COLUMNS * KI_BOOT_MARK_ROWS);

static volatile ULONG *KiBootMarkPixels;
static ULONG KiBootMarkPitch, KiBootMarkLeft, KiBootMarkTop;

/* The loader maps the framebuffer only on a screen debug boot, the one where no log survives the handoff. */
static
VOID
KiArmBootMarkStart(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLOADER_PARAMETER_EXTENSION Extension = LoaderBlock->Extension;
    ULONG GridWidth = KI_BOOT_MARK_COLUMNS * (KI_BOOT_MARK_WIDTH + KI_BOOT_MARK_GAP);
    ULONG GridHeight = KI_BOOT_MARK_ROWS * (KI_BOOT_MARK_HEIGHT + KI_BOOT_MARK_GAP);
    ULONG Width, Height, Pitch;

    if (!LoaderBlock->u.Arm.FramebufferAddress || !Extension ||
        Extension->Size < RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, GopFramebuffer))
    {
        return;
    }

    Width = Extension->GopFramebuffer.HorizontalResolution;
    Height = Extension->GopFramebuffer.VerticalResolution;
    Pitch = Extension->GopFramebuffer.PixelsPerScanLine;
    if (Pitch < Width || Width < GridWidth || Height < GridHeight + KI_BOOT_MARK_BELOW ||
        (ULONGLONG)Pitch * Height * sizeof(ULONG) > Extension->GopFramebuffer.FrameBufferSize)
    {
        return;
    }

    KiBootMarkPitch = Pitch;
    KiBootMarkLeft = Width - GridWidth;
    KiBootMarkTop = Height - KI_BOOT_MARK_BELOW - GridHeight;
    KiBootMarkPixels = (volatile ULONG *)(ULONG_PTR)LoaderBlock->u.Arm.FramebufferAddress;
}

VOID
NTAPI
KiArmBootMark(
    _In_ ULONG Mark)
{
    static const ULONG Colours[KI_BOOT_MARK_ROWS] =
        { 0x00FFFFFF, 0x0000FFFF, 0x00FF00FF, 0x00FF8000 };
    volatile ULONG *Pixels = KiBootMarkPixels;
    ULONG Row, Col, Left, Top;

    if (!Pixels || Mark >= BootMarkMaximum)
        return;

    Left = KiBootMarkLeft + (Mark % KI_BOOT_MARK_COLUMNS) * (KI_BOOT_MARK_WIDTH + KI_BOOT_MARK_GAP);
    Top = KiBootMarkTop + (Mark / KI_BOOT_MARK_COLUMNS) * (KI_BOOT_MARK_HEIGHT + KI_BOOT_MARK_GAP);
    ASSERT(Left + KI_BOOT_MARK_WIDTH <= KiBootMarkPitch);

    for (Row = 0; Row < KI_BOOT_MARK_HEIGHT; Row++)
    {
        for (Col = 0; Col < KI_BOOT_MARK_WIDTH; Col++)
            Pixels[(Top + Row) * KiBootMarkPitch + Left + Col] = Colours[Mark / KI_BOOT_MARK_COLUMNS];
    }
}

static
DECLSPEC_NORETURN
VOID
KiArmStartupStop(
    _In_ PCSTR Reason)
{
    static const CHAR Prefix[] = "\nKiArmSystemStartup: ";
    static const CHAR Suffix[] = ". Halting.\n";

    _disable();
    if (KiArmConsoleReady())
    {
        KiArmConsoleWrite(Prefix, sizeof(Prefix) - 1);
        KiArmConsoleWrite(Reason, strlen(Reason));
        KiArmConsoleWrite(Suffix, sizeof(Suffix) - 1);
    }
    for (;;)
        __wfi();
}

VOID
NTAPI
KiArmInitializePcr(
    _Out_ PKIPCR Pcr,
    _In_ PKTHREAD Thread,
    _In_ ULONG Number,
    _In_ PVOID DpcStack,
    _In_ PVOID PanicStack)
{
    PKPRCB Prcb = &Pcr->Prcb;

    RtlZeroMemory(Pcr, sizeof(*Pcr));
    Pcr->Self = (PKPCR)Pcr;
    Pcr->CurrentPrcb = Prcb;
    Pcr->CurrentIrql = HIGH_LEVEL;
    Pcr->MajorVersion = PCR_MAJOR_VERSION;
    Pcr->MinorVersion = PCR_MINOR_VERSION;
    Pcr->NtTib.Self = &Pcr->NtTib;
    Pcr->NtTib.ExceptionList = EXCEPTION_CHAIN_END;
    Pcr->NtTib.StackBase = NULL;
    Pcr->NtTib.StackLimit = NULL;

    Prcb->LegacyNumber = (UCHAR)Number;
    Prcb->Number = Number;
    Prcb->CurrentThread = Thread;
    Prcb->IdleThread = Thread;
    Prcb->DpcStack = DpcStack;
    Prcb->PanicStackBase = (ULONG)(ULONG_PTR)PanicStack;
    Prcb->MajorVersion = PRCB_MAJOR_VERSION;
    Prcb->Context = &Prcb->ProcessorState.ContextFrame;
    KiPrcbContext(Prcb) = &Prcb->ProcessorState.ContextFrame;
#ifndef CONFIG_SMP
    Prcb->BuildType |= PRCB_BUILD_UNIPROCESSOR;
#endif
#if DBG
    Prcb->BuildType |= PRCB_BUILD_DEBUG;
#endif
    Prcb->SetMember = AFFINITY_MASK(Number);
    Prcb->GroupSetMember = (ULONG)AFFINITY_MASK(Number);
    Prcb->GroupIndex = (UCHAR)Number;
    Prcb->ParentNode = &KiNode0;
    Prcb->MultiThreadProcessorSet = (ULONG)Prcb->SetMember;
    Prcb->CoresPerPhysicalProcessor = 1;
    Prcb->LogicalProcessorsPerCore = 1;
    Prcb->CoreProcessorSet = (ULONG)Prcb->SetMember;
    KiInitSpinLocks(Prcb, Number);

    Pcr->KdVersionBlock = Number ? CONTAINING_RECORD(KiProcessorBlock[0], KIPCR, Prcb)->KdVersionBlock : NULL;
}

static
VOID
KiArmValidateLoaderBlock(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PARM_LOADER_BLOCK ArmBlock = &LoaderBlock->u.Arm;

    if (((ULONG_PTR)LoaderBlock < ARM_LOADER_KSEG0_BASE) ||
        (ArmBlock->Version != ARM_LOADER_BLOCK_VERSION) ||
        (ArmBlock->Size != sizeof(*ArmBlock)))
    {
        KiArmStartupStop("loader block version mismatch");
    }

    if ((ArmBlock->PcrPage & (PAGE_SIZE - 1)) ||
        (LoaderBlock->Prcb != ArmBlock->PcrPage + FIELD_OFFSET(KIPCR, Prcb)) ||
        (LoaderBlock->Thread & 7) || (LoaderBlock->Process & 7) ||
        (LoaderBlock->KernelStack & 7) || (ArmBlock->DpcStack & 7))
    {
        KiArmStartupStop("loader block layout mismatch");
    }

    if ((ArmBlock->PageTableRoot & 0x3FFF) || (KiReadDirectoryTableBase() != ArmBlock->PageTableRoot))
        KiArmStartupStop("page table root mismatch");
}

DECLSPEC_NORETURN
VOID
NTAPI
KiArmSystemStartup(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PARM_LOADER_BLOCK ArmBlock = &LoaderBlock->u.Arm;
    ULONG_PTR DirectoryTableBase[2];
    PKPROCESS InitialProcess;
    PKTHREAD InitialThread;
    PKPRCB Prcb;
    PKIPCR Pcr;

    KiArmConsoleInitialize(LoaderBlock);
    KiArmValidateLoaderBlock(LoaderBlock);

    Pcr = (PKIPCR)(ULONG_PTR)ArmBlock->PcrPage;
    LoaderBlock->Process = (ULONG_PTR)&KiInitialProcess.Pcb;
    InitialProcess = (PKPROCESS)(ULONG_PTR)LoaderBlock->Process;
    InitialThread = (PKTHREAD)(ULONG_PTR)LoaderBlock->Thread;
    InitialThread->ApcState.Process = InitialProcess;

    KiArmInitializePcr(Pcr, InitialThread, 0,
                       (PVOID)(ULONG_PTR)ArmBlock->DpcStack,
                       (PVOID)(ULONG_PTR)ArmBlock->PanicStack);
    KiArmWriteCp15(13, 0, 0, 4, (ULONG_PTR)Pcr);
    KiArmWriteCp15(13, 0, 0, 3, (ULONG_PTR)InitialThread);
    KiArmIsb();
    KeLoaderBlock = LoaderBlock;
    KeMemoryBarrier();

    KiArmBootMarkStart(LoaderBlock);
    KiArmBootMark(BootMarkBootStructures);

    KiArmInitializeVectors();
    KiArmBootMark(BootMarkExceptions);

    Prcb = KeGetCurrentPrcb();
    ASSERT(KeProcessorCount == 0 && Prcb->Number == 0);
    KiProcessorBlock[0] = Prcb;
    KeMemoryBarrier();
    KiSetProcessorCount(1);
    KiArmIdentifyProcessor(Prcb);
    KiArmBootMark(BootMarkProcessor);
    KeProcessorArchitecture = PROCESSOR_ARCHITECTURE_ARM;
    KeProcessorLevel = (USHORT)Prcb->ProcessorModel;
    KeProcessorRevision = Prcb->ProcessorRevision;
    KeFeatureBits = Prcb->FeatureBits;
    KeSetDmaIoCoherency(0);

    KiNode0.ProcessorMask |= Prcb->SetMember;
    PoInitializePrcb(Prcb);
    KiSaveProcessorControlState(&Prcb->ProcessorState);
    ExInitPoolLookasidePointers();

    KfLowerIrql(APC_LEVEL);
    MiInitializeKernelVaLayout(LoaderBlock);
    KiArmBootMark(BootMarkVaLayout);
    KiInitSystem();

    DirectoryTableBase[0] = (ULONG_PTR)ArmBlock->PageTableRoot;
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
#if (NTDDI_VERSION >= NTDDI_WIN7)
    InitialThread->Running = TRUE;
#endif
    RtlZeroMemory(&InitialThread->Affinity, sizeof(InitialThread->Affinity));
    KiThreadAffinityMask(InitialThread) = 1;
    InitialThread->WaitIrql = DISPATCH_LEVEL;
    InitialProcess->ActiveProcessors = 1;
    Prcb->CurrentThread = InitialThread;
    Prcb->NextThread = NULL;
    Prcb->IdleThread = InitialThread;

    KiArmBootMark(BootMarkHalProcessorEntry);
    HalInitializeProcessor(0, LoaderBlock);
    KiArmBootMark(BootMarkHalProcessor);
    KiActivateProcessor(Prcb);

    KdInitSystem(0, LoaderBlock);
    KiArmBootMark(BootMarkDebugger);
    KiArmBootMark(BootMarkExecutiveEntry);
    ExpInitializeExecutive(0, LoaderBlock);
    KiArmBootMark(BootMarkExecutiveDone);

    KfRaiseIrql(DISPATCH_LEVEL);
    KeSetPriorityThread(InitialThread, 0);
    KiAcquirePrcbLock(Prcb);
    if (Prcb->NextThread == NULL)
        InterlockedOr((PLONG)&KiIdleSummary[0], (LONG)Prcb->SetMember);
    KiReleasePrcbLock(Prcb);
    KfRaiseIrql(HIGH_LEVEL);
    LoaderBlock->Prcb = 0;
    InitialThread->Priority = 0;
    KfLowerIrql(DISPATCH_LEVEL);
    InitialThread->WaitIrql = DISPATCH_LEVEL;
    KiArmBootMark(BootMarkIdleLoop);
    KiBootMarkPixels = NULL;
    KiIdleLoop();
}

VOID
NTAPI
KiInitMachineDependent(VOID)
{
    LARGE_INTEGER Frequency;

    Frequency.QuadPart = 0;
    KeQueryPerformanceCounter(&Frequency);
    if (Frequency.QuadPart != 0)
    {
        MmWriteableSharedUserData->QpcFrequency = Frequency.QuadPart;
        MmWriteableSharedUserData->QpcBias = 0;
    }

    /* ARMv7-A with VFPv3-D32 and NEON is the minimum this port boots on. */
    MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_VFP_32_REGISTERS_AVAILABLE] = TRUE;
    MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_NEON_INSTRUCTIONS_AVAILABLE] = TRUE;
    MmWriteableSharedUserData->ProcessorFeatures[PF_FLOATING_POINT_EMULATED] = FALSE;
    MmWriteableSharedUserData->ProcessorFeatures[PF_COMPARE_EXCHANGE_DOUBLE] = TRUE;
    MmWriteableSharedUserData->ProcessorFeatures[PF_FASTFAIL_AVAILABLE] = TRUE;
    if (KeGetCurrentPrcb()->FeatureBits & KI_ARM_FEATURE_DIVIDE)
        MmWriteableSharedUserData->ProcessorFeatures[PF_ARM_DIVIDE_INSTRUCTION_AVAILABLE] = TRUE;
}
