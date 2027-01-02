/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Executive internals
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

#ifndef ExArchPostHalInitSystemPhase0
#define ExArchPostHalInitSystemPhase0() ((VOID)0)
#endif

#ifndef ExArchPostHalInitSystemPhase1
#define ExArchPostHalInitSystemPhase1() ((VOID)0)
#endif

extern RTL_TIME_ZONE_INFORMATION ExpTimeZoneInfo;

extern LARGE_INTEGER ExpTimeZoneBias;

extern ULONG ExpTimeZoneId;

extern ULONG ExpTickCountMultiplier;

extern ULONG ExpLastTimeZoneBias;

extern BOOLEAN ExpRealTimeIsUniversal;

extern FAST_MUTEX ExpEnvironmentLock;

extern ERESOURCE ExpFirmwareTableResource;

extern ERESOURCE ExpTimeRefreshLock;

extern LIST_ENTRY ExpFirmwareTableProviderListHead;

extern FIRMWARE_TYPE ExpFirmwareType;

/* The most a firmware variable may hold */
#define EXP_FIRMWARE_VALUE_MAXIMUM (32 * 1024)

extern SYSTEM_BOOT_ENVIRONMENT_INFORMATION ExpBootEnvironmentInformation;

extern ULONG ExpResourceTimeoutCount;

extern LIST_ENTRY ExpSystemResourcesList;

extern KSPIN_LOCK ExpResourceSpinLock;

extern ULONG ExpAnsiCodePageDataOffset, ExpOemCodePageDataOffset;

extern ULONG ExpUnicodeCaseTableDataOffset;

extern PVOID ExpNlsSectionPointer;

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpCreateNlsDirectory(VOID);

extern EX_WORK_QUEUE ExWorkerQueue[MaximumWorkQueue];

extern ULONG NtGlobalFlag;

/* The version, edition and start options of the system */
extern ULONG NtMajorVersion, NtMinorVersion, NtBuildNumber;
extern CHAR NtBuildLab[];
extern UNICODE_STRING NtSystemRoot, CmCSDVersionString;
extern ULONG CmNtCSDVersion, CmNtCSDReleaseType, CmNtSpBuildNumber;
extern ULONG ExSuiteMask, CmTsAppCompat;
extern WCHAR CmSuiteBuffer[128];
extern ULONG CmSuiteBufferLength, CmSuiteBufferType;

#define NT_BUILD_TYPE_MASK    0xF0000000
#define NT_BUILD_TYPE_FREE    0xF0000000
#define NT_BUILD_TYPE_CHECKED 0xC0000000

/* How far the executive has started, and whether hard errors can be shown yet */
extern ULONG ExpInitializationPhase;
extern BOOLEAN ExReadyForErrors;

/* Every lookaside list, by who made it and by pool */
extern LIST_ENTRY ExSystemLookasideListHead, ExPoolLookasideListHead;
extern LIST_ENTRY ExpNonPagedLookasideListHead, ExpPagedLookasideListHead;

/* The callback objects the system notifies itself */
extern PCALLBACK_OBJECT PowerStateCallback, SetSystemTimeCallback;

#define SIG_ACPI 0x41435049

#define SIG_RSMB 0x52534D42

#ifdef _WIN64
#define MAX_FAST_REFS           15
#else
#define MAX_FAST_REFS           7
#endif

C_ASSERT(MAX_FAST_REFS + 1 == MEMORY_ALLOCATION_ALIGNMENT);

#define ExAcquireRundownProtection          _ExAcquireRundownProtection

#define ExReleaseRundownProtection          _ExReleaseRundownProtection

#define ExInitializeRundownProtection       _ExInitializeRundownProtection

#define ExWaitForRundownProtectionRelease   _ExWaitForRundownProtectionRelease

#define ExRundownCompleted                  _ExRundownCompleted

#define ExGetPreviousMode                   KeGetPreviousMode

#define EXHANDLE_TABLE_ENTRY_LOCK_BIT    1

#define LOW_LEVEL_ENTRIES   (PAGE_SIZE / sizeof(HANDLE_TABLE_ENTRY))

#define MID_LEVEL_ENTRIES   (PAGE_SIZE / sizeof(PHANDLE_TABLE_ENTRY))

#define HIGH_LEVEL_ENTRIES  (16777216 / (LOW_LEVEL_ENTRIES * MID_LEVEL_ENTRIES))

#define HANDLE_TABLE_ENTRY_INFO_SIZE \
    (LOW_LEVEL_ENTRIES * (sizeof(HANDLE_TABLE_ENTRY_INFO) + sizeof(ULONG)))

#define MAX_MID_INDEX       (MID_LEVEL_ENTRIES * LOW_LEVEL_ENTRIES)

#define MAX_HIGH_INDEX      (MID_LEVEL_ENTRIES * MID_LEVEL_ENTRIES * LOW_LEVEL_ENTRIES)

#define ExpChangeRundown(x, y, z)   (ULONG_PTR)InterlockedCompareExchangePointer(&(x)->Ptr, (PVOID)(y), (PVOID)(z))

#define ExpChangePushlock(x, y, z)  InterlockedCompareExchangePointer((PVOID*)(x), (PVOID)(y), (PVOID)(z))

#define ExpSetRundown(x, y)         InterlockedExchangePointer(&(x)->Ptr, (PVOID)(y))

typedef struct _EX_RESERVE_OBJECT
{
    volatile LONG InUse;
    KAPC Apc;
} EX_RESERVE_OBJECT, *PEX_RESERVE_OBJECT;

extern POBJECT_TYPE ExUserApcReserveObjectType;

extern POBJECT_TYPE ExIoCompletionReserveObjectType;

typedef NTSTATUS
(NTAPI *PEXP_SHARE_DEVICE_ADDRESS_SPACE)(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_ PULONG ReturnedAsid);

typedef struct _EXP_DEVICE_ADDRESS_SPACE_PROVIDER
{
    PEXP_SHARE_DEVICE_ADDRESS_SPACE ShareAddressSpace;
} EXP_DEVICE_ADDRESS_SPACE_PROVIDER, *PEXP_DEVICE_ADDRESS_SPACE_PROVIDER;

typedef NTSTATUS
(NTAPI *PEXP_MANAGE_MEMORY_PARTITION)(
    _In_opt_ PVOID ProviderContext,
    _In_opt_ HANDLE SourceHandle,
    _In_ ULONG PartitionInformationClass,
    _Inout_updates_bytes_opt_(PartitionInformationLength) PVOID PartitionInformation,
    _In_ ULONG PartitionInformationLength);

/* What a walk over a handle table calls for every entry it holds locked */
typedef BOOLEAN NTAPI EX_SWEEP_HANDLE_ROUTINE(_Inout_ PHANDLE_TABLE_ENTRY Entry, _In_ HANDLE Handle, _In_opt_ PVOID Context);
typedef EX_SWEEP_HANDLE_ROUTINE *PEX_SWEEP_HANDLE_CALLBACK;

/* Changes one locked entry. FALSE leaves the entry as it was. */
typedef BOOLEAN NTAPI EX_CHANGE_HANDLE_ROUTINE(_Inout_ PHANDLE_TABLE_ENTRY Entry, _In_ ULONG_PTR Context);
typedef EX_CHANGE_HANDLE_ROUTINE *PEX_CHANGE_HANDLE_CALLBACK;

/* Decides whether the copy of a table gets a copy of an entry */
typedef BOOLEAN NTAPI EX_DUPLICATE_HANDLE_ROUTINE(_In_ PEPROCESS Process, _In_ PHANDLE_TABLE Table, _In_ PHANDLE_TABLE_ENTRY Entry, _Inout_ PHANDLE_TABLE_ENTRY Copy);
typedef EX_DUPLICATE_HANDLE_ROUTINE *PEX_DUPLICATE_HANDLE_CALLBACK;

#define ExInitializePushLock _ExInitializePushLock

#define InterlockedDecrementUL(Addend) \
   (ULONG)InterlockedDecrement((PLONG)(Addend))

#define InterlockedIncrementUL(Addend) \
   (ULONG)InterlockedIncrement((PLONG)(Addend))

#define InterlockedCompareExchangeSizeT(Destination, Exchange, Comperand) \
   (SIZE_T)InterlockedCompareExchangePointer((PVOID*)(Destination), (PVOID)(SIZE_T)(Exchange), (PVOID)(SIZE_T)(Comperand))

#ifdef __cplusplus
}
#endif

PEX_CALLBACK_ROUTINE_BLOCK
NTAPI
ExAllocateCallBack(
    _In_ PEX_CALLBACK_FUNCTION Function,
    _In_ PVOID Context);

BOOLEAN
NTAPI
ExCompareExchangeCallBack(
    _Inout_ PEX_CALLBACK CallBack,
    _In_ PEX_CALLBACK_ROUTINE_BLOCK NewBlock,
    _In_ PEX_CALLBACK_ROUTINE_BLOCK OldBlock);

VOID
NTAPI
ExDereferenceCallBackBlock(
    _Inout_ PEX_CALLBACK CallBack,
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock);

VOID
NTAPI
ExFreeCallBack(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock);

PVOID
NTAPI
ExGetCallBackBlockContext(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock);

PEX_CALLBACK_FUNCTION
NTAPI
ExGetCallBackBlockRoutine(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock);

VOID
NTAPI
ExInitializeCallBack(
    _Inout_ PEX_CALLBACK Callback);

PEX_CALLBACK_ROUTINE_BLOCK
NTAPI
ExReferenceCallBackBlock(
    _Inout_ PEX_CALLBACK CallBack);

VOID
NTAPI
ExWaitForCallBacks(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeCallbackObjects(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeCallbacks(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeEventImplementation(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeKeyedEventImplementation(VOID);

CODE_SEG("INIT")
VOID
NTAPI
ExpInitializeSecureBoot(VOID);

BOOLEAN
NTAPI
ExChangeHandle(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ HANDLE Handle,
    _In_ PEX_CHANGE_HANDLE_CALLBACK ChangeRoutine,
    _In_ ULONG_PTR Context);

HANDLE
NTAPI
ExCreateHandle(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ PHANDLE_TABLE_ENTRY HandleTableEntry);

HANDLE
NTAPI
ExCreateLockedHandle(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ PHANDLE_TABLE_ENTRY HandleTableEntry,
    _Outptr_ PHANDLE_TABLE_ENTRY *LockedEntry);

PHANDLE_TABLE
NTAPI
ExCreateHandleTable(
    _In_opt_ PEPROCESS Process,
    _In_ BOOLEAN InsertInList);

BOOLEAN
NTAPI
ExDestroyHandle(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ HANDLE Handle,
    _In_opt_ PHANDLE_TABLE_ENTRY HandleTableEntry);

VOID
NTAPI
ExDestroyHandleTable(
    _In_ PHANDLE_TABLE HandleTable,
    _In_opt_ PVOID DestroyHandleProcedure);

PHANDLE_TABLE
NTAPI
ExDupHandleTable(
    _In_ PEPROCESS Process,
    _In_ PHANDLE_TABLE HandleTable,
    _In_ PEX_DUPLICATE_HANDLE_CALLBACK DupHandleProcedure,
    _In_ ULONG_PTR Mask);

PULONG
NTAPI
ExGetHandleCachedReferenceCount(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ HANDLE Handle,
    _In_ PHANDLE_TABLE_ENTRY HandleTableEntry);

PHANDLE_TABLE_ENTRY
NTAPI
ExMapHandleToPointer(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ HANDLE Handle);

VOID
NTAPI
ExSweepHandleTable(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ PEX_SWEEP_HANDLE_CALLBACK EnumHandleProcedure,
    _In_ PVOID Context);

VOID
NTAPI
ExUnlockHandleTableEntry(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ PHANDLE_TABLE_ENTRY HandleTableEntry);

PLIST_ENTRY
NTAPI
ExpFirstHandleTableEntry(
    _Out_ PULONG Bucket);

LONG
NTAPI
ExpGetHandleCount(
    _In_ PHANDLE_TABLE HandleTable);

CODE_SEG("INIT")
VOID
NTAPI
ExpInitializeHandleTables(VOID);

BOOLEAN
NTAPI
ExpLockHandleTableEntry(
    _In_ PHANDLE_TABLE HandleTable,
    _In_ PHANDLE_TABLE_ENTRY HandleTableEntry);

PLIST_ENTRY
NTAPI
ExpNextHandleTableEntry(
    _Inout_ PULONG Bucket,
    _In_ PLIST_ENTRY Entry);

LONG
NTAPI
ExSystemExceptionFilter(VOID);

NTSTATUS
NTAPI
ExpProbeOutput(
    _In_ KPROCESSOR_MODE AccessMode,
    _Inout_updates_bytes_(Size) PVOID Output,
    _In_ ULONG Size);

NTSTATUS
NTAPI
ExpLockPagesOrFreeMdl(
    _In_ PMDL Mdl,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ LOCK_OPERATION Operation);

#define ExProbeOutput(AccessMode, Pointer) ExpProbeOutput((AccessMode), (Pointer), sizeof(*(Pointer)))

CODE_SEG("INIT")
VOID
NTAPI
HeadlessInit(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);

CODE_SEG("INIT")
VOID
NTAPI
ExpInitializeExecutive(
    _In_ ULONG Cpu,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);

VOID
NTAPI
Phase1Initialization(
    _In_ PVOID Context);

CODE_SEG("INIT")
VOID
NTAPI
ExInitPoolLookasidePointers(VOID);

CODE_SEG("INIT")
VOID
NTAPI
ExInitializeSystemLookasideList(
    _In_ PGENERAL_LOOKASIDE List,
    _In_ POOL_TYPE Type,
    _In_ ULONG Size,
    _In_ ULONG Tag,
    _In_ USHORT MaximumDepth,
    _In_ PLIST_ENTRY ListHead);

CODE_SEG("INIT")
VOID
NTAPI
ExpInitLookasideLists(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeProfileImplementation(VOID);

VOID
FASTCALL
ExBlockPushLock(
    _In_ PEX_PUSH_LOCK PushLock,
    _In_ PVOID WaitBlock);

VOID
FASTCALL
ExWaitForUnblockPushLock(
    _In_ PEX_PUSH_LOCK PushLock,
    _In_ PVOID WaitBlock);

VOID
FASTCALL
ExfUnblockPushLock(
    _In_ PEX_PUSH_LOCK PushLock,
    _In_ PVOID CurrentWaitBlock);

CODE_SEG("INIT")
VOID
NTAPI
ExpInitializePushLocks(VOID);

BOOLEAN
NTAPI
ExTryToAcquireResourceExclusiveLite(
    _In_ PERESOURCE Resource);

CODE_SEG("INIT")
VOID
NTAPI
ExpResourceInitialization(VOID);

BOOLEAN
FASTCALL
ExfAcquireRundownProtection(
    _Inout_ PEX_RUNDOWN_REF RunRef);

BOOLEAN
FASTCALL
ExfAcquireRundownProtectionEx(
    _Inout_ PEX_RUNDOWN_REF RunRef,
    _In_ ULONG Count);

VOID
FASTCALL
ExfInitializeRundownProtection(
    _Out_ PEX_RUNDOWN_REF RunRef);

VOID
FASTCALL
ExfReInitializeRundownProtection(
    _Out_ PEX_RUNDOWN_REF RunRef);

VOID
FASTCALL
ExfReleaseRundownProtection(
    _Inout_ PEX_RUNDOWN_REF RunRef);

VOID
FASTCALL
ExfReleaseRundownProtectionEx(
    _Inout_ PEX_RUNDOWN_REF RunRef,
    _In_ ULONG Count);

VOID
FASTCALL
ExfRundownCompleted(
    _Out_ PEX_RUNDOWN_REF RunRef);

VOID
FASTCALL
ExfWaitForRundownProtectionRelease(
    _Inout_ PEX_RUNDOWN_REF RunRef);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeMutantImplementation(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeSemaphoreImplementation(VOID);

VOID
NTAPI
ExShutdownSystem(VOID);

NTSTATUS
NTAPI
ExLockUserBuffer(
    PVOID BaseAddress,
    ULONG Length,
    KPROCESSOR_MODE AccessMode,
    LOCK_OPERATION Operation,
    PVOID *MappedSystemVa,
    PMDL *OutMdl);

VOID
NTAPI
ExUnlockUserBuffer(
    PMDL Mdl);

NTSTATUS
NTAPI
ExpGetRawSMBiosTable(
    _Out_opt_ PVOID Buffer,
    _Out_ ULONG *OutSize,
    _In_ ULONG BufferSize);

BOOLEAN
NTAPI
ExAcquireTimeRefreshLock(
    _In_ BOOLEAN Wait);

ULONG
NTAPI
ExComputeTickCountMultiplier(
    _In_ ULONG TimeIncrement);

BOOLEAN
NTAPI
ExRefreshTimeZoneInformation(
    _In_ PLARGE_INTEGER SystemBootTime);

VOID
NTAPI
ExReleaseProcessTimerResolution(
    _Inout_ PEPROCESS Process);

VOID
NTAPI
ExReleaseTimeRefreshLock(VOID);

VOID
NTAPI
ExUpdateSystemTimeFromCmos(
    _In_ BOOLEAN UpdateInterruptTime,
    _In_ ULONG MaxSepInSeconds);

VOID
NTAPI
ExpSetHighResolutionClock(
    _In_ ULONG Resolution);

NTSTATUS
ExpSetTimeZoneInformation(
    _In_ PRTL_TIME_ZONE_INFORMATION TimeZoneInformation);

VOID
NTAPI
ExTimerRundown(VOID);

BOOLEAN
NTAPI
ExQueryWakeTimer(
    _Out_ PULONGLONG Deadline,
    _Out_ PLONG Generation);

BOOLEAN
NTAPI
ExWakeTimersChanged(
    _In_ LONG Generation);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeTimerImplementation(VOID);

VOID
NTAPI
ExAllocateLocallyUniqueId(
    _Out_ LUID *LocallyUniqueId);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExLuidInitialization(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpUuidInitialization(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpWin32kInit(VOID);

VOID
NTAPI
ExSwapinWorkerThreads(
    _In_ BOOLEAN AllowSwap);

CODE_SEG("INIT")
VOID
NTAPI
ExpInitializeWorkerThreads(VOID);

CODE_SEG("INIT")
VOID
NTAPI
XIPInit(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);

NTSTATUS
NTAPI
ExpCreateMemoryPartition(
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ PEXP_MANAGE_MEMORY_PARTITION ManagePartition,
    _In_opt_ PVOID ProviderContext,
    _Out_ PHANDLE PartitionHandle);

BOOLEAN
NTAPI
ExpInitializePartitionImplementation(VOID);

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeReserveObjectTypes(VOID);

NTSTATUS
NTAPI
ExpRegisterDeviceAddressSpaceProvider(
    _In_ const EXP_DEVICE_ADDRESS_SPACE_PROVIDER *Provider);

VOID
NTAPI
ExTrimPoolHeaps(VOID);

NTSTATUS
NTAPI
ExGetPoolTagInfo(
    _In_ PSYSTEM_POOLTAG_INFORMATION SystemInformation,
    _In_ ULONG SystemInformationLength,
    _Inout_opt_ PULONG ReturnLength);

VOID
NTAPI
EtwpShutdownLoggers(VOID);

NTSTATUS
NTAPI
WmipQueryRawSMBiosTables(
    _Inout_ ULONG *InOutBufferSize,
    _Out_opt_ PVOID OutBuffer);

NTSTATUS
NTAPI
ExGetSystemFirmwareTable(
    _In_ ULONG FirmwareTableProviderSignature,
    _In_ ULONG FirmwareTableID,
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PVOID FirmwareTableBuffer,
    _In_ ULONG BufferLength,
    _Out_opt_ PULONG ReturnLength);

NTSTATUS
NTAPI
ExpEnumerateAcpiTables(
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ReturnLength);

/* Calls the routine registered in one callback slot, which stays registered until it returns */
FORCEINLINE
VOID
ExDoCallBack(
    _Inout_ PEX_CALLBACK Slot,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    PEX_CALLBACK_ROUTINE_BLOCK Registration = ExReferenceCallBackBlock(Slot);

    if (Registration == NULL)
        return;

    ExGetCallBackBlockRoutine(Registration)(Context, Argument1, Argument2);
    ExDereferenceCallBackBlock(Slot, Registration);
}

/*
 * A fast reference is an object address whose low bits, zero in every object,
 * count references the slot already paid for. Taking one is a decrement of the
 * whole word, so it never touches the object. Each routine below answers the
 * word as it was before.
 */
FORCEINLINE
PVOID
ExGetObjectFastReference(
    _In_ EX_FAST_REF Reference)
{
    return (PVOID)(Reference.Value & ~(ULONG_PTR)MAX_FAST_REFS);
}

FORCEINLINE
ULONG
ExGetCountFastReference(
    _In_ EX_FAST_REF Reference)
{
    return (ULONG)(Reference.Value & MAX_FAST_REFS);
}

/* The word for an object with every spare reference in place. An empty slot has none. */
FORCEINLINE
ULONG_PTR
ExpFullFastReference(
    _In_opt_ PVOID Object)
{
    ASSERT(((ULONG_PTR)Object & MAX_FAST_REFS) == 0);
    return (Object != NULL) ? (ULONG_PTR)Object + MAX_FAST_REFS : 0;
}

FORCEINLINE
ULONG_PTR
ExpReplaceFastReference(
    _Inout_ PEX_FAST_REF Slot,
    _In_ ULONG_PTR Expected,
    _In_ ULONG_PTR Replacement)
{
    return (ULONG_PTR)InterlockedCompareExchangePointer(&Slot->Object, (PVOID)Replacement, (PVOID)Expected);
}

FORCEINLINE
VOID
ExInitializeFastReference(
    _Out_ PEX_FAST_REF Slot,
    _In_opt_ PVOID Object)
{
    Slot->Value = ExpFullFastReference(Object);
}

/* With a count of zero in the answer nothing was taken: the caller has to lock the slot */
FORCEINLINE
EX_FAST_REF
ExAcquireFastReference(
    _Inout_ PEX_FAST_REF Slot)
{
    EX_FAST_REF Before;
    ULONG_PTR Found = (ULONG_PTR)ReadPointerAcquire(&Slot->Object);

    do
    {
        Before.Value = Found;
        if (ExGetCountFastReference(Before) == 0)
            break;

        Found = ExpReplaceFastReference(Slot, Before.Value, Before.Value - 1);
    } while (Found != Before.Value);

    return Before;
}

/* Refills a slot that ran out. It only fits while the slot still holds the object without a spare. */
FORCEINLINE
BOOLEAN
ExInsertFastReference(
    _Inout_ PEX_FAST_REF Slot,
    _In_ PVOID Object)
{
    const ULONG_PTR Drained = (ULONG_PTR)Object;

    return ExpReplaceFastReference(Slot, Drained, ExpFullFastReference(Object)) == Drained;
}

/* Puts one reference back. FALSE when the slot moved on to another object, or is full. */
FORCEINLINE
BOOLEAN
ExReleaseFastReference(
    _Inout_ PEX_FAST_REF Slot,
    _In_ PVOID Object)
{
    const ULONG_PTR Full = ExpFullFastReference(Object);
    ULONG_PTR Seen, Found = (ULONG_PTR)ReadPointerAcquire(&Slot->Object);

    ASSERT(Full != 0);

    do
    {
        Seen = Found;
        if (Seen < (ULONG_PTR)Object || Seen >= Full)
            return FALSE;

        Found = ExpReplaceFastReference(Slot, Seen, Seen + 1);
    } while (Found != Seen);

    return TRUE;
}

FORCEINLINE
EX_FAST_REF
ExSwapFastReference(
    _Inout_ PEX_FAST_REF Slot,
    _In_opt_ PVOID Object)
{
    EX_FAST_REF Before;

    Before.Object = InterlockedExchangePointer(&Slot->Object, (PVOID)ExpFullFastReference(Object));
    return Before;
}

/* Swaps only while the slot holds Expected, however many of its references are taken */
FORCEINLINE
EX_FAST_REF
ExCompareSwapFastReference(
    _Inout_ PEX_FAST_REF Slot,
    _In_opt_ PVOID Object,
    _In_opt_ PVOID Expected)
{
    const ULONG_PTR Replacement = ExpFullFastReference(Object);
    EX_FAST_REF Before;
    ULONG_PTR Found = (ULONG_PTR)ReadPointerAcquire(&Slot->Object);

    do
    {
        Before.Value = Found;
        if (ExGetObjectFastReference(Before) != Expected)
            break;

        Found = ExpReplaceFastReference(Slot, Before.Value, Replacement);
    } while (Found != Before.Value);

    return Before;
}

/* The part of a cache-aware rundown reference one processor counts in */
FORCEINLINE
PEX_RUNDOWN_REF
ExGetRunRefForGivenProcessor(
    _In_ PEX_RUNDOWN_REF_CACHE_AWARE Reference,
    _In_ ULONG Processor)
{
    const SIZE_T Offset = (SIZE_T)(Processor % Reference->Number) * Reference->RunRefSize;

    return (PEX_RUNDOWN_REF)((PUCHAR)Reference->RunRefs + Offset);
}

/*
 * The usual case of a rundown reference: nobody else is changing the count, and
 * no rundown started. Expecting a count without the active bit makes the one
 * exchange fail in every other case, which the full routine then sorts out.
 */
FORCEINLINE
BOOLEAN
ExpAdjustIdleRundown(
    _Inout_ PEX_RUNDOWN_REF Reference,
    _In_ LONG_PTR Change)
{
    const ULONG_PTR Expected = Reference->Count & ~(ULONG_PTR)EX_RUNDOWN_ACTIVE;

    return ExpChangeRundown(Reference, Expected + Change, Expected) == Expected;
}

FORCEINLINE
BOOLEAN
_ExAcquireRundownProtection(
    _Inout_ PEX_RUNDOWN_REF Reference)
{
    return ExpAdjustIdleRundown(Reference, EX_RUNDOWN_COUNT_INC) || ExfAcquireRundownProtection(Reference);
}

FORCEINLINE
VOID
_ExReleaseRundownProtection(
    _Inout_ PEX_RUNDOWN_REF Reference)
{
    /* A cache-aware reference can be given back on another processor than the one it was taken on */
    ASSERT(Reference->Count != 0 || KeNumberProcessors > 1);

    if (!ExpAdjustIdleRundown(Reference, -(LONG_PTR)EX_RUNDOWN_COUNT_INC))
        ExfReleaseRundownProtection(Reference);
}

FORCEINLINE
VOID
_ExInitializeRundownProtection(
    _Out_ PEX_RUNDOWN_REF Reference)
{
    Reference->Ptr = NULL;
}

FORCEINLINE
VOID
_ExWaitForRundownProtectionRelease(
    _Inout_ PEX_RUNDOWN_REF Reference)
{
    switch (ExpChangeRundown(Reference, EX_RUNDOWN_ACTIVE, 0))
    {
        case 0:
        case EX_RUNDOWN_ACTIVE:
            return;

        default:
            ExfWaitForRundownProtectionRelease(Reference);
    }
}

FORCEINLINE
VOID
_ExRundownCompleted(
    _Inout_ PEX_RUNDOWN_REF Reference)
{
    const ULONG_PTR Before = (ULONG_PTR)ExpSetRundown(Reference, EX_RUNDOWN_ACTIVE);

    ASSERT(Before & EX_RUNDOWN_ACTIVE);
    UNREFERENCED_PARAMETER(Before);
}

/* A push lock with one shared owner and nobody waiting */
#define EXP_PUSH_LOCK_ONE_READER (EX_PUSH_LOCK_SHARE_INC | EX_PUSH_LOCK_LOCK)

/* Every inline push lock routine is one exchange that fits the uncontended case */
FORCEINLINE
BOOLEAN
ExpMovePushLock(
    _Inout_ PEX_PUSH_LOCK Lock,
    _In_ ULONG_PTR From,
    _In_ ULONG_PTR To)
{
    return (ULONG_PTR)ExpChangePushlock(&Lock->Ptr, To, From) == From;
}

FORCEINLINE
VOID
_ExInitializePushLock(
    _Out_ PEX_PUSH_LOCK Lock)
{
    Lock->Value = 0;
}

/* Setting the lock bit takes the lock even with waiters queued, as long as nobody owns it */
FORCEINLINE
BOOLEAN
ExTryToAcquirePushLockExclusive(
    _Inout_ PEX_PUSH_LOCK Lock)
{
#ifdef _WIN64
    const BOOLEAN Owned = InterlockedBitTestAndSet64((PLONG64)&Lock->Value, EX_PUSH_LOCK_LOCK_V);
#else
    const BOOLEAN Owned = InterlockedBitTestAndSet((PLONG)&Lock->Value, EX_PUSH_LOCK_LOCK_V);
#endif

    ASSERT(Lock->Locked || Owned);
    return !Owned;
}

FORCEINLINE
VOID
ExAcquirePushLockExclusive(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    if (!ExTryToAcquirePushLockExclusive(Lock))
        ExfAcquirePushLockExclusive(Lock);

    ASSERT(Lock->Locked);
}

FORCEINLINE
VOID
ExAcquirePushLockShared(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    if (!ExpMovePushLock(Lock, 0, EXP_PUSH_LOCK_ONE_READER))
        ExfAcquirePushLockShared(Lock);

    ASSERT(Lock->Locked);
}

FORCEINLINE
BOOLEAN
ExConvertPushLockSharedToExclusive(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    return ExpMovePushLock(Lock, EXP_PUSH_LOCK_ONE_READER, EX_PUSH_LOCK_LOCK);
}

FORCEINLINE
VOID
ExReleasePushLockShared(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    ASSERT(Lock->Locked);

    if (!ExpMovePushLock(Lock, EXP_PUSH_LOCK_ONE_READER, 0))
        ExfReleasePushLockShared(Lock);
}

FORCEINLINE
VOID
ExReleasePushLockExclusive(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    EX_PUSH_LOCK Before;

    /* The lock bit is known to be set, so taking one off the word clears it and nothing else */
    Before.Value = InterlockedExchangeAddSizeT((PSIZE_T)&Lock->Value, -(SSIZE_T)EX_PUSH_LOCK_LOCK);

    ASSERT(Before.Locked);
    ASSERT(Before.Shared == 0 || Before.Waiting);

    if (Before.Waiting && !Before.Waking)
        ExfTryToWakePushLock(Lock);
}

/* For an owner that does not know which way the lock is held */
FORCEINLINE
VOID
ExReleasePushLock(
    _Inout_ PEX_PUSH_LOCK Lock)
{
    const EX_PUSH_LOCK Before = *Lock;
    const ULONG_PTR After = (Before.Shared > 1) ? Before.Value - EX_PUSH_LOCK_SHARE_INC : 0;

    ASSERT(Before.Locked);

    if (Before.Waiting || !ExpMovePushLock(Lock, Before.Value, After))
        ExfReleasePushLock(Lock);
}

FORCEINLINE
VOID
ExpTakeFastMutex(PFAST_MUTEX Mutex, PKTHREAD Thread)
{
    ASSERT(ReadPointerAcquire((PVOID volatile *)&Mutex->Owner) != Thread);
    if (InterlockedBitTestAndReset(&Mutex->Count, FM_LOCK_BIT_V))
        KiPublishMutexOwner(Mutex, &Mutex->Count, (PVOID volatile *)&Mutex->Owner, Thread);
    else
        KiWaitForMutex(Mutex, FALSE);
}

FORCEINLINE
VOID
ExpReleaseFastMutexState(PFAST_MUTEX Mutex)
{
    ASSERT(ReadPointerAcquire((PVOID volatile *)&Mutex->Owner) == KeGetCurrentThread());
    WritePointerRelease((PVOID volatile *)&Mutex->Owner, NULL);
    if (InterlockedCompareExchange(&Mutex->Count, FM_LOCK_BIT, 0) != 0)
        KiReleaseContendedMutex(Mutex, FALSE);
}

/* A thread that owns a fast mutex must not be stopped by a kernel APC that wants the same one */
FORCEINLINE
BOOLEAN
ExpKernelApcsAreOff(
    _In_ PKTHREAD Thread)
{
    if (KeGetCurrentIrql() == APC_LEVEL || Thread->CombinedApcDisable != 0)
        return TRUE;

    /* Threads without a user part have nobody to send them one */
    return Thread->Teb == NULL || (ULONG_PTR)Thread->Teb >= (ULONG_PTR)MM_SYSTEM_RANGE_START;
}

FORCEINLINE
VOID
_ExAcquireFastMutexUnsafe(
    _Inout_ PFAST_MUTEX Mutex)
{
    PKTHREAD Thread = KeGetCurrentThread();

    ASSERT(ExpKernelApcsAreOff(Thread));
    ExpTakeFastMutex(Mutex, Thread);
}

FORCEINLINE
VOID
_ExReleaseFastMutexUnsafe(
    _Inout_ PFAST_MUTEX Mutex)
{
    ASSERT(ExpKernelApcsAreOff(KeGetCurrentThread()));
    ExpReleaseFastMutexState(Mutex);
}

FORCEINLINE
VOID
_ExAcquireFastMutex(
    _Inout_ PFAST_MUTEX Mutex)
{
    KIRQL CallerIrql;

    KeRaiseIrql(APC_LEVEL, &CallerIrql);
    ASSERT(CallerIrql <= APC_LEVEL);
    ExpTakeFastMutex(Mutex, KeGetCurrentThread());

    /* The mutex protects this field as well, so it is only written once it is ours */
    Mutex->OldIrql = CallerIrql;
}

FORCEINLINE
VOID
_ExReleaseFastMutex(
    _Inout_ PFAST_MUTEX Mutex)
{
    const KIRQL CallerIrql = (KIRQL)Mutex->OldIrql;

    ASSERT(KeGetCurrentIrql() == APC_LEVEL);
    ExpReleaseFastMutexState(Mutex);
    KeLowerIrql(CallerIrql);
}

FORCEINLINE
BOOLEAN
_ExTryToAcquireFastMutex(
    _Inout_ PFAST_MUTEX Mutex)
{
    KIRQL CallerIrql;

    KeRaiseIrql(APC_LEVEL, &CallerIrql);
    ASSERT(CallerIrql <= APC_LEVEL);

    if (InterlockedCompareExchange(&Mutex->Count, 0, FM_LOCK_BIT) != FM_LOCK_BIT)
    {
        KeLowerIrql(CallerIrql);
        YieldProcessor();
        return FALSE;
    }

    KiPublishMutexOwner(Mutex, &Mutex->Count, (PVOID volatile *)&Mutex->Owner, KeGetCurrentThread());
    Mutex->OldIrql = CallerIrql;
    return TRUE;
}

FORCEINLINE
VOID
_ExEnterCriticalRegionAndAcquireFastMutexUnsafe(
    _Inout_ PFAST_MUTEX Mutex)
{
    KeEnterCriticalRegion();
    _ExAcquireFastMutexUnsafe(Mutex);
}

FORCEINLINE
VOID
_ExReleaseFastMutexUnsafeAndLeaveCriticalRegion(
    _Inout_ PFAST_MUTEX Mutex)
{
    _ExReleaseFastMutexUnsafe(Mutex);
    KeLeaveCriticalRegion();
}
