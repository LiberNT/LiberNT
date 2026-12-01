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
    ExWin32RetireBodyOnly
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
