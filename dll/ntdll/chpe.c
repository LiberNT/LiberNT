/*
 * PROJECT:         ReactOS NT Library
 * FILE:            dll/ntdll/chpe.c
 * PURPOSE:         CHPE (ARM64EC) emulator integration for x64-on-ARM64
 * LICENSE:         LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * COPYRIGHT:       Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *
 * CHPE (Compiled Hybrid Portable Executable) allows running x86_64 (AMD64)
 * binaries on an ARM64 host by loading the FEX ARM64EC emulator DLL and
 * calling its process/thread init, exception translation, and memory
 * notification hooks.
 */

#include <ntdll.h>
#include <libernt/chpe.h>
#include <libernt/arm64/sysreg.h>

#define NDEBUG
#include <debug.h>

#if defined(_M_ARM64)

/* Function pointer types for the arm64ecfex.dll exports */
typedef NTSTATUS (NTAPI *PCHPE_PROCESS_INIT)(VOID);
typedef VOID     (NTAPI *PCHPE_PROCESS_TERM)(HANDLE, BOOLEAN, NTSTATUS);
typedef NTSTATUS (NTAPI *PCHPE_THREAD_INIT)(VOID);
typedef NTSTATUS (NTAPI *PCHPE_THREAD_TERM)(HANDLE, LONG);
typedef NTSTATUS (NTAPI *PCHPE_RESET_TO_CONSISTENT_STATE)(PEXCEPTION_RECORD, PCONTEXT, PVOID /* ARM64_NT_CONTEXT * */);

typedef VOID     (NTAPI *PCHPE_NOTIFY_MEMORY_ALLOC)(PVOID, SIZE_T, ULONG, ULONG, BOOLEAN, NTSTATUS);
typedef VOID     (NTAPI *PCHPE_NOTIFY_MEMORY_FREE)(PVOID, SIZE_T, ULONG, BOOLEAN, NTSTATUS);
typedef VOID     (NTAPI *PCHPE_NOTIFY_MEMORY_PROTECT)(PVOID, SIZE_T, ULONG, BOOLEAN, NTSTATUS);
typedef NTSTATUS (NTAPI *PCHPE_NOTIFY_MAP_VIEW)(PVOID, PVOID, PVOID, SIZE_T, ULONG, ULONG);
typedef VOID     (NTAPI *PCHPE_NOTIFY_UNMAP_VIEW)(PVOID, BOOLEAN, NTSTATUS);
typedef VOID     (NTAPI *PCHPE_FLUSH_ICACHE_HEAVY)(const void *, SIZE_T);
typedef VOID     (NTAPI *PCHPE_FLUSH_ICACHE)(const void *, SIZE_T);
typedef VOID     (NTAPI *PCHPE_NOTIFY_MEMORY_DIRTY)(void *, SIZE_T);
typedef VOID     (NTAPI *PCHPE_NOTIFY_READ_FILE)(HANDLE, void *, SIZE_T, BOOLEAN, NTSTATUS);
typedef BOOLEAN  (WINAPI *PCHPE_IS_PROCESSOR_FEATURE_PRESENT)(UINT);
typedef VOID     (NTAPI *PCHPE_UPDATE_PROCESSOR_INFO)(PVOID);

typedef struct _IMAGE_ARM64EC_METADATA
{
    ULONG Version;
    ULONG CodeMap;
    ULONG CodeMapCount;
    ULONG CodeRangesToEntryPoints;
    ULONG RedirectionMetadata;
    ULONG DispatchCallNoRedirect;
    ULONG DispatchRet;
    ULONG DispatchCall;
    ULONG DispatchIcall;
    ULONG DispatchIcallCfg;
    ULONG AlternateEntryPoint;
    ULONG AuxiliaryIat;
    ULONG CodeRangesToEntryPointsCount;
    ULONG RedirectionMetadataCount;
    ULONG GetX64InformationFunctionPointer;
    ULONG SetX64InformationFunctionPointer;
    ULONG ExtraRfeTable;
    ULONG ExtraRfeTableSize;
    ULONG DispatchFptr;
    ULONG AuxiliaryIatCopy;
    ULONG Helper[9];
} IMAGE_ARM64EC_METADATA, *PIMAGE_ARM64EC_METADATA;

typedef struct _IMAGE_ARM64EC_REDIRECTION_ENTRY
{
    ULONG Source;
    ULONG Destination;
} IMAGE_ARM64EC_REDIRECTION_ENTRY, *PIMAGE_ARM64EC_REDIRECTION_ENTRY;

typedef struct _IMAGE_DYNAMIC_RELOCATION_TABLE
{
    ULONG Version;
    ULONG Size;
} IMAGE_DYNAMIC_RELOCATION_TABLE, *PIMAGE_DYNAMIC_RELOCATION_TABLE;

#pragma pack(push, 1)

typedef struct _IMAGE_DYNAMIC_RELOCATION64
{
    ULONGLONG Symbol;
    ULONG BaseRelocSize;
} IMAGE_DYNAMIC_RELOCATION64, *PIMAGE_DYNAMIC_RELOCATION64;

typedef struct _IMAGE_DYNAMIC_RELOCATION64_V2
{
    ULONG HeaderSize;
    ULONG FixupInfoSize;
    ULONGLONG Symbol;
    ULONG SymbolGroup;
    ULONG Flags;
} IMAGE_DYNAMIC_RELOCATION64_V2, *PIMAGE_DYNAMIC_RELOCATION64_V2;

#pragma pack(pop)

#define IMAGE_DYNAMIC_RELOCATION_ARM64X         0x00000006
#define IMAGE_DVRT_ARM64X_FIXUP_TYPE_ZEROFILL   0
#define IMAGE_DVRT_ARM64X_FIXUP_TYPE_VALUE      1
#define IMAGE_DVRT_ARM64X_FIXUP_TYPE_DELTA      2

typedef struct _IMAGE_CHPE_RANGE_ENTRY
{
    union
    {
        ULONG StartOffset;
        struct
        {
            ULONG NativeCode : 1;
            ULONG AddressBits : 31;
        } DUMMYSTRUCTNAME;
    } DUMMYUNIONNAME;
    ULONG Length;
} IMAGE_CHPE_RANGE_ENTRY, *PIMAGE_CHPE_RANGE_ENTRY;

#define CHPE_CONTEXT_AMD64_SIZE  0x1000
#define CHPE_CONTEXT_AMD64_LENGTH 0x4d0
#define CHPE_PEB_EC_CODE_BITMAP_OFFSET 0x368
#define CHPE_EC_CODE_BITMAP_SIZE (1ULL << 32)
#define CHPE_EC_CODE_BITMAP_INITIAL_COMMIT_SIZE 0x100000
#define CHPE_EC_CODE_BITMAP_PAGE_COUNT (CHPE_EC_CODE_BITMAP_SIZE / PAGE_SIZE)
#define CHPE_EC_CODE_BITMAP_PAGE_TRACKING_SIZE (CHPE_EC_CODE_BITMAP_PAGE_COUNT / 8)
#define CHPE_CROSS_PROCESS_WORK_LIST_SIZE 0x4000

/* Exported entry/dispatch trampolines (DATA exports, resolved at load time) */
typedef struct _CHPE_DISPATCH_TABLE
{
    PVOID DispatchJump;
    PVOID RetToEntryThunk;
    PVOID ExitToX64;
    PVOID BeginSimulation;
    PVOID BeginSimulationFromContext;
} CHPE_DISPATCH_TABLE, *PCHPE_DISPATCH_TABLE;

#if defined(_MSC_VER) && !defined(__clang__)
typedef VOID (NTAPI *PCHPE_BEGIN_SIMULATION)(VOID);
#else
typedef DECLSPEC_NORETURN VOID (NTAPI *PCHPE_BEGIN_SIMULATION)(VOID);
#endif

/* CHPE emulator state, stored in ntdll globals (per-process) */
static HMODULE ChpeEmulatorModule;
static VOID ChpepRegisterSyscallStubs(PVOID ImageBase);
static VOID ChpepRelinkPatchableImports(PVOID ImageBase);
static VOID ChpepResolvePatchableStubs(PVOID ImageBase);
static PCHPE_PROCESS_INIT              pChpeProcessInit;
static PCHPE_PROCESS_TERM              pChpeProcessTerm;
static PCHPE_THREAD_INIT               pChpeThreadInit;
static PCHPE_THREAD_TERM               pChpeThreadTerm;
static PCHPE_RESET_TO_CONSISTENT_STATE pChpeResetToConsistentState;
static PCHPE_NOTIFY_MEMORY_ALLOC       pChpeNotifyMemoryAlloc;
static PCHPE_NOTIFY_MEMORY_FREE        pChpeNotifyMemoryFree;
static PCHPE_NOTIFY_MEMORY_PROTECT     pChpeNotifyMemoryProtect;
static PCHPE_NOTIFY_MAP_VIEW           pChpeNotifyMapViewOfSection;
static PCHPE_NOTIFY_UNMAP_VIEW         pChpeNotifyUnmapViewOfSection;
static PCHPE_FLUSH_ICACHE_HEAVY        pChpeFlushInstructionCacheHeavy;
static PCHPE_FLUSH_ICACHE              pChpeFlushInstructionCache;
static PCHPE_NOTIFY_MEMORY_DIRTY       pChpeNotifyMemoryDirty;
static PCHPE_NOTIFY_READ_FILE          pChpeNotifyReadFile;
static PCHPE_IS_PROCESSOR_FEATURE_PRESENT pChpeIsProcessorFeaturePresent;
static PCHPE_UPDATE_PROCESSOR_INFO     pChpeUpdateProcessorInfo;
typedef NTSTATUS (NTAPI *PCHPE_DISPATCH_EXCEPTION_NATIVE)(PEXCEPTION_RECORD ExceptionRecord, PARM64_NT_CONTEXT NativeContext);
#if defined(_MSC_VER) && !defined(__clang__)
typedef VOID (NTAPI *PCHPE_EMULATION_DISPATCH)(PCONTEXT);
#else
typedef DECLSPEC_NORETURN VOID (NTAPI *PCHPE_EMULATION_DISPATCH)(PCONTEXT);
#endif
static PCHPE_DISPATCH_EXCEPTION_NATIVE pChpeDispatchExceptionNative;

static
BOOLEAN
NTAPI
ChpepDispatchMixedException(PEXCEPTION_RECORD ExceptionRecord,
                            PCONTEXT Context,
                            PBOOLEAN Handled);
static PCHPE_EMULATION_DISPATCH pChpeEmulationDispatch;
static CHPE_DISPATCH_TABLE             ChpeDispatchTable;

BOOLEAN NTAPI RtlCallVectoredExceptionHandlers(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT ContextRecord);
VOID NTAPI RtlCallVectoredContinueHandlers(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT ContextRecord);

/* Whether the CHPE emulator has been loaded for this process */
static BOOLEAN ChpeEmulatorLoaded = FALSE;
static BOOLEAN ChpeProcessInitialized = FALSE;
static PVOID volatile ChpeEcCodeBitmap;
static PULONGLONG volatile ChpeEcCodeBitmapCommitted;
static CHPEV2_PROCESS_INFO64 ChpeProcessInfoStorage;
static PCHPEV2_PROCESS_INFO64 ChpeProcessInfo;
static PVOID ChpePreviousFlsBitmap;
static BOOLEAN ChpeProcessorFeatures[PROCESSOR_FEATURE_MAX];

extern PVOID NtDllBase;
extern IMAGE_DOS_HEADER __ImageBase;

static const UNICODE_STRING ChpeDllName = RTL_CONSTANT_STRING(L"arm64ecfex.dll");

static
PIMAGE_ARM64EC_METADATA
ChpepGetArm64EcMetadata(PVOID ImageBase);

static
PIMAGE_NT_HEADERS
ChpepGetImageNtHeader(PVOID ImageBase)
{
    MEMORY_BASIC_INFORMATION MemoryInfo;
    SIZE_T ReturnLength;
    NTSTATUS Status;

    if (!ImageBase)
        return NULL;

    Status = ZwQueryVirtualMemory(NtCurrentProcess(), ImageBase, MemoryBasicInformation, &MemoryInfo, sizeof(MemoryInfo), &ReturnLength);
    if (!NT_SUCCESS(Status) ||
        MemoryInfo.AllocationBase != ImageBase ||
        MemoryInfo.Type != MEM_IMAGE)
    {
        return NULL;
    }

    return RtlImageNtHeader(ImageBase);
}

static
USHORT
ChpepGetImageMachine(PVOID ImageBase)
{
    PIMAGE_NT_HEADERS NtHeader;

    if (!ImageBase)
        return IMAGE_FILE_MACHINE_UNKNOWN;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader)
        return IMAGE_FILE_MACHINE_UNKNOWN;

    if (NtHeader->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 && ChpepGetArm64EcMetadata(ImageBase))
        return IMAGE_FILE_MACHINE_ARM64EC;

    return NtHeader->FileHeader.Machine;
}

USHORT
NTAPI
ChpeGetImageMachine(PVOID ImageBase)
{
    return ChpepGetImageMachine(ImageBase);
}

static
PCHPE_V2_CPU_AREA_INFO *
ChpepGetTebCpuAreaSlot(VOID)
{
    return (PCHPE_V2_CPU_AREA_INFO *)((PBYTE)NtCurrentTeb() +
                                      CHPE_TEB_CPU_AREA_OFFSET);
}

static
PCHPE_V2_CPU_AREA_INFO
ChpepGetCurrentCpuArea(VOID)
{
    return *ChpepGetTebCpuAreaSlot();
}

static
BOOLEAN
ChpepIsCurrentThreadInitialized(VOID)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea = ChpepGetCurrentCpuArea();

    return CpuArea && CpuArea->EmulatorData[1];
}

static
PCHPE_V2_CPU_AREA_INFO
ChpepEnterCurrentThreadCallback(VOID)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea = ChpepGetCurrentCpuArea();

    if (!CpuArea ||
        !CpuArea->EmulatorData[1] ||
        CpuArea->InSimulation ||
        CpuArea->InSyscallCallback)
        return NULL;

    CpuArea->InSyscallCallback = TRUE;
    return CpuArea;
}

static
VOID
ChpepLeaveCurrentThreadCallback(PCHPE_V2_CPU_AREA_INFO CpuArea)
{
    CONTEXT Context;

    CpuArea->InSyscallCallback = FALSE;

    /*
     * A suspend can race with an emulator callback.  The kernel sets the
     * doorbell while the callback is non-suspendable; re-entering NtContinue
     * after dropping the guard gives FEX a safe point at which to reconstruct
     * and suspend the guest context.
     *
     * Keep the callback-state and context-flag checks aligned with the
     * Windows 11 ARM64EC NTDLL callback epilogue.
     */
    if (CpuArea->SuspendDoorbell &&
        *CpuArea->SuspendDoorbell &&
        !CpuArea->InSimulation &&
        !CpuArea->InSyscallCallback &&
        !CpuArea->CriticalLockHeld)
    {
        RtlCaptureContext(&Context);
        Context.ContextFlags = CONTEXT_ARM64;
        if (*CpuArea->SuspendDoorbell)
            NtContinue(&Context, FALSE);
    }
}

PVOID
NTAPI
ChpeEnterEmulatorCallback(VOID)
{
    if (!ChpeIsEmulatorReady())
        return NULL;

    return ChpepEnterCurrentThreadCallback();
}

VOID
NTAPI
ChpeLeaveEmulatorCallback(PVOID CallbackToken)
{
    if (CallbackToken)
        ChpepLeaveCurrentThreadCallback(CallbackToken);
}

static
PVOID *
ChpepGetPebEcCodeBitmapSlot(VOID)
{
    C_ASSERT(FIELD_OFFSET(PEB, EcCodeBitMap) == CHPE_PEB_EC_CODE_BITMAP_OFFSET);
    return &NtCurrentPeb()->EcCodeBitMap;
}

static
ULONG_PTR
ChpepEcCodeBitmapOffset(ULONG_PTR Address)
{
    return (Address >> 15) & 0x1FFFFFFFFFFF8ULL;
}

static
BOOLEAN
ChpepIsExecutableProtection(ULONG Protect)
{
    return (Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

static
NTSTATUS
ChpepCreateEcCodeBitmapTracking(VOID)
{
    PVOID Tracking = NULL;
    SIZE_T RegionSize = CHPE_EC_CODE_BITMAP_PAGE_TRACKING_SIZE;
    NTSTATUS Status;
    ULONG_PTR InitialPages;

    if (ChpeEcCodeBitmapCommitted)
        return STATUS_SUCCESS;

    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Tracking, 0, &RegionSize, MEM_RESERVE | MEM_COMMIT | MEM_TOP_DOWN, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return Status;

    InitialPages = CHPE_EC_CODE_BITMAP_INITIAL_COMMIT_SIZE / PAGE_SIZE;
    RtlFillMemory(Tracking, InitialPages / 8, 0xFF);

    if (InterlockedCompareExchangePointer((PVOID volatile *)&ChpeEcCodeBitmapCommitted, Tracking, NULL) != NULL)
    {
        RegionSize = 0;
        ZwFreeVirtualMemory(NtCurrentProcess(), &Tracking, &RegionSize, MEM_RELEASE);
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
ChpepEnsureProcessData(VOID)
{
    PVOID *EcCodeBitmapSlot = ChpepGetPebEcCodeBitmapSlot();
    PVOID EcCodeBitmap = NULL;
    PVOID CommitBase;
    PVOID ExistingBitmap;
    SIZE_T RegionSize = CHPE_EC_CODE_BITMAP_SIZE;
    NTSTATUS Status;

    ExistingBitmap = InterlockedCompareExchangePointer(EcCodeBitmapSlot, NULL, NULL);
    if (ExistingBitmap)
    {
        InterlockedCompareExchangePointer(&ChpeEcCodeBitmap, ExistingBitmap, NULL);
        return ChpepCreateEcCodeBitmapTracking();
    }

    /* Keep the low address range available for fixed system mappings used by
     * both native and emulated process initialization. */
    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &EcCodeBitmap, 0, &RegionSize, MEM_RESERVE | MEM_TOP_DOWN, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("CHPE: EC bitmap reserve failed, Status = 0x%08lx, Base = %p, Size = %Iu\n", Status, EcCodeBitmap, RegionSize);
        return Status;
    }

    CommitBase = EcCodeBitmap;
    RegionSize = CHPE_EC_CODE_BITMAP_INITIAL_COMMIT_SIZE;
    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &CommitBase, 0, &RegionSize, MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        SIZE_T FreeSize = 0;

        DPRINT1("CHPE: EC bitmap initial commit failed, Status = 0x%08lx, Reserve = %p, Commit = %p, Size = %Iu\n", Status, EcCodeBitmap, CommitBase, RegionSize);
        ZwFreeVirtualMemory(NtCurrentProcess(), &EcCodeBitmap, &FreeSize, MEM_RELEASE);
        return Status;
    }

    ExistingBitmap = InterlockedCompareExchangePointer(EcCodeBitmapSlot, EcCodeBitmap, NULL);
    if (ExistingBitmap)
    {
        SIZE_T FreeSize = 0;

        ZwFreeVirtualMemory(NtCurrentProcess(), &EcCodeBitmap, &FreeSize, MEM_RELEASE);
        EcCodeBitmap = ExistingBitmap;
    }

    InterlockedCompareExchangePointer(&ChpeEcCodeBitmap, EcCodeBitmap, NULL);
    return ChpepCreateEcCodeBitmapTracking();
}

static
BOOLEAN
ChpepIsEcCodeBitmapPageCommitted(ULONG_PTR BitmapPage)
{
    PULONGLONG Tracking = ChpeEcCodeBitmapCommitted;

    if (!Tracking || BitmapPage >= CHPE_EC_CODE_BITMAP_PAGE_COUNT)
        return FALSE;

    return (Tracking[BitmapPage / 64] & (1ULL << (BitmapPage & 63))) != 0;
}

static
VOID
ChpepSetEcCodeBitmapPagesCommitted(ULONG_PTR FirstBitmapPage,
                                   ULONG_PTR LastBitmapPage)
{
    PULONGLONG Tracking = ChpeEcCodeBitmapCommitted;
    ULONG_PTR BitmapPage;

    for (BitmapPage = FirstBitmapPage; BitmapPage <= LastBitmapPage; ++BitmapPage)
        InterlockedOr64((PLONG64)&Tracking[BitmapPage / 64], 1LL << (BitmapPage & 63));
}

static
BOOLEAN
ChpepCommitEcCodeBitmapRange(ULONG_PTR Address,
                             SIZE_T Length)
{
    PBYTE BitmapBase;
    ULONG_PTR StartOffset, EndOffset, CommitStart, CommitEnd, FirstPage, LastPage;
    PVOID CommitBase;
    SIZE_T CommitSize;
    NTSTATUS Status;

    if (!Length)
        return TRUE;

    if (!NT_SUCCESS(ChpepEnsureProcessData()))
        return FALSE;

    if (Address + Length - 1 < Address)
        return FALSE;

    BitmapBase = *ChpepGetPebEcCodeBitmapSlot();
    if (!BitmapBase)
        return FALSE;

    StartOffset = ChpepEcCodeBitmapOffset(Address);
    EndOffset = ChpepEcCodeBitmapOffset(Address + Length - 1) + sizeof(ULONGLONG);
    if (EndOffset < StartOffset || EndOffset > CHPE_EC_CODE_BITMAP_SIZE)
        return FALSE;

    CommitStart = StartOffset & ~((ULONG_PTR)PAGE_SIZE - 1);
    CommitEnd = (EndOffset + PAGE_SIZE - 1) & ~((ULONG_PTR)PAGE_SIZE - 1);
    if (CommitEnd < CommitStart)
        return FALSE;

    if (!ChpeEcCodeBitmapCommitted && !NT_SUCCESS(ChpepCreateEcCodeBitmapTracking()))
        return FALSE;

    FirstPage = CommitStart >> PAGE_SHIFT;
    LastPage = (CommitEnd >> PAGE_SHIFT) - 1;
    while (FirstPage <= LastPage)
    {
        ULONG_PTR RunEnd;

        if (ChpepIsEcCodeBitmapPageCommitted(FirstPage))
        {
            FirstPage++;
            continue;
        }

        RunEnd = FirstPage;
        while (RunEnd < LastPage && !ChpepIsEcCodeBitmapPageCommitted(RunEnd + 1))
            RunEnd++;

        CommitBase = BitmapBase + (FirstPage << PAGE_SHIFT);
        CommitSize = (RunEnd - FirstPage + 1) << PAGE_SHIFT;
        Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &CommitBase, 0, &CommitSize, MEM_COMMIT, PAGE_READWRITE);
        if (!NT_SUCCESS(Status) && Status != STATUS_ALREADY_COMMITTED)
        {
            DPRINT1("CHPE: EC bitmap range commit failed, Status = 0x%08lx, Bitmap = %p, Address = %p, Length = %Iu, Commit = %p, Size = %Iu\n", Status, BitmapBase, (PVOID)Address, Length, CommitBase, CommitSize);
            return FALSE;
        }

        ChpepSetEcCodeBitmapPagesCommitted(FirstPage, RunEnd);
        FirstPage = RunEnd + 1;
    }

    return TRUE;
}

static
VOID
ChpepFreeProcessData(VOID)
{
    PVOID *EcCodeBitmapSlot = ChpepGetPebEcCodeBitmapSlot();

    if (*EcCodeBitmapSlot == ChpeEcCodeBitmap)
        *EcCodeBitmapSlot = NULL;

    if (ChpeEcCodeBitmap)
    {
        PVOID BaseAddress = ChpeEcCodeBitmap;
        SIZE_T RegionSize = 0;

        ZwFreeVirtualMemory(NtCurrentProcess(), &BaseAddress, &RegionSize, MEM_RELEASE);
        ChpeEcCodeBitmap = NULL;
    }

    if (ChpeEcCodeBitmapCommitted)
    {
        PVOID BaseAddress = ChpeEcCodeBitmapCommitted;
        SIZE_T RegionSize = 0;

        ChpeEcCodeBitmapCommitted = NULL;
        ZwFreeVirtualMemory(NtCurrentProcess(), &BaseAddress, &RegionSize, MEM_RELEASE);
    }
}

/*
 * ARM64EC uses the PEB FlsBitmap/ChpeV2ProcessInfo union for a discoverable
 * shared work queue.  NTDLL keeps the actual FLS bitmap in process-global
 * state, so publishing this pointer does not consume or corrupt FLS state.
 *
 * Queue layout and initialization are adapted from Wine
 * dlls/ntdll/signal_arm64ec.c.
 * Copyright 2023 Alexandre Julliard.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
static
NTSTATUS
ChpepCreateCrossProcessWorkList(VOID)
{
    PCHPEV2_PROCESS_INFO64 Info = &ChpeProcessInfoStorage;
    PCROSS_PROCESS_WORK_LIST List = NULL;
    PCROSS_PROCESS_WORK_ENTRY Entry, End;
    LARGE_INTEGER MaximumSize;
    SIZE_T ViewSize;
    HANDLE Section = NULL;
    NTSTATUS Status;

    if (ChpeProcessInfo)
        return STATUS_SUCCESS;

    MaximumSize.QuadPart = CHPE_CROSS_PROCESS_WORK_LIST_SIZE;
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &MaximumSize, PAGE_READWRITE, SEC_COMMIT, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    ViewSize = CHPE_CROSS_PROCESS_WORK_LIST_SIZE;
    Status = NtMapViewOfSection(Section, NtCurrentProcess(), (PVOID *)&List, 0, 0, NULL, &ViewSize, ViewShare, MEM_TOP_DOWN, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        NtClose(Section);
        return Status;
    }

    End = (PCROSS_PROCESS_WORK_ENTRY)((PBYTE)List + ViewSize);
    for (Entry = List->entries; Entry + 1 <= End; ++Entry)
        RtlWow64PushCrossProcessWorkOntoFreeList(&List->free_list, Entry);

    RtlZeroMemory(Info, sizeof(*Info));
    Info->NativeMachineType = IMAGE_FILE_MACHINE_ARM64;
    Info->EmulatedMachineType = IMAGE_FILE_MACHINE_AMD64;
    Info->SectionHandle = (ULONGLONG)(ULONG_PTR)Section;
    Info->CrossProcessWorkList = (ULONGLONG)(ULONG_PTR)List;
    ChpeProcessInfo = Info;
    MemoryBarrier();
    ChpePreviousFlsBitmap = InterlockedExchangePointer((PVOID volatile *)&NtCurrentPeb()->ChpeV2ProcessInfo, Info);
    return STATUS_SUCCESS;
}

static
VOID
ChpepFreeCrossProcessWorkList(VOID)
{
    PCHPEV2_PROCESS_INFO64 Info = ChpeProcessInfo;
    PVOID List;
    HANDLE Section;

    if (!Info)
        return;

    InterlockedCompareExchangePointer((PVOID volatile *)&NtCurrentPeb()->ChpeV2ProcessInfo, ChpePreviousFlsBitmap, Info);
    MemoryBarrier();
    List = (PVOID)(ULONG_PTR)Info->CrossProcessWorkList;
    Section = (HANDLE)(ULONG_PTR)Info->SectionHandle;
    ChpeProcessInfo = NULL;
    ChpePreviousFlsBitmap = NULL;

    if (List)
        NtUnmapViewOfSection(NtCurrentProcess(), List);
    if (Section)
        NtClose(Section);
    RtlZeroMemory(Info, sizeof(*Info));
}

static
PIMAGE_ARM64EC_METADATA
ChpepGetArm64EcMetadata(PVOID ImageBase)
{
    PIMAGE_NT_HEADERS NtHeader;
    PIMAGE_LOAD_CONFIG_DIRECTORY LoadConfig;
    ULONG ConfigSize, SizeOfImage;
    ULONG_PTR ImageStart, ImageEnd, Candidate;
    PIMAGE_ARM64EC_METADATA Metadata;

    if (!ImageBase)
        return NULL;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader ||
        (NtHeader->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 &&
         NtHeader->FileHeader.Machine != IMAGE_FILE_MACHINE_ARM64EC))
    {
        return NULL;
    }

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    if (SizeOfImage < sizeof(*Metadata))
        return NULL;

    ImageStart = (ULONG_PTR)ImageBase;
    ImageEnd = ImageStart + SizeOfImage;
    if (ImageEnd < ImageStart)
        return NULL;

    LoadConfig = RtlImageDirectoryEntryToData(ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG, &ConfigSize);
    if (!LoadConfig ||
        ConfigSize < RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY, CHPEMetadataPointer))
        return NULL;

    Candidate = (ULONG_PTR)LoadConfig->CHPEMetadataPointer;
    if (Candidate < ImageStart || Candidate > ImageEnd - sizeof(*Metadata))
        return NULL;

    Metadata = (PIMAGE_ARM64EC_METADATA)Candidate;
    if (Metadata->Version < 1 || Metadata->Version > 2 ||
        !Metadata->CodeMap ||
        !Metadata->CodeMapCount ||
        Metadata->CodeMap >= SizeOfImage ||
        Metadata->CodeMapCount >
        (SizeOfImage - Metadata->CodeMap) / sizeof(IMAGE_CHPE_RANGE_ENTRY))
    {
        return NULL;
    }

    return Metadata;
}

static
BOOLEAN
ChpepSetEcCodePage(ULONG_PTR Page,
                   BOOLEAN Mark)
{
    PVOID BitmapBase;
    volatile LONGLONG *Bitmap;
    ULONG_PTR Index;
    ULONGLONG Mask;

    BitmapBase = *ChpepGetPebEcCodeBitmapSlot();
    if (!BitmapBase)
        return FALSE;

    Index = Page / 64;
    if (((Index + 1) * sizeof(ULONGLONG)) > CHPE_EC_CODE_BITMAP_SIZE)
        return FALSE;

    Bitmap = (volatile LONGLONG *)BitmapBase;
    Mask = 1ULL << (Page & 63);
    if (Mark)
        InterlockedOr64(&Bitmap[Index], (LONGLONG)Mask);
    else
        InterlockedAnd64(&Bitmap[Index], (LONGLONG)~Mask);

    return TRUE;
}

static
BOOLEAN
ChpepSetEcCodeRange(
    ULONG_PTR BaseAddress,
    SIZE_T Offset,
    SIZE_T Length,
    BOOLEAN Mark,
    BOOLEAN CommitBitmap)
{
    ULONG_PTR Address, EndAddress, Page, EndPage;

    if (!Length)
        return TRUE;

    if (Offset > MAXULONG_PTR - BaseAddress)
        return FALSE;

    Address = BaseAddress + Offset;
    if (Length - 1 > MAXULONG_PTR - Address)
        return FALSE;

    EndAddress = Address + Length - 1;
    if (CommitBitmap && !ChpepCommitEcCodeBitmapRange(Address, Length))
        return FALSE;

    Page = Address >> PAGE_SHIFT;
    EndPage = EndAddress >> PAGE_SHIFT;

    while (Page <= EndPage)
    {
        ULONG_PTR BitmapPage = Page >> (PAGE_SHIFT + 3);
        ULONG_PTR NextBitmapPageStart = (BitmapPage + 1) << (PAGE_SHIFT + 3);
        ULONG_PTR RunEnd = min(EndPage, NextBitmapPageStart - 1);

        if (!ChpepIsEcCodeBitmapPageCommitted(BitmapPage))
        {
            if (CommitBitmap)
                return FALSE;
            Page = NextBitmapPageStart;
            continue;
        }

        for (; Page <= RunEnd; ++Page)
        {
            if (!ChpepSetEcCodePage(Page, Mark))
                return FALSE;
        }
    }

    return TRUE;
}

static
BOOLEAN
ChpepMarkEcCodeRange(ULONG_PTR BaseAddress,
                     SIZE_T Offset,
                     SIZE_T Length)
{
    return ChpepSetEcCodeRange(BaseAddress, Offset, Length, TRUE, TRUE);
}

static
BOOLEAN
ChpepClearEcCodeRange(ULONG_PTR BaseAddress,
                      SIZE_T Offset,
                      SIZE_T Length)
{
    return ChpepSetEcCodeRange(BaseAddress, Offset, Length, FALSE, TRUE);
}

static
BOOLEAN
ChpepClearEcCodeRangeIfCommitted(ULONG_PTR BaseAddress,
                                 SIZE_T Offset,
                                 SIZE_T Length)
{
    return ChpepSetEcCodeRange(BaseAddress, Offset, Length, FALSE, FALSE);
}

BOOLEAN
NTAPI
ChpeMarkEcCodeRange(PVOID Address,
                    SIZE_T Length)
{
    if (!Address)
        return FALSE;

    return ChpepMarkEcCodeRange((ULONG_PTR)Address, 0, Length);
}

BOOLEAN
NTAPI
RtlIsEcCode(ULONG_PTR CodeAddress)
{
    PVOID BitmapBase;
    PULONGLONG Bitmap;
    ULONG_PTR Page, Index;

    BitmapBase = *ChpepGetPebEcCodeBitmapSlot();
    if (!BitmapBase)
        return FALSE;

    Page = CodeAddress >> PAGE_SHIFT;
    Index = Page / 64;
    if (((Index + 1) * sizeof(ULONGLONG)) > CHPE_EC_CODE_BITMAP_SIZE)
        return FALSE;

    if (!ChpepIsEcCodeBitmapPageCommitted(Page >> (PAGE_SHIFT + 3)))
        return FALSE;

    Bitmap = (PULONGLONG)BitmapBase;
    return (Bitmap[Index] & (1ULL << (Page & 63))) != 0;
}

static
BOOLEAN
ChpepSetImageExecuteSections(PVOID ImageBase,
                             PIMAGE_NT_HEADERS NtHeader,
                             BOOLEAN Mark)
{
    PIMAGE_SECTION_HEADER Section;
    ULONG Index, StartRva, Length, SizeOfImage;

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    Section = IMAGE_FIRST_SECTION(NtHeader);
    for (Index = 0; Index < NtHeader->FileHeader.NumberOfSections; ++Index)
    {
        if (!(Section[Index].Characteristics & IMAGE_SCN_MEM_EXECUTE))
            continue;

        StartRva = Section[Index].VirtualAddress;
        Length = Section[Index].Misc.VirtualSize;
        if (Length < Section[Index].SizeOfRawData)
            Length = Section[Index].SizeOfRawData;

        if (!Length || StartRva >= SizeOfImage)
            continue;

        if (Length > SizeOfImage - StartRva)
            Length = SizeOfImage - StartRva;

        if (!ChpepSetEcCodeRange((ULONG_PTR)ImageBase, StartRva, Length, Mark, TRUE))
            return FALSE;
    }

    return TRUE;
}

static
BOOLEAN
ChpepWritePointer(PVOID Address,
                  PVOID Value)
{
    PVOID ProtectBase;
    SIZE_T ProtectSize;
    ULONG OldProtect, IgnoredProtect;
    NTSTATUS Status;

    ProtectBase = Address;
    ProtectSize = sizeof(PVOID);
    Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                    &ProtectBase,
                                    &ProtectSize,
                                    PAGE_READWRITE,
                                    &OldProtect);
    if (!NT_SUCCESS(Status))
        return FALSE;

    *(PVOID *)Address = Value;

    ProtectBase = Address;
    ProtectSize = sizeof(PVOID);
    NtProtectVirtualMemory(NtCurrentProcess(),
                           &ProtectBase,
                           &ProtectSize,
                           OldProtect,
                           &IgnoredProtect);

    return TRUE;
}

static
BOOLEAN
ChpepPatchArm64EcPointer(PVOID ImageBase,
                        ULONG SizeOfImage,
                        ULONG Rva,
                        PVOID Value)
{
    if (!ImageBase || !Value || !Rva || SizeOfImage < sizeof(PVOID) || Rva > SizeOfImage - sizeof(PVOID))
        return FALSE;

    return ChpepWritePointer((PBYTE)ImageBase + Rva, Value);
}

#define CHPE_SYSCALL_STUB_SIZE  32
#define CHPE_SYSCALL_STUB_COUNT 0x400

typedef struct _CHPE_SYSCALL_STUB
{
    ULONG64 Code;
    PVOID Target;
} CHPE_SYSCALL_STUB;
C_ASSERT(sizeof(CHPE_SYSCALL_STUB) * 2 == CHPE_SYSCALL_STUB_SIZE);

/* The original code of the x64 system call stubs and the native functions behind them, by position */
CHPE_SYSCALL_STUB ChpepSyscallStubs[CHPE_SYSCALL_STUB_COUNT];
ULONG_PTR ChpepSyscallStubStart;
static ULONG_PTR ChpepSyscallStubEnd;

/*
 * Resolve indirect ARM64EC calls without entering FEX when the target is
 * native code or one of the standard hybrid/import forwarding thunks.
 *
 * Adapted from Wine dlls/ntdll/signal_arm64ec.c.
 * Copyright 1999, 2005, 2023 Alexandre Julliard.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#if !defined(_MSC_VER) || defined(__clang__)
static
VOID
__attribute__((naked))
ChpepArm64EcCheckCall(VOID)
{
    __asm__ volatile(
        "1:\n"
        "ldr x16, [x18, #0x60]\n"
        "ldr x16, [x16, #0x368]\n"
        "cbz x16, 4f\n"
        "lsr x17, x11, #18\n"
        "ldr x16, [x16, x17, lsl #3]\n"
        "lsr x9, x11, #12\n"
        "lsr x16, x16, x9\n"
        "tbnz x16, #0, 5f\n"
        "tst x11, #15\n"
        "b.ne 3f\n"
        "ldr x16, [x11]\n"
        "ldr x17, 6f\n"
        "cmp x16, x17\n"
        "b.ne 2f\n"
        "ldr x16, [x11, #8]\n"
        "ldr x17, 7f\n"
        "eor x17, x16, x17\n"
        "tst x17, #0xffff\n"
        "b.ne 4f\n"
        "add x11, x11, #14\n"
        "lsr x9, x16, #16\n"
        "add x11, x11, w9, sxtw\n"
        "ret\n"
        "2:\n"
        "adrp x17, ChpepSyscallStubStart\n"
        "ldr x17, [x17, :lo12:ChpepSyscallStubStart]\n"
        "sub x9, x11, x17\n"
        "tst x9, #31\n"
        "b.ne 3f\n"
        "cmp x9, %0\n"
        "b.hs 3f\n"
        "adrp x17, ChpepSyscallStubs\n"
        "add x17, x17, :lo12:ChpepSyscallStubs\n"
        "add x17, x17, x9, lsr #1\n"
        "ldr x9, [x17]\n"
        "cmp x16, x9\n"
        "b.ne 4f\n"
        "ldr w16, [x11, #8]\n"
        "ldr w9, 8f\n"
        "cmp w16, w9\n"
        "b.ne 4f\n"
        "ldr x17, [x17, #8]\n"
        "cbz x17, 4f\n"
        "mov x11, x17\n"
        "ret\n"
        "3:\n"
        "ldrb w16, [x11]\n"
        "cmp w16, #0xff\n"
        "b.ne 4f\n"
        "ldrb w16, [x11, #1]\n"
        "cmp w16, #0x25\n"
        "b.ne 4f\n"
        "ldr w9, [x11, #2]\n"
        "add x16, x11, #6\n"
        "ldr x11, [x16, w9, sxtw]\n"
        "b 1b\n"
        "4:\n"
        "mov x9, x11\n"
        "mov x11, x10\n"
        "5:\n"
        "ret\n"
        ".balign 8\n"
        "6:\n"
        ".byte 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x20, 0x55\n"
        "7:\n"
        ".byte 0x5d, 0xe9, 0, 0, 0, 0, 0, 0\n"
        "8:\n"
        ".byte 0x0f, 0x05, 0xc3, 0x90\n"
        :: "i" (CHPE_SYSCALL_STUB_COUNT * CHPE_SYSCALL_STUB_SIZE));
}
#else
VOID
ChpepArm64EcCheckCall(VOID);
#endif

/*
 * The MXCSR/FPCR/FPSR conversion and x64 information helpers below are
 * derived from Wine dlls/ntdll/unwind.h and signal_arm64ec.c.
 *
 * Copyright 1999, 2005, 2023 Alexandre Julliard
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
static
ULONG64
ChpepMxCsrToFpCsr(ULONG MxCsr)
{
    ULONG Fpcr = 0, Fpsr = 0;

    if (MxCsr & 0x0001) Fpsr |= 0x0001;
    if (MxCsr & 0x0002) Fpsr |= 0x0080;
    if (MxCsr & 0x0004) Fpsr |= 0x0002;
    if (MxCsr & 0x0008) Fpsr |= 0x0004;
    if (MxCsr & 0x0010) Fpsr |= 0x0008;
    if (MxCsr & 0x0020) Fpsr |= 0x0010;

    if (MxCsr & 0x0040) Fpcr |= 0x00080000;
    if (!(MxCsr & 0x0080)) Fpcr |= 0x00000100;
    if (!(MxCsr & 0x0100)) Fpcr |= 0x00008000;
    if (!(MxCsr & 0x0200)) Fpcr |= 0x00000200;
    if (!(MxCsr & 0x0400)) Fpcr |= 0x00000400;
    if (!(MxCsr & 0x0800)) Fpcr |= 0x00000800;
    if (!(MxCsr & 0x1000)) Fpcr |= 0x00001000;
    if (MxCsr & 0x2000) Fpcr |= 0x00800000;
    if (MxCsr & 0x4000) Fpcr |= 0x00400000;
    if (MxCsr & 0x8000) Fpcr |= 0x01000000;

    return Fpcr | ((ULONG64)Fpsr << 32);
}

static
ULONG
ChpepFpCsrToMxCsr(ULONG Fpcr,
                  ULONG Fpsr)
{
    ULONG MxCsr = 0;

    if (Fpsr & 0x0001) MxCsr |= 0x0001;
    if (Fpsr & 0x0002) MxCsr |= 0x0004;
    if (Fpsr & 0x0004) MxCsr |= 0x0008;
    if (Fpsr & 0x0008) MxCsr |= 0x0010;
    if (Fpsr & 0x0010) MxCsr |= 0x0020;
    if (Fpsr & 0x0080) MxCsr |= 0x0002;

    if (Fpcr & 0x00080000) MxCsr |= 0x0040;
    if (!(Fpcr & 0x00000100)) MxCsr |= 0x0080;
    if (!(Fpcr & 0x00000200)) MxCsr |= 0x0200;
    if (!(Fpcr & 0x00000400)) MxCsr |= 0x0400;
    if (!(Fpcr & 0x00000800)) MxCsr |= 0x0800;
    if (!(Fpcr & 0x00001000)) MxCsr |= 0x1000;
    if (!(Fpcr & 0x00008000)) MxCsr |= 0x0100;
    if (Fpcr & 0x00400000) MxCsr |= 0x4000;
    if (Fpcr & 0x00800000) MxCsr |= 0x2000;
    if (Fpcr & 0x01000000) MxCsr |= 0x8000;

    return MxCsr;
}

static
NTSTATUS
NTAPI
ChpepGetX64Information(ULONG Type,
                       PVOID Output,
                       PVOID ExtraInformation)
{
    ULONG64 Fpcr, Fpsr;

    UNREFERENCED_PARAMETER(ExtraInformation);

    switch (Type)
    {
        case 0:
            Fpcr = ARM64_READ_SYSREG(FPCR);
            Fpsr = ARM64_READ_SYSREG(FPSR);
            *(PULONG)Output = ChpepFpCsrToMxCsr((ULONG)Fpcr, (ULONG)Fpsr);
            return STATUS_SUCCESS;

        case 2:
            *(PULONG)Output = 0x27F;
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static
NTSTATUS
NTAPI
ChpepSetX64Information(ULONG Type,
                       ULONG_PTR Input,
                       PVOID ExtraInformation)
{
    ULONG64 FpCsr;

    UNREFERENCED_PARAMETER(ExtraInformation);

    if (Type != 0)
        return STATUS_INVALID_PARAMETER;

    FpCsr = ChpepMxCsrToFpCsr((ULONG)Input);
    ARM64_WRITE_SYSREG(FPCR, FpCsr);
    ARM64_WRITE_SYSREG(FPSR, FpCsr >> 32);
    return STATUS_SUCCESS;
}

static
VOID
ChpepPatchArm64EcDispatchHelpers(PVOID ImageBase,
                                 ULONG SizeOfImage,
                                 PIMAGE_ARM64EC_METADATA Metadata)
{
    PVOID CheckTarget = ChpepArm64EcCheckCall;

    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->DispatchCall, CheckTarget);
    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->DispatchIcall, CheckTarget);
    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->DispatchIcallCfg, CheckTarget);
    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->GetX64InformationFunctionPointer, ChpepGetX64Information);
    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->SetX64InformationFunctionPointer, ChpepSetX64Information);

    if (!ChpeEmulatorLoaded)
        return;

    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->DispatchCallNoRedirect, ChpeDispatchTable.ExitToX64);
    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->DispatchRet, ChpeDispatchTable.RetToEntryThunk);
    ChpepPatchArm64EcPointer(ImageBase, SizeOfImage, Metadata->DispatchFptr, ChpeDispatchTable.DispatchJump);
}

BOOLEAN
NTAPI
ChpeRegisterArm64EcImage(PVOID ImageBase)
{
    PIMAGE_ARM64EC_METADATA Metadata;
    PIMAGE_CHPE_RANGE_ENTRY Range;
    PIMAGE_NT_HEADERS NtHeader;
    ULONG Index, StartRva, Length, SizeOfImage;

    Metadata = ChpepGetArm64EcMetadata(ImageBase);
    if (!Metadata)
        return FALSE;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader)
        return FALSE;

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    if (!NT_SUCCESS(ChpepEnsureProcessData()))
        return FALSE;

    ChpepPatchArm64EcDispatchHelpers(ImageBase, SizeOfImage, Metadata);

    Range = (PIMAGE_CHPE_RANGE_ENTRY)((PBYTE)ImageBase + Metadata->CodeMap);
    for (Index = 0; Index < Metadata->CodeMapCount; ++Index)
    {
        StartRva = Range[Index].StartOffset & ~1UL;
        Length = Range[Index].Length;

        if (!Length)
            continue;

        if (StartRva >= SizeOfImage || Length > SizeOfImage - StartRva)
            return FALSE;

        if (!ChpepSetEcCodeRange((ULONG_PTR)ImageBase, StartRva, Length, (Range[Index].StartOffset & 1) != 0, TRUE))
            return FALSE;
    }

    return TRUE;
}

static
VOID
ChpepClearImageCodeRanges(PVOID ImageBase)
{
    PIMAGE_NT_HEADERS NtHeader;
    PIMAGE_ARM64EC_METADATA Metadata;
    PIMAGE_CHPE_RANGE_ENTRY Range;
    ULONG Index, StartRva, Length, SizeOfImage;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader)
        return;

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    Metadata = ChpepGetArm64EcMetadata(ImageBase);
    if (!Metadata)
    {
        ChpepSetImageExecuteSections(ImageBase, NtHeader, FALSE);
        return;
    }

    Range = (PIMAGE_CHPE_RANGE_ENTRY)((PBYTE)ImageBase + Metadata->CodeMap);
    for (Index = 0; Index < Metadata->CodeMapCount; ++Index)
    {
        StartRva = Range[Index].StartOffset & ~1UL;
        Length = Range[Index].Length;
        if (!Length || StartRva >= SizeOfImage)
            continue;

        if (Length > SizeOfImage - StartRva)
            Length = SizeOfImage - StartRva;

        ChpepClearEcCodeRange((ULONG_PTR)ImageBase, StartRva, Length);
    }
}

BOOLEAN
NTAPI
ChpeRegisterImageCodeRanges(PVOID ImageBase)
{
    PIMAGE_NT_HEADERS NtHeader;
    USHORT Machine;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader)
        return FALSE;

    Machine = ChpepGetImageMachine(ImageBase);
    if (Machine == IMAGE_FILE_MACHINE_ARM64EC)
        return ChpeRegisterArm64EcImage(ImageBase);

    if (!NT_SUCCESS(ChpepEnsureProcessData()))
        return FALSE;

    if (Machine == IMAGE_FILE_MACHINE_AMD64)
        return ChpepSetImageExecuteSections(ImageBase, NtHeader, FALSE);

    if (Machine == IMAGE_FILE_MACHINE_ARM64)
    {
        if (ImageBase != NtDllBase && ImageBase != (PVOID)&__ImageBase)
        {
            DPRINT1("CHPE: native ARM64 image %p has no entry thunks, refusing to mark as EC code\n", ImageBase);
            return FALSE;
        }

        return ChpepSetImageExecuteSections(ImageBase, NtHeader, TRUE);
    }

    return TRUE;
}

static
VOID
ChpepRegisterNativeRuntimeImages(VOID)
{
    PPEB Peb = NtCurrentPeb();
    PLIST_ENTRY ListHead, ListEntry;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PVOID CurrentNtDllBase = &__ImageBase;

    ChpeRegisterImageCodeRanges(CurrentNtDllBase);
    if (NtDllBase && NtDllBase != CurrentNtDllBase)
        ChpeRegisterImageCodeRanges(NtDllBase);

    if (!Peb->Ldr)
        return;

    ListHead = &Peb->Ldr->InLoadOrderModuleList;
    for (ListEntry = ListHead->Flink; ListEntry != ListHead; ListEntry = ListEntry->Flink)
    {
        LdrEntry = CONTAINING_RECORD(ListEntry, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        ChpeRegisterImageCodeRanges(LdrEntry->DllBase);
    }
}

static
VOID
ChpepFreeCurrentCpuArea(VOID)
{
    PCHPE_V2_CPU_AREA_INFO *Slot = ChpepGetTebCpuAreaSlot();
    PCHPE_V2_CPU_AREA_INFO CpuArea = *Slot;

    if (!CpuArea)
        return;

    if (CpuArea->ContextAmd64)
        RtlFreeHeap(RtlGetProcessHeap(), 0, CpuArea->ContextAmd64);

    RtlFreeHeap(RtlGetProcessHeap(), 0, CpuArea);
    *Slot = NULL;
}

static
NTSTATUS
ChpepEnsureCurrentCpuArea(VOID)
{
    PCHPE_V2_CPU_AREA_INFO *Slot = ChpepGetTebCpuAreaSlot();
    PCHPE_V2_CPU_AREA_INFO CpuArea;

    if (*Slot)
        return STATUS_SUCCESS;

    CpuArea = RtlAllocateHeap(RtlGetProcessHeap(),
                              HEAP_ZERO_MEMORY,
                              sizeof(*CpuArea));
    if (!CpuArea)
        return STATUS_NO_MEMORY;

    CpuArea->ContextAmd64 = RtlAllocateHeap(RtlGetProcessHeap(),
                                            HEAP_ZERO_MEMORY,
                                            CHPE_CONTEXT_AMD64_SIZE);
    if (!CpuArea->ContextAmd64)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, CpuArea);
        return STATUS_NO_MEMORY;
    }

    *Slot = CpuArea;
    return STATUS_SUCCESS;
}

#if defined(_MSC_VER) && !defined(__clang__)
ULONG_PTR
ChpepInvokeX64Routine(ULONG_PTR Arg0,
                      ULONG_PTR Arg1,
                      ULONG_PTR Arg2,
                      ULONG_PTR Arg3,
                      ULONG_PTR Arg4,
                      ULONG_PTR Arg5,
                      PVOID EntryPoint,
                      PVOID Dispatch);
#endif

static
ULONG_PTR
ChpepCallX64RoutineEx(PVOID EntryPoint,
                      ULONG_PTR Arg0,
                      ULONG_PTR Arg1,
                      ULONG_PTR Arg2,
                      ULONG_PTR Arg3,
                      ULONG_PTR Arg4,
                      ULONG_PTR Arg5)
{
    ULONG_PTR Result;

    if (!ChpeEmulatorLoaded || !ChpeDispatchTable.ExitToX64)
        return 0;

    /* FEX uses the ARM64EC static register map, including x8 for x64 RAX. */
#if !defined(_MSC_VER) || defined(__clang__)
    __asm__ volatile(
        "sub sp, sp, #0x110\n"
        "stp x19, x20, [sp, #0x30]\n"
        "stp x21, x22, [sp, #0x40]\n"
        "stp x23, x24, [sp, #0x50]\n"
        "stp x25, x26, [sp, #0x60]\n"
        "stp x27, x28, [sp, #0x70]\n"
        "str x29, [sp, #0x80]\n"
        "stp q8, q9, [sp, #0x90]\n"
        "stp q10, q11, [sp, #0xb0]\n"
        "stp q12, q13, [sp, #0xd0]\n"
        "stp q14, q15, [sp, #0xf0]\n"
        "stp %x[arg4], %x[arg5], [sp, #0x20]\n"
        "mov x0, %x[arg0]\n"
        "mov x1, %x[arg1]\n"
        "mov x2, %x[arg2]\n"
        "mov x3, %x[arg3]\n"
        "mov x9, %x[target]\n"
        "mov x16, %x[dispatch]\n"
        "blr x16\n"
        "ldp q14, q15, [sp, #0xf0]\n"
        "ldp q12, q13, [sp, #0xd0]\n"
        "ldp q10, q11, [sp, #0xb0]\n"
        "ldp q8, q9, [sp, #0x90]\n"
        "ldr x29, [sp, #0x80]\n"
        "ldp x27, x28, [sp, #0x70]\n"
        "ldp x25, x26, [sp, #0x60]\n"
        "ldp x23, x24, [sp, #0x50]\n"
        "ldp x21, x22, [sp, #0x40]\n"
        "ldp x19, x20, [sp, #0x30]\n"
        "add sp, sp, #0x110\n"
        "mov %x[result], x8\n"
        : [result] "=r" (Result)
        : [arg0] "r" (Arg0),
          [arg1] "r" (Arg1),
          [arg2] "r" (Arg2),
          [arg3] "r" (Arg3),
          [arg4] "r" (Arg4),
          [arg5] "r" (Arg5),
          [target] "r" (EntryPoint),
          [dispatch] "r" (ChpeDispatchTable.ExitToX64)
        : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
          "x8", "x9", "x10", "x11", "x12", "x13", "x14",
          "x15", "x16", "x17", "x30",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
          "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
          "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31",
          "cc", "memory");
#else
    Result = ChpepInvokeX64Routine(Arg0, Arg1, Arg2, Arg3, Arg4, Arg5, EntryPoint, ChpeDispatchTable.ExitToX64);
#endif

    return Result;
}

static
ULONG_PTR
ChpepCallX64Routine(PVOID EntryPoint,
                    ULONG_PTR Arg0,
                    ULONG_PTR Arg1,
                    ULONG_PTR Arg2,
                    ULONG_PTR Arg3,
                    ULONG_PTR Arg4)
{
    return ChpepCallX64RoutineEx(EntryPoint, Arg0, Arg1, Arg2, Arg3, Arg4, 0);
}

static
VOID
NTAPI
ChpepCallFlsCallback(PFLS_CALLBACK_FUNCTION Callback,
                     PVOID Data)
{
    NTSTATUS Status;

    if (RtlIsEcCode((ULONG_PTR)Callback))
    {
        ChpeCallArm64Routine((PVOID)Callback, (ULONG_PTR)Data, 0, 0, 0, 0);
        return;
    }

    Status = ChpeInitializeThread();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: cannot dispatch x64 FLS callback %p, ThreadInit failed with Status = 0x%08lx\n", Callback, Status);
        return;
    }

    ChpepCallX64Routine((PVOID)Callback, (ULONG_PTR)Data, 0, 0, 0, 0);
}

static
BOOLEAN
NTAPI
ChpepCallRunOnceCallback(PRTL_RUN_ONCE_INIT_FN InitFn,
                         PRTL_RUN_ONCE RunOnce,
                         PVOID Parameter,
                         PVOID *Context)
{
    NTSTATUS Status;

    if (RtlIsEcCode((ULONG_PTR)InitFn))
        return (ULONG)ChpeCallArm64Routine((PVOID)InitFn,
                                           (ULONG_PTR)RunOnce,
                                           (ULONG_PTR)Parameter,
                                           (ULONG_PTR)Context,
                                           0,
                                           0) != 0;

    Status = ChpeInitializeThread();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: cannot dispatch x64 run-once callback %p, ThreadInit failed with Status = 0x%08lx\n", InitFn, Status);
        return FALSE;
    }

    return ChpepCallX64Routine((PVOID)InitFn,
                               (ULONG_PTR)RunOnce,
                               (ULONG_PTR)Parameter,
                               (ULONG_PTR)Context,
                               0,
                               0) != 0;
}

static
VOID
NTAPI
ChpepCallThreadpoolCallback(PVOID Callback,
                            ULONG_PTR Argument0,
                            ULONG_PTR Argument1,
                            ULONG_PTR Argument2,
                            ULONG_PTR Argument3,
                            ULONG_PTR Argument4)
{
    PVOID ImageBase = NULL;
    NTSTATUS Status;

    if (RtlIsEcCode((ULONG_PTR)Callback) ||
        (RtlPcToFileHeader(Callback, &ImageBase) &&
         ChpepGetImageMachine(ImageBase) == IMAGE_FILE_MACHINE_ARM64))
    {
        ChpeCallArm64Routine(Callback, Argument0, Argument1, Argument2, Argument3, Argument4);
        return;
    }

    Status = ChpeInitializeThread();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: cannot dispatch x64 threadpool callback %p, ThreadInit failed with Status = 0x%08lx\n", Callback, Status);
        return;
    }

    ChpepCallX64Routine(Callback, Argument0, Argument1, Argument2, Argument3, Argument4);
}

static
VOID
NTAPI
ChpepCallDllNotification(PLDR_DLL_NOTIFICATION_FUNCTION Callback,
                         ULONG NotificationReason,
                         PCLDR_DLL_NOTIFICATION_DATA NotificationData,
                         PVOID Context)
{
    ChpepCallThreadpoolCallback((PVOID)Callback,
                                NotificationReason,
                                (ULONG_PTR)NotificationData,
                                (ULONG_PTR)Context,
                                0,
                                0);
}

VOID
NTAPI
ChpeInvokeUserApcRoutine(PVOID NormalContext, PVOID SystemArgument1,
                         PVOID SystemArgument2, PCONTEXT SavedContext,
                         PKNORMAL_ROUTINE NormalRoutine)
{
    PVOID ImageBase = NULL;
    NTSTATUS Status;

    /* The first APC enters LdrInitializeThunk before the loader lock and the
     * emulator exist. It is a native ARM64 bootstrap call. */
    if (!ChpeIsChpeProcess() || !ChpeIsEmulatorReady() ||
        RtlIsEcCode((ULONG_PTR)NormalRoutine) ||
        (RtlPcToFileHeader((PVOID)NormalRoutine, &ImageBase) &&
         ChpepGetImageMachine(ImageBase) == IMAGE_FILE_MACHINE_ARM64))
    {
        /* LdrInitializeThunk consumes the saved CONTEXT in x3; ordinary
         * three-argument APC routines simply ignore the fourth argument. */
        ChpeCallArm64Routine((PVOID)NormalRoutine,
                             (ULONG_PTR)NormalContext,
                             (ULONG_PTR)SystemArgument1,
                             (ULONG_PTR)SystemArgument2,
                             (ULONG_PTR)SavedContext,
                             0);
        return;
    }

    Status = ChpeInitializeThread();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: cannot dispatch x64 APC %p, ThreadInit failed with Status = 0x%08lx\n",
                NormalRoutine, Status);
        RtlRaiseStatus(Status);
        return;
    }

    ChpepCallX64Routine((PVOID)NormalRoutine, (ULONG_PTR)NormalContext,
                         (ULONG_PTR)SystemArgument1, (ULONG_PTR)SystemArgument2,
                         (ULONG_PTR)SavedContext, 0);
}

static
NTSTATUS
ChpepGetNativeProcedureAddress(PVOID Base,
                               PANSI_STRING Name,
                               PVOID *Procedure)
{
    NTSTATUS Status;
    ULONG_PTR ExportRva, NativeRva;

    Status = LdrGetProcedureAddress(Base, Name, 0, Procedure);
    if (!NT_SUCCESS(Status))
        return Status;

    ExportRva = (ULONG_PTR)*Procedure - (ULONG_PTR)Base;
    if (!ChpeGetArm64EcRedirection(Base, ExportRva, &NativeRva))
    {
        if (RtlIsEcCode((ULONG_PTR)*Procedure))
            return STATUS_SUCCESS;

        DPRINT1("CHPE: %Z rva %Ix is neither redirected nor EC code\n", Name, ExportRva);
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    *Procedure = (PBYTE)Base + NativeRva;
    return STATUS_SUCCESS;
}

static
VOID
ChpepResetEmulatorState(VOID)
{
    HMODULE Module = ChpeEmulatorModule;

    RtlpSetFlsCallbackDispatcher(NULL);
    RtlpSetThreadpoolCallbackDispatcher(NULL);
    LdrpSetDllNotificationDispatcher(NULL);
    ChpeProcessInitialized = FALSE;
    ChpeEmulatorLoaded = FALSE;
    RtlZeroMemory(&ChpeDispatchTable, sizeof(ChpeDispatchTable));
    ChpeEmulatorModule = NULL;
    pChpeProcessInit = NULL;
    pChpeProcessTerm = NULL;
    pChpeThreadInit = NULL;
    pChpeThreadTerm = NULL;
    pChpeResetToConsistentState = NULL;
    pChpeNotifyMemoryAlloc = NULL;
    pChpeNotifyMemoryFree = NULL;
    pChpeNotifyMemoryProtect = NULL;
    pChpeNotifyMapViewOfSection = NULL;
    pChpeNotifyUnmapViewOfSection = NULL;
    pChpeFlushInstructionCacheHeavy = NULL;
    pChpeFlushInstructionCache = NULL;
    pChpeNotifyMemoryDirty = NULL;
    pChpeNotifyReadFile = NULL;
    pChpeIsProcessorFeaturePresent = NULL;
    pChpeUpdateProcessorInfo = NULL;
    RtlpDispatchExceptionHook = NULL;
    pChpeDispatchExceptionNative = NULL;
    pChpeEmulationDispatch = NULL;
    RtlZeroMemory(ChpeProcessorFeatures, sizeof(ChpeProcessorFeatures));

    if (Module)
        LdrUnloadDll(Module);
}

static
NTSTATUS
ChpepLoadEmulator(VOID)
{
    ANSI_STRING ProcInitName = RTL_CONSTANT_STRING("ProcessInit");
    ANSI_STRING ProcTermName = RTL_CONSTANT_STRING("ProcessTerm");
    ANSI_STRING ThreadInitName = RTL_CONSTANT_STRING("ThreadInit");
    ANSI_STRING ThreadTermName = RTL_CONSTANT_STRING("ThreadTerm");
    ANSI_STRING ResetName = RTL_CONSTANT_STRING("ResetToConsistentState");
    ANSI_STRING NotifyAllocName = RTL_CONSTANT_STRING("NotifyMemoryAlloc");
    ANSI_STRING NotifyFreeName = RTL_CONSTANT_STRING("NotifyMemoryFree");
    ANSI_STRING NotifyProtectName = RTL_CONSTANT_STRING("NotifyMemoryProtect");
    ANSI_STRING NotifyMapName = RTL_CONSTANT_STRING("NotifyMapViewOfSection");
    ANSI_STRING NotifyUnmapName = RTL_CONSTANT_STRING("NotifyUnmapViewOfSection");
    ANSI_STRING FlushHeavyName = RTL_CONSTANT_STRING("FlushInstructionCacheHeavy");
    ANSI_STRING FlushName = RTL_CONSTANT_STRING("BTCpu64FlushInstructionCache");
    ANSI_STRING DirtyName = RTL_CONSTANT_STRING("BTCpu64NotifyMemoryDirty");
    ANSI_STRING ReadFileName = RTL_CONSTANT_STRING("BTCpu64NotifyReadFile");
    ANSI_STRING IsFeatureName = RTL_CONSTANT_STRING("BTCpu64IsProcessorFeaturePresent");
    ANSI_STRING UpdateProcInfoName = RTL_CONSTANT_STRING("UpdateProcessorInformation");
    ANSI_STRING DispatchExceptionName = RTL_CONSTANT_STRING("ChpeDispatchExceptionNative");
    ANSI_STRING EmulationDispatchName = RTL_CONSTANT_STRING("ChpeEmulationDispatch");
    ANSI_STRING DispatchJumpName = RTL_CONSTANT_STRING("DispatchJump");
    ANSI_STRING RetToEntryName = RTL_CONSTANT_STRING("RetToEntryThunk");
    ANSI_STRING ExitToX64Name = RTL_CONSTANT_STRING("ExitToX64");
    ANSI_STRING BeginSimName = RTL_CONSTANT_STRING("BeginSimulation");
    ANSI_STRING BeginFullSimName = RTL_CONSTANT_STRING("BeginSimulationFromContext");
    NTSTATUS Status;
    UNICODE_STRING DllName;
    UNICODE_STRING BridgeDllName = RTL_CONSTANT_STRING(L"ntdll_chpe.dll");
    PVOID Base;
    PVOID BridgeBase;
    PLIST_ENTRY Entry;
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    RtlInitUnicodeString(&DllName, ChpeDllName.Buffer);

    /* The emulator may import the ARM64EC exports of ntdll, which the bridge holds */
    Status = LdrGetDllHandle(NULL, NULL, &BridgeDllName, &BridgeBase);
    if (!NT_SUCCESS(Status))
        Status = LdrLoadDll(NULL, NULL, &BridgeDllName, &BridgeBase);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("CHPE: Failed to load %wZ, Status = 0x%08lx\n", &BridgeDllName, Status);
        return Status;
    }

    ChpepRegisterSyscallStubs(BridgeBase);
    ChpepResolvePatchableStubs(BridgeBase);

    Status = LdrLoadDll(NULL, NULL, &DllName, &Base);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("CHPE: Failed to load %wZ, Status = 0x%08lx\n", &DllName, Status);
        return Status;
    }

    ChpeEmulatorModule = Base;

    Status = ChpepGetNativeProcedureAddress(BridgeBase, &DispatchExceptionName, (PVOID *)&pChpeDispatchExceptionNative);
    if (!NT_SUCCESS(Status))
        goto Failure;

    Status = ChpepGetNativeProcedureAddress(BridgeBase, &EmulationDispatchName, (PVOID *)&pChpeEmulationDispatch);
    if (!NT_SUCCESS(Status))
        goto Failure;

#define CHPE_GET_PROC(name, field) \
    Status = ChpepGetNativeProcedureAddress(Base, &name##Name, (PVOID*)&field); \
    if (!NT_SUCCESS(Status)) { \
        DPRINT1("CHPE: Failed to resolve native ARM64EC entry for %Z, Status = 0x%08lx\n", \
                &name##Name, Status); \
        goto Failure; \
    }

    CHPE_GET_PROC(ProcInit, pChpeProcessInit);
    CHPE_GET_PROC(ProcTerm, pChpeProcessTerm);
    CHPE_GET_PROC(ThreadInit, pChpeThreadInit);
    CHPE_GET_PROC(ThreadTerm, pChpeThreadTerm);
    CHPE_GET_PROC(Reset, pChpeResetToConsistentState);
    CHPE_GET_PROC(NotifyAlloc, pChpeNotifyMemoryAlloc);
    CHPE_GET_PROC(NotifyFree, pChpeNotifyMemoryFree);
    CHPE_GET_PROC(NotifyProtect, pChpeNotifyMemoryProtect);
    CHPE_GET_PROC(NotifyMap, pChpeNotifyMapViewOfSection);
    CHPE_GET_PROC(NotifyUnmap, pChpeNotifyUnmapViewOfSection);
    CHPE_GET_PROC(FlushHeavy, pChpeFlushInstructionCacheHeavy);
    CHPE_GET_PROC(Flush, pChpeFlushInstructionCache);
    CHPE_GET_PROC(Dirty, pChpeNotifyMemoryDirty);
    CHPE_GET_PROC(ReadFile, pChpeNotifyReadFile);
    CHPE_GET_PROC(IsFeature, pChpeIsProcessorFeaturePresent);
    CHPE_GET_PROC(UpdateProcInfo, pChpeUpdateProcessorInfo);

    /* Resolve DATA exports (trampoline addresses) */
    Status = LdrGetProcedureAddress(Base, &DispatchJumpName, 0, (PVOID*)&ChpeDispatchTable.DispatchJump);
    if (!NT_SUCCESS(Status)) goto Failure;
    Status = LdrGetProcedureAddress(Base, &RetToEntryName, 0, (PVOID*)&ChpeDispatchTable.RetToEntryThunk);
    if (!NT_SUCCESS(Status)) goto Failure;
    Status = LdrGetProcedureAddress(Base, &ExitToX64Name, 0, (PVOID*)&ChpeDispatchTable.ExitToX64);
    if (!NT_SUCCESS(Status)) goto Failure;
    Status = LdrGetProcedureAddress(Base, &BeginSimName, 0, (PVOID*)&ChpeDispatchTable.BeginSimulation);
    if (!NT_SUCCESS(Status)) goto Failure;

    /* Optional extension: older emulators only accept ARM64-converted flags. */
    LdrGetProcedureAddress(Base, &BeginFullSimName, 0, &ChpeDispatchTable.BeginSimulationFromContext);

#undef CHPE_GET_PROC

    RtlpDispatchExceptionHook = ChpepDispatchMixedException;
    ChpeEmulatorLoaded = TRUE;

    /* The images the emulator brought in were linked straight to the native functions */
    for (Entry = NtCurrentPeb()->Ldr->InLoadOrderModuleList.Flink;
         Entry != &NtCurrentPeb()->Ldr->InLoadOrderModuleList;
         Entry = Entry->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Entry, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (LdrEntry->DllBase != Base && LdrEntry->DllBase != BridgeBase)
            ChpepRelinkPatchableImports(LdrEntry->DllBase);
    }
    return STATUS_SUCCESS;

Failure:
#undef CHPE_GET_PROC
    ChpepResetEmulatorState();
    return Status;
}

/*
 * Called by LdrpInitializeProcess for the first thread of a CHPE process.
 * Returns STATUS_SUCCESS on success, or an error if the emulator could
 * not be loaded or initialized.
 */
NTSTATUS
NTAPI
ChpeInitializeProcess(VOID)
{
    ULONG Feature;
    NTSTATUS Status;

    if (ChpeProcessInitialized)
        return STATUS_SUCCESS;

    Status = ChpeInitializeSyscallWrappers();
    if (!NT_SUCCESS(Status))
        return Status;

    if (!ChpeEmulatorLoaded)
    {
        Status = ChpepLoadEmulator();
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = ChpepEnsureProcessData();
    if (!NT_SUCCESS(Status))
        goto Failure;

    ChpepRegisterNativeRuntimeImages();

    Status = pChpeProcessInit();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: ProcessInit failed, Status = 0x%08lx\n", Status);
        goto Failure;
    }

    for (Feature = 0; Feature < RTL_NUMBER_OF(ChpeProcessorFeatures); ++Feature)
        ChpeProcessorFeatures[Feature] = pChpeIsProcessorFeaturePresent(Feature);

    ChpeProcessInitialized = TRUE;
    RtlpSetFlsCallbackDispatcher(ChpepCallFlsCallback);
    RtlpSetThreadpoolCallbackDispatcher(ChpepCallThreadpoolCallback);
    LdrpSetDllNotificationDispatcher(ChpepCallDllNotification);
    RtlpSetRunOnceCallbackDispatcher(ChpepCallRunOnceCallback);

    Status = ChpepCreateCrossProcessWorkList();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: cross-process work-list initialization failed, Status = 0x%08lx\n", Status);
        goto ProcessFailure;
    }

    Status = ChpeInitializeThread();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: initial ThreadInit failed, Status = 0x%08lx\n", Status);
        goto ProcessFailure;
    }

    return STATUS_SUCCESS;

ProcessFailure:
    pChpeProcessTerm(NtCurrentProcess(), TRUE, Status);

Failure:
    ChpepFreeCrossProcessWorkList();
    ChpepFreeProcessData();
    ChpepResetEmulatorState();
    return Status;
}

/*
 * Called by LdrpInitializeThread for each thread in a CHPE process.
 */
NTSTATUS
NTAPI
ChpeInitializeThread(VOID)
{
    NTSTATUS Status;

    if (!ChpeProcessInitialized)
        return STATUS_UNSUCCESSFUL;

    if (ChpepIsCurrentThreadInitialized())
        return STATUS_SUCCESS;

    Status = ChpepEnsureCurrentCpuArea();
    if (!NT_SUCCESS(Status))
        return Status;


    Status = pChpeThreadInit();
    if (!NT_SUCCESS(Status))
        ChpepFreeCurrentCpuArea();

    return Status;
}

/*
 * Called when a CHPE thread terminates.
 */
VOID
NTAPI
ChpeCleanupThread(HANDLE ThreadHandle, LONG ExitCode)
{
    NTSTATUS Status;

    if (!ChpeProcessInitialized)
        return;

    if (!ChpepIsCurrentThreadInitialized())
        return;

    Status = pChpeThreadTerm(ThreadHandle, ExitCode);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[CHPE] ntdll: ThreadTerm failed, Status = 0x%08lx\n", Status);
        return;
    }

    ChpepFreeCurrentCpuArea();
}

/*
 * Prepare an explicitly terminated thread while its TEB and emulator state
 * are still addressable. A thread that ends itself uses ChpeCleanupThread.
 */
NTSTATUS
NTAPI
ChpePrepareThreadTermination(HANDLE ThreadHandle, LONG ExitCode)
{
    if (!ChpeIsEmulatorReady() || !pChpeThreadTerm)
        return STATUS_SUCCESS;

    return pChpeThreadTerm(ThreadHandle, ExitCode);
}

VOID
NTAPI
ChpeNotifyProcessTermination(HANDLE ProcessHandle, BOOLEAN After, NTSTATUS Status)
{
    if (ChpeIsEmulatorReady() && pChpeProcessTerm)
        pChpeProcessTerm(ProcessHandle, After, Status);
}

/*
 * Determine if the current process is a CHPE (x64-on-ARM64) process by
 * checking the PE header machine type of the main executable.
 *
 * Returns TRUE if the process image is IMAGE_FILE_MACHINE_AMD64
 * running on an ARM64 host.
 */
BOOLEAN
NTAPI
ChpeIsChpeProcess(VOID)
{
    static volatile LONG ProcessKind;
    PPEB Peb = NtCurrentPeb();
    PIMAGE_NT_HEADERS NtHeader;
    LONG Kind = ProcessKind;
    BOOLEAN IsChpe;

    if (Kind != 0)
        return Kind == 2;

    if (Peb == NULL || Peb->ImageBaseAddress == NULL)
        return FALSE;

    NtHeader = ChpepGetImageNtHeader(Peb->ImageBaseAddress);
    if (NtHeader == NULL)
        return FALSE;

    IsChpe = NtHeader->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 ||
             NtHeader->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64EC;
    InterlockedExchange(&ProcessKind, IsChpe ? 2 : 1);
    return IsChpe;
}

static
NTSTATUS
ChpepApplyArm64XBlock(PVOID ImageBase,
                      ULONG SizeOfImage,
                      PIMAGE_BASE_RELOCATION Block)
{
    PUSHORT Record, RecordEnd;
    PUCHAR Target, Page;
    PVOID ProtectBase;
    SIZE_T ProtectSize;
    ULONG OldProtect[2], Protect, PageCount = 1, Index, Size, Offset, Type, Argument;
    LONG Delta;
    NTSTATUS Status = STATUS_SUCCESS;

    Page = (PUCHAR)ImageBase + Block->VirtualAddress;
    RecordEnd = (PUSHORT)((PUCHAR)Block + Block->SizeOfBlock);
    for (Record = (PUSHORT)(Block + 1); Record < RecordEnd && *Record; Record++)
    {
        Offset = *Record & 0xFFF;
        Type = (*Record >> 12) & 3;
        Argument = *Record >> 14;
        Size = (Type == IMAGE_DVRT_ARM64X_FIXUP_TYPE_DELTA) ? sizeof(LONG) : (1UL << Argument);
        if (Type == IMAGE_DVRT_ARM64X_FIXUP_TYPE_VALUE && !Argument)
            return STATUS_INVALID_IMAGE_FORMAT;
        else if (Type == IMAGE_DVRT_ARM64X_FIXUP_TYPE_VALUE)
            Record += Size / sizeof(USHORT);
        else if (Type == IMAGE_DVRT_ARM64X_FIXUP_TYPE_DELTA)
            Record++;
        else if (Type != IMAGE_DVRT_ARM64X_FIXUP_TYPE_ZEROFILL)
            return STATUS_INVALID_IMAGE_FORMAT;

        if (Record >= RecordEnd || Offset + Size > SizeOfImage - Block->VirtualAddress)
            return STATUS_INVALID_IMAGE_FORMAT;
        if (Offset + Size > PAGE_SIZE)
            PageCount = 2;
    }

    for (Index = 0; Index < PageCount; Index++)
    {
        ProtectBase = Page + Index * PAGE_SIZE;
        ProtectSize = PAGE_SIZE;
        Status = ZwProtectVirtualMemory(NtCurrentProcess(), &ProtectBase, &ProtectSize, PAGE_READWRITE, &OldProtect[Index]);
        if (!NT_SUCCESS(Status))
        {
            PageCount = Index;
            goto Restore;
        }
    }

    for (Record = (PUSHORT)(Block + 1); Record < RecordEnd && *Record; Record++)
    {
        Target = Page + (*Record & 0xFFF);
        Type = (*Record >> 12) & 3;
        Argument = *Record >> 14;
        switch (Type)
        {
            case IMAGE_DVRT_ARM64X_FIXUP_TYPE_ZEROFILL:
                RtlZeroMemory(Target, 1UL << Argument);
                break;

            case IMAGE_DVRT_ARM64X_FIXUP_TYPE_VALUE:
                RtlCopyMemory(Target, Record + 1, 1UL << Argument);
                Record += (1UL << Argument) / sizeof(USHORT);
                break;

            case IMAGE_DVRT_ARM64X_FIXUP_TYPE_DELTA:
                Delta = (LONG)(Record[1] * ((Argument & 2) ? 8 : 4));
                if (Argument & 1)
                    Delta = -Delta;
                *(LONG UNALIGNED *)Target += Delta;
                Record++;
                break;
        }
    }

Restore:
    for (Index = 0; Index < PageCount; Index++)
    {
        ProtectBase = Page + Index * PAGE_SIZE;
        ProtectSize = PAGE_SIZE;
        ZwProtectVirtualMemory(NtCurrentProcess(), &ProtectBase, &ProtectSize, OldProtect[Index], &Protect);
        if (OldProtect[Index] & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))
            ZwFlushInstructionCache(NtCurrentProcess(), Page + Index * PAGE_SIZE, PAGE_SIZE);
    }

    return Status;
}

static
NTSTATUS
ChpepApplyArm64XRelocations(PVOID ImageBase)
{
    PIMAGE_NT_HEADERS NtHeader;
    PIMAGE_LOAD_CONFIG_DIRECTORY64 Config;
    PIMAGE_SECTION_HEADER Section;
    PIMAGE_DYNAMIC_RELOCATION_TABLE Table;
    PIMAGE_DYNAMIC_RELOCATION64 Relocation;
    PIMAGE_DYNAMIC_RELOCATION64_V2 RelocationV2;
    PIMAGE_BASE_RELOCATION Block;
    PUCHAR Entry, End, Fixups = NULL;
    ULONG ConfigSize, FixupsSize = 0, SizeOfImage;
    const ULONG ConfigLength = RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY64, DynamicValueRelocTableSection);
    NTSTATUS Status;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader || NtHeader->FileHeader.Machine != IMAGE_FILE_MACHINE_ARM64 ||
        NtHeader->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        return STATUS_SUCCESS;
    }

    Config = RtlImageDirectoryEntryToData(ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG, &ConfigSize);
    if (!Config || ConfigSize < RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY64, CHPEMetadataPointer) ||
        Config->Size < RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY64, CHPEMetadataPointer) ||
        !Config->CHPEMetadataPointer)
    {
        return STATUS_SUCCESS;
    }

    if (ConfigSize < ConfigLength || Config->Size < ConfigLength ||
        !Config->DynamicValueRelocTableSection ||
        Config->DynamicValueRelocTableSection > NtHeader->FileHeader.NumberOfSections)
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    Section = IMAGE_FIRST_SECTION(NtHeader) + Config->DynamicValueRelocTableSection - 1;
    if (Config->DynamicValueRelocTableOffset > Section->Misc.VirtualSize ||
        Section->Misc.VirtualSize - Config->DynamicValueRelocTableOffset < sizeof(*Table) ||
        Section->VirtualAddress > SizeOfImage ||
        Section->Misc.VirtualSize > SizeOfImage - Section->VirtualAddress)
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    Table = (PIMAGE_DYNAMIC_RELOCATION_TABLE)((PUCHAR)ImageBase + Section->VirtualAddress +
                                              Config->DynamicValueRelocTableOffset);
    if (Table->Size > Section->Misc.VirtualSize - Config->DynamicValueRelocTableOffset - sizeof(*Table))
        return STATUS_INVALID_IMAGE_FORMAT;

    Entry = (PUCHAR)(Table + 1);
    End = Entry + Table->Size;
    while (Entry < End && !Fixups)
    {
        if (Table->Version == 1)
        {
            Relocation = (PIMAGE_DYNAMIC_RELOCATION64)Entry;
            if ((ULONG_PTR)(End - Entry) < sizeof(*Relocation) ||
                Relocation->BaseRelocSize > (ULONG_PTR)(End - Entry) - sizeof(*Relocation))
            {
                return STATUS_INVALID_IMAGE_FORMAT;
            }

            if (Relocation->Symbol == IMAGE_DYNAMIC_RELOCATION_ARM64X)
            {
                Fixups = (PUCHAR)(Relocation + 1);
                FixupsSize = Relocation->BaseRelocSize;
            }
            Entry += sizeof(*Relocation) + Relocation->BaseRelocSize;
        }
        else if (Table->Version == 2)
        {
            RelocationV2 = (PIMAGE_DYNAMIC_RELOCATION64_V2)Entry;
            if ((ULONG_PTR)(End - Entry) < sizeof(*RelocationV2) ||
                RelocationV2->HeaderSize < sizeof(*RelocationV2) ||
                RelocationV2->HeaderSize > (ULONG_PTR)(End - Entry) ||
                RelocationV2->FixupInfoSize > (ULONG_PTR)(End - Entry) - RelocationV2->HeaderSize)
            {
                return STATUS_INVALID_IMAGE_FORMAT;
            }

            if (RelocationV2->Symbol == IMAGE_DYNAMIC_RELOCATION_ARM64X)
            {
                Fixups = Entry + RelocationV2->HeaderSize;
                FixupsSize = RelocationV2->FixupInfoSize;
            }
            Entry += RelocationV2->HeaderSize + RelocationV2->FixupInfoSize;
        }
        else
        {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
    }

    if (!Fixups)
        return STATUS_INVALID_IMAGE_FORMAT;

    End = Fixups + FixupsSize;
    while ((ULONG_PTR)(End - Fixups) >= sizeof(*Block))
    {
        Block = (PIMAGE_BASE_RELOCATION)Fixups;
        if (!Block->SizeOfBlock)
            break;

        if (Block->SizeOfBlock < sizeof(*Block) || Block->SizeOfBlock > (ULONG_PTR)(End - Fixups) ||
            (Block->VirtualAddress & (PAGE_SIZE - 1)) || Block->VirtualAddress >= SizeOfImage)
        {
            return STATUS_INVALID_IMAGE_FORMAT;
        }

        Status = ChpepApplyArm64XBlock(ImageBase, SizeOfImage, Block);
        if (!NT_SUCCESS(Status))
            return Status;

        Fixups += Block->SizeOfBlock;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
LdrpArchApplyImageView(
    _In_ PVOID ImageBase)
{
    if (!ChpeIsChpeProcess())
        return STATUS_SUCCESS;

    return ChpepApplyArm64XRelocations(ImageBase);
}

/*
 * Check whether the CHPE emulator has been loaded and ProcessInit called.
 */
BOOLEAN
NTAPI
ChpeIsEmulatorReady(VOID)
{
    return ChpeProcessInitialized;
}

/*
 * Forward an ARM64 exception to the CHPE emulator for translation to x64.
 * Called by KiUserExceptionDispatcher before native ARM64 exception dispatch.
 *
 * If the emulator handles the exception internally, this call continues
 * execution through the native context and does not return.  If it returns,
 * dispatch the exception normally through the ARM64 SEH chain.
 */
BOOLEAN
NTAPI
ChpeDispatchException(PEXCEPTION_RECORD ExceptionRecord,
                      PCONTEXT Context)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea;

    if (!pChpeResetToConsistentState || !pChpeDispatchExceptionNative)
        return FALSE;

    CpuArea = ChpepGetCurrentCpuArea();
    if (!CpuArea)
        return FALSE;

    if (ExceptionRecord->ExceptionCode == STATUS_EMULATION_SYSCALL)
        return pChpeDispatchExceptionNative(ExceptionRecord, (PARM64_NT_CONTEXT)Context) == STATUS_SUCCESS;

    pChpeResetToConsistentState(ExceptionRecord, CpuArea->ContextAmd64, Context);
    return FALSE;
}

static
BOOLEAN
NTAPI
ChpepDispatchMixedException(PEXCEPTION_RECORD ExceptionRecord,
                            PCONTEXT Context,
                            PBOOLEAN Handled)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea;
    NTSTATUS Status;

    if (!ChpeProcessInitialized || !pChpeDispatchExceptionNative)
        return FALSE;

    CpuArea = ChpepGetCurrentCpuArea();
    if (!CpuArea || !CpuArea->EmulatorData[1] || !CpuArea->ContextAmd64)
        return FALSE;

    *Handled = TRUE;
    if (RtlCallVectoredExceptionHandlers(ExceptionRecord, Context))
    {
        RtlCallVectoredContinueHandlers(ExceptionRecord, Context);
        return TRUE;
    }

    Status = pChpeDispatchExceptionNative(ExceptionRecord, (PARM64_NT_CONTEXT)Context);
    if (Status == STATUS_SUCCESS)
    {
        RtlCallVectoredContinueHandlers(ExceptionRecord, Context);
        return TRUE;
    }

    if (Status != STATUS_UNHANDLED_EXCEPTION)
        RtlRaiseStatus(Status);

    *Handled = FALSE;
    return TRUE;
}

BOOLEAN
NTAPI
ChpeShouldEmulateImage(PVOID ImageBase)
{
    PIMAGE_NT_HEADERS NtHeader;

    if (!ImageBase)
        return FALSE;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    return (NtHeader &&
            NtHeader->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64);
}

static const UNICODE_STRING ChpeNtdllImportName = RTL_CONSTANT_STRING(L"ntdll.dll");

static
BOOLEAN
ChpepIsX64CallableImageMachine(USHORT Machine)
{
    return (Machine == IMAGE_FILE_MACHINE_AMD64 || Machine == IMAGE_FILE_MACHINE_ARM64EC);
}

static
BOOLEAN
ChpepIsPureAmd64Image(PVOID ImageBase)
{
    return ChpepGetImageMachine(ImageBase) == IMAGE_FILE_MACHINE_AMD64 &&
           ChpepGetArm64EcMetadata(ImageBase) == NULL;
}

static
VOID
ChpepGetImportBaseName(PUNICODE_STRING ImportName,
                       PUNICODE_STRING BaseName)
{
    USHORT Index;

    *BaseName = *ImportName;
    BaseName->MaximumLength = BaseName->Length;

    for (Index = ImportName->Length / sizeof(WCHAR); Index > 0; --Index)
    {
        if (ImportName->Buffer[Index - 1] == L'\\' || ImportName->Buffer[Index - 1] == L'/')
        {
            BaseName->Buffer += Index;
            BaseName->Length -= Index * sizeof(WCHAR);
            BaseName->MaximumLength = BaseName->Length;
            break;
        }
    }
}

BOOLEAN
NTAPI
ChpeShouldRedirectImport(PVOID ImportBase,
                         PUNICODE_STRING ImportName)
{
    UNICODE_STRING BaseName;

    if (!ImportName || !ImportName->Buffer || !ChpeIsChpeProcess() || !ChpepIsPureAmd64Image(ImportBase))
        return FALSE;

    ChpepGetImportBaseName(ImportName, &BaseName);
    return RtlEqualUnicodeString(&BaseName, &ChpeNtdllImportName, TRUE);
}

NTSTATUS
NTAPI
ChpeValidateImportThunk(PVOID ImportBase,
                        PVOID ExportBase,
                        ULONG_PTR Function,
                        PCSTR DllName,
                        PCSTR ImportName,
                        ULONG Ordinal,
                        BOOLEAN IsOrdinal)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    MEMORY_BASIC_INFORMATION MemoryInfo;
    USHORT ExportMachine;

    if (!ChpeIsChpeProcess() || !ChpepIsPureAmd64Image(ImportBase))
        return STATUS_SUCCESS;

    if (NT_SUCCESS(LdrFindEntryForAddress((PVOID)Function, &LdrEntry)))
        ExportBase = LdrEntry->DllBase;

    ExportMachine = ChpepGetImageMachine(ExportBase);
    if (ChpepIsX64CallableImageMachine(ExportMachine))
        return STATUS_SUCCESS;

    if (NT_SUCCESS(ZwQueryVirtualMemory(NtCurrentProcess(), (PVOID)Function, MemoryBasicInformation, &MemoryInfo, sizeof(MemoryInfo), NULL)) &&
        !(MemoryInfo.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
    {
        return STATUS_SUCCESS;
    }

    if (IsOrdinal)
    {
        DPRINT1("CHPE: refusing AMD64 import %s!#%lu at %p: target image machine 0x%04x is not x64-callable\n",
                DllName ? DllName : "<unknown>", Ordinal, (PVOID)Function, ExportMachine);
    }
    else
    {
        DPRINT1("CHPE: refusing AMD64 import %s!%s at %p: target image machine 0x%04x is not x64-callable\n",
                DllName ? DllName : "<unknown>", ImportName ? ImportName : "<unknown>",
                (PVOID)Function, ExportMachine);
    }

    return STATUS_INVALID_IMAGE_FORMAT;
}

BOOLEAN
NTAPI
ChpeGetArm64EcRedirection(PVOID ImageBase,
                          ULONG_PTR SourceRva,
                          PULONG_PTR DestinationRva)
{
    PIMAGE_NT_HEADERS NtHeader;
    ULONG Index;
    ULONG SizeOfImage;
    PIMAGE_ARM64EC_METADATA Metadata;
    PIMAGE_ARM64EC_REDIRECTION_ENTRY Redirection;

    if (!ImageBase || !DestinationRva || SourceRva > MAXULONG)
        return FALSE;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    if (!NtHeader)
        return FALSE;

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    Metadata = ChpepGetArm64EcMetadata(ImageBase);
    if (!Metadata ||
        !Metadata->RedirectionMetadata ||
        !Metadata->RedirectionMetadataCount ||
        Metadata->RedirectionMetadata >= SizeOfImage ||
        Metadata->RedirectionMetadataCount >
        (SizeOfImage - Metadata->RedirectionMetadata) / sizeof(*Redirection))
    {
        return FALSE;
    }

    Redirection = (PIMAGE_ARM64EC_REDIRECTION_ENTRY)
        ((PBYTE)ImageBase + Metadata->RedirectionMetadata);
    for (Index = 0; Index < Metadata->RedirectionMetadataCount; Index++)
    {
        if (Redirection[Index].Source == (ULONG)SourceRva)
        {
            if (Redirection[Index].Destination >= SizeOfImage)
                return FALSE;

            *DestinationRva = Redirection[Index].Destination;
            return TRUE;
        }
    }

    return FALSE;
}

BOOLEAN
NTAPI
ChpeGetArm64EcNativeFunction(PVOID ExportBase,
                             ULONG_PTR Function,
                             PULONG_PTR NativeFunction)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PIMAGE_NT_HEADERS ExportNtHeader;
    ULONG_PTR FunctionRva, NativeFunctionRva;

    if (!ExportBase || !Function || !NativeFunction)
        return FALSE;

    ExportNtHeader = ChpepGetImageNtHeader(ExportBase);
    if (!ExportNtHeader || Function < (ULONG_PTR)ExportBase ||
        Function - (ULONG_PTR)ExportBase >= ExportNtHeader->OptionalHeader.SizeOfImage)
    {
        if (!NT_SUCCESS(LdrFindEntryForAddress((PVOID)Function, &LdrEntry)))
            return FALSE;

        ExportBase = LdrEntry->DllBase;
        ExportNtHeader = ChpepGetImageNtHeader(ExportBase);
        if (!ExportNtHeader)
            return FALSE;
    }

    if (ChpepGetImageMachine(ExportBase) != IMAGE_FILE_MACHINE_ARM64EC)
        return FALSE;

    FunctionRva = Function - (ULONG_PTR)ExportBase;
    if (FunctionRva >= ExportNtHeader->OptionalHeader.SizeOfImage ||
        !ChpeGetArm64EcRedirection(ExportBase, FunctionRva, &NativeFunctionRva))
    {
        return FALSE;
    }

    *NativeFunction = (ULONG_PTR)ExportBase + NativeFunctionRva;
    return ChpeRegisterArm64EcImage(ExportBase);
}

static
BOOLEAN
ChpepIsSyscallStub(ULONG_PTR Address)
{
    static const UCHAR Move[] = {0x4C, 0x8B, 0xD1, 0xB8}, Call[] = {0x0F, 0x05, 0xC3, 0x90};

    return RtlEqualMemory((PVOID)Address, Move, sizeof(Move)) &&
           RtlEqualMemory((PVOID)(Address + sizeof(ULONG64)), Call, sizeof(Call));
}

static
VOID
ChpepRegisterSyscallStubs(PVOID ImageBase)
{
    PIMAGE_ARM64EC_REDIRECTION_ENTRY Redirection;
    PIMAGE_ARM64EC_METADATA Metadata;
    PIMAGE_NT_HEADERS NtHeader;
    ULONG SizeOfImage, Index;
    ULONG_PTR Stub, Start = MAXULONG_PTR, End = 0, Position;

    ASSERT(!ChpeEmulatorLoaded);
    NtHeader = ChpepGetImageNtHeader(ImageBase);
    Metadata = ChpepGetArm64EcMetadata(ImageBase);
    if (!NtHeader || !Metadata || !Metadata->RedirectionMetadata)
        return;

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    if (Metadata->RedirectionMetadata >= SizeOfImage ||
        Metadata->RedirectionMetadataCount > (SizeOfImage - Metadata->RedirectionMetadata) / sizeof(*Redirection))
    {
        return;
    }

    Redirection = (PIMAGE_ARM64EC_REDIRECTION_ENTRY)((PBYTE)ImageBase + Metadata->RedirectionMetadata);
    for (Index = 0; Index < Metadata->RedirectionMetadataCount; Index++)
    {
        Stub = (ULONG_PTR)ImageBase + Redirection[Index].Source;
        if (Redirection[Index].Source > SizeOfImage - CHPE_SYSCALL_STUB_SIZE || !ChpepIsSyscallStub(Stub))
            continue;
        Start = min(Start, Stub);
        End = max(End, Stub + CHPE_SYSCALL_STUB_SIZE);
    }
    if (!End)
        return;

    ASSERT((Start & 15) == 0);
    ASSERT(End - Start <= CHPE_SYSCALL_STUB_COUNT * CHPE_SYSCALL_STUB_SIZE);
    for (Index = 0; Index < Metadata->RedirectionMetadataCount; Index++)
    {
        Stub = (ULONG_PTR)ImageBase + Redirection[Index].Source;
        if (Stub < Start || Stub >= End || Redirection[Index].Destination >= SizeOfImage || !ChpepIsSyscallStub(Stub))
            continue;

        Position = (Stub - Start) / CHPE_SYSCALL_STUB_SIZE;
        ASSERT((Stub - Start) % CHPE_SYSCALL_STUB_SIZE == 0);
        if (Position >= CHPE_SYSCALL_STUB_COUNT || (Stub - Start) % CHPE_SYSCALL_STUB_SIZE)
            continue;

        ChpepSyscallStubs[Position].Code = *(PULONG64)Stub;
        ChpepSyscallStubs[Position].Target = (PBYTE)ImageBase + Redirection[Index].Destination;
    }

    ChpepSyscallStubEnd = End;
    ChpepSyscallStubStart = Start;
}

/* The x64 stubs behind the native file calls, in the order of CHPE_PATCHABLE_CALL */
static PVOID ChpepPatchableStubs[ChpePatchableCallMaximum];

static
VOID
ChpepResolvePatchableStubs(PVOID ImageBase)
{
    static const PCSTR Names[ChpePatchableCallMaximum] = {"NtOpenFile", "NtQueryAttributesFile", "NtClose"};
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Names); Index++)
    {
        ChpepPatchableStubs[Index] = RtlFindExportedRoutineByName(ImageBase, Names[Index]);
        ASSERT(ChpepPatchableStubs[Index]);
        ASSERT(ChpepIsSyscallStub((ULONG_PTR)ChpepPatchableStubs[Index]));
    }
}

/*
 * On x64 the loader and the application share one copy of each system call, so a patch
 * sees the calls of both. Returns the x64 entry when the application has patched it.
 */
PVOID
NTAPI
ChpeGetPatchedCall(CHPE_PATCHABLE_CALL Call)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea;
    PULONG64 Stub;
    ULONG_PTR Position;

    ASSERT(Call < ChpePatchableCallMaximum);
    Stub = ChpepPatchableStubs[Call];
    if (!ChpeProcessInitialized || !Stub || !ChpepSyscallStubStart)
        return NULL;

    Position = ((ULONG_PTR)Stub - ChpepSyscallStubStart) / CHPE_SYSCALL_STUB_SIZE;
    if (Position >= CHPE_SYSCALL_STUB_COUNT ||
        (Stub[0] == ChpepSyscallStubs[Position].Code && ChpepIsSyscallStub((ULONG_PTR)Stub)))
    {
        return NULL;
    }

    /* The emulator's own calls must never be emulated */
    CpuArea = ChpepGetCurrentCpuArea();
    if (!CpuArea || !CpuArea->EmulatorData[1] || CpuArea->InSimulation || CpuArea->InSyscallCallback)
        return NULL;

    return Stub;
}

ULONG_PTR
NTAPI
ChpeCallPatchedCall(PVOID Entry,
                    ULONG_PTR Arg0,
                    ULONG_PTR Arg1,
                    ULONG_PTR Arg2,
                    ULONG_PTR Arg3,
                    ULONG_PTR Arg4,
                    ULONG_PTR Arg5)
{
    return ChpepCallX64RoutineEx(Entry, Arg0, Arg1, Arg2, Arg3, Arg4, Arg5);
}

/* An application can patch these x64 entries, so their callers have to look at the code on every call. */
static
BOOLEAN
ChpepIsPatchableEntry(ULONG_PTR Function)
{
    static const UCHAR SectionName[IMAGE_SIZEOF_SHORT_NAME] = {'.', 'h', 'e', 'x', 'p', 't', 'h', 'k'};
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PIMAGE_SECTION_HEADER Section;
    PIMAGE_NT_HEADERS NtHeader;

    if (Function >= ChpepSyscallStubStart && Function < ChpepSyscallStubEnd)
        return TRUE;

    if (!NT_SUCCESS(LdrFindEntryForAddress((PVOID)Function, &LdrEntry)))
        return FALSE;

    NtHeader = ChpepGetImageNtHeader(LdrEntry->DllBase);
    if (!NtHeader)
        return FALSE;

    Section = RtlImageRvaToSection(NtHeader, LdrEntry->DllBase, (ULONG)(Function - (ULONG_PTR)LdrEntry->DllBase));
    return Section && RtlEqualMemory(Section->Name, SectionName, sizeof(SectionName));
}

static
VOID
ChpepRelinkPatchableImports(PVOID ImageBase)
{
    PIMAGE_ARM64EC_METADATA Metadata;
    PIMAGE_DATA_DIRECTORY Directory;
    PIMAGE_NT_HEADERS NtHeader;
    PULONG_PTR Iat, Auxiliary, Copy;
    ULONG SizeOfImage, Index;

    ASSERT(ChpeEmulatorLoaded);
    if (ChpepGetImageMachine(ImageBase) != IMAGE_FILE_MACHINE_ARM64EC)
        return;

    NtHeader = ChpepGetImageNtHeader(ImageBase);
    Metadata = ChpepGetArm64EcMetadata(ImageBase);
    if (!NtHeader || !Metadata || !Metadata->AuxiliaryIat || !Metadata->AuxiliaryIatCopy)
        return;

    SizeOfImage = NtHeader->OptionalHeader.SizeOfImage;
    Directory = &NtHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    if (!Directory->VirtualAddress || Directory->Size > SizeOfImage ||
        Directory->VirtualAddress > SizeOfImage - Directory->Size ||
        Metadata->AuxiliaryIat > SizeOfImage - Directory->Size ||
        Metadata->AuxiliaryIatCopy > SizeOfImage - Directory->Size)
    {
        return;
    }

    Iat = (PULONG_PTR)((PBYTE)ImageBase + Directory->VirtualAddress);
    Auxiliary = (PULONG_PTR)((PBYTE)ImageBase + Metadata->AuxiliaryIat);
    Copy = (PULONG_PTR)((PBYTE)ImageBase + Metadata->AuxiliaryIatCopy);
    for (Index = 0; Index < Directory->Size / sizeof(*Iat); Index++)
    {
        if (Iat[Index] && Copy[Index] && Auxiliary[Index] != Copy[Index] && ChpepIsPatchableEntry(Iat[Index]))
            ChpepWritePointer(&Auxiliary[Index], (PVOID)Copy[Index]);
    }
}

BOOLEAN
NTAPI
ChpePatchArm64EcAuxiliaryIat(PVOID ImportBase,
                             PVOID ExportBase,
                             PIMAGE_THUNK_DATA Thunk,
                             ULONG_PTR Function)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PIMAGE_NT_HEADERS ImportNtHeader;
    PIMAGE_DATA_DIRECTORY IatDirectory;
    PIMAGE_ARM64EC_METADATA ImportMetadata;
    ULONG ImportSizeOfImage, IatRva, IatSize;
    ULONG_PTR ThunkRva, AuxiliaryIatRva, AuxiliaryIatCopyRva, ThunkOffset;
    ULONG_PTR AuxiliaryFunction, NativeFunction;
    PIMAGE_THUNK_DATA AuxiliaryThunk, AuxiliaryCopyThunk;
    PVOID FunctionBase;

    if (!Thunk || !Function || ChpepGetImageMachine(ImportBase) != IMAGE_FILE_MACHINE_ARM64EC)
        return FALSE;

    ImportNtHeader = ChpepGetImageNtHeader(ImportBase);
    ImportMetadata = ChpepGetArm64EcMetadata(ImportBase);
    if (!ImportNtHeader || !ImportMetadata || !ImportMetadata->AuxiliaryIat)
        return FALSE;

    ImportSizeOfImage = ImportNtHeader->OptionalHeader.SizeOfImage;
    IatDirectory = &ImportNtHeader->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    IatRva = IatDirectory->VirtualAddress;
    IatSize = IatDirectory->Size;
    if (!IatRva || IatSize < sizeof(PVOID) || IatRva >= ImportSizeOfImage || IatSize > ImportSizeOfImage - IatRva)
        return FALSE;

    if (ImportMetadata->AuxiliaryIat >= ImportSizeOfImage || IatSize > ImportSizeOfImage - ImportMetadata->AuxiliaryIat)
        return FALSE;

    if (ImportMetadata->AuxiliaryIatCopy &&
        (ImportMetadata->AuxiliaryIatCopy >= ImportSizeOfImage ||
         IatSize > ImportSizeOfImage - ImportMetadata->AuxiliaryIatCopy))
    {
        return FALSE;
    }

    if ((ULONG_PTR)Thunk < (ULONG_PTR)ImportBase)
        return FALSE;

    ThunkRva = (ULONG_PTR)Thunk - (ULONG_PTR)ImportBase;
    /* Imports added after linking have slots outside the IAT, which the auxiliary IAT does not mirror. */
    if (ThunkRva < IatRva || ThunkRva > IatRva + IatSize - sizeof(PVOID))
        return TRUE;

    ThunkOffset = ThunkRva - IatRva;
    AuxiliaryIatRva = ImportMetadata->AuxiliaryIat + ThunkOffset;
    AuxiliaryThunk = (PIMAGE_THUNK_DATA)((PBYTE)ImportBase + AuxiliaryIatRva);

    AuxiliaryCopyThunk = AuxiliaryThunk;
    if (ImportMetadata->AuxiliaryIatCopy)
    {
        AuxiliaryIatCopyRva = ImportMetadata->AuxiliaryIatCopy + ThunkOffset;
        AuxiliaryCopyThunk = (PIMAGE_THUNK_DATA)((PBYTE)ImportBase + AuxiliaryIatCopyRva);
    }

    /* A zero copy entry denotes data. Function entries contain an ARM64-callable import checker thunk. */
    AuxiliaryFunction = AuxiliaryCopyThunk->u1.Function;
    if (!AuxiliaryFunction)
    {
        AuxiliaryFunction = Function;
    }
    else if (ChpeGetArm64EcNativeFunction(ExportBase, Function, &NativeFunction))
    {
        /* The emulator is loaded before this is set, and its own calls must never be emulated. */
        if (!ChpeEmulatorLoaded || !ChpepIsPatchableEntry(Function))
            AuxiliaryFunction = NativeFunction;
    }
    else
    {
        FunctionBase = ExportBase;
        if (NT_SUCCESS(LdrFindEntryForAddress((PVOID)Function, &LdrEntry)))
            FunctionBase = LdrEntry->DllBase;

        if (ChpepGetImageMachine(FunctionBase) == IMAGE_FILE_MACHINE_ARM64)
            AuxiliaryFunction = Function;
    }

    if (!ChpeRegisterArm64EcImage(ImportBase))
        return FALSE;

    return ChpepWritePointer(&AuxiliaryThunk->u1.Function, (PVOID)AuxiliaryFunction);
}

BOOLEAN
NTAPI
ChpeCallX64DllMain(PVOID EntryPoint,
                   PVOID BaseAddress,
                   ULONG Reason,
                   PVOID Context)
{
    ULONG_PTR Result;
    NTSTATUS Status;

    Status = ChpeInitializeThread();
    if (!NT_SUCCESS(Status))
        return FALSE;

    Result = ChpepCallX64Routine(EntryPoint, (ULONG_PTR)BaseAddress, Reason, (ULONG_PTR)Context, 0, 0);
    return (BOOLEAN)Result;
}

extern PRTLP_UNHANDLED_EXCEPTION_FILTER RtlpUnhandledExceptionFilter;
extern PVOID Kernel32ThreadInitThunkFunction;
extern BOOLEAN InsideCsrProcess;

static
LONG
ChpepUserThreadFilter(
    _In_ PEXCEPTION_POINTERS ExceptionInfo)
{
    PRTLP_UNHANDLED_EXCEPTION_FILTER Filter = RtlDecodePointer(RtlpUnhandledExceptionFilter);

    if (Filter == NULL)
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    return Filter(ExceptionInfo);
}

VOID
NTAPI
ChpeRtlUserThreadStart(PVOID StartAddress, PVOID Parameter)
{
    NTSTATUS InitStatus;
    ULONG_PTR Status = 0;

    StartAddress = LdrpGetThreadStartAddress(StartAddress);

    _SEH2_TRY
    {
        if (ChpeIsChpeProcess() && ChpeIsEmulatorReady())
        {
            InitStatus = ChpeInitializeThread();
            if (!NT_SUCCESS(InitStatus))
            {
                RtlExitUserThread(InitStatus);
            }

            Status = ChpepCallX64Routine(StartAddress, (ULONG_PTR)Parameter, 0, 0, 0, 0);
        }
        else if (!ChpeIsChpeProcess() && (Kernel32ThreadInitThunkFunction != NULL))
        {
            ((VOID (FASTCALL *)(ULONG, PVOID, PVOID))Kernel32ThreadInitThunkFunction)(0,
                                                                                StartAddress,
                                                                                Parameter);
        }
        else
        {
            Status = ((ULONG_PTR (NTAPI *)(PVOID))StartAddress)(Parameter);
        }
    }
    _SEH2_EXCEPT(ChpepUserThreadFilter(_SEH2_GetExceptionInformation()))
    {
        if (InsideCsrProcess)
        {
            RtlExitUserThread(_SEH2_GetExceptionCode());
        }

        NtTerminateProcess(NtCurrentProcess(), _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    RtlExitUserThread((NTSTATUS)Status);
}

BOOLEAN
NTAPI
ChpeCanContinueToGuest(VOID);

DECLSPEC_NORETURN
VOID
NTAPI
ChpeContinueToGuestEx(PVOID Amd64Context, BOOLEAN FullContext)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea = ChpepGetCurrentCpuArea();
    PVOID BeginSimulation;

    if (!ChpeCanContinueToGuest())
        RtlRaiseStatus(STATUS_NOT_SUPPORTED);

    RtlCopyMemory(CpuArea->ContextAmd64, Amd64Context, CHPE_CONTEXT_AMD64_LENGTH);
    CpuArea->InSimulation = TRUE;

    BeginSimulation = FullContext && ChpeDispatchTable.BeginSimulationFromContext ?
                      ChpeDispatchTable.BeginSimulationFromContext : ChpeDispatchTable.BeginSimulation;
    ((PCHPE_BEGIN_SIMULATION)BeginSimulation)();
    RtlRaiseStatus(STATUS_ILLEGAL_INSTRUCTION);
}

DECLSPEC_NORETURN
VOID
NTAPI
ChpeContinueToGuest(PVOID Amd64Context)
{
    ChpeContinueToGuestEx(Amd64Context, TRUE);
}

DECLSPEC_NORETURN
VOID
NTAPI
KiUserEmulationDispatcherWorker(PCONTEXT Context)
{
    if (!ChpeEmulatorLoaded || !pChpeEmulationDispatch)
        RtlRaiseStatus(STATUS_NOT_SUPPORTED);

    pChpeEmulationDispatch(Context);
}

BOOLEAN
NTAPI
ChpeCanContinueToGuest(VOID)
{
    PCHPE_V2_CPU_AREA_INFO CpuArea;

    if (!ChpeEmulatorLoaded || !ChpeDispatchTable.BeginSimulation)
        return FALSE;

    CpuArea = ChpepGetCurrentCpuArea();
    return CpuArea && CpuArea->EmulatorData[1] && CpuArea->ContextAmd64;
}

NTSTATUS
WINAPI
RtlWow64GetCurrentCpuArea(USHORT *Machine, void **Context, void **CpuArea)
{
    PCHPE_V2_CPU_AREA_INFO Area = ChpepGetCurrentCpuArea();

    if (!Area)
    {
        WOW64_CPU_AREA_INFO Info;
        NTSTATUS Status;

        Status = RtlWow64GetCpuAreaInfo(NtCurrentTeb()->TlsSlots[WOW64_TLS_CPURESERVED], 0, &Info);
        if (!NT_SUCCESS(Status))
            return STATUS_NOT_SUPPORTED;

        if (Machine)
            *Machine = Info.Machine;

        if (Context)
            *Context = Info.Context;

        if (CpuArea)
            *CpuArea = *(void **)Info.ContextEx;

        return STATUS_SUCCESS;
    }

    if (Machine)
        *Machine = IMAGE_FILE_MACHINE_AMD64;

    if (Context)
        *Context = Area->ContextAmd64;

    if (CpuArea)
        *CpuArea = Area;

    return STATUS_SUCCESS;
}

/*
 * Notify the CHPE emulator of a memory allocation.
 */
VOID
NTAPI
ChpeNotifyMemoryAlloc(PVOID Address, SIZE_T Size, ULONG Type,
                      ULONG Prot, BOOLEAN After, NTSTATUS Status)
{
    if (After && NT_SUCCESS(Status) && Address && Size && ChpeEcCodeBitmap)
    {
        if (Type & MEM_RESERVE)
        {
            if (ChpepIsExecutableProtection(Prot))
                ChpepClearEcCodeRange((ULONG_PTR)Address, 0, Size);
            else
                ChpepClearEcCodeRangeIfCommitted((ULONG_PTR)Address, 0, Size);
        }
        else if ((Type & MEM_COMMIT) && ChpepIsExecutableProtection(Prot))
        {
            ChpepCommitEcCodeBitmapRange((ULONG_PTR)Address, Size);
        }
    }

    if (!ChpeProcessInitialized || !pChpeNotifyMemoryAlloc)
        return;

    pChpeNotifyMemoryAlloc(Address, Size, Type, Prot, After, Status);
}

/*
 * Notify the CHPE emulator of a memory free.
 */
VOID
NTAPI
ChpeNotifyMemoryFree(PVOID Address, SIZE_T Size, ULONG FreeType,
                     BOOLEAN After, NTSTATUS Status)
{
    if (!ChpeProcessInitialized || !pChpeNotifyMemoryFree)
        return;

    pChpeNotifyMemoryFree(Address, Size, FreeType, After, Status);
}

/*
 * Notify the CHPE emulator of a memory protection change.
 */
VOID
NTAPI
ChpeNotifyMemoryProtect(PVOID Address, SIZE_T Size, ULONG NewProt,
                        BOOLEAN After, NTSTATUS Status)
{
    if (After && NT_SUCCESS(Status) && Address && Size && ChpeEcCodeBitmap &&
        ChpepIsExecutableProtection(NewProt))
        ChpepCommitEcCodeBitmapRange((ULONG_PTR)Address, Size);

    if (!ChpeProcessInitialized || !pChpeNotifyMemoryProtect)
        return;

    pChpeNotifyMemoryProtect(Address, Size, NewProt, After, Status);
}

/*
 * Notify the CHPE emulator of a section mapping.
 */
NTSTATUS
NTAPI
ChpeNotifyMapViewOfSection(PVOID Unk1, PVOID Address, PVOID Unk2,
                           SIZE_T Size, ULONG AllocType, ULONG Prot)
{
    PIMAGE_NT_HEADERS NtHeader;

    if (Address && Size && ChpeEcCodeBitmap)
    {
        if (ChpepIsExecutableProtection(Prot))
            ChpepClearEcCodeRange((ULONG_PTR)Address, 0, Size);
        else
            ChpepClearEcCodeRangeIfCommitted((ULONG_PTR)Address, 0, Size);
    }

    if (!ChpeProcessInitialized || !pChpeNotifyMapViewOfSection)
        return STATUS_SUCCESS;

    /* FEX treats this callback as an image-map notification. NtMapViewOfSection
     * also maps data sections, so do not pass non-image views to FEX. */
    NtHeader = ChpepGetImageNtHeader(Address);
    if (!NtHeader)
    {
        if (Address && Size && ChpepIsExecutableProtection(Prot))
        {
            ChpeNotifyMemoryProtect(Address, Size, Prot, FALSE, STATUS_SUCCESS);
            ChpeNotifyMemoryProtect(Address, Size, Prot, TRUE, STATUS_SUCCESS);
        }
        return STATUS_SUCCESS;
    }

    /* A plain ARM64 image has no x64 ranges for the emulator.  It can still be
     * mapped for inspection, but it must not be registered as ARM64EC code. */
    if (NtHeader->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64 &&
        Address != NtDllBase && Address != (PVOID)&__ImageBase)
    {
        return STATUS_SUCCESS;
    }

    if (!ChpeRegisterImageCodeRanges(Address))
        return STATUS_INVALID_IMAGE_FORMAT;

    return pChpeNotifyMapViewOfSection(Unk1, Address, Unk2, Size, AllocType, Prot);
}

/*
 * Notify the CHPE emulator of a section unmapping.
 */
VOID
NTAPI
ChpeNotifyUnmapViewOfSection(PVOID Address, BOOLEAN After, NTSTATUS Status)
{
    if (!After && Address && ChpeEcCodeBitmap)
        ChpepClearImageCodeRanges(Address);
    else if (After && !NT_SUCCESS(Status) && Address && ChpeEcCodeBitmap)
        ChpeRegisterImageCodeRanges(Address);

    if (!ChpeProcessInitialized || !pChpeNotifyUnmapViewOfSection)
        return;

    pChpeNotifyUnmapViewOfSection(Address, After, Status);
}

/*
 * Flush the instruction cache for a range.
 */
VOID
NTAPI
ChpeFlushInstructionCache(const void *Address, SIZE_T Size)
{
    if (!ChpeProcessInitialized || !pChpeFlushInstructionCache)
        return;

    pChpeFlushInstructionCache(Address, Size);
}

VOID
NTAPI
ChpeNotifyMemoryDirty(PVOID Address, SIZE_T Size)
{
    if (!ChpeProcessInitialized || !pChpeNotifyMemoryDirty)
        return;

    pChpeNotifyMemoryDirty(Address, Size);
}

VOID
NTAPI
ChpeNotifyReadFile(HANDLE FileHandle, PVOID Address, SIZE_T Size, BOOLEAN After, NTSTATUS Status)
{
    if (pChpeNotifyReadFile)
        pChpeNotifyReadFile(FileHandle, Address, Size, After, Status);
}

BOOLEAN
NTAPI
ChpeIsProcessorFeaturePresent(ULONG ProcessorFeature)
{
    static const ULONGLONG NativeFeatureMask =
        (1ULL << PF_COMPARE_EXCHANGE_DOUBLE) |
        (1ULL << PF_NX_ENABLED) |
        (1ULL << PF_ARM_VFP_32_REGISTERS_AVAILABLE) |
        (1ULL << PF_ARM_NEON_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_SECOND_LEVEL_ADDRESS_TRANSLATION) |
        (1ULL << PF_FASTFAIL_AVAILABLE) |
        (1ULL << PF_ARM_DIVIDE_INSTRUCTION_AVAILABLE) |
        (1ULL << PF_ARM_64BIT_LOADSTORE_ATOMIC) |
        (1ULL << PF_ARM_EXTERNAL_CACHE_AVAILABLE) |
        (1ULL << PF_ARM_FMAC_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V8_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V83_JSCVT_INSTRUCTIONS_AVAILABLE) |
        (1ULL << PF_ARM_V83_LRCPC_INSTRUCTIONS_AVAILABLE);

    if (ProcessorFeature >= RTL_NUMBER_OF(ChpeProcessorFeatures))
        return FALSE;

    if (ProcessorFeature < 64 && (NativeFeatureMask & (1ULL << ProcessorFeature)))
        return RtlIsProcessorFeaturePresent(ProcessorFeature);

    return ChpeProcessorFeatures[ProcessorFeature];
}

VOID
NTAPI
ChpeUpdateProcessorInformation(PVOID ProcessorInformation)
{
    if (pChpeUpdateProcessorInfo && ProcessorInformation)
        pChpeUpdateProcessorInfo(ProcessorInformation);
}

/*
 * Dispatch the memory notifications queued by another process and recycle
 * every consumed entry.  A heavy-flush request supersedes the individual
 * notifications in the detached batch.
 *
 * Adapted from Wine dlls/ntdll/signal_arm64ec.c.
 * Copyright 2023 Alexandre Julliard.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
VOID
WINAPI
ProcessPendingCrossProcessEmulatorWork(VOID)
{
    PCHPEV2_PROCESS_INFO64 Info = ChpeProcessInfo;
    PCROSS_PROCESS_WORK_LIST List;
    PCROSS_PROCESS_WORK_ENTRY Entry;
    BOOLEAN Flush = FALSE;
    ULONG Next;

    if (!ChpeProcessInitialized || !Info || !Info->CrossProcessWorkList)
        return;

    List = (PCROSS_PROCESS_WORK_LIST)(ULONG_PTR)Info->CrossProcessWorkList;
    Entry = RtlWow64PopAllCrossProcessWorkFromWorkList(&List->work_list, &Flush);

    if (Flush)
    {
        if (pChpeFlushInstructionCacheHeavy)
            pChpeFlushInstructionCacheHeavy(NULL, 0);

        while (Entry)
        {
            Next = Entry->next;
            RtlWow64PushCrossProcessWorkOntoFreeList(&List->free_list, Entry);
            Entry = Next ? CROSS_PROCESS_LIST_ENTRY(&List->work_list, Next) : NULL;
        }
        return;
    }

    while (Entry)
    {
        switch (Entry->id)
        {
            case CrossProcessPreVirtualAlloc:
            case CrossProcessPostVirtualAlloc:
                if (pChpeNotifyMemoryAlloc)
                    pChpeNotifyMemoryAlloc((PVOID)(ULONG_PTR)Entry->addr, (SIZE_T)Entry->size, Entry->args[0], Entry->args[1], Entry->id == CrossProcessPostVirtualAlloc, (NTSTATUS)Entry->args[2]);
                break;

            case CrossProcessPreVirtualFree:
            case CrossProcessPostVirtualFree:
                if (pChpeNotifyMemoryFree)
                    pChpeNotifyMemoryFree((PVOID)(ULONG_PTR)Entry->addr, (SIZE_T)Entry->size, Entry->args[0], Entry->id == CrossProcessPostVirtualFree, (NTSTATUS)Entry->args[1]);
                break;

            case CrossProcessPreVirtualProtect:
            case CrossProcessPostVirtualProtect:
                if (pChpeNotifyMemoryProtect)
                    pChpeNotifyMemoryProtect((PVOID)(ULONG_PTR)Entry->addr, (SIZE_T)Entry->size, Entry->args[0], Entry->id == CrossProcessPostVirtualProtect, (NTSTATUS)Entry->args[1]);
                break;

            case CrossProcessFlushCache:
                if (pChpeFlushInstructionCache)
                    pChpeFlushInstructionCache((PVOID)(ULONG_PTR)Entry->addr, (SIZE_T)Entry->size);
                break;

            case CrossProcessFlushCacheHeavy:
                if (pChpeFlushInstructionCacheHeavy)
                    pChpeFlushInstructionCacheHeavy((PVOID)(ULONG_PTR)Entry->addr, (SIZE_T)Entry->size);
                break;

            case CrossProcessMemoryWrite:
                if (pChpeNotifyMemoryDirty)
                    pChpeNotifyMemoryDirty((PVOID)(ULONG_PTR)Entry->addr, (SIZE_T)Entry->size);
                break;
        }

        Next = Entry->next;
        RtlWow64PushCrossProcessWorkOntoFreeList(&List->free_list, Entry);
        Entry = Next ? CROSS_PROCESS_LIST_ENTRY(&List->work_list, Next) : NULL;
    }
}

#endif /* _M_ARM64 */
