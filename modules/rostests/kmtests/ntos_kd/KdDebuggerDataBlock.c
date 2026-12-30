/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Debugger data in a captured thread dump
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <libernt/dump.h>
#include <ndk/rtlfuncs.h>
#include <wdbgexts.h>

NTSYSAPI PVOID NTAPI RtlPcToFileHeader(_In_ PVOID PcValue, _Out_ PVOID *BaseOfImage);

typedef ULONG (NTAPI *PCAPTURE_THREAD_STATE)(PCONTEXT, PKTHREAD, ULONG, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, PVOID);

C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, KdPrintCircularBufferPtr) == 0x2C8);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, PteBase) == 0x360);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, OffsetEProcessMmHotPatchContext) == 0x37C);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, OffsetKThreadShadowStackLimit) == 0x380);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, OffsetKThreadShadowStackBase) == 0x384);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, ShadowStackEnabled) == 0x388);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, PointerAuthMask) == 0x390);
C_ASSERT(FIELD_OFFSET(KDDEBUGGER_DATA64, OffsetPrcbExceptionStack) == 0x398);

#ifdef _M_AMD64
static VOID
CheckLayout(PKDDEBUGGER_DATA64 Data, PDUMP_TRIAGE64 Triage)
{
    ULONG ThreadSize = Triage->CallStackOffset - Triage->ThreadOffset;
    BOOLEAN NativeLayout = ThreadSize == sizeof(ETHREAD);

    ok_eq_ulong(Data->PaeEnabled, 1UL);
    ok_eq_ulong(Data->PagingLevels, (__readcr4() & 0x1000) ? 5UL : 4UL);
    ok_eq_ulong(Data->ThCallbackStack, NativeLayout ? (ULONG)FIELD_OFFSET(KTHREAD, CallbackStack) : 0UL);
    ok_eq_ulong(Data->NextCallback, 0UL);
    ok_eq_ulong(Data->FramePointer, 0UL);
    ok_eq_ulong(Data->SizeEThread, ThreadSize);
    ok_eq_ulong(Data->SizeEProcess, Triage->ThreadOffset - Triage->ProcessOffset);
    ok_eq_ulong(Data->SizePrcb, Triage->ProcessOffset - Triage->PrcbOffset);
    ok_eq_ulong(Data->SizeEProcess, (ULONG)sizeof(EPROCESS));
    ok_eq_ulong(Data->SizePrcb, (ULONG)sizeof(KPRCB));
    ok_eq_ulong(Data->SizePcr, (ULONG)sizeof(KIPCR));

#define CHECK_OFFSET(Field, Type, Member) ok_eq_ulong(Data->Field, (ULONG)FIELD_OFFSET(Type, Member))
    CHECK_OFFSET(OffsetKThreadNextProcessor, KTHREAD, NextProcessor);
    CHECK_OFFSET(OffsetKThreadTeb, KTHREAD, Teb);
    CHECK_OFFSET(OffsetKThreadKernelStack, KTHREAD, KernelStack);
    CHECK_OFFSET(OffsetKThreadInitialStack, KTHREAD, InitialStack);
    CHECK_OFFSET(OffsetKThreadApcProcess, KTHREAD, ApcState.Process);
    CHECK_OFFSET(OffsetKThreadState, KTHREAD, State);
    CHECK_OFFSET(OffsetKThreadStackLimit, KTHREAD, StackLimit);
    CHECK_OFFSET(OffsetKThreadStackBase, KTHREAD, StackBase);
    CHECK_OFFSET(OffsetKThreadQueueListEntry, KTHREAD, QueueListEntry);
    CHECK_OFFSET(OffsetKThreadWaitReason, KTHREAD, WaitReason);
    CHECK_OFFSET(OffsetEThreadIrpList, ETHREAD, IrpList);
    CHECK_OFFSET(OffsetEprocessPeb, EPROCESS, Peb);
    CHECK_OFFSET(OffsetEprocessParentCID, EPROCESS, InheritedFromUniqueProcessId);
    CHECK_OFFSET(OffsetEprocessDirectoryTableBase, EPROCESS, Pcb.DirectoryTableBase);
    CHECK_OFFSET(OffsetPrcbDpcRoutine, KPRCB, DpcRoutineActive);
    CHECK_OFFSET(OffsetPrcbCurrentThread, KPRCB, CurrentThread);
    CHECK_OFFSET(OffsetPrcbMhz, KPRCB, MHz);
    CHECK_OFFSET(OffsetPrcbCpuType, KPRCB, CpuType);
    CHECK_OFFSET(OffsetPrcbVendorString, KPRCB, VendorString);
    CHECK_OFFSET(OffsetPrcbProcStateContext, KPRCB, ProcessorState.ContextFrame);
    CHECK_OFFSET(OffsetPrcbNumber, KPRCB, Number);
    CHECK_OFFSET(OffsetPrcbProcStateSpecialReg, KPRCB, ProcessorState.SpecialRegisters);
    CHECK_OFFSET(OffsetPrcbContext, KPRCB, Context);
    CHECK_OFFSET(OffsetPrcbIdleThread, KPRCB, IdleThread);
    CHECK_OFFSET(OffsetPrcbNormalDpcState, KPRCB, NormalDpcState);
    CHECK_OFFSET(OffsetPrcbDpcStack, KPRCB, DpcStack);
    CHECK_OFFSET(OffsetPrcbIsrStack, KPRCB, IsrStack);
    CHECK_OFFSET(OffsetPcrSelfPcr, KIPCR, Self);
    CHECK_OFFSET(OffsetPcrCurrentPrcb, KIPCR, CurrentPrcb);
    CHECK_OFFSET(OffsetPcrContainedPrcb, KIPCR, Prcb);
    if (Triage->DebuggerDataSize >= sizeof(*Data))
    {
        CHECK_OFFSET(OffsetKThreadShadowStackLimit, KTHREAD, KernelShadowStackLimit);
        CHECK_OFFSET(OffsetKThreadShadowStackBase, KTHREAD, KernelShadowStackBase);
        CHECK_OFFSET(OffsetEProcessMmHotPatchContext, EPROCESS, MmHotPatchContext);
        CHECK_OFFSET(OffsetPrcbExceptionStack, KPRCB, ExceptionStack);
        ok_eq_ulonglong(Data->PointerAuthMask, 0ULL);
    }
#undef CHECK_OFFSET

    ok_eq_ulong(Data->OffsetKThreadBStore, 0UL);
    ok_eq_ulong(Data->OffsetKThreadBStoreLimit, 0UL);
    ok_eq_ulong(Data->OffsetPcrInitialBStore, 0UL);
    ok_eq_ulong(Data->OffsetPcrBStoreLimit, 0UL);
    ok_eq_ulong(Data->OffsetPcrInitialStack, 0UL);
    ok_eq_ulong(Data->OffsetPcrStackLimit, 0UL);
    ok_eq_ulong(Data->OffsetPrcbPcrPage, 0UL);
    ok_eq_ulong(Data->OffsetPrcbMaxBreakpoints, 0UL);
    ok_eq_ulong(Data->OffsetPrcbMaxWatchpoints, 0UL);
    ok_eq_ulong(Data->GdtR0Code, (ULONG)KGDT64_R0_CODE);
    ok_eq_ulong(Data->GdtR0Data, (ULONG)KGDT64_R0_DATA);
    ok_eq_ulong(Data->GdtR0Pcr, 0UL);
    ok_eq_ulong(Data->GdtR3Code, (ULONG)KGDT64_R3_CODE);
    ok_eq_ulong(Data->GdtR3Data, (ULONG)KGDT64_R3_DATA);
    ok_eq_ulong(Data->GdtR3Teb, 0UL);
    ok_eq_ulong(Data->GdtLdt, 0UL);
    ok_eq_ulong(Data->GdtTss, (ULONG)KGDT64_SYS_TSS);
    ok_eq_ulong(Data->Gdt64R3CmCode, (ULONG)KGDT64_R3_CMCODE);
    ok_eq_ulong(Data->Gdt64R3CmTeb, (ULONG)KGDT64_R3_CMTEB);
    ok_eq_ulong(Data->RetpolineStubOffset, 0UL);
    ok_eq_ulong(Data->RetpolineStubSize, 0UL);

#define CHECK_ADDRESS(Field) ok(Data->Field >= (ULONG64)(ULONG_PTR)MmSystemRangeStart, #Field " = %I64x\n", Data->Field)
    CHECK_ADDRESS(KernBase);
    CHECK_ADDRESS(BreakpointWithStatus);
    CHECK_ADDRESS(KiCallUserMode);
    CHECK_ADDRESS(PspCidTable);
    CHECK_ADDRESS(ExpSystemResourcesList);
    CHECK_ADDRESS(KeTimeIncrement);
    CHECK_ADDRESS(KeBugCheckCallbackListHead);
    CHECK_ADDRESS(KiBugcheckData);
    CHECK_ADDRESS(IopErrorLogListHead);
    CHECK_ADDRESS(ObpRootDirectoryObject);
    CHECK_ADDRESS(ObpTypeObjectType);
    CHECK_ADDRESS(MmPfnDatabase);
    CHECK_ADDRESS(MmSizeOfPagedPoolInBytes);
    CHECK_ADDRESS(MmPagedPoolCommit);
    CHECK_ADDRESS(MmHighestUserAddress);
    CHECK_ADDRESS(MmSystemRangeStart);
    CHECK_ADDRESS(MmUserProbeAddress);
    CHECK_ADDRESS(KdPrintCircularBuffer);
    CHECK_ADDRESS(KdPrintCircularBufferEnd);
    CHECK_ADDRESS(KdPrintWritePointer);
    CHECK_ADDRESS(KdPrintRolloverCount);
    CHECK_ADDRESS(NtBuildLab);
    CHECK_ADDRESS(KiProcessorBlock);
    CHECK_ADDRESS(MmUnloadedDrivers);
    CHECK_ADDRESS(MmLastUnloadedDriver);
    CHECK_ADDRESS(MmTriageActionTaken);
    CHECK_ADDRESS(MmSpecialPoolTag);
    CHECK_ADDRESS(KernelVerifier);
    CHECK_ADDRESS(MmVerifierData);
    CHECK_ADDRESS(CmNtCSDVersion);
    CHECK_ADDRESS(MmPhysicalMemoryBlock);
    CHECK_ADDRESS(KdPrintCircularBufferPtr);
    CHECK_ADDRESS(KdPrintBufferSize);
    CHECK_ADDRESS(KeLoaderBlock);
    CHECK_ADDRESS(IopNumTriageDumpDataBlocks);
    CHECK_ADDRESS(IopTriageDumpDataBlocks);
    CHECK_ADDRESS(PteBase);
    if (!NativeLayout)
    {
        CHECK_ADDRESS(PoolTrackTable);
        CHECK_ADDRESS(EtwpDebuggerData);
        ok_eq_ulong(Data->SizeKDPC_STACK_FRAME, 0x50UL);
        ok_eq_ulong(Data->OffsetKPriQueueThreadListHead, 0x2A0UL);
        if (Triage->DebuggerDataSize >= sizeof(*Data))
            CHECK_ADDRESS(ShadowStackEnabled);
        CHECK_ADDRESS(RetpolineStubFunctionTable);
        ok(Data->RetpolineStubFunctionTableSize != 0, "Empty stub table\n");
    }
#undef CHECK_ADDRESS
}
#endif

START_TEST(KdDebuggerDataBlock)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"KeCapturePersistentThreadState");
    PCAPTURE_THREAD_STATE Capture = (PCAPTURE_THREAD_STATE)MmGetSystemRoutineAddress(&Name);
    PDUMP_HEADER64 Header;
    PDUMP_TRIAGE64 Triage;
    PKDDEBUGGER_DATA64 Data;
    CONTEXT Context;
    ULONG Size;

    ok(Capture != NULL, "No thread state capture\n");
    if (Capture == NULL)
        return;

    Header = ExAllocatePoolWithTag(NonPagedPool, DUMP_TRIAGE_SIZE, 'bDdK');
    ok(Header != NULL, "No dump buffer\n");
    if (Header == NULL)
        return;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlCaptureContext(&Context);
    Size = Capture(&Context, KeGetCurrentThread(), 0, 0, 0, 0, 0, Header);
    ok_eq_ulong(Size, (ULONG)DUMP_TRIAGE_SIZE);
    Triage = (PDUMP_TRIAGE64)(Header + 1);
    if (Size == DUMP_TRIAGE_SIZE)
    {
        ULONG64 Address = Header->KdDebuggerDataBlock;
#ifdef _WIN64
        PVOID Base = NULL;
#endif
        ULONG Needed;
        NTSTATUS Status;
        BOOLEAN Valid = Triage->DebuggerDataSize >= FIELD_OFFSET(KDDEBUGGER_DATA64, OffsetEProcessMmHotPatchContext) &&
                        Triage->DebuggerDataSize <= Size && Triage->DebuggerDataOffset <= Size - Triage->DebuggerDataSize;

        ok(Valid, "Invalid debugger data extent %lx + %lx\n", Triage->DebuggerDataOffset, Triage->DebuggerDataSize);
        ok_eq_ulong(Triage->DebuggerDataSize, 0x3A0UL);
        if (Valid)
        {
            Data = (PKDDEBUGGER_DATA64)((PUCHAR)Header + Triage->DebuggerDataOffset);
            ok_eq_ulong(Data->Header.Size, 0x3A0UL);
            ok_eq_ulong(Data->Header.OwnerTag, KDBG_TAG);
            ok_eq_ulonglong(Data->MmPageSize, (ULONG64)PAGE_SIZE);
            ok(RtlEqualMemory(&Data->PsLoadedModuleList, &Header->PsLoadedModuleList, sizeof(ULONG64)), "Wrong module list\n");
            ok(RtlEqualMemory(&Data->PsActiveProcessHead, &Header->PsActiveProcessHead, sizeof(ULONG64)), "Wrong process list\n");
#ifdef _WIN64
            RtlPcToFileHeader((PVOID)(ULONG_PTR)Address, &Base);
            ok(Base != NULL, "Debugger data at %I64x outside the kernel\n", Address);
            ok_eq_ulonglong(Data->KernBase, (ULONG64)(ULONG_PTR)Base);
#endif
#ifdef _M_AMD64
            CheckLayout(Data, Triage);
#endif
        }
        RtlZeroMemory(Header, DUMP_HEADER64_SIZE);
        Status = KeInitializeCrashDumpHeader(DUMP_TYPE_FULL, 0, Header, DUMP_HEADER64_SIZE, &Needed);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            ok_eq_ulonglong(Header->KdDebuggerDataBlock, Address);
    }
    ExFreePoolWithTag(Header, 'bDdK');
}
