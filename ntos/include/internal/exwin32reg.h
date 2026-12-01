#pragma once

#define EX_WIN32_INDEX_BUCKETS 64

typedef enum _EX_WIN32_OBJECT_TYPE
{
    ExWin32WindowStation = 1,
    ExWin32Desktop = 2,
    ExWin32ObjectTypeLimit
} EX_WIN32_OBJECT_TYPE;

typedef enum _EX_WIN32_REGISTRY_STATE
{
    ExWin32RegistryNew = 0,
    ExWin32RegistryClaimed,
    ExWin32RegistryPublished,
    ExWin32RegistryClosing,
    ExWin32RegistryDetached
} EX_WIN32_REGISTRY_STATE;

typedef enum _EX_WIN32_RECORD_STATE
{
    ExWin32RecordPrepared = 1,
    ExWin32RecordBound,
    ExWin32RecordUnbound
} EX_WIN32_RECORD_STATE;

typedef enum _EX_WIN32_LIFE_STATE
{
    ExWin32LifeConstructing = 0,
    ExWin32LifeReady,
    ExWin32LifeFailed
} EX_WIN32_LIFE_STATE;

typedef enum _EX_WIN32_GATE_PHASE
{
    ExWin32GateNone,
    ExWin32GateClassifying,
    ExWin32GateStarting,
    ExWin32GateReady,
    ExWin32GateDying
} EX_WIN32_GATE_PHASE;

typedef struct _EX_WIN32_REGISTRY
{
    KSPIN_LOCK Lock;
    volatile LONG References;
    ULONG SessionId;
    EX_WIN32_REGISTRY_STATE State;
    volatile LONG ClaimConsumed;
    PVOID MmSession;
    PKTHREAD ClaimThread;
    EX_RUNDOWN_REF Rundown;
    LIST_ENTRY Records;
    LIST_ENTRY Admitted;
    ULONG Prepared;
    ULONG Bound[ExWin32ObjectTypeLimit];
} EX_WIN32_REGISTRY, *PEX_WIN32_REGISTRY;

typedef struct _EX_WIN32_RECORD
{
    LIST_ENTRY IndexLink;
    LIST_ENTRY RegistryLink;
    PVOID Body;
    PEX_WIN32_REGISTRY Registry;
    volatile LONG References;
    volatile LONG Resources;
    volatile LONG Life;
    volatile LONG CreatorOpened;
    PKTHREAD Creator;
    EX_WIN32_OBJECT_TYPE Type;
    EX_WIN32_RECORD_STATE State;
} EX_WIN32_RECORD, *PEX_WIN32_RECORD;

typedef struct _EX_WIN32_PIN
{
    LIST_ENTRY Link;
    PKTHREAD Thread;
    PEX_WIN32_REGISTRY Registry;
    struct _EX_WIN32_PIN *Owner;
    ULONG Depth;
} EX_WIN32_PIN, *PEX_WIN32_PIN;

typedef enum _EX_WIN32_RETIRE_STATE
{
    ExWin32RetireLive = 0,
    ExWin32RetireQueued,
    ExWin32RetireClaimed,
    ExWin32RetireBodyOnly,
    ExWin32RetireHeld
} EX_WIN32_RETIRE_STATE;

typedef
VOID
(NTAPI *PEX_WIN32_RETIRE_BODY)(
    _In_ PVOID Body,
    _In_ BOOLEAN Draining);

typedef struct _EX_WIN32_RETIRE_CALLBACKS
{
    PEX_WIN32_RETIRE_BODY Delete;
    PEX_WIN32_RETIRE_BODY Free;
} EX_WIN32_RETIRE_CALLBACKS, *PEX_WIN32_RETIRE_CALLBACKS;

typedef
VOID
(NTAPI *PEX_WIN32_RELEASE_RESOURCES)(
    _In_ PVOID Body);

typedef struct _EX_WIN32_RETIRE_CUTOFF
{
    PEX_WIN32_RELEASE_RESOURCES Release[ExWin32ObjectTypeLimit];
} EX_WIN32_RETIRE_CUTOFF, *PEX_WIN32_RETIRE_CUTOFF;

VOID
NTAPI
ExpInitializeWin32Index(VOID);

VOID
NTAPI
ExRegisterWin32RetireCallbacks(
    _In_ const EX_WIN32_RETIRE_CALLBACKS *Callbacks);

BOOLEAN
NTAPI
ExQueueWin32Retirement(
    _In_ PVOID Body);

BOOLEAN
NTAPI
ExSealWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry);

EX_WIN32_RETIRE_STATE
NTAPI
ExQueryWin32RetireState(
    _In_ PVOID Body);

BOOLEAN
NTAPI
ExIsWin32RetirementEnabled(VOID);

VOID
NTAPI
ExActivateWin32Retirement(VOID);

VOID
NTAPI
ExBeginWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry);

NTSTATUS
NTAPI
ExCompleteWin32Retirement(
    _In_ const EX_WIN32_RETIRE_CUTOFF *Cutoff);

BOOLEAN
NTAPI
ExEndWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry);

VOID
NTAPI
ExRetireWin32BodyOnly(
    _In_ PVOID Body);

NTSTATUS
NTAPI
ExAdmitWin32ObjectUse(
    _In_ PVOID Body,
    _Out_ PEX_WIN32_PIN Pin);

#if DBG
VOID
NTAPI
ExpDbgEnableWin32Retirement(VOID);
#endif

BOOLEAN
NTAPI
ExIsWin32ObjectForeign(
    _In_ PVOID Body,
    _In_ PEPROCESS Process);

VOID
NTAPI
ExSetWin32StationGate(
    _In_ PVOID Body,
    _In_ EX_WIN32_GATE_PHASE Phase);

EX_WIN32_GATE_PHASE
NTAPI
ExQueryWin32StationGate(
    _In_ PVOID Body);

NTSTATUS
NTAPI
ExCheckWin32StationGate(
    _In_ PVOID Body,
    _In_ PEPROCESS Process);

VOID
NTAPI
ExSetWin32RegistryCsr(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Registered);

ULONG
NTAPI
ExQueryWin32RegistryResources(
    _In_ PEX_WIN32_REGISTRY Registry);

NTSTATUS
NTAPI
ExStageWin32InheritedHandles(
    _In_ PEPROCESS Process);

VOID
NTAPI
ExUnstageWin32InheritedHandles(
    _In_ PEPROCESS Process);

BOOLEAN
NTAPI
ExIsWin32ProcessStaged(
    _In_ PEPROCESS Process);

#if DBG
NTSTATUS
NTAPI
ExpDbgPauseWin32Commit(
    _In_ PEPROCESS Process);
#endif

NTSTATUS
NTAPI
ExCommitWin32InheritedHandles(
    _In_ PEPROCESS Process);

NTSTATUS
NTAPI
ExAcquireWin32ObjectRundown(
    _In_ PVOID Body,
    _Out_ PEX_WIN32_REGISTRY *Held);

NTSTATUS
NTAPI
ExReferenceCurrentWin32Registry(
    _Out_ PEX_WIN32_REGISTRY *Registry);

NTSTATUS
NTAPI
ExAcquireWin32RegistryRundown(
    _In_ PEX_WIN32_REGISTRY Registry);

NTSTATUS
NTAPI
ExReferenceWin32StationBodies(
    _In_ PEX_WIN32_REGISTRY Registry,
    _In_ ULONG Tag,
    _Outptr_result_maybenull_ PVOID **Bodies,
    _Out_ PULONG Count);

VOID
NTAPI
ExReleaseWin32ObjectRundown(
    _In_opt_ PEX_WIN32_REGISTRY Held);

BOOLEAN
NTAPI
ExIsWin32ObjectParticipating(
    _In_ PVOID Body);

NTSTATUS
NTAPI
ExCheckWin32ObjectHolder(
    _In_ PVOID Body,
    _In_ PEPROCESS Holder);

BOOLEAN
NTAPI
ExFindWin32HolderHandle(
    _In_ PEPROCESS Holder,
    _In_ POBJECT_TYPE ObjectType,
    _Out_ PHANDLE Handle,
    _Outptr_ PVOID *Object);

NTSTATUS
NTAPI
ExCreateWin32Registry(
    _In_ ULONG SessionId,
    _Out_ PEX_WIN32_REGISTRY *Registry);

VOID
NTAPI
ExReferenceWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry);

VOID
NTAPI
ExDereferenceWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry);

EX_WIN32_REGISTRY_STATE
NTAPI
ExQueryWin32RegistryState(
    _In_ PEX_WIN32_REGISTRY Registry);

NTSTATUS
NTAPI
ExClaimWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _In_ PVOID MmSession,
    _In_ ULONG SessionId);

BOOLEAN
NTAPI
ExConsumeWin32Claim(
    _Inout_ PEX_WIN32_REGISTRY Registry);

VOID
NTAPI
ExPublishWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry);

VOID
NTAPI
ExCloseWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry);

VOID
NTAPI
ExDetachWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry);

NTSTATUS
NTAPI
ExAdmitWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _Out_ PEX_WIN32_PIN Pin);

VOID
NTAPI
ExReleaseWin32Pin(
    _Inout_ PEX_WIN32_PIN Pin);

VOID
NTAPI
ExWaitWin32RegistryRundown(
    _Inout_ PEX_WIN32_REGISTRY Registry);

NTSTATUS
NTAPI
ExPrepareWin32Record(
    _In_opt_ PEX_WIN32_REGISTRY Registry,
    _In_ EX_WIN32_OBJECT_TYPE Type,
    _Out_ PEX_WIN32_RECORD *Record);

VOID
NTAPI
ExReleasePreparedWin32Record(
    _Inout_ PEX_WIN32_RECORD Record);

NTSTATUS
NTAPI
ExBindWin32Record(
    _Inout_ PEX_WIN32_RECORD Record,
    _In_ PVOID Body);

PEX_WIN32_RECORD
NTAPI
ExLookupWin32Record(
    _In_ PVOID Body);

VOID
NTAPI
ExDereferenceWin32Record(
    _Inout_ PEX_WIN32_RECORD Record);

VOID
NTAPI
ExUnbindWin32Record(
    _In_ PVOID Body);

VOID
NTAPI
ExMarkWin32Resource(
    _In_ PVOID Body,
    _In_ ULONG Resource);

VOID
NTAPI
ExClearWin32Resource(
    _In_ PVOID Body,
    _In_ ULONG Resource);

ULONG
NTAPI
ExQueryWin32Resources(
    _In_ PVOID Body);

VOID
NTAPI
ExSetWin32ObjectLife(
    _In_ PVOID Body,
    _In_ EX_WIN32_LIFE_STATE Life);

EX_WIN32_LIFE_STATE
NTAPI
ExQueryWin32ObjectLife(
    _In_ PVOID Body);

BOOLEAN
NTAPI
ExConsumeWin32CreatorOpen(
    _In_ PVOID Body);

NTSTATUS
NTAPI
ExPrepareWin32SessionRecord(
    _In_ EX_WIN32_OBJECT_TYPE Type,
    _Out_ PEX_WIN32_RECORD *Record,
    _Out_ PEX_WIN32_PIN Pin);
