/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Composition connections, producer commands and resource ownership
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "../w32kbasep.h"
#include "../dxgk/wddm_bridge.h"
#include <pseh/pseh2.h>
#include <libernt/dwmframe.h>
#include <libernt/dcompbatch.h>
#include <libernt/ntdcomp.h>

#define NDEBUG
#include <debug.h>

#define DCOMP_TAG 'pmCD'
#define DCOMP_MAX_REFS 4

typedef struct _DCOMP_RESOURCE
{
    LIST_ENTRY Entry;
    LIST_ENTRY DirtyEntry;
    UINT Identifier;
    UINT Type;
    UINT RefHolders;
    struct _DCOMP_RESOURCE *Parent;
    LIST_ENTRY Children;
    LIST_ENTRY Sibling;
    UINT FloatValues[12];
    UINT FloatProperties;
    UINT IntegerValues[19];
    UINT IntegerProperties;
    UINT InternalId;
    UINT DirtyFloats;
    UINT DirtyIntegers;
    BOOLEAN Published;
    BOOLEAN ChildrenDirty;
    struct _DCOMP_RESOURCE *Refs[DCOMP_MAX_REFS];
    UINT RefProps[DCOMP_MAX_REFS];
    UINT DirtyRefs;
    ULONGLONG TargetWindow;
    UINT TargetBindingId;
    UINT TargetTopmost;
    BOOLEAN TargetDirty;
    ULONGLONG SurfaceToken;
    BOOLEAN SurfaceTokenDirty;
    PVOID SharedObject;
    BOOLEAN SharedObjectDirty;
    struct _DCOMP_INPUT_SINK *InputSink;
    BOOLEAN InputSinkDirty;
    UINT FloatArray0[16];
    UINT FloatArray0Count;
    UINT FloatArray0Prop;
    UINT FloatArray1[8];
    UINT FloatArray1Count;
    UINT FloatArray1Prop;
    UCHAR DirtyFloatArrays;
    struct _DCOMP_RESOURCE *AnimTarget;
    UINT AnimTargetProp;
    ULONGLONG AnimBeginNs;
    ULONGLONG AnimEndNs;
    UINT AnimFlags;
    UINT AnimSegCount;
    DCOMP_ANIM_SEGMENT AnimSegments[DCOMP_ANIM_MAX_SEGMENTS];
    BOOLEAN AnimDirty;
} DCOMP_RESOURCE;

typedef struct _DCOMP_RESOURCE_ENTRY
{
    UINT Identifier;
    DCOMP_RESOURCE *Resource;
} DCOMP_RESOURCE_ENTRY;

typedef enum _DCOMP_BATCH_TYPE
{
    DCompBatchOpen = 5,
    DCompBatchClose = 6,
    DCompBatchCommands = 7
} DCOMP_BATCH_TYPE;

/* The connection owns published batches. A live producer keeps a second
 * link to its commands, but retiring that producer must not discard them. */
typedef struct _DCOMP_BATCH
{
    DXGK_COMPOSITION_BATCH_LIST Interface;
    struct _DCOMP_BATCH *Next;
    struct _DCOMP_CONNECTION *Connection;
    struct _DCOMP_CHANNEL *Producer;
    ULONGLONG Generation;
    ULONGLONG BatchSeq;
    LIST_ENTRY ConnectionEntry;
    LIST_ENTRY ChannelEntry;
    DCOMP_BATCH_TYPE Type;
    BOOLEAN Returned;
    BOOLEAN Discarded;
    UINT ChannelId;
    UINT CommitId;
    ULONG Flags;
    UINT ByteCount;
    ULONG ProcessId;
    ULONGLONG ProcessSequence;
    PKEVENT Event;
    UCHAR Commands[ANYSIZE_ARRAY];
} DCOMP_BATCH;

C_ASSERT((FIELD_OFFSET(DCOMP_BATCH, Commands) & (sizeof(UINT) - 1)) == 0);

typedef struct _DCOMP_DETACHED_EVENT
{
    LIST_ENTRY Entry;
    ULONGLONG Window;
    UINT BindingId;
    ULONG Topmost;
} DCOMP_DETACHED_EVENT;

typedef struct _DCOMP_TARGET_BINDING
{
    LIST_ENTRY GlobalEntry;
    LIST_ENTRY ProcessEntry;
    UINT BindingId;
    ULONGLONG Window;
    ULONG Topmost;
    ULONG SessionId;
    BOOLEAN Detached;
    BOOLEAN InGlobalList;
} DCOMP_TARGET_BINDING;

typedef struct _DCOMP_SURFACE_PUB
{
    LIST_ENTRY Entry;
    PKEVENT ReadyEvent;
    ULONGLONG UpdateId;
    ULONG Generation;
    BOOLEAN Delivered;
} DCOMP_SURFACE_PUB;

typedef struct _DCOMP_SURFACE
{
    LIST_ENTRY GlobalEntry;
    LIST_ENTRY ProcessEntry;
    ULONGLONG Token;
    ULONG SessionId;
    PEPROCESS OwnerProcess;
    ULONG Generation;
    ULONGLONG PublishedUpdateId;
    LUID AdapterLuid;
    ULONG GlobalShare;
    ULONG Width;
    ULONG Height;
    ULONG Format;
    ULONG Flags;
    ULONG SourceWidth;
    ULONG SourceHeight;
    BOOLEAN PendingUpdate;
    BOOLEAN Destroyed;
    BOOLEAN InProcessList;
    LIST_ENTRY Publications;
} DCOMP_SURFACE;

typedef struct _DCOMP_CONNECTION
{
    LIST_ENTRY Entry;
    ULONG SessionId;
    LONG References;
    PEPROCESS Owner;
    PKEVENT Event;
    BOOLEAN ConnectionFlag;
    LIST_ENTRY Batches;
    LIST_ENTRY InFlightBatches;
    LIST_ENTRY ReturnedBatches;
    LIST_ENTRY DetachedTargets;
    UINT NextChannelId;
    ULONGLONG Generation;
    ULONGLONG NextBatchSeq;
} DCOMP_CONNECTION;

typedef struct _DCOMP_CHANNEL
{
    LIST_ENTRY Entry;
    LONG References;
    UINT Identifier;
    BOOLEAN Listed;
    DCOMP_CONNECTION *Connection;
    PEPROCESS Process;
    PVOID Section;
    PVOID SessionView;
    PVOID UserView;
    UINT SectionSize;
    ULONG_PTR ResourceLock;
    RTL_AVL_TABLE ResourceTable;
    LIST_ENTRY Resources;
    LIST_ENTRY ChangedResources;
    LIST_ENTRY ReleasedResources;
    LIST_ENTRY Batches;
    UINT NextResourceId;
    UINT ConnectionId;
    UINT CommitSequence;
    UINT PublishedCommitId;
    UINT ReturnedCommitId;
    BOOLEAN DescriptionDirty;
    DCOMP_BATCH *OpenBatch;
    DCOMP_BATCH *CloseBatch;
    PKEVENT Event;
    PKEVENT CommitCompletionEvent;
    ULONGLONG OpenGeneration;
} DCOMP_CHANNEL;

typedef struct _DCOMP_PROCESS
{
    LIST_ENTRY Channels;
    LIST_ENTRY Targets;
    LIST_ENTRY Surfaces;
    DCOMP_CONNECTION *Connection;
    ULONG_PTR ConnectionIdentifier;
} DCOMP_PROCESS;

typedef struct _W32K_DCOMP_SESSION
{
    /* This lock protects identifiers and references, never section mapping or
     * destruction. USER may precede it during compositor/process teardown. */
    ULONG_PTR g_DCompLock;
    /* This lock is taken last: USER, g_DCompLock and the resource lock of a channel may all precede it */
    LIST_ENTRY g_DCompInputSinks;
    LIST_ENTRY g_DCompInputTables;
    ULONG_PTR g_DCompInputLock;
    ULONGLONG g_DCompInputSinkId;
    LIST_ENTRY g_DCompConnections;
    LIST_ENTRY g_DCompTargets;
    LIST_ENTRY g_DCompSurfaces;
    /* TODO: set by the compositor attach of the composition engine, which is not ported yet; no process connects until then */
    PEPROCESS g_DCompCompositor;
    UINT g_NextTargetBindingId;
    ULONGLONG g_NextSurfaceToken;
    ULONGLONG g_NextSurfaceUpdateId;
} W32K_DCOMP_SESSION;

static
VOID
NTAPI
W32kInitializeDCompSession(
    _Inout_ PVOID Part)
{
    W32K_DCOMP_SESSION *Session = Part;

    InitializeListHead(&Session->g_DCompInputSinks);
    InitializeListHead(&Session->g_DCompInputTables);
    InitializeListHead(&Session->g_DCompConnections);
    InitializeListHead(&Session->g_DCompTargets);
    InitializeListHead(&Session->g_DCompSurfaces);
}

W32K_DEFINE_SESSION_PART(W32kDCompSession, W32K_DCOMP_SESSION, W32kInitializeDCompSession);

#define W32kDCompSessionOf() W32K_BASE_SESSION(W32kDCompSession, W32K_DCOMP_SESSION)
#define g_DCompLock (W32kDCompSessionOf()->g_DCompLock)
#define g_DCompInputSinks (W32kDCompSessionOf()->g_DCompInputSinks)
#define g_DCompInputTables (W32kDCompSessionOf()->g_DCompInputTables)
#define g_DCompInputLock (W32kDCompSessionOf()->g_DCompInputLock)
#define g_DCompInputSinkId (W32kDCompSessionOf()->g_DCompInputSinkId)
#define g_DCompConnections (W32kDCompSessionOf()->g_DCompConnections)
#define g_DCompTargets (W32kDCompSessionOf()->g_DCompTargets)
#define g_DCompSurfaces (W32kDCompSessionOf()->g_DCompSurfaces)
#define g_DCompCompositor (W32kDCompSessionOf()->g_DCompCompositor)
#define g_NextTargetBindingId (W32kDCompSessionOf()->g_NextTargetBindingId)
#define g_NextSurfaceToken (W32kDCompSessionOf()->g_NextSurfaceToken)
#define g_NextSurfaceUpdateId (W32kDCompSessionOf()->g_NextSurfaceUpdateId)

/* A sink that visuals refer to. The compositor only knows its identifier. */
typedef struct _DCOMP_INPUT_SINK
{
    LIST_ENTRY Entry;
    ULONGLONG Identifier;
    PVOID Object;
} DCOMP_INPUT_SINK;

/* The places on screen that visuals take input at, topmost first, as the compositor of the session last reported them */
typedef struct _DCOMP_INPUT_TABLE
{
    LIST_ENTRY Entry;
    ULONG SessionId;
    ULONG Count;
    struct
    {
        PVOID Sink;
        DWM_DCOMP_INPUT_REGION Region;
    } Items[ANYSIZE_ARRAY];
} DCOMP_INPUT_TABLE;



static VOID DCompDestroyResources(DCOMP_CHANNEL *Channel);
static VOID DCompDereferenceConnection(DCOMP_CONNECTION *Connection);
static VOID DCompLock(VOID);
static VOID DCompUnlock(VOID);
static const DXGK_COMPOSITION_BATCH_LIST_VTABLE DCompBatchVtbl;

static DCOMP_BATCH *
DCompAllocateBatch(DCOMP_BATCH_TYPE Type, UINT ByteCount)
{
    SIZE_T Size = FIELD_OFFSET(DCOMP_BATCH, Commands) + (SIZE_T)ByteCount;
    DCOMP_BATCH *Batch;

    if (Size < ByteCount)
        return NULL;
    Batch = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Size, DCOMP_TAG);
    if (Batch != NULL)
    {
        RtlZeroMemory(Batch, FIELD_OFFSET(DCOMP_BATCH, Commands));
        Batch->Interface.Vtbl = &DCompBatchVtbl;
        InitializeListHead(&Batch->ConnectionEntry);
        InitializeListHead(&Batch->ChannelEntry);
        Batch->Type = Type;
        Batch->ByteCount = ByteCount;
    }
    return Batch;
}

static VOID
DCompFreeBatch(DCOMP_BATCH *Batch)
{
    DCOMP_CONNECTION *Connection = Batch->Connection;

    if (Batch->Event != NULL)
        ObDereferenceObject(Batch->Event);
    ExFreePoolWithTag(Batch, DCOMP_TAG);
    if (Connection != NULL)
        DCompDereferenceConnection(Connection);
}

/* The caller holds g_DCompLock and owns a connection reference. A detached
 * batch pins the connection independently of the compositor and producer. */
static DXGK_COMPOSITION_BATCH_LIST *
DCompTakeConnectionBatchesLocked(DCOMP_CONNECTION *Connection)
{
    DCOMP_BATCH *First = NULL;
    DCOMP_BATCH **Tail = &First;

    while (!IsListEmpty(&Connection->Batches))
    {
        DCOMP_BATCH *Batch = CONTAINING_RECORD(RemoveHeadList(&Connection->Batches), DCOMP_BATCH, ConnectionEntry);
        InitializeListHead(&Batch->ConnectionEntry);
        ASSERT(Batch->Connection == NULL && Batch->Next == NULL);
        Batch->Connection = Connection;
        Batch->Generation = Connection->Generation;
        ++Connection->References;
        *Tail = Batch;
        Tail = &Batch->Next;
    }
    return First != NULL ? &First->Interface : NULL;
}

static DXGK_COMPOSITION_BATCH_LIST *NTAPI
DCompBatchGetNext(DXGK_COMPOSITION_BATCH_LIST *Interface)
{
    DCOMP_BATCH *Batch = CONTAINING_RECORD(Interface, DCOMP_BATCH, Interface);
    return Batch->Next != NULL ? &Batch->Next->Interface : NULL;
}

static VOID NTAPI
DCompBatchReturn(DXGK_COMPOSITION_BATCH_LIST *Interface, BOOLEAN Discard)
{
    DCOMP_BATCH *Batch = CONTAINING_RECORD(Interface, DCOMP_BATCH, Interface);
    DCOMP_CONNECTION *Connection = Batch->Connection;
    BOOLEAN Connected;
    BOOLEAN Recycle;

    DCompLock();
    ASSERT(Connection != NULL && !Batch->Returned && IsListEmpty(&Batch->ConnectionEntry));
    Connected = Connection->Owner != NULL && Batch->Generation == Connection->Generation;
    Recycle = Connected && Batch->Producer != NULL;
    Batch->Discarded = Discard || !Connected;
    Batch->Returned = TRUE;
    Batch->Next = NULL;
    if (Batch->Producer != NULL)
    {
        if (Connected)
        {
            /* Return progress includes cancelled batches. It is separate
             * from rendering or presentation completion. */
            Batch->Producer->ReturnedCommitId = Batch->CommitId;
            KeSetEvent(Batch->Producer->Event, IO_NO_INCREMENT, FALSE);
            if (Batch->Producer->CommitCompletionEvent != NULL)
                KeSetEvent(Batch->Producer->CommitCompletionEvent, IO_NO_INCREMENT, FALSE);
        }
        Batch->Producer = NULL;
    }
    if (!IsListEmpty(&Batch->ChannelEntry))
    {
        RemoveEntryList(&Batch->ChannelEntry);
        InitializeListHead(&Batch->ChannelEntry);
    }
    if (Recycle)
        InsertTailList(&Connection->ReturnedBatches, &Batch->ConnectionEntry);
    DCompUnlock();

    if (!Recycle)
        DCompFreeBatch(Batch);
}

static const DXGK_COMPOSITION_BATCH_LIST_VTABLE DCompBatchVtbl =
{
    DCompBatchGetNext,
    DCompBatchReturn
};

static VOID
DCompCompleteSurfacePubs(PLIST_ENTRY Retired)
{
    while (!IsListEmpty(Retired))
    {
        DCOMP_SURFACE_PUB *Pub = CONTAINING_RECORD(RemoveHeadList(Retired), DCOMP_SURFACE_PUB, Entry);
        if (Pub->ReadyEvent != NULL)
        {
            KeSetEvent(Pub->ReadyEvent, IO_NO_INCREMENT, FALSE);
            ObDereferenceObject(Pub->ReadyEvent);
        }
        ExFreePoolWithTag(Pub, DCOMP_TAG);
    }
}

static VOID
DCompFreeDetachedEvents(PLIST_ENTRY Retired)
{
    while (!IsListEmpty(Retired))
    {
        DCOMP_DETACHED_EVENT *Ev = CONTAINING_RECORD(RemoveHeadList(Retired), DCOMP_DETACHED_EVENT, Entry);
        ExFreePoolWithTag(Ev, DCOMP_TAG);
    }
}

static VOID
DCompRetireSessionSurfacePubsLocked(ULONG SessionId, PLIST_ENTRY RetiredPubs, PLIST_ENTRY FreedSurfaces)
{
    PLIST_ENTRY Entry = g_DCompSurfaces.Flink;

    ASSERT(KeAreApcsDisabled());
    while (Entry != &g_DCompSurfaces)
    {
        PLIST_ENTRY Next = Entry->Flink;
        DCOMP_SURFACE *Surface = CONTAINING_RECORD(Entry, DCOMP_SURFACE, GlobalEntry);
        if (Surface->SessionId == SessionId)
        {
            Surface->PendingUpdate = FALSE;
            while (!IsListEmpty(&Surface->Publications))
                InsertTailList(RetiredPubs, RemoveHeadList(&Surface->Publications));
            if (Surface->Destroyed && !Surface->InProcessList)
            {
                RemoveEntryList(&Surface->GlobalEntry);
                InsertTailList(FreedSurfaces, &Surface->GlobalEntry);
            }
        }
        Entry = Next;
    }
}

/* All list changes happen under g_DCompLock; pool frees happen outside it. */
static VOID
DCompRetireConnectionBatches(DCOMP_CONNECTION *Connection, PLIST_ENTRY Retired,
                             PLIST_ENTRY RetiredDetached, PLIST_ENTRY RetiredPubs,
                             PLIST_ENTRY FreedSurfaces)
{
    DXGK_COMPOSITION_BATCH_LIST *Interface = DCompTakeConnectionBatchesLocked(Connection);

    while (Interface != NULL)
    {
        DCOMP_BATCH *Batch = CONTAINING_RECORD(Interface, DCOMP_BATCH, Interface);
        Interface = Interface->Vtbl->GetNext(Interface);
        Batch->Next = NULL;
        if (Batch->Producer != NULL)
        {
            KeSetEvent(Batch->Producer->Event, IO_NO_INCREMENT, FALSE);
            Batch->Producer = NULL;
        }
        if (!IsListEmpty(&Batch->ChannelEntry))
        {
            RemoveEntryList(&Batch->ChannelEntry);
            InitializeListHead(&Batch->ChannelEntry);
        }
        InsertTailList(Retired, &Batch->ConnectionEntry);
    }
    while (!IsListEmpty(&Connection->InFlightBatches))
    {
        DCOMP_BATCH *Batch = CONTAINING_RECORD(RemoveHeadList(&Connection->InFlightBatches), DCOMP_BATCH, ConnectionEntry);
        Batch->Next = NULL;
        if (Batch->Producer != NULL)
        {
            KeSetEvent(Batch->Producer->Event, IO_NO_INCREMENT, FALSE);
            Batch->Producer = NULL;
        }
        if (!IsListEmpty(&Batch->ChannelEntry))
        {
            RemoveEntryList(&Batch->ChannelEntry);
            InitializeListHead(&Batch->ChannelEntry);
        }
        InsertTailList(Retired, &Batch->ConnectionEntry);
    }
    while (!IsListEmpty(&Connection->ReturnedBatches))
        InsertTailList(Retired, RemoveHeadList(&Connection->ReturnedBatches));
    while (!IsListEmpty(&Connection->DetachedTargets))
        InsertTailList(RetiredDetached, RemoveHeadList(&Connection->DetachedTargets));
    DCompRetireSessionSurfacePubsLocked(Connection->SessionId, RetiredPubs, FreedSurfaces);
}

static VOID
DCompFreeBatches(PLIST_ENTRY Retired)
{
    while (!IsListEmpty(Retired))
        DCompFreeBatch(CONTAINING_RECORD(RemoveHeadList(Retired), DCOMP_BATCH, ConnectionEntry));
}

static VOID
DCompReapReturnedBatches(DCOMP_CONNECTION *Connection)
{
    LIST_ENTRY Retired;

    InitializeListHead(&Retired);
    DCompLock();
    while (!IsListEmpty(&Connection->ReturnedBatches))
        InsertTailList(&Retired, RemoveHeadList(&Connection->ReturnedBatches));
    DCompUnlock();
    DCompFreeBatches(&Retired);
}

static RTL_GENERIC_COMPARE_RESULTS NTAPI
DCompCompareResource(PRTL_AVL_TABLE Table, PVOID First, PVOID Second)
{
    UINT Left = ((DCOMP_RESOURCE_ENTRY *)First)->Identifier;
    UINT Right = ((DCOMP_RESOURCE_ENTRY *)Second)->Identifier;

    UNREFERENCED_PARAMETER(Table);
    return Left < Right ? GenericLessThan : Left > Right ? GenericGreaterThan : GenericEqual;
}

static PVOID NTAPI
DCompAllocateResourceEntry(PRTL_AVL_TABLE Table, CLONG Size)
{
    UNREFERENCED_PARAMETER(Table);
    return ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Size, DCOMP_TAG);
}

static VOID NTAPI
DCompFreeResourceEntry(PRTL_AVL_TABLE Table, PVOID Buffer)
{
    UNREFERENCED_PARAMETER(Table);
    ExFreePoolWithTag(Buffer, DCOMP_TAG);
}

static VOID
DCompLock(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&g_DCompLock);
}

static VOID
DCompUnlock(VOID)
{
    ExReleasePushLockExclusive(&g_DCompLock);
    KeLeaveCriticalRegion();
}

static BOOLEAN
DCompIsCompositor(VOID)
{
    ASSERT(W32kIsUserLocked());
    return g_DCompCompositor != NULL && g_DCompCompositor == PsGetCurrentProcess();
}

static DCOMP_CHANNEL *
DCompReferenceChannel(UINT Identifier)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    DCOMP_PROCESS *Data;
    DCOMP_CHANNEL *Channel = NULL;
    PLIST_ENTRY Entry;

    DCompLock();
    Data = ProcessInfo != NULL ? ProcessInfo->CompositionState : NULL;
    if (Data != NULL)
    {
        for (Entry = Data->Channels.Flink; Entry != &Data->Channels; Entry = Entry->Flink)
        {
            DCOMP_CHANNEL *Current = CONTAINING_RECORD(Entry, DCOMP_CHANNEL, Entry);
            if (Current->Identifier == Identifier)
            {
                Channel = Current;
                InterlockedIncrement(&Channel->References);
                break;
            }
        }
    }
    DCompUnlock();
    return Channel;
}

static DCOMP_PROCESS *
DCompGetProcessLocked(PW32K_PROCESS ProcessInfo)
{
    DCOMP_PROCESS *Data;

    ASSERT(KeAreApcsDisabled());

    if (ProcessInfo == NULL)
        return NULL;
    Data = ProcessInfo->CompositionState;
    if (Data == NULL)
    {
        Data = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Data), DCOMP_TAG);
        if (Data != NULL)
        {
            RtlZeroMemory(Data, sizeof(*Data));
            InitializeListHead(&Data->Channels);
            InitializeListHead(&Data->Targets);
            InitializeListHead(&Data->Surfaces);
            ProcessInfo->CompositionState = Data;
        }
    }
    return Data;
}

static DCOMP_CONNECTION *
DCompFindConnectionLocked(ULONG SessionId)
{
    PLIST_ENTRY Entry;

    ASSERT(KeAreApcsDisabled());

    for (Entry = g_DCompConnections.Flink; Entry != &g_DCompConnections; Entry = Entry->Flink)
    {
        DCOMP_CONNECTION *Connection = CONTAINING_RECORD(Entry, DCOMP_CONNECTION, Entry);
        if (Connection->SessionId == SessionId)
            return Connection;
    }
    return NULL;
}

static VOID
DCompDereferenceConnection(DCOMP_CONNECTION *Connection)
{
    BOOLEAN Free = FALSE;

    DCompLock();
    ASSERT(Connection->References > 1);
    if (--Connection->References == 1 && Connection->Owner == NULL)
    {
        /* The disconnected session entry has no producers or temporary
         * references left. Reconnection can otherwise reuse this entry. */
        RemoveEntryList(&Connection->Entry);
        Connection->References = 0;
        Free = TRUE;
    }
    DCompUnlock();
    if (Free)
    {
        ASSERT(IsListEmpty(&Connection->Batches));
        ASSERT(IsListEmpty(&Connection->InFlightBatches));
        ASSERT(IsListEmpty(&Connection->ReturnedBatches));
        ASSERT(IsListEmpty(&Connection->DetachedTargets));
        ExFreePoolWithTag(Connection, DCOMP_TAG);
    }
}

static VOID
DCompDereferenceChannel(DCOMP_CHANNEL *Channel)
{
    if (InterlockedDecrement(&Channel->References) != 0)
        return;
    ASSERT(!Channel->Listed);
    DCompLock();
    while (!IsListEmpty(&Channel->Batches))
    {
        DCOMP_BATCH *Batch = CONTAINING_RECORD(RemoveHeadList(&Channel->Batches), DCOMP_BATCH, ChannelEntry);
        InitializeListHead(&Batch->ChannelEntry);
        Batch->Producer = NULL;
    }
    /* Reserve this record at creation: closing must not lose its ordered
     * notification merely because a later allocation would fail. */
    if (Channel->CloseBatch != NULL && Channel->ConnectionId != 0 && Channel->Connection->Owner != NULL &&
        Channel->OpenGeneration == Channel->Connection->Generation)
    {
        Channel->CloseBatch->ChannelId = Channel->ConnectionId;
        InsertTailList(&Channel->Connection->Batches, &Channel->CloseBatch->ConnectionEntry);
        Channel->CloseBatch = NULL;
        KeSetEvent(Channel->Connection->Event, IO_NO_INCREMENT, FALSE);
    }
    DCompUnlock();
    DCompReapReturnedBatches(Channel->Connection);
    if (Channel->OpenBatch != NULL)
        DCompFreeBatch(Channel->OpenBatch);
    if (Channel->CloseBatch != NULL)
        DCompFreeBatch(Channel->CloseBatch);
    if (Channel->Event != NULL)
        ObDereferenceObject(Channel->Event);
    if (Channel->CommitCompletionEvent != NULL)
        ObDereferenceObject(Channel->CommitCompletionEvent);
    DCompDestroyResources(Channel);
    if (Channel->UserView != NULL)
        MmUnmapViewOfSection(Channel->Process, Channel->UserView);
    if (Channel->SessionView != NULL)
        MmUnmapViewInSessionSpace(Channel->SessionView);
    if (Channel->Section != NULL)
        ObDereferenceObject(Channel->Section);
    ObDereferenceObject(Channel->Process);
    DCompDereferenceConnection(Channel->Connection);
    ExFreePoolWithTag(Channel, DCOMP_TAG);
}

static VOID
DCompLockInput(VOID)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&g_DCompInputLock);
}

static VOID
DCompUnlockInput(VOID)
{
    ExReleasePushLockExclusive(&g_DCompInputLock);
    KeLeaveCriticalRegion();
}

static VOID
DCompFreeInputSink(DCOMP_INPUT_SINK *Sink)
{
    DCompLockInput();
    RemoveEntryList(&Sink->Entry);
    DCompUnlockInput();
    ObDereferenceObject(Sink->Object);
    ExFreePoolWithTag(Sink, DCOMP_TAG);
}

static VOID
DCompFreeInputTable(DCOMP_INPUT_TABLE *Table)
{
    ULONG Index;

    for (Index = 0; Index < Table->Count; ++Index)
    {
        if (Table->Items[Index].Sink != NULL)
            ObDereferenceObject(Table->Items[Index].Sink);
    }
    ExFreePoolWithTag(Table, DCOMP_TAG);
}

/* Puts a table, or none, in the place of the one of the session */
static VOID
DCompReplaceInputTable(ULONG SessionId, DCOMP_INPUT_TABLE *Table)
{
    DCOMP_INPUT_TABLE *Old = NULL;
    PLIST_ENTRY Entry;

    DCompLockInput();
    for (Entry = g_DCompInputTables.Flink; Entry != &g_DCompInputTables; Entry = Entry->Flink)
    {
        Old = CONTAINING_RECORD(Entry, DCOMP_INPUT_TABLE, Entry);
        if (Old->SessionId == SessionId)
        {
            RemoveEntryList(&Old->Entry);
            break;
        }
        Old = NULL;
    }
    if (Table != NULL)
        InsertTailList(&g_DCompInputTables, &Table->Entry);
    DCompUnlockInput();
    if (Old != NULL)
        DCompFreeInputTable(Old);
}

static VOID
DCompDisconnect(DCOMP_CONNECTION *Connection, PEPROCESS Owner, PKEVENT Event)
{
    if (Event != NULL)
    {
        KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
        ObDereferenceObject(Event);
    }
    ObDereferenceObject(Owner);
    DCompReplaceInputTable(Connection->SessionId, NULL);
    DCompDereferenceConnection(Connection);
}

static VOID
DCompFreeSurfaces(PLIST_ENTRY Freed)
{
    while (!IsListEmpty(Freed))
    {
        DCOMP_SURFACE *Surface = CONTAINING_RECORD(RemoveHeadList(Freed), DCOMP_SURFACE, GlobalEntry);
        ASSERT(IsListEmpty(&Surface->Publications));
        if (Surface->OwnerProcess != NULL)
            ObDereferenceObject(Surface->OwnerProcess);
        ExFreePoolWithTag(Surface, DCOMP_TAG);
    }
}

static NTSTATUS
DCompDestroyConnection(PEPROCESS Process, HANDLE Identifier, BOOLEAN CheckIdentifier)
{
    PW32K_PROCESS ProcessInfo = PsGetProcessWin32Process(Process);
    DCOMP_PROCESS *Data;
    DCOMP_CONNECTION *Connection = NULL;
    PKEVENT Event = NULL;
    LIST_ENTRY Retired, RetiredDetached, RetiredPubs, FreedSurfaces;

    InitializeListHead(&Retired);
    InitializeListHead(&RetiredDetached);
    InitializeListHead(&RetiredPubs);
    InitializeListHead(&FreedSurfaces);
    DCompLock();
    Data = ProcessInfo != NULL ? ProcessInfo->CompositionState : NULL;
    if (Data != NULL && Data->Connection != NULL &&
        (!CheckIdentifier || Data->ConnectionIdentifier == (ULONG_PTR)Identifier))
    {
        Connection = Data->Connection;
        ASSERT(Connection->Owner == Process);
        Data->Connection = NULL;
        Event = Connection->Event;
        Connection->Event = NULL;
        Connection->Owner = NULL;
        DCompRetireConnectionBatches(Connection, &Retired, &RetiredDetached, &RetiredPubs, &FreedSurfaces);
    }
    DCompUnlock();
    if (Connection == NULL)
        return ProcessInfo != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;
    DCompFreeBatches(&Retired);
    DCompFreeDetachedEvents(&RetiredDetached);
    DCompCompleteSurfacePubs(&RetiredPubs);
    DCompFreeSurfaces(&FreedSurfaces);
    DCompDisconnect(Connection, Process, Event);
    return STATUS_SUCCESS;
}

VOID
NTAPI
W32kDCompositionDisconnectProcess(_In_ PEPROCESS Process)
{
    (void)DCompDestroyConnection(Process, NULL, FALSE);
}

VOID
NTAPI
W32kSetCompositor(_In_opt_ PEPROCESS Process)
{
    PEPROCESS Previous;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Previous = g_DCompCompositor;
    g_DCompCompositor = Process;
    if (Previous != NULL && Previous != Process)
        W32kDCompositionDisconnectProcess(Previous);
    if (Process != NULL && Process != Previous)
    {
        ASSERT(Process == PsGetCurrentProcess());
        Status = WddmBridgeRegisterDwmProcess();
        if (!NT_SUCCESS(Status))
            DPRINT1("Registering the compositor with the graphics kernel failed: 0x%lx\n", Status);
    }
}

LONG NTAPI
NtDCompositionCreateConnection(BOOL ConnectionFlag, HANDLE EventHandle, HANDLE *Identifier)
{
    PEPROCESS Process = PsGetCurrentProcess();
    DCOMP_PROCESS *Data;
    DCOMP_CONNECTION *Connection;
    PKEVENT Event = NULL;
    ULONG_PTR Value = 0;
    NTSTATUS Status;

    if (Identifier == NULL)
        return STATUS_INVALID_PARAMETER;

    /* Registration/redirection bootstrap establishes the compositor owner.
     * Take USER before the composition lock, as process teardown does. */
    W32kEnterUserShared();
    if (!DCompIsCompositor())
    {
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    DCompLock();
    Data = DCompGetProcessLocked(W32kGetCurrentProcess());
    Connection = DCompFindConnectionLocked(PsGetProcessSessionId(Process));
    if (Data == NULL)
        Status = STATUS_UNSUCCESSFUL;
    else if (Data->Connection != NULL || (Connection != NULL && Connection->Owner != NULL))
        Status = STATUS_ACCESS_DENIED;
    else
    {
        Status = ObReferenceObjectByHandle(EventHandle, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (PVOID *)&Event, NULL);
        if (NT_SUCCESS(Status))
        {
            if (Connection == NULL)
            {
                Connection = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Connection), DCOMP_TAG);
                if (Connection != NULL)
                {
                    RtlZeroMemory(Connection, sizeof(*Connection));
                    Connection->References = 1; /* session list */
                    Connection->SessionId = PsGetProcessSessionId(Process);
                    InitializeListHead(&Connection->Batches);
                    InitializeListHead(&Connection->InFlightBatches);
                    InitializeListHead(&Connection->ReturnedBatches);
                    InitializeListHead(&Connection->DetachedTargets);
                    InsertTailList(&g_DCompConnections, &Connection->Entry);
                }
            }
            if (Connection == NULL)
                Status = STATUS_NO_MEMORY;
            else
            {
                ++Connection->References; /* process identifier */
                ObReferenceObject(Process);
                Connection->Owner = Process;
                ++Connection->Generation;
                Connection->Event = Event;
                Connection->ConnectionFlag = !!ConnectionFlag;
                Data->Connection = Connection;
                Value = Data->ConnectionIdentifier += 4;
                KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
                Event = NULL;
                Status = STATUS_SUCCESS;
            }
        }
    }
    DCompUnlock();
    W32kLeaveUser();
    if (Event != NULL)
        ObDereferenceObject(Event);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        ProbeForWrite(Identifier, sizeof(*Identifier), 1);
        *Identifier = (HANDLE)Value;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        (void)DCompDestroyConnection(Process, (HANDLE)Value, TRUE);
    return Status;
}

LONG NTAPI
NtDCompositionDestroyConnection(HANDLE Identifier)
{
    return DCompDestroyConnection(PsGetCurrentProcess(), Identifier, TRUE);
}

static NTSTATUS
DCompMapChannel(DCOMP_CHANNEL *Channel, UINT Size)
{
    LARGE_INTEGER MaximumSize, Offset;
    SIZE_T ViewSize;
    NTSTATUS Status;

    if (Size == 0)
        return STATUS_SUCCESS;
    if (Size > MAXUINT - (PAGE_SIZE - 1))
        return STATUS_NO_MEMORY;
    Channel->SectionSize = (Size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    MaximumSize.QuadPart = Channel->SectionSize;
    Status = MmCreateSection(&Channel->Section, SECTION_ALL_ACCESS, NULL, &MaximumSize, PAGE_READWRITE, SEC_COMMIT, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    ViewSize = Channel->SectionSize;
    Status = MmMapViewInSessionSpace(Channel->Section, &Channel->SessionView, &ViewSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Offset.QuadPart = 0;
    ViewSize = Channel->SectionSize;
    return MmMapViewOfSection(Channel->Section, Channel->Process, &Channel->UserView, 0, Channel->SectionSize, &Offset, &ViewSize, ViewUnmap, SEC_NO_CHANGE, PAGE_READWRITE);
}

static VOID
DCompRemoveChannel(DCOMP_CHANNEL *Channel)
{
    BOOLEAN Removed = FALSE;

    DCompLock();
    if (Channel->Listed)
    {
        RemoveEntryList(&Channel->Entry);
        Channel->Listed = FALSE;
        Removed = TRUE;
    }
    DCompUnlock();
    if (Removed)
        DCompDereferenceChannel(Channel);
}

static NTSTATUS
DCompPrepareChannelNotifications(DCOMP_CHANNEL *Channel)
{
    OBJECT_ATTRIBUTES Attributes;
    HANDLE EventHandle;
    NTSTATUS Status;

    Channel->OpenBatch = DCompAllocateBatch(DCompBatchOpen, 0);
    Channel->CloseBatch = DCompAllocateBatch(DCompBatchClose, 0);
    if (Channel->OpenBatch == NULL || Channel->CloseBatch == NULL)
        return STATUS_NO_MEMORY;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&EventHandle, EVENT_MODIFY_STATE, &Attributes, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(EventHandle, EVENT_MODIFY_STATE, *ExEventObjectType, KernelMode, (PVOID *)&Channel->Event, NULL);
    ZwClose(EventHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Channel->OpenBatch->ProcessId = HandleToUlong(PsGetProcessId(Channel->Process));
    Channel->OpenBatch->ProcessSequence = PsGetProcessSequenceNumber(Channel->Process);
    Channel->OpenBatch->Event = Channel->Event;
    ObReferenceObject(Channel->Event);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompPublishChannel(DCOMP_CHANNEL *Channel, UINT *Identifier, UINT *SectionSize, PVOID *SectionBase)
{
    DCOMP_CONNECTION *Connection = Channel->Connection;
    DCOMP_PROCESS *Data;
    PLIST_ENTRY Entry;
    UINT Value;
    NTSTATUS Status = STATUS_SUCCESS;

    DCompLock();
    Data = DCompGetProcessLocked(W32kGetCurrentProcess());
    if (Connection->Owner == NULL)
        Status = STATUS_ACCESS_DENIED;
    else if (Data == NULL || Connection->NextChannelId == MAXUINT)
        Status = STATUS_NO_MEMORY;
    else
    {
        /* Keep identifiers sorted so a retired identifier can be reused,
         * without allocating an address-sized or fixed-capacity table. */
        Value = 1;
        for (Entry = Data->Channels.Flink; Entry != &Data->Channels; Entry = Entry->Flink)
        {
            DCOMP_CHANNEL *Current = CONTAINING_RECORD(Entry, DCOMP_CHANNEL, Entry);
            if (Current->Identifier != Value || ++Value == 0)
                break;
        }
        if (Value == 0)
            Status = STATUS_NO_MEMORY;
        else
        {
            Channel->Identifier = Value;
            Channel->ConnectionId = ++Connection->NextChannelId;
            Channel->OpenGeneration = Connection->Generation;
            Channel->Listed = TRUE;
            InterlockedIncrement(&Channel->References); /* identifier table */
            InsertTailList(Entry, &Channel->Entry);
            Channel->OpenBatch->ChannelId = Channel->ConnectionId;
            InsertTailList(&Connection->Batches, &Channel->OpenBatch->ConnectionEntry);
            Channel->OpenBatch = NULL;
            KeSetEvent(Connection->Event, IO_NO_INCREMENT, FALSE);
        }
    }
    DCompUnlock();
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        ProbeForWrite(SectionSize, sizeof(*SectionSize), 1);
        *SectionSize = Channel->SectionSize;
        ProbeForWrite(Identifier, sizeof(*Identifier), 1);
        *Identifier = Channel->Identifier;
        ProbeForWrite(SectionBase, sizeof(*SectionBase), 1);
        *SectionBase = Channel->UserView;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        DCompRemoveChannel(Channel);
    return Status;
}

LONG NTAPI
NtDCompositionCreateChannel(UINT *Identifier, UINT *SectionSize, PVOID *SectionBase)
{
    PEPROCESS Process = PsGetCurrentProcess();
    DCOMP_CONNECTION *Connection;
    DCOMP_CHANNEL *Channel;
    UINT Size = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (Identifier == NULL || SectionSize == NULL || SectionBase == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(SectionSize, sizeof(*SectionSize), 1);
        Size = *SectionSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    DCompLock();
    Connection = DCompFindConnectionLocked(PsGetProcessSessionId(Process));
    if (Connection == NULL || Connection->Owner == NULL)
    {
        DCompUnlock();
        return STATUS_ACCESS_DENIED;
    }
    ++Connection->References;
    DCompUnlock();
    Channel = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Channel), DCOMP_TAG);
    if (Channel == NULL)
    {
        DCompDereferenceConnection(Connection);
        return STATUS_NO_MEMORY;
    }
    RtlZeroMemory(Channel, sizeof(*Channel));
    Channel->References = 1; /* construction/output capture */
    Channel->Connection = Connection;
    Channel->Process = Process;
    InitializeListHead(&Channel->Resources);
    InitializeListHead(&Channel->ChangedResources);
    InitializeListHead(&Channel->ReleasedResources);
    InitializeListHead(&Channel->Batches);
    Channel->CommitSequence = 1;
    Channel->DescriptionDirty = TRUE;
    RtlInitializeGenericTableAvl(&Channel->ResourceTable, DCompCompareResource, DCompAllocateResourceEntry, DCompFreeResourceEntry, NULL);
    ObReferenceObject(Process);
    Status = DCompMapChannel(Channel, Size);
    if (NT_SUCCESS(Status))
        Status = DCompPrepareChannelNotifications(Channel);
    if (NT_SUCCESS(Status))
        Status = DCompPublishChannel(Channel, Identifier, SectionSize, SectionBase);
    DCompDereferenceChannel(Channel);
    return Status;
}

/* Resource lookup and pending changes are serialized per channel. The process
 * identifier lock is never held while copying commands or editing resources. */
static DCOMP_RESOURCE *
DCompFindResource(DCOMP_CHANNEL *Channel, UINT Identifier)
{
    DCOMP_RESOURCE_ENTRY Key = {Identifier, NULL};
    DCOMP_RESOURCE_ENTRY *Entry;

    Entry = RtlLookupElementGenericTableAvl(&Channel->ResourceTable, &Key);
    return Entry != NULL ? Entry->Resource : NULL;
}

static VOID
DCompMarkResourceChanged(DCOMP_CHANNEL *Channel, DCOMP_RESOURCE *Resource)
{
    if (IsListEmpty(&Resource->DirtyEntry))
        InsertTailList(&Channel->ChangedResources, &Resource->DirtyEntry);
}

static BOOLEAN
DCompIsSupportedResourceType(UINT Type)
{
    return Type == DCOMP_RESOURCE_VISUAL ||
           (Type >= DCOMP_RESOURCE_HWND_TARGET && Type <= DCOMP_RESOURCE_SHARED_TARGET);
}

static NTSTATUS
DCompCreateResource(DCOMP_CHANNEL *Channel, UINT Identifier, UINT Type, UINT Shared)
{
    DCOMP_RESOURCE *Resource;
    DCOMP_RESOURCE_ENTRY Entry;

    if (Type == 0 || (Type > 190 && (Type < DCOMP_RESOURCE_HWND_TARGET || Type > DCOMP_RESOURCE_SHARED_TARGET)))
        return STATUS_INVALID_PARAMETER;
    if (!DCompIsSupportedResourceType(Type) || Shared != 0)
        return STATUS_NOT_SUPPORTED;
    if (Identifier == 0)
        return STATUS_INVALID_PARAMETER;
    if (DCompFindResource(Channel, Identifier) != NULL)
        return STATUS_ACCESS_DENIED;
    if (Channel->NextResourceId == MAXUINT)
        return STATUS_NO_MEMORY;
    Resource = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Resource), DCOMP_TAG);
    if (Resource == NULL)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Identifier = Identifier;
    Resource->Type = Type;
    if (Type == DCOMP_RESOURCE_VISUAL)
    {
        Resource->FloatValues[5] = 0x3f800000u; /* opacity */
        Resource->IntegerValues[1] = MAXUINT; /* interpolation */
        Resource->IntegerValues[2] = MAXUINT; /* border */
        Resource->IntegerValues[3] = MAXUINT; /* composite */
        Resource->IntegerValues[4] = MAXUINT; /* antialias */
        Resource->IntegerValues[9] = MAXUINT; /* text antialias */
        Resource->IntegerValues[10] = MAXUINT; /* text rendering */
        Resource->IntegerValues[13] = 1; /* visible */
    }
    InitializeListHead(&Resource->Children);
    InitializeListHead(&Resource->Sibling);
    InitializeListHead(&Resource->DirtyEntry);
    Entry.Identifier = Identifier;
    Entry.Resource = Resource;
    if (RtlInsertElementGenericTableAvl(&Channel->ResourceTable, &Entry, sizeof(Entry), NULL) == NULL)
    {
        ExFreePoolWithTag(Resource, DCOMP_TAG);
        return STATUS_NO_MEMORY;
    }
    InsertTailList(&Channel->Resources, &Resource->Entry);
    Resource->InternalId = ++Channel->NextResourceId;
    DCompMarkResourceChanged(Channel, Resource);
    return STATUS_SUCCESS;
}

static VOID
DCompFreeResource(DCOMP_RESOURCE *Resource)
{
    if (Resource->SharedObject != NULL)
        ObDereferenceObject(Resource->SharedObject);
    if (Resource->InputSink != NULL)
        DCompFreeInputSink(Resource->InputSink);
    ExFreePoolWithTag(Resource, DCOMP_TAG);
}

static VOID
DCompReleaseUnusedResource(DCOMP_CHANNEL *Channel, DCOMP_RESOURCE *Resource)
{
    LIST_ENTRY Unused;

    if (Resource->Identifier != 0 || Resource->Parent != NULL || Resource->RefHolders != 0)
        return;
    InitializeListHead(&Unused);
    RemoveEntryList(&Resource->Entry);
    InsertTailList(&Unused, &Resource->Entry);
    while (!IsListEmpty(&Unused))
    {
        UINT Slot;

        Resource = CONTAINING_RECORD(RemoveHeadList(&Unused), DCOMP_RESOURCE, Entry);
        if (!IsListEmpty(&Resource->DirtyEntry))
        {
            RemoveEntryList(&Resource->DirtyEntry);
            InitializeListHead(&Resource->DirtyEntry);
        }
        while (!IsListEmpty(&Resource->Children))
        {
            DCOMP_RESOURCE *Child = CONTAINING_RECORD(RemoveHeadList(&Resource->Children), DCOMP_RESOURCE, Sibling);
            Child->Parent = NULL;
            InitializeListHead(&Child->Sibling);
            if (Child->Identifier == 0 && Child->RefHolders == 0)
            {
                RemoveEntryList(&Child->Entry);
                InsertTailList(&Unused, &Child->Entry);
            }
        }
        for (Slot = 0; Slot < DCOMP_MAX_REFS; ++Slot)
        {
            DCOMP_RESOURCE *Ref = Resource->Refs[Slot];
            if (Ref != NULL)
            {
                Resource->Refs[Slot] = NULL;
                ASSERT(Ref->RefHolders > 0);
                if (--Ref->RefHolders == 0 && Ref->Identifier == 0 && Ref->Parent == NULL)
                {
                    RemoveEntryList(&Ref->Entry);
                    InsertTailList(&Unused, &Ref->Entry);
                }
            }
        }
        if (Resource->AnimTarget != NULL)
        {
            DCOMP_RESOURCE *Target = Resource->AnimTarget;
            Resource->AnimTarget = NULL;
            ASSERT(Target->RefHolders > 0);
            if (--Target->RefHolders == 0 && Target->Identifier == 0 && Target->Parent == NULL)
            {
                RemoveEntryList(&Target->Entry);
                InsertTailList(&Unused, &Target->Entry);
            }
        }
        if (Resource->Published)
            InsertTailList(&Channel->ReleasedResources, &Resource->Entry);
        else
            DCompFreeResource(Resource);
    }
}

static NTSTATUS
DCompReleaseResource(DCOMP_CHANNEL *Channel, UINT Identifier)
{
    DCOMP_RESOURCE_ENTRY Key = {Identifier, NULL};
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    RtlDeleteElementGenericTableAvl(&Channel->ResourceTable, &Key);
    Resource->Identifier = 0;
    /* A child remains owned by its parent after the external identifier goes
     * away. Reusing that identifier must create a different resource. */
    DCompReleaseUnusedResource(Channel, Resource);
    return STATUS_SUCCESS;
}

static VOID
DCompDestroyResources(DCOMP_CHANNEL *Channel)
{
    while (!IsListEmpty(&Channel->ReleasedResources))
        DCompFreeResource(CONTAINING_RECORD(RemoveHeadList(&Channel->ReleasedResources), DCOMP_RESOURCE, Entry));
    while (!IsListEmpty(&Channel->Resources))
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(RemoveHeadList(&Channel->Resources), DCOMP_RESOURCE, Entry);
        DCOMP_RESOURCE_ENTRY Key = {Resource->Identifier, NULL};
        if (!IsListEmpty(&Resource->DirtyEntry))
            RemoveEntryList(&Resource->DirtyEntry);
        if (Resource->Identifier != 0)
            RtlDeleteElementGenericTableAvl(&Channel->ResourceTable, &Key);
        /* Cycles are permitted in pending visual changes. At final channel
         * retirement the ownership list also collects unreachable cycles. */
        DCompFreeResource(Resource);
    }
}

static NTSTATUS
DCompSetFloatProperty(DCOMP_CHANNEL *Channel, UINT Identifier, UINT Property, UINT Value)
{
    static const UINT Properties[] = {1, 2, 3, 24, 25, 26, 32, 33, 34, 35, 36, 44};
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);
    UINT Index;

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    for (Index = 0; Index < RTL_NUMBER_OF(Properties); ++Index)
    {
        BOOLEAN Changed;

        if (Property != Properties[Index])
            continue;
        if (Property == 26)
        {
            /* Clamp opacity to [0, 1], with NaN becoming zero, using IEEE-754
             * bits so command validation does not acquire kernel FP state. */
            if ((Value & 0x80000000u) || Value > 0x7f800000u)
                Value = 0;
            else if (Value > 0x3f800000u)
                Value = 0x3f800000u;
        }
        /* The first six visual properties dirty their command group even for
         * equal values. The others use floating-point equality: signed zeros
         * compare equal and every NaN compares unequal, without kernel FP. */
        Changed = (Value & 0x7fffffffu) > 0x7f800000u ||
                  (Resource->FloatValues[Index] & 0x7fffffffu) > 0x7f800000u ||
                  (Value != Resource->FloatValues[Index] &&
                   ((Value | Resource->FloatValues[Index]) & 0x7fffffffu) != 0);
        if (Changed)
            Resource->FloatValues[Index] = Value;
        if (Index < 6 || Changed)
        {
            Resource->DirtyFloats |= 1u << Index;
            DCompMarkResourceChanged(Channel, Resource);
        }
        Resource->FloatProperties |= 1u << Index;
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS
DCompSetIntegerProperty(DCOMP_CHANNEL *Channel, UINT Identifier, UINT Property, ULONGLONG Value)
{
    static const UINT Properties[] = {0, 8, 9, 10, 14, 16, 17, 18, 19, 20, 21, 27, 37, 38, 41, 42, 43, 48, 51};
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);
    UINT Index;

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    switch (Property)
    {
        case 8:
            if (Value == 6)
                break;
            /* Fall through to the inherited/disabled/enabled range. */
        case 9:
        case 14:
        case 20:
        case 21:
        case 22:
            if (Value != (ULONGLONG)-1 && Value > 1)
                return STATUS_INVALID_PARAMETER;
            break;
        case 10:
            if (Value != (ULONGLONG)-1 && Value > 2)
                return STATUS_INVALID_PARAMETER;
            break;
        case 16:
            if (Value > 2)
                return STATUS_INVALID_PARAMETER;
            break;
        case 18:
        case 19:
        case 27:
        case 37:
        case 41:
        case 43:
        case 48:
        case 51:
            Value = (UINT)Value != 0;
            break;
        case 38:
            Value = Value != 0;
            break;
        case 0:
        case 17:
        case 42:
            break;
        default:
            return STATUS_INVALID_PARAMETER;
    }
    /* These two producer properties update the same visual state. */
    if (Property == 22)
        Property = 21;
    for (Index = 0; Index < RTL_NUMBER_OF(Properties); ++Index)
    {
        if (Property == Properties[Index])
        {
            BOOLEAN Changed;

            if (Property == 38)
                Changed = TRUE;
            else if (Property == 17)
                Changed = Value != (ULONGLONG)(LONG)Resource->IntegerValues[Index];
            else
                Changed = (UINT)Value != Resource->IntegerValues[Index];
            /* The inherited blend mode is normalized on its first setter. */
            if (Property == 10 && !(Resource->IntegerProperties & (1u << Index)) && Value == (ULONGLONG)-1)
                Changed = TRUE;
            if (Changed)
            {
                Resource->DirtyIntegers |= 1u << Index;
                DCompMarkResourceChanged(Channel, Resource);
            }
            Resource->IntegerValues[Index] = (UINT)Value;
            Resource->IntegerProperties |= 1u << Index;
            break;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompAddVisualChild(DCOMP_CHANNEL *Channel, UINT ParentId, UINT ChildId, UINT InsertAfter, UINT RelativeId)
{
    DCOMP_RESOURCE *Parent = DCompFindResource(Channel, ParentId);
    DCOMP_RESOURCE *Child = DCompFindResource(Channel, ChildId);
    DCOMP_RESOURCE *Relative = RelativeId != 0 ? DCompFindResource(Channel, RelativeId) : NULL;
    PLIST_ENTRY Position;

    if (Parent == NULL)
        return STATUS_ACCESS_DENIED;
    if (Child == NULL || Child->Parent != NULL ||
        (RelativeId != 0 && (Relative == NULL || Relative->Parent != Parent)))
        return STATUS_INVALID_PARAMETER;
    Position = Relative != NULL ? &Relative->Sibling : &Parent->Children;
    if (InsertAfter != 0)
        Position = Position->Flink;
    InsertTailList(Position, &Child->Sibling);
    Child->Parent = Parent;
    Parent->ChildrenDirty = TRUE;
    DCompMarkResourceChanged(Channel, Parent);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompRemoveVisualChild(DCOMP_CHANNEL *Channel, UINT ParentId, UINT ChildId)
{
    DCOMP_RESOURCE *Parent = DCompFindResource(Channel, ParentId);
    DCOMP_RESOURCE *Child = DCompFindResource(Channel, ChildId);

    if (Parent == NULL)
        return STATUS_ACCESS_DENIED;
    if (ChildId == 0)
    {
        while (!IsListEmpty(&Parent->Children))
        {
            Parent->ChildrenDirty = TRUE;
            DCompMarkResourceChanged(Channel, Parent);
            Child = CONTAINING_RECORD(RemoveHeadList(&Parent->Children), DCOMP_RESOURCE, Sibling);
            InitializeListHead(&Child->Sibling);
            Child->Parent = NULL;
            DCompReleaseUnusedResource(Channel, Child);
        }
        return STATUS_SUCCESS;
    }
    if (Child == NULL || Child->Parent != Parent)
        return STATUS_INVALID_PARAMETER;
    RemoveEntryList(&Child->Sibling);
    InitializeListHead(&Child->Sibling);
    Child->Parent = NULL;
    Parent->ChildrenDirty = TRUE;
    DCompMarkResourceChanged(Channel, Parent);
    return STATUS_SUCCESS;
}

static NTSTATUS DCompProcessCommands(DCOMP_CHANNEL *Channel, const UCHAR *Buffer, UINT Size, BOOLEAN AllowExternal, UINT *CommandCount);

typedef struct _DCOMP_BATCH_WRITER
{
    UCHAR *Buffer;
    UINT Capacity;
    UINT Size;
    NTSTATUS Status;
} DCOMP_BATCH_WRITER;

static VOID
DCompWriteCommand(DCOMP_BATCH_WRITER *Writer, DCOMP_MIL_COMMAND Command, UINT Resource, const UINT *Values, UINT Count)
{
    UINT Length;

    if (!NT_SUCCESS(Writer->Status))
        return;
    if (Count > (MAXUINT / sizeof(UINT)) - 3)
    {
        Writer->Status = STATUS_NO_MEMORY;
        return;
    }
    Length = (Count + 3) * sizeof(UINT);
    if (Length > MAXUINT - Writer->Size)
    {
        Writer->Status = STATUS_NO_MEMORY;
        return;
    }
    if (Writer->Buffer != NULL)
    {
        UINT *Destination = (UINT *)(Writer->Buffer + Writer->Size);
        if (Writer->Size > Writer->Capacity || Length > Writer->Capacity - Writer->Size)
        {
            Writer->Status = STATUS_NO_MEMORY;
            return;
        }
        Destination[0] = Length;
        Destination[1] = Command;
        Destination[2] = Resource;
        if (Count != 0)
            RtlCopyMemory(Destination + 3, Values, Count * sizeof(UINT));
    }
    Writer->Size += Length;
}

static VOID
DCompWriteVisual(DCOMP_BATCH_WRITER *Writer, DCOMP_RESOURCE *Resource)
{
    const UINT *Floats = Resource->FloatValues;
    const UINT *Integers = Resource->IntegerValues;
    UINT Dirty = Resource->DirtyIntegers;
    UINT Values[10] = {0};
    PLIST_ENTRY Entry;

    if (Dirty & 1u)
        DCompWriteCommand(Writer, DCompMilResourceNotificationId, Resource->InternalId, Integers, 1);
    if (Resource->ChildrenDirty)
    {
        UINT Previous = 0;
        for (Entry = Resource->Children.Flink; Entry != &Resource->Children; Entry = Entry->Flink)
        {
            DCOMP_RESOURCE *Child = CONTAINING_RECORD(Entry, DCOMP_RESOURCE, Sibling);
            UINT Insert[3] = {Child->InternalId, Previous, TRUE};
            DCompWriteCommand(Writer, DCompMilVisualInsertChild, Resource->InternalId, Insert, RTL_NUMBER_OF(Insert));
            Previous = Child->InternalId;
        }
    }
    if (Resource->DirtyFloats & 0x7)
        DCompWriteCommand(Writer, DCompMilVisualOffset, Resource->InternalId, Floats, 3);
    if (Resource->DirtyFloats & 0x18)
        DCompWriteCommand(Writer, DCompMilVisualSize, Resource->InternalId, Floats + 3, 2);
    if (Resource->DirtyFloats & 0x1c0)
        DCompWriteCommand(Writer, DCompMilVisualRelativeOffset, Resource->InternalId, Floats + 6, 3);
    if (Resource->DirtyFloats & 0x600)
        DCompWriteCommand(Writer, DCompMilVisualRelativeSize, Resource->InternalId, Floats + 9, 2);
    if (Dirty & ((1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 9) | (1u << 10)))
    {
        static const UINT Indices[] = {1, 2, 3, 4, 9, 10};
        static const UINT Offsets[] = {1, 2, 5, 6, 7, 8};
        UINT Index;

        for (Index = 0; Index < RTL_NUMBER_OF(Indices); ++Index)
        {
            UINT Value = Integers[Indices[Index]];
            if (Indices[Index] == 3 && (Resource->IntegerProperties & (1u << 3)))
                Value = Value == MAXUINT ? 5 : Value * 2;
            if (Value != MAXUINT)
            {
                Values[0] |= 1u << (Index + 1);
                Values[Offsets[Index]] = Value;
            }
        }
        DCompWriteCommand(Writer, DCompMilVisualRenderOptions, Resource->InternalId, Values, RTL_NUMBER_OF(Values));
    }
    if (Dirty & ((1u << 11) | (1u << 12) | (1u << 16) | (1u << 18)))
    {
        UINT Options = Integers[12] | (Integers[11] << 8) | (Integers[16] << 16) | (Integers[18] << 24);
        DCompWriteCommand(Writer, DCompMilVisualOptions, Resource->InternalId, &Options, 1);
    }
    if (Dirty & (1u << 17))
        DCompWriteCommand(Writer, DCompMilVisualProtection, Resource->InternalId, Integers + 17, 1);
    if (Dirty & ((1u << 7) | (1u << 8)))
    {
        UINT Options = Integers[7] | (Integers[8] << 8);
        DCompWriteCommand(Writer, DCompMilVisualRedrawRegion, Resource->InternalId, &Options, 1);
    }
    if (Dirty & ((1u << 5) | (1u << 6)))
    {
        UINT HeatMap[6] = {0, 0, 0, 0, Integers[5], Integers[6]};
        DCompWriteCommand(Writer, DCompMilVisualHeatMap, Resource->InternalId, HeatMap, RTL_NUMBER_OF(HeatMap));
    }
    if (Resource->DirtyFloats & (1u << 5))
        DCompWriteCommand(Writer, DCompMilVisualOpacity, Resource->InternalId, Floats + 5, 1);
    if (Dirty & (1u << 13))
        DCompWriteCommand(Writer, DCompMilVisualVisible, Resource->InternalId, Integers + 13, 1);
    if (Dirty & (1u << 14))
        DCompWriteCommand(Writer, DCompMilVisualForceLowColor, Resource->InternalId, Integers + 14, 1);
    if (Dirty & (1u << 15))
        DCompWriteCommand(Writer, DCompMilVisualResampleMode, Resource->InternalId, Integers + 15, 1);
    if (Resource->DirtyFloats & (1u << 11))
    {
        UINT Overrides[4] = {Floats[11], 0, 0, 0};
        DCompWriteCommand(Writer, DCompMilVisualContextOverrides, Resource->InternalId, Overrides, RTL_NUMBER_OF(Overrides));
    }
}

static VOID
DCompWriteExtendedResource(DCOMP_BATCH_WRITER *Writer, DCOMP_RESOURCE *Resource)
{
    UINT Slot;

    for (Slot = 0; Slot < DCOMP_MAX_REFS; ++Slot)
    {
        if (Resource->DirtyRefs & (1u << Slot))
        {
            UINT RefData[2] = {
                Resource->RefProps[Slot],
                Resource->Refs[Slot] != NULL ? Resource->Refs[Slot]->InternalId : 0
            };
            DCompWriteCommand(Writer, DCompMilSetReference, Resource->InternalId, RefData, RTL_NUMBER_OF(RefData));
        }
    }
    if (Resource->TargetDirty)
    {
        UINT TargetData[4] = {
            (UINT)(Resource->TargetWindow & 0xffffffffu),
            (UINT)(Resource->TargetWindow >> 32),
            Resource->TargetTopmost,
            Resource->TargetBindingId
        };
        DCompWriteCommand(Writer, DCompMilSetTargetWindow, Resource->InternalId, TargetData, RTL_NUMBER_OF(TargetData));
    }
    if (Resource->SurfaceTokenDirty)
    {
        UINT TokenData[2] = {
            (UINT)(Resource->SurfaceToken & 0xffffffffu),
            (UINT)(Resource->SurfaceToken >> 32)
        };
        DCompWriteCommand(Writer, DCompMilSetSurfaceToken, Resource->InternalId, TokenData, RTL_NUMBER_OF(TokenData));
    }
    if (Resource->SharedObjectDirty)
    {
        ULONGLONG Token = (ULONG_PTR)Resource->SharedObject;
        UINT TokenData[2] = {(UINT)Token, (UINT)(Token >> 32)};

        DCompWriteCommand(Writer, DCompMilSetSharedToken, Resource->InternalId, TokenData, RTL_NUMBER_OF(TokenData));
    }
    if (Resource->InputSinkDirty)
    {
        ULONGLONG Token = Resource->InputSink != NULL ? Resource->InputSink->Identifier : 0;
        UINT TokenData[2] = {(UINT)Token, (UINT)(Token >> 32)};

        DCompWriteCommand(Writer, DCompMilSetInputSink, Resource->InternalId, TokenData, RTL_NUMBER_OF(TokenData));
    }
    if (Resource->DirtyFloatArrays & 1u)
    {
        UINT Payload[18];
        Payload[0] = Resource->FloatArray0Prop;
        Payload[1] = Resource->FloatArray0Count;
        if (Resource->FloatArray0Count != 0)
            RtlCopyMemory(&Payload[2], Resource->FloatArray0, Resource->FloatArray0Count * sizeof(UINT));
        DCompWriteCommand(Writer, DCompMilSetFloatArray, Resource->InternalId, Payload, 2 + Resource->FloatArray0Count);
    }
    if (Resource->DirtyFloatArrays & 2u)
    {
        UINT Payload[10];
        Payload[0] = Resource->FloatArray1Prop;
        Payload[1] = Resource->FloatArray1Count;
        if (Resource->FloatArray1Count != 0)
            RtlCopyMemory(&Payload[2], Resource->FloatArray1, Resource->FloatArray1Count * sizeof(UINT));
        DCompWriteCommand(Writer, DCompMilSetFloatArray, Resource->InternalId, Payload, 2 + Resource->FloatArray1Count);
    }
    if (Resource->AnimDirty)
    {
        UINT Payload[8 + DCOMP_ANIM_MAX_SEGMENTS * (sizeof(DCOMP_ANIM_SEGMENT) / sizeof(UINT))];
        UINT SegUints = Resource->AnimSegCount * (sizeof(DCOMP_ANIM_SEGMENT) / sizeof(UINT));

        Payload[0] = Resource->AnimTarget != NULL ? Resource->AnimTarget->InternalId : 0;
        Payload[1] = Resource->AnimTargetProp;
        Payload[2] = (UINT)(Resource->AnimBeginNs & 0xffffffffu);
        Payload[3] = (UINT)(Resource->AnimBeginNs >> 32);
        Payload[4] = (UINT)(Resource->AnimEndNs & 0xffffffffu);
        Payload[5] = (UINT)(Resource->AnimEndNs >> 32);
        Payload[6] = Resource->AnimFlags;
        Payload[7] = Resource->AnimSegCount;
        if (SegUints != 0)
            RtlCopyMemory(&Payload[8], Resource->AnimSegments, SegUints * sizeof(UINT));
        DCompWriteCommand(Writer, DCompMilSetAnimation, Resource->InternalId, Payload, 8 + SegUints);
    }
}

static VOID
DCompWriteChannel(DCOMP_CHANNEL *Channel, DCOMP_BATCH_WRITER *Writer)
{
    PLIST_ENTRY Entry;

    if (Channel->DescriptionDirty)
    {
        UINT Name[4] = {0};
        const CHAR *ImageName = PsGetProcessImageFileName(Channel->Process);
        UINT Length = 0;

        while (Length < sizeof(Name) - 1 && ImageName[Length] != 0)
            ++Length;
        RtlCopyMemory(Name, ImageName, Length);
        DCompWriteCommand(Writer, DCompMilChannelDescription, Length, Name, (Length + sizeof(UINT)) / sizeof(UINT));
    }
    for (Entry = Channel->ChangedResources.Flink; Entry != &Channel->ChangedResources; Entry = Entry->Flink)
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(Entry, DCOMP_RESOURCE, DirtyEntry);
        if (!Resource->Published)
            DCompWriteCommand(Writer, DCompMilCreateResource, Resource->InternalId, &Resource->Type, 1);
    }
    /* Remove old ownership edges before adding new ones, including moves
     * between parents whose identifiers have a different ordering. */
    for (Entry = Channel->ReleasedResources.Flink; Entry != &Channel->ReleasedResources; Entry = Entry->Flink)
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(Entry, DCOMP_RESOURCE, Entry);
        if (Resource->Type == DCOMP_RESOURCE_VISUAL)
            DCompWriteCommand(Writer, DCompMilVisualRemoveAllChildren, Resource->InternalId, NULL, 0);
    }
    for (Entry = Channel->ChangedResources.Flink; Entry != &Channel->ChangedResources; Entry = Entry->Flink)
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(Entry, DCOMP_RESOURCE, DirtyEntry);
        if (Resource->Type == DCOMP_RESOURCE_VISUAL && Resource->ChildrenDirty)
            DCompWriteCommand(Writer, DCompMilVisualRemoveAllChildren, Resource->InternalId, NULL, 0);
    }
    for (Entry = Channel->ChangedResources.Flink; Entry != &Channel->ChangedResources; Entry = Entry->Flink)
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(Entry, DCOMP_RESOURCE, DirtyEntry);
        if (Resource->Type == DCOMP_RESOURCE_VISUAL)
            DCompWriteVisual(Writer, Resource);
        DCompWriteExtendedResource(Writer, Resource);
    }
    for (Entry = Channel->ReleasedResources.Flink; Entry != &Channel->ReleasedResources; Entry = Entry->Flink)
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(Entry, DCOMP_RESOURCE, Entry);
        DCompWriteCommand(Writer, DCompMilReleaseResource, Resource->InternalId, NULL, 0);
    }
}

static NTSTATUS
DCompCommitChannel(DCOMP_CHANNEL *Channel, ULONG Flags)
{
    DCOMP_BATCH_WRITER Writer = {NULL, 0, 0, STATUS_SUCCESS};
    DCOMP_BATCH *Batch;
    UINT CommitId = ++Channel->CommitSequence;

    DCompReapReturnedBatches(Channel->Connection);
    /* Count and encode under the same resource lock. Allocation failure leaves
     * every pending resource and dirty bit available for a later retry. */
    DCompWriteChannel(Channel, &Writer);
    if (!NT_SUCCESS(Writer.Status))
        return Writer.Status;
    if (Writer.Size == 0 && !(Flags & 1))
        return STATUS_SUCCESS;
    Batch = DCompAllocateBatch(DCompBatchCommands, Writer.Size);
    if (Batch == NULL)
        return STATUS_NO_MEMORY;
    Batch->ChannelId = Channel->ConnectionId;
    Batch->CommitId = CommitId;
    Batch->Flags = Flags & 3;
    Batch->ByteCount = Writer.Size;
    Writer.Buffer = Batch->Commands;
    Writer.Capacity = Writer.Size;
    Writer.Size = 0;
    DCompWriteChannel(Channel, &Writer);
    if (!NT_SUCCESS(Writer.Status))
    {
        DCompFreeBatch(Batch);
        return Writer.Status;
    }
    ASSERT(Writer.Size == Batch->ByteCount);
    DCompLock();
    if (Channel->Connection->Owner == NULL || !Channel->Listed)
    {
        DCompUnlock();
        DCompFreeBatch(Batch);
        return STATUS_ACCESS_DENIED;
    }
    InsertTailList(&Channel->Connection->Batches, &Batch->ConnectionEntry);
    Batch->Producer = Channel;
    InsertTailList(&Channel->Batches, &Batch->ChannelEntry);
    KeSetEvent(Channel->Connection->Event, IO_NO_INCREMENT, FALSE);
    DCompUnlock();
    Channel->PublishedCommitId = CommitId;
    Channel->DescriptionDirty = FALSE;
    while (!IsListEmpty(&Channel->ChangedResources))
    {
        DCOMP_RESOURCE *Resource = CONTAINING_RECORD(RemoveHeadList(&Channel->ChangedResources), DCOMP_RESOURCE, DirtyEntry);
        InitializeListHead(&Resource->DirtyEntry);
        Resource->Published = TRUE;
        Resource->ChildrenDirty = FALSE;
        Resource->DirtyFloats = Resource->DirtyIntegers = 0;
        Resource->DirtyRefs = 0;
        Resource->TargetDirty = FALSE;
        Resource->SurfaceTokenDirty = FALSE;
        Resource->SharedObjectDirty = FALSE;
        Resource->InputSinkDirty = FALSE;
        Resource->DirtyFloatArrays = 0;
        Resource->AnimDirty = FALSE;
    }
    while (!IsListEmpty(&Channel->ReleasedResources))
        DCompFreeResource(CONTAINING_RECORD(RemoveHeadList(&Channel->ReleasedResources), DCOMP_RESOURCE, Entry));
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompSetReferenceProperty(DCOMP_CHANNEL *Channel, UINT Identifier, UINT Property, UINT TargetId)
{
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);
    DCOMP_RESOURCE *Target = TargetId != 0 ? DCompFindResource(Channel, TargetId) : NULL;
    DCOMP_RESOURCE *Previous;
    UINT Slot;

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    if (TargetId != 0 && Target == NULL)
        return STATUS_INVALID_PARAMETER;

    if (Resource->Type == DCOMP_RESOURCE_VISUAL)
    {
        switch (Property)
        {
            case DCOMP_REF_VISUAL_CONTENT:
                if (Target != NULL && Target->Type != DCOMP_RESOURCE_SURFACE)
                    return STATUS_INVALID_PARAMETER;
                Slot = 0;
                break;
            case DCOMP_REF_VISUAL_CLIP:
                if (Target != NULL && Target->Type != DCOMP_RESOURCE_RECTANGLE_CLIP)
                    return STATUS_INVALID_PARAMETER;
                Slot = 1;
                break;
            case DCOMP_REF_VISUAL_TRANSFORM:
                if (Target != NULL && Target->Type != DCOMP_RESOURCE_TRANSFORM_2D &&
                    Target->Type != DCOMP_RESOURCE_TRANSFORM_3D)
                    return STATUS_INVALID_PARAMETER;
                Slot = 2;
                break;
            case DCOMP_REF_VISUAL_EFFECT:
                if (Target != NULL && Target->Type != DCOMP_RESOURCE_EFFECT_GROUP &&
                    Target->Type != DCOMP_RESOURCE_TRANSFORM_2D &&
                    Target->Type != DCOMP_RESOURCE_TRANSFORM_3D)
                    return STATUS_INVALID_PARAMETER;
                Slot = 3;
                break;
            default:
                return STATUS_INVALID_PARAMETER;
        }
    }
    else if ((Resource->Type == DCOMP_RESOURCE_HWND_TARGET || Resource->Type == DCOMP_RESOURCE_SHARED_TARGET) &&
             Property == DCOMP_REF_TARGET_ROOT)
    {
        if (Target != NULL && Target->Type != DCOMP_RESOURCE_VISUAL)
            return STATUS_INVALID_PARAMETER;
        Slot = 0;
    }
    else if (Resource->Type == DCOMP_RESOURCE_EFFECT_GROUP && Property == DCOMP_REF_EFFECT_TRANSFORM3D)
    {
        if (Target != NULL && Target->Type != DCOMP_RESOURCE_TRANSFORM_3D &&
            Target->Type != DCOMP_RESOURCE_TRANSFORM_2D)
            return STATUS_INVALID_PARAMETER;
        Slot = 0;
    }
    else
    {
        return STATUS_INVALID_PARAMETER;
    }

    Previous = Resource->Refs[Slot];
    if (Previous != Target)
    {
        if (Target != NULL)
            ++Target->RefHolders;
        Resource->Refs[Slot] = Target;
        Resource->RefProps[Slot] = Property;
        Resource->DirtyRefs |= 1u << Slot;
        DCompMarkResourceChanged(Channel, Resource);
        if (Previous != NULL)
        {
            ASSERT(Previous->RefHolders > 0);
            --Previous->RefHolders;
            DCompReleaseUnusedResource(Channel, Previous);
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompSetTargetWindow(DCOMP_CHANNEL *Channel, UINT Identifier, ULONGLONG Window, UINT Topmost, UINT BindingId)
{
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    if (Resource->Type != DCOMP_RESOURCE_HWND_TARGET)
        return STATUS_INVALID_PARAMETER;
    Resource->TargetWindow = Window;
    Resource->TargetTopmost = Topmost != 0 ? 1u : 0u;
    Resource->TargetBindingId = BindingId;
    Resource->TargetDirty = TRUE;
    DCompMarkResourceChanged(Channel, Resource);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompSetSurfaceToken(DCOMP_CHANNEL *Channel, UINT Identifier, ULONGLONG Token)
{
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    if (Resource->Type != DCOMP_RESOURCE_SURFACE)
        return STATUS_INVALID_PARAMETER;
    Resource->SurfaceToken = Token;
    Resource->SurfaceTokenDirty = TRUE;
    DCompMarkResourceChanged(Channel, Resource);
    return STATUS_SUCCESS;
}

/* A shared visual shows the root of every shared target that names the same
 * composition object. The object identifies the pair, so only a process that
 * was given a handle to it can take part. */
static NTSTATUS
DCompSetSharedHandle(DCOMP_CHANNEL *Channel, UINT Identifier, HANDLE Handle)
{
    static const UNICODE_STRING TypeName = RTL_CONSTANT_STRING(L"DxgkCompositionObject");
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    if (Resource->Type != DCOMP_RESOURCE_VISUAL && Resource->Type != DCOMP_RESOURCE_SHARED_TARGET)
        return STATUS_INVALID_PARAMETER;

    Status = ObReferenceObjectByHandle(Handle, 0, NULL, UserMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!RtlEqualUnicodeString(&ObGetObjectType(Object)->Name, &TypeName, FALSE))
    {
        ObDereferenceObject(Object);
        return STATUS_OBJECT_TYPE_MISMATCH;
    }

    if (Resource->SharedObject != NULL)
        ObDereferenceObject(Resource->SharedObject);
    Resource->SharedObject = Object;
    Resource->SharedObjectDirty = TRUE;
    DCompMarkResourceChanged(Channel, Resource);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompSetInputSink(DCOMP_CHANNEL *Channel, UINT Identifier, HANDLE Handle)
{
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);
    DCOMP_INPUT_SINK *Sink = NULL;
    PLIST_ENTRY Entry;
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    if (Resource->Type != DCOMP_RESOURCE_VISUAL)
        return STATUS_INVALID_PARAMETER;
    if (Handle != NULL)
    {
        Status = W32kReferenceInputSink(Handle, &Object);
        if (!NT_SUCCESS(Status))
            return Status;
        Sink = ExAllocatePoolWithTag(PagedPool, sizeof(*Sink), DCOMP_TAG);
        if (Sink == NULL)
        {
            ObDereferenceObject(Object);
            return STATUS_NO_MEMORY;
        }
        Sink->Object = Object;
        DCompLockInput();
        for (Entry = g_DCompInputSinks.Flink; Entry != &g_DCompInputSinks; Entry = Entry->Flink)
        {
            DCOMP_INPUT_SINK *Other = CONTAINING_RECORD(Entry, DCOMP_INPUT_SINK, Entry);

            if (Other->Object == Object && Other != Resource->InputSink)
            {
                DCompUnlockInput();
                ObDereferenceObject(Object);
                ExFreePoolWithTag(Sink, DCOMP_TAG);
                return STATUS_UNSUCCESSFUL;
            }
        }
        Sink->Identifier = ++g_DCompInputSinkId;
        InsertTailList(&g_DCompInputSinks, &Sink->Entry);
        DCompUnlockInput();
    }

    if (Resource->InputSink != NULL)
        DCompFreeInputSink(Resource->InputSink);
    Resource->InputSink = Sink;
    Resource->InputSinkDirty = TRUE;
    DCompMarkResourceChanged(Channel, Resource);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompSetFloatArray(DCOMP_CHANNEL *Channel, UINT Identifier, UINT Property, UINT Count, const UINT *Values)
{
    DCOMP_RESOURCE *Resource = DCompFindResource(Channel, Identifier);
    UINT ResolvedIds[16];
    UINT Slot = 0;

    if (Resource == NULL)
        return STATUS_ACCESS_DENIED;
    if (Count > 16)
        return STATUS_INVALID_PARAMETER;

    switch (Property)
    {
        case DCOMP_FARR_CLIP_RECT:
            if (Resource->Type != DCOMP_RESOURCE_RECTANGLE_CLIP || Count != 4)
                return STATUS_INVALID_PARAMETER;
            Slot = 0;
            break;
        case DCOMP_FARR_CLIP_RADII:
            if (Resource->Type != DCOMP_RESOURCE_RECTANGLE_CLIP || Count != 8)
                return STATUS_INVALID_PARAMETER;
            Slot = 1;
            break;
        case DCOMP_FARR_TRANSFORM_2D:
            if (Resource->Type != DCOMP_RESOURCE_TRANSFORM_2D || Count != 6)
                return STATUS_INVALID_PARAMETER;
            Slot = 0;
            break;
        case DCOMP_FARR_TRANSFORM_3D:
            if (Resource->Type != DCOMP_RESOURCE_TRANSFORM_3D || Count != 16)
                return STATUS_INVALID_PARAMETER;
            Slot = 0;
            break;
        case DCOMP_FARR_EFFECT_PARAMS:
            if (Resource->Type != DCOMP_RESOURCE_EFFECT_GROUP || Count != 8)
                return STATUS_INVALID_PARAMETER;
            Slot = 0;
            break;
        case DCOMP_FARR_VISUAL_CLIP_RECT:
            if (Resource->Type != DCOMP_RESOURCE_VISUAL || (Count != 0 && Count != 4))
                return STATUS_INVALID_PARAMETER;
            Slot = 1;
            break;
        case DCOMP_FARR_VISUAL_TRANSFORM:
            if (Resource->Type != DCOMP_RESOURCE_VISUAL || (Count != 0 && Count != 6 && Count != 16))
                return STATUS_INVALID_PARAMETER;
            Slot = 0;
            break;
        case DCOMP_FARR_TRANSFORM_2D_PARAMS:
            if (Resource->Type != DCOMP_RESOURCE_TRANSFORM_2D || Count != 5)
                return STATUS_INVALID_PARAMETER;
            Slot = 0;
            break;
        case DCOMP_FARR_TRANSFORM_GROUP:
        {
            UINT Index;
            if (Resource->Type != DCOMP_RESOURCE_TRANSFORM_2D)
                return STATUS_INVALID_PARAMETER;
            for (Index = 0; Index < Count; ++Index)
            {
                DCOMP_RESOURCE *Member = DCompFindResource(Channel, Values[Index]);
                if (Member == NULL || Member->Type != DCOMP_RESOURCE_TRANSFORM_2D)
                    return STATUS_INVALID_PARAMETER;
                ResolvedIds[Index] = Member->InternalId;
            }
            Values = ResolvedIds;
            Slot = 0;
            break;
        }
        default:
            return STATUS_INVALID_PARAMETER;
    }

    if (Slot == 0)
    {
        Resource->FloatArray0Prop = Property;
        Resource->FloatArray0Count = Count;
        if (Count != 0)
            RtlCopyMemory(Resource->FloatArray0, Values, Count * sizeof(UINT));
        Resource->DirtyFloatArrays |= 1u;
    }
    else
    {
        Resource->FloatArray1Prop = Property;
        Resource->FloatArray1Count = Count;
        if (Count != 0)
            RtlCopyMemory(Resource->FloatArray1, Values, Count * sizeof(UINT));
        Resource->DirtyFloatArrays |= 2u;
    }
    DCompMarkResourceChanged(Channel, Resource);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompSetAnimation(DCOMP_CHANNEL *Channel, const UINT *Command, UINT SegCount, const DCOMP_ANIM_SEGMENT *Segments)
{
    DCOMP_RESOURCE *Anim = DCompFindResource(Channel, Command[1]);
    DCOMP_RESOURCE *Target = Command[2] != 0 ? DCompFindResource(Channel, Command[2]) : NULL;
    DCOMP_RESOURCE *Previous;

    if (Anim == NULL)
        return STATUS_ACCESS_DENIED;
    if (Anim->Type != DCOMP_RESOURCE_ANIMATION || SegCount > DCOMP_ANIM_MAX_SEGMENTS)
        return STATUS_INVALID_PARAMETER;
    if (Command[2] != 0 && Target == NULL)
        return STATUS_INVALID_PARAMETER;

    Previous = Anim->AnimTarget;
    if (Previous != Target)
    {
        if (Target != NULL)
            ++Target->RefHolders;
        Anim->AnimTarget = Target;
        if (Previous != NULL)
        {
            ASSERT(Previous->RefHolders > 0);
            --Previous->RefHolders;
            DCompReleaseUnusedResource(Channel, Previous);
        }
    }
    Anim->AnimTargetProp = Command[3];
    Anim->AnimBeginNs = (ULONGLONG)Command[4] | ((ULONGLONG)Command[5] << 32);
    Anim->AnimEndNs = (ULONGLONG)Command[6] | ((ULONGLONG)Command[7] << 32);
    Anim->AnimFlags = Command[8];
    Anim->AnimSegCount = SegCount;
    if (SegCount != 0)
        RtlCopyMemory(Anim->AnimSegments, Segments, SegCount * sizeof(*Segments));
    Anim->AnimDirty = TRUE;
    DCompMarkResourceChanged(Channel, Anim);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompProcessExternalBuffer(DCOMP_CHANNEL *Channel, const UCHAR *Buffer, UINT *CommandCount)
{
    DCOMP_EXTERNAL_BUFFER Command;
    PVOID Captured;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlCopyMemory(&Command, Buffer, sizeof(Command));
    if (Command.ByteCount == 0)
        return STATUS_INVALID_PARAMETER;
    if ((ULONGLONG)(ULONG_PTR)Command.Address != Command.Address)
        return STATUS_ACCESS_VIOLATION;
    Captured = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Command.ByteCount, DCOMP_TAG);
    if (Captured == NULL)
        return STATUS_NO_MEMORY;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)(ULONG_PTR)Command.Address, Command.ByteCount, 1);
        RtlCopyMemory(Captured, (PVOID)(ULONG_PTR)Command.Address, Command.ByteCount);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
        Status = DCompProcessCommands(Channel, Captured, Command.ByteCount, FALSE, CommandCount);
    ExFreePoolWithTag(Captured, DCOMP_TAG);
    return Status;
}

static NTSTATUS
DCompProcessCommands(DCOMP_CHANNEL *Channel, const UCHAR *Buffer, UINT Size, BOOLEAN AllowExternal, UINT *CommandCount)
{
    while (Size >= sizeof(UINT))
    {
        const UINT *Command = (const UINT *)Buffer;
        UINT Length;
        NTSTATUS Status;

        ++*CommandCount;
        switch (Command[0])
        {
            case DCompCommandExternalBuffer: Length = sizeof(DCOMP_EXTERNAL_BUFFER); break;
            case DCompCommandCreateResource: Length = 16; break;
            case DCompCommandReleaseResource: Length = 8; break;
            case DCompCommandSetIntegerProperty: Length = 24; break;
            case DCompCommandSetFloatProperty: Length = 16; break;
            case DCompCommandAddVisualChild: Length = 20; break;
            case DCompCommandRemoveVisualChild: Length = 12; break;
            case DCompCommandSetReferenceProperty: Length = 16; break;
            case DCompCommandSetTargetWindow: Length = 24; break;
            case DCompCommandSetSurfaceToken: Length = 16; break;
            case DCompCommandSetSharedHandle: Length = 16; break;
            case DCompCommandSetInputSink: Length = 16; break;
            case DCompCommandSetFloatArray:
                if (Size < 16 || Command[3] > 16)
                    return STATUS_INVALID_PARAMETER;
                Length = 16 + Command[3] * sizeof(UINT);
                break;
            case DCompCommandSetAnimation:
                if (Size < 40 || Command[9] > DCOMP_ANIM_MAX_SEGMENTS)
                    return STATUS_INVALID_PARAMETER;
                Length = 40 + Command[9] * sizeof(DCOMP_ANIM_SEGMENT);
                break;
            default: return Command[0] > 23 ? STATUS_INVALID_PARAMETER : STATUS_NOT_SUPPORTED;
        }
        if (Size < Length)
            return STATUS_INVALID_PARAMETER;
        switch (Command[0])
        {
            case DCompCommandExternalBuffer:
                Status = AllowExternal ? DCompProcessExternalBuffer(Channel, Buffer, CommandCount) : STATUS_INVALID_PARAMETER;
                break;
            case DCompCommandCreateResource:
                Status = DCompCreateResource(Channel, Command[1], Command[2], Command[3]);
                break;
            case DCompCommandReleaseResource:
                Status = DCompReleaseResource(Channel, Command[1]);
                break;
            case DCompCommandSetFloatProperty:
                Status = DCompSetFloatProperty(Channel, Command[1], Command[2], Command[3]);
                break;
            case DCompCommandSetIntegerProperty:
            {
                ULONGLONG Value;
                RtlCopyMemory(&Value, Buffer + 16, sizeof(Value));
                Status = DCompSetIntegerProperty(Channel, Command[1], Command[2], Value);
                break;
            }
            case DCompCommandAddVisualChild:
                Status = DCompAddVisualChild(Channel, Command[1], Command[2], Command[3], Command[4]);
                break;
            case DCompCommandRemoveVisualChild:
                Status = DCompRemoveVisualChild(Channel, Command[1], Command[2]);
                break;
            case DCompCommandSetReferenceProperty:
                Status = DCompSetReferenceProperty(Channel, Command[1], Command[2], Command[3]);
                break;
            case DCompCommandSetTargetWindow:
            {
                ULONGLONG Window = (ULONGLONG)Command[2] | ((ULONGLONG)Command[3] << 32);
                Status = DCompSetTargetWindow(Channel, Command[1], Window, Command[4], Command[5]);
                break;
            }
            case DCompCommandSetSurfaceToken:
            {
                ULONGLONG Token = (ULONGLONG)Command[2] | ((ULONGLONG)Command[3] << 32);
                Status = DCompSetSurfaceToken(Channel, Command[1], Token);
                break;
            }
            case DCompCommandSetSharedHandle:
            {
                ULONGLONG Handle = (ULONGLONG)Command[2] | ((ULONGLONG)Command[3] << 32);
                Status = DCompSetSharedHandle(Channel, Command[1], (HANDLE)(ULONG_PTR)Handle);
                break;
            }
            case DCompCommandSetInputSink:
            {
                ULONGLONG Handle = (ULONGLONG)Command[2] | ((ULONGLONG)Command[3] << 32);
                Status = DCompSetInputSink(Channel, Command[1], (HANDLE)(ULONG_PTR)Handle);
                break;
            }
            case DCompCommandSetFloatArray:
                Status = DCompSetFloatArray(Channel, Command[1], Command[2], Command[3], Command + 4);
                break;
            default:
                Status = DCompSetAnimation(Channel, Command, Command[9],
                                           (const DCOMP_ANIM_SEGMENT *)(Buffer + 40));
                break;
        }
        if (!NT_SUCCESS(Status))
            return Status;
        Buffer += Length;
        Size -= Length;
    }
    return Size == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

LONG NTAPI
NtDCompositionProcessChannelBatchBuffer(UINT Identifier, UINT ByteCount, UINT *CommandCount, BOOLEAN *State)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    DCOMP_CHANNEL *Channel = DCompReferenceChannel(Identifier);
    PVOID Captured = NULL;
    UINT Count = 0;
    NTSTATUS Status;

    if (Channel == NULL)
        Status = ProcessInfo != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;
    else if (ByteCount > Channel->SectionSize)
        Status = STATUS_INVALID_PARAMETER;
    else
    {
        Status = STATUS_SUCCESS;
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&Channel->ResourceLock);
        if (ByteCount != 0)
        {
            Captured = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, ByteCount, DCOMP_TAG);
            if (Captured == NULL)
                Status = STATUS_NO_MEMORY;
            else
                RtlCopyMemory(Captured, Channel->SessionView, ByteCount);
        }
        if (NT_SUCCESS(Status))
            Status = DCompProcessCommands(Channel, Captured, ByteCount, TRUE, &Count);
        ExReleasePushLockExclusive(&Channel->ResourceLock);
        KeLeaveCriticalRegion();
        if (Captured != NULL)
            ExFreePoolWithTag(Captured, DCOMP_TAG);
    }
    _SEH2_TRY
    {
        ProbeForWrite(CommandCount, sizeof(*CommandCount), 1);
        *CommandCount = Count;
        ProbeForWrite(State, sizeof(*State), 1);
        /* Private visual commands do not generate channel notifications. */
        *State = FALSE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (NT_SUCCESS(Status))
            Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Channel != NULL)
        DCompDereferenceChannel(Channel);
    return Status;
}

LONG NTAPI
NtDCompositionCommitChannel(UINT Identifier, UINT *CommitId, BOOLEAN *State, ULONG Flags, HANDLE Synchronization, const VOID *Commands, const UINT *Resources, UINT ResourceCount)
{
    DCOMP_CHANNEL *Channel;
    NTSTATUS Status;
    UINT PublishedId;

    if (State == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Commands != NULL || Resources != NULL || ResourceCount != 0)
    {
        BOOLEAN Compositor;
        W32kEnterUserShared();
        Compositor = DCompIsCompositor();
        W32kLeaveUser();
        /* The compositor-only protocol block/release array needs its own
         * capture and validation path, separate from producer commands. */
        return Compositor ? STATUS_NOT_SUPPORTED : STATUS_INVALID_PARAMETER;
    }
    Channel = DCompReferenceChannel(Identifier);
    if (Channel == NULL)
        return W32kGetCurrentProcess() != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;

    /* Invalid synchronization handles are ignored by the native call. A
     * composition synchronization object cannot yet be created in this stack. */
    UNREFERENCED_PARAMETER(Synchronization);
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Channel->ResourceLock);
    Status = DCompCommitChannel(Channel, Flags);
    PublishedId = Channel->PublishedCommitId;
    ExReleasePushLockExclusive(&Channel->ResourceLock);
    KeLeaveCriticalRegion();
    if (NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            /* Publication precedes output capture, including its faults. */
            if (CommitId != NULL)
            {
                ProbeForWrite(CommitId, sizeof(*CommitId), 1);
                *CommitId = PublishedId;
            }
            ProbeForWrite(State, sizeof(*State), 1);
            *State = FALSE;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    DCompDereferenceChannel(Channel);
    return Status;
}

LONG NTAPI
NtDCompositionDestroyChannel(UINT Identifier)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    DCOMP_PROCESS *Data;
    DCOMP_CHANNEL *Channel = NULL;
    PLIST_ENTRY Entry;

    DCompLock();
    Data = ProcessInfo != NULL ? ProcessInfo->CompositionState : NULL;
    if (Data != NULL)
    {
        for (Entry = Data->Channels.Flink; Entry != &Data->Channels; Entry = Entry->Flink)
        {
            DCOMP_CHANNEL *Current = CONTAINING_RECORD(Entry, DCOMP_CHANNEL, Entry);
            if (Current->Identifier == Identifier)
            {
                Channel = Current;
                RemoveEntryList(Entry);
                Channel->Listed = FALSE;
                break;
            }
        }
    }
    DCompUnlock();
    if (Channel == NULL)
        return ProcessInfo != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;
    DCompDereferenceChannel(Channel);
    return STATUS_SUCCESS;
}

static VOID
DCompEnqueueDetachedLocked(ULONG SessionId, ULONGLONG Window, UINT BindingId, ULONG Topmost)
{
    DCOMP_CONNECTION *Connection;
    DCOMP_DETACHED_EVENT *Event;

    ASSERT(KeAreApcsDisabled());
    Connection = DCompFindConnectionLocked(SessionId);
    if (Connection == NULL || Connection->Owner == NULL)
        return;
    Event = ExAllocatePoolWithTag(PagedPool, sizeof(*Event), DCOMP_TAG);
    if (Event == NULL)
        return;
    Event->Window = Window;
    Event->BindingId = BindingId;
    Event->Topmost = Topmost;
    InsertTailList(&Connection->DetachedTargets, &Event->Entry);
    if (Connection->Event != NULL)
        KeSetEvent(Connection->Event, IO_NO_INCREMENT, FALSE);
}

static DCOMP_SURFACE *
DCompFindSurfaceLocked(ULONGLONG Token, ULONG SessionId)
{
    PLIST_ENTRY Entry;

    ASSERT(KeAreApcsDisabled());
    for (Entry = g_DCompSurfaces.Flink; Entry != &g_DCompSurfaces; Entry = Entry->Flink)
    {
        DCOMP_SURFACE *Surface = CONTAINING_RECORD(Entry, DCOMP_SURFACE, GlobalEntry);
        if (Surface->Token == Token && Surface->SessionId == SessionId)
            return Surface;
    }
    return NULL;
}

VOID
W32kDCompositionProcessExit(_Inout_ PW32K_PROCESS ProcessInfo)
{
    DCOMP_PROCESS *Data;
    DCOMP_CONNECTION *Connection;
    PKEVENT Event = NULL;
    LIST_ENTRY Channels;
    LIST_ENTRY Retired, RetiredDetached, RetiredPubs, FreedSurfaces, FreedTargets;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    InitializeListHead(&Channels);
    InitializeListHead(&Retired);
    InitializeListHead(&RetiredDetached);
    InitializeListHead(&RetiredPubs);
    InitializeListHead(&FreedSurfaces);
    InitializeListHead(&FreedTargets);
    if (g_DCompCompositor == ProcessInfo->Process)
        g_DCompCompositor = NULL;
    DCompLock();
    Data = ProcessInfo->CompositionState;
    ProcessInfo->CompositionState = NULL;
    if (Data == NULL)
    {
        DCompUnlock();
        return;
    }
    Connection = Data->Connection;
    if (Connection != NULL)
    {
        ASSERT(Connection->Owner == ProcessInfo->Process);
        Event = Connection->Event;
        Connection->Event = NULL;
        Connection->Owner = NULL;
        DCompRetireConnectionBatches(Connection, &Retired, &RetiredDetached, &RetiredPubs, &FreedSurfaces);
    }
    while (!IsListEmpty(&Data->Targets))
    {
        DCOMP_TARGET_BINDING *Binding = CONTAINING_RECORD(RemoveHeadList(&Data->Targets), DCOMP_TARGET_BINDING, ProcessEntry);
        if (Binding->InGlobalList)
        {
            RemoveEntryList(&Binding->GlobalEntry);
            Binding->InGlobalList = FALSE;
        }
        if (!Binding->Detached)
        {
            Binding->Detached = TRUE;
            DCompEnqueueDetachedLocked(Binding->SessionId, Binding->Window, Binding->BindingId, Binding->Topmost);
        }
        InsertTailList(&FreedTargets, &Binding->ProcessEntry);
    }
    while (!IsListEmpty(&Data->Surfaces))
    {
        DCOMP_SURFACE *Surface = CONTAINING_RECORD(RemoveHeadList(&Data->Surfaces), DCOMP_SURFACE, ProcessEntry);
        DCOMP_CONNECTION *SessionConn = DCompFindConnectionLocked(Surface->SessionId);
        PLIST_ENTRY PubEntry = Surface->Publications.Flink;

        Surface->InProcessList = FALSE;
        Surface->Destroyed = TRUE;
        Surface->Flags |= DWM_DCOMP_SURFACE_DESTROYED;
        while (PubEntry != &Surface->Publications)
        {
            PLIST_ENTRY Next = PubEntry->Flink;
            DCOMP_SURFACE_PUB *Pub = CONTAINING_RECORD(PubEntry, DCOMP_SURFACE_PUB, Entry);
            if (!Pub->Delivered || SessionConn == NULL || SessionConn->Owner == NULL)
            {
                RemoveEntryList(PubEntry);
                InsertTailList(&RetiredPubs, PubEntry);
            }
            PubEntry = Next;
        }
        if (SessionConn != NULL && SessionConn->Owner != NULL)
        {
            Surface->PendingUpdate = TRUE;
            if (SessionConn->Event != NULL)
                KeSetEvent(SessionConn->Event, IO_NO_INCREMENT, FALSE);
        }
        if (IsListEmpty(&Surface->Publications) && !Surface->PendingUpdate)
        {
            RemoveEntryList(&Surface->GlobalEntry);
            InsertTailList(&FreedSurfaces, &Surface->GlobalEntry);
        }
    }
    while (!IsListEmpty(&Data->Channels))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&Data->Channels);
        CONTAINING_RECORD(Entry, DCOMP_CHANNEL, Entry)->Listed = FALSE;
        InsertTailList(&Channels, Entry);
    }
    DCompUnlock();
    DCompFreeBatches(&Retired);
    DCompFreeDetachedEvents(&RetiredDetached);
    DCompCompleteSurfacePubs(&RetiredPubs);
    DCompFreeSurfaces(&FreedSurfaces);
    while (!IsListEmpty(&FreedTargets))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&FreedTargets), DCOMP_TARGET_BINDING, ProcessEntry), DCOMP_TAG);
    while (!IsListEmpty(&Channels))
        DCompDereferenceChannel(CONTAINING_RECORD(RemoveHeadList(&Channels), DCOMP_CHANNEL, Entry));
    if (Connection != NULL)
        DCompDisconnect(Connection, ProcessInfo->Process, Event);
    ExFreePoolWithTag(Data, DCOMP_TAG);
}

VOID
NTAPI
W32kDCompositionWindowDestroyed(_In_ HWND Window)
{
    ULONGLONG WindowHandle = (ULONGLONG)(ULONG_PTR)Window;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (WindowHandle == 0)
        return;

    DCompLock();
    Entry = g_DCompTargets.Flink;
    while (Entry != &g_DCompTargets)
    {
        PLIST_ENTRY Next = Entry->Flink;
        DCOMP_TARGET_BINDING *Binding = CONTAINING_RECORD(Entry, DCOMP_TARGET_BINDING, GlobalEntry);
        if (Binding->Window == WindowHandle)
        {
            RemoveEntryList(&Binding->GlobalEntry);
            Binding->InGlobalList = FALSE;
            Binding->Detached = TRUE;
            DCompEnqueueDetachedLocked(Binding->SessionId, Binding->Window, Binding->BindingId, Binding->Topmost);
        }
        Entry = Next;
    }
    DCompUnlock();
}

static BOOLEAN
DCompWindowMatchesTarget(
    _In_ HWND TopLevel,
    _In_ ULONGLONG TargetWindow)
{
    ASSERT(W32kIsUserLocked());

    if (TargetWindow == 0 || TargetWindow > (ULONGLONG)MAXULONG_PTR)
        return FALSE;
    if (TargetWindow == (ULONGLONG)(ULONG_PTR)TopLevel)
        return TRUE;
    return W32kFullCallbacks.TopLevelWindow((HWND)(ULONG_PTR)TargetWindow) == TopLevel;
}

ULONG
NTAPI
W32kDCompositionQueryWindowTargets(_In_ HWND TopLevel)
{
    PLIST_ENTRY Entry;
    ULONG Flags = 0;

    PAGED_CODE();

    if (TopLevel == NULL)
        return 0;
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kFullCallbacks.TopLevelWindow(TopLevel) == TopLevel);

    DCompLock();
    for (Entry = g_DCompTargets.Flink; Entry != &g_DCompTargets; Entry = Entry->Flink)
    {
        DCOMP_TARGET_BINDING *Binding = CONTAINING_RECORD(Entry, DCOMP_TARGET_BINDING, GlobalEntry);
        if (Binding->Detached)
            continue;
        if (DCompWindowMatchesTarget(TopLevel, Binding->Window))
        {
            Flags |= Binding->Topmost ? DWM_DCOMP_TARGET_TOPMOST : DWM_DCOMP_TARGET_NORMAL;
            if ((Flags & (DWM_DCOMP_TARGET_TOPMOST | DWM_DCOMP_TARGET_NORMAL)) ==
                (DWM_DCOMP_TARGET_TOPMOST | DWM_DCOMP_TARGET_NORMAL))
            {
                break;
            }
        }
    }
    DCompUnlock();
    return Flags;
}

/* Returns the window of the first target below the content of a top-level window or its descendants after BindingId */
HWND
NTAPI
W32kDCompositionNextTargetWindow(
    _In_ HWND TopLevel,
    _Inout_ PULONG BindingId)
{
    DCOMP_TARGET_BINDING *Next = NULL;
    PLIST_ENTRY Entry;
    HWND Window = NULL;

    PAGED_CODE();
    ASSERT(TopLevel != NULL);
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kFullCallbacks.TopLevelWindow(TopLevel) == TopLevel);

    DCompLock();
    for (Entry = g_DCompTargets.Flink; Entry != &g_DCompTargets; Entry = Entry->Flink)
    {
        DCOMP_TARGET_BINDING *Binding = CONTAINING_RECORD(Entry, DCOMP_TARGET_BINDING, GlobalEntry);

        if (Binding->Detached || Binding->Topmost || Binding->BindingId <= *BindingId ||
            (Next != NULL && Binding->BindingId >= Next->BindingId))
        {
            continue;
        }
        if (DCompWindowMatchesTarget(TopLevel, Binding->Window))
            Next = Binding;
    }
    if (Next != NULL)
    {
        ASSERT(Next->BindingId > *BindingId);
        *BindingId = Next->BindingId;
        Window = (HWND)(ULONG_PTR)Next->Window;
    }
    DCompUnlock();
    return Window;
}

BOOLEAN
NTAPI
W32kDCompositionHasPending(VOID)
{
    ULONG SessionId = PsGetProcessSessionId(PsGetCurrentProcess());
    DCOMP_CONNECTION *Connection;
    PLIST_ENTRY Entry;
    BOOLEAN Pending = FALSE;

    DCompLock();
    Connection = DCompFindConnectionLocked(SessionId);
    if (Connection != NULL && Connection->Owner != NULL)
    {
        if (!IsListEmpty(&Connection->Batches) || !IsListEmpty(&Connection->DetachedTargets))
        {
            Pending = TRUE;
        }
        else
        {
            for (Entry = g_DCompSurfaces.Flink; Entry != &g_DCompSurfaces; Entry = Entry->Flink)
            {
                DCOMP_SURFACE *Surface = CONTAINING_RECORD(Entry, DCOMP_SURFACE, GlobalEntry);
                if (Surface->SessionId == SessionId && Surface->PendingUpdate)
                {
                    Pending = TRUE;
                    break;
                }
            }
        }
    }
    DCompUnlock();
    return Pending;
}

static NTSTATUS
DCompOpWaitChannel(DWM_DCOMP_EXCHANGE *Request)
{
    DCOMP_CHANNEL *Channel = DCompReferenceChannel(Request->ChannelId);
    UINT TargetCommit;
    ULONGLONG Deadline;
    ULONG TimeoutMs;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Channel == NULL)
        return W32kGetCurrentProcess() != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;

    TargetCommit = Request->CommitId != 0 ? Request->CommitId : Channel->PublishedCommitId;
    TimeoutMs = Request->TimeoutMs != 0 && Request->TimeoutMs <= 30000 ? Request->TimeoutMs : 5000;
    Deadline = KeQueryInterruptTime() + (ULONGLONG)TimeoutMs * 10000ULL;

    for (;;)
    {
        BOOLEAN Ready = FALSE;
        BOOLEAN Disconnected = FALSE;
        LARGE_INTEGER Timeout;
        ULONGLONG Now;

        DCompLock();
        if (Channel->Connection->Owner == NULL || !Channel->Listed)
        {
            Disconnected = TRUE;
        }
        else if (TargetCommit == 0 || (INT)(Channel->ReturnedCommitId - TargetCommit) >= 0)
        {
            Ready = TRUE;
        }
        else
        {
            KeClearEvent(Channel->Event);
        }
        DCompUnlock();

        if (Ready)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (Disconnected)
        {
            Status = STATUS_DEVICE_NOT_READY;
            break;
        }
        Now = KeQueryInterruptTime();
        if (Now >= Deadline)
        {
            Status = STATUS_TIMEOUT;
            break;
        }
        Timeout.QuadPart = -(LONGLONG)(Deadline - Now);
        W32kLeaveUser();
        Status = KeWaitForSingleObject(Channel->Event, Executive, KernelMode, FALSE, &Timeout);
        W32kEnterUserExclusive();
        if (Status == STATUS_TIMEOUT || !NT_SUCCESS(Status))
            break;
    }

    DCompDereferenceChannel(Channel);
    return Status;
}

static NTSTATUS
DCompOpBindTarget(DWM_DCOMP_EXCHANGE *Request)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    PEPROCESS Process = PsGetCurrentProcess();
    PW32K_USER_OBJECT Window;
    PW32K_THREAD Owner;
    HWND TopWnd;
    DCOMP_PROCESS *Data;
    DCOMP_TARGET_BINDING *Binding;
    PLIST_ENTRY Entry;
    ULONG Topmost = Request->Flags != 0 ? 1u : 0u;
    ULONG SessionId = PsGetProcessSessionId(Process);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLockedExclusive());
    if (ProcessInfo == NULL || Request->Window == 0 || Request->Window > (ULONGLONG)MAXULONG_PTR)
        return STATUS_INVALID_HANDLE;

    Window = W32kValidateUserHandle((HANDLE)(ULONG_PTR)Request->Window, W32kUserWindow);
    Owner = Window != NULL ? Window->Owner : NULL;
    if (Owner == NULL || Owner->Process != ProcessInfo)
        return STATUS_ACCESS_DENIED;
    TopWnd = W32kFullCallbacks.TopLevelWindow((HWND)(ULONG_PTR)Request->Window);
    if (TopWnd == NULL)
        return STATUS_INVALID_HANDLE;

    Binding = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Binding), DCOMP_TAG);
    if (Binding == NULL)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Binding, sizeof(*Binding));

    DCompLock();
    Data = DCompGetProcessLocked(ProcessInfo);
    if (Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        for (Entry = g_DCompTargets.Flink; Entry != &g_DCompTargets; Entry = Entry->Flink)
        {
            DCOMP_TARGET_BINDING *Current = CONTAINING_RECORD(Entry, DCOMP_TARGET_BINDING, GlobalEntry);
            if (!Current->Detached && Current->Window == Request->Window && Current->Topmost == Topmost)
            {
                Status = STATUS_OBJECT_NAME_COLLISION;
                break;
            }
        }
        if (NT_SUCCESS(Status))
        {
            Binding->BindingId = ++g_NextTargetBindingId;
            if (Binding->BindingId == 0)
                Binding->BindingId = ++g_NextTargetBindingId;
            Binding->Window = Request->Window;
            Binding->Topmost = Topmost;
            Binding->SessionId = SessionId;
            Binding->InGlobalList = TRUE;
            InsertTailList(&g_DCompTargets, &Binding->GlobalEntry);
            InsertTailList(&Data->Targets, &Binding->ProcessEntry);
            Request->BindingId = Binding->BindingId;
            Binding = NULL;
        }
    }
    DCompUnlock();

    if (Binding != NULL)
        ExFreePoolWithTag(Binding, DCOMP_TAG);
    else if (NT_SUCCESS(Status))
        W32kFullCallbacks.CompositionTargetChanged(TopWnd);
    return Status;
}

static NTSTATUS
DCompOpUnbindTarget(DWM_DCOMP_EXCHANGE *Request)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    DCOMP_PROCESS *Data;
    DCOMP_TARGET_BINDING *Found = NULL;
    PLIST_ENTRY Entry;

    if (ProcessInfo == NULL || Request->BindingId == 0)
        return STATUS_INVALID_PARAMETER;

    DCompLock();
    Data = ProcessInfo->CompositionState;
    if (Data != NULL)
    {
        for (Entry = Data->Targets.Flink; Entry != &Data->Targets; Entry = Entry->Flink)
        {
            DCOMP_TARGET_BINDING *Current = CONTAINING_RECORD(Entry, DCOMP_TARGET_BINDING, ProcessEntry);
            if (Current->BindingId == Request->BindingId)
            {
                RemoveEntryList(&Current->ProcessEntry);
                if (Current->InGlobalList)
                {
                    RemoveEntryList(&Current->GlobalEntry);
                    Current->InGlobalList = FALSE;
                }
                if (!Current->Detached)
                {
                    Current->Detached = TRUE;
                    DCompEnqueueDetachedLocked(Current->SessionId, Current->Window, Current->BindingId, Current->Topmost);
                }
                Found = Current;
                break;
            }
        }
    }
    DCompUnlock();

    if (Found == NULL)
        return STATUS_NOT_FOUND;
    ExFreePoolWithTag(Found, DCOMP_TAG);
    W32kFullCallbacks.CompositionTargetChanged(NULL);
    return STATUS_SUCCESS;
}

static NTSTATUS
DCompOpSurfaceCreate(DWM_DCOMP_EXCHANGE *Request)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    PEPROCESS Process = PsGetCurrentProcess();
    DCOMP_PROCESS *Data;
    DCOMP_SURFACE *Surface;
    NTSTATUS Status = STATUS_SUCCESS;

    if (ProcessInfo == NULL)
        return STATUS_UNSUCCESSFUL;

    Surface = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Surface), DCOMP_TAG);
    if (Surface == NULL)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Surface, sizeof(*Surface));
    InitializeListHead(&Surface->Publications);
    Surface->SessionId = PsGetProcessSessionId(Process);
    Surface->OwnerProcess = Process;
    ObReferenceObject(Process);

    DCompLock();
    Data = DCompGetProcessLocked(ProcessInfo);
    if (Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        Surface->Token = ++g_NextSurfaceToken;
        Surface->InProcessList = TRUE;
        InsertTailList(&g_DCompSurfaces, &Surface->GlobalEntry);
        InsertTailList(&Data->Surfaces, &Surface->ProcessEntry);
        Request->SurfaceToken = Surface->Token;
        Surface = NULL;
    }
    DCompUnlock();

    if (Surface != NULL)
    {
        ObDereferenceObject(Surface->OwnerProcess);
        ExFreePoolWithTag(Surface, DCOMP_TAG);
    }
    return Status;
}

static NTSTATUS
DCompOpSurfaceOpen(DWM_DCOMP_EXCHANGE *Request)
{
    ULONG SessionId = PsGetProcessSessionId(PsGetCurrentProcess());
    DCOMP_SURFACE *Surface;
    NTSTATUS Status;

    if (Request->SurfaceToken == 0)
        return STATUS_INVALID_PARAMETER;

    DCompLock();
    Surface = DCompFindSurfaceLocked(Request->SurfaceToken, SessionId);
    Status = (Surface != NULL && !Surface->Destroyed) ? STATUS_SUCCESS : STATUS_NOT_FOUND;
    DCompUnlock();
    return Status;
}

static NTSTATUS
DCompOpSurfaceDestroy(DWM_DCOMP_EXCHANGE *Request)
{
    PW32K_PROCESS ProcessInfo = W32kGetCurrentProcess();
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG SessionId = PsGetProcessSessionId(Process);
    DCOMP_SURFACE *Surface;
    DCOMP_CONNECTION *Connection;
    LIST_ENTRY RetiredPubs, FreedSurfaces;
    NTSTATUS Status = STATUS_SUCCESS;

    if (ProcessInfo == NULL || Request->SurfaceToken == 0)
        return STATUS_INVALID_PARAMETER;

    InitializeListHead(&RetiredPubs);
    InitializeListHead(&FreedSurfaces);

    DCompLock();
    Surface = DCompFindSurfaceLocked(Request->SurfaceToken, SessionId);
    if (Surface == NULL || Surface->OwnerProcess != Process || Surface->Destroyed)
    {
        Status = STATUS_NOT_FOUND;
    }
    else
    {
        PLIST_ENTRY Entry = Surface->Publications.Flink;
        Connection = DCompFindConnectionLocked(SessionId);
        if (Surface->InProcessList)
        {
            RemoveEntryList(&Surface->ProcessEntry);
            Surface->InProcessList = FALSE;
        }
        Surface->Destroyed = TRUE;
        Surface->Flags |= DWM_DCOMP_SURFACE_DESTROYED;
        while (Entry != &Surface->Publications)
        {
            PLIST_ENTRY Next = Entry->Flink;
            DCOMP_SURFACE_PUB *Pub = CONTAINING_RECORD(Entry, DCOMP_SURFACE_PUB, Entry);
            if (!Pub->Delivered || Connection == NULL || Connection->Owner == NULL)
            {
                RemoveEntryList(Entry);
                InsertTailList(&RetiredPubs, Entry);
            }
            Entry = Next;
        }
        if (Connection != NULL && Connection->Owner != NULL)
        {
            Surface->PendingUpdate = TRUE;
            if (Connection->Event != NULL)
                KeSetEvent(Connection->Event, IO_NO_INCREMENT, FALSE);
        }
        if (IsListEmpty(&Surface->Publications) && !Surface->PendingUpdate)
        {
            RemoveEntryList(&Surface->GlobalEntry);
            InsertTailList(&FreedSurfaces, &Surface->GlobalEntry);
        }
    }
    DCompUnlock();

    DCompCompleteSurfacePubs(&RetiredPubs);
    DCompFreeSurfaces(&FreedSurfaces);
    return Status;
}

static NTSTATUS
DCompOpSurfacePublish(DWM_DCOMP_EXCHANGE *Request)
{
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG SessionId = PsGetProcessSessionId(Process);
    PKEVENT ReadyEvent = NULL;
    DCOMP_SURFACE_PUB *Pub = NULL;
    DCOMP_SURFACE *Surface;
    DCOMP_CONNECTION *Connection;
    LIST_ENTRY RetiredPubs;
    ULONG GlobalShare = Request->GlobalShare;
    NTSTATUS Status;

    if (Request->SurfaceToken == 0)
        return STATUS_INVALID_PARAMETER;

    if (Request->Flags & DWM_DCOMP_SURFACE_CLEAR)
    {
        InitializeListHead(&RetiredPubs);
        DCompLock();
        Surface = DCompFindSurfaceLocked(Request->SurfaceToken, SessionId);
        if (Surface == NULL || Surface->Destroyed || Surface->OwnerProcess != Process)
        {
            Status = STATUS_NOT_FOUND;
        }
        else
        {
            PLIST_ENTRY Entry = Surface->Publications.Flink;
            Connection = DCompFindConnectionLocked(SessionId);
            Surface->GlobalShare = 0;
            Surface->Flags = DWM_DCOMP_SURFACE_CLEAR;
            Surface->PublishedUpdateId = ++g_NextSurfaceUpdateId;
            while (Entry != &Surface->Publications)
            {
                PLIST_ENTRY Next = Entry->Flink;
                DCOMP_SURFACE_PUB *Old = CONTAINING_RECORD(Entry, DCOMP_SURFACE_PUB, Entry);
                if (!Old->Delivered || Connection == NULL || Connection->Owner == NULL)
                {
                    RemoveEntryList(Entry);
                    InsertTailList(&RetiredPubs, Entry);
                }
                Entry = Next;
            }
            if (Connection != NULL && Connection->Owner != NULL)
            {
                Surface->PendingUpdate = TRUE;
                if (Connection->Event != NULL)
                    KeSetEvent(Connection->Event, IO_NO_INCREMENT, FALSE);
            }
            Status = STATUS_SUCCESS;
        }
        DCompUnlock();
        DCompCompleteSurfacePubs(&RetiredPubs);
        return Status;
    }

    if ((Request->Flags & DWM_DCOMP_SURFACE_NT_HANDLE) && GlobalShare != 0)
    {
        Status = WddmBridgeResolveSharedResourceNtHandle(ULongToHandle(Request->GlobalShare), &GlobalShare);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(GlobalShare != 0);
    }
    if (GlobalShare == 0 ||
        Request->Info.Magic != DWM_DX_SURFACE_INFO_MAGIC ||
        Request->Info.Width == 0 || Request->Info.Height == 0 ||
        Request->Info.Width > MAXLONG || Request->Info.Height > MAXLONG ||
        Request->SourceWidth > Request->Info.Width || Request->SourceHeight > Request->Info.Height ||
        (Request->Info.Format != DWM_DX_FORMAT_B8G8R8A8_UNORM &&
         Request->Info.Format != DWM_DX_FORMAT_R8G8B8A8_UNORM &&
         Request->Info.Format != DWM_DX_FORMAT_R10G10B10A2_UNORM &&
         Request->Info.Format != DWM_DX_FORMAT_R16G16B16A16_FLOAT))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Request->ReadyEvent != 0)
    {
        if (Request->ReadyEvent > (ULONGLONG)MAXULONG_PTR)
            return STATUS_INVALID_HANDLE;
        Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Request->ReadyEvent,
                                           EVENT_MODIFY_STATE,
                                           *ExEventObjectType,
                                           UserMode,
                                           (PVOID *)&ReadyEvent,
                                           NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Pub = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, sizeof(*Pub), DCOMP_TAG);
    if (Pub == NULL)
    {
        if (ReadyEvent != NULL)
            ObDereferenceObject(ReadyEvent);
        return STATUS_NO_MEMORY;
    }
    RtlZeroMemory(Pub, sizeof(*Pub));
    Pub->ReadyEvent = ReadyEvent;

    InitializeListHead(&RetiredPubs);
    DCompLock();
    Surface = DCompFindSurfaceLocked(Request->SurfaceToken, SessionId);
    if (Surface == NULL || Surface->Destroyed || Surface->OwnerProcess != Process)
    {
        Status = STATUS_NOT_FOUND;
    }
    else
    {
        PLIST_ENTRY Entry = Surface->Publications.Flink;
        Connection = DCompFindConnectionLocked(SessionId);

        if (Surface->GlobalShare != GlobalShare ||
            Surface->Width != Request->Info.Width ||
            Surface->Height != Request->Info.Height ||
            Surface->Format != Request->Info.Format)
        {
            ++Surface->Generation;
            if (Surface->Generation == 0)
                ++Surface->Generation;
        }
        Surface->AdapterLuid = Request->AdapterLuid;
        Surface->GlobalShare = GlobalShare;
        Surface->Width = Request->Info.Width;
        Surface->Height = Request->Info.Height;
        Surface->Format = Request->Info.Format;
        Surface->SourceWidth = Request->SourceWidth ? Request->SourceWidth : Request->Info.Width;
        Surface->SourceHeight = Request->SourceHeight ? Request->SourceHeight : Request->Info.Height;
        Surface->Flags = Request->Flags & (DWM_DCOMP_SURFACE_PREMULTIPLIED | DWM_DCOMP_SURFACE_RETAINED |
                                           DWM_DCOMP_SURFACE_STRAIGHT_ALPHA);
        Surface->PublishedUpdateId = ++g_NextSurfaceUpdateId;

        Request->Generation = Surface->Generation;
        Request->UpdateId = Surface->PublishedUpdateId;

        while (Entry != &Surface->Publications)
        {
            PLIST_ENTRY Next = Entry->Flink;
            DCOMP_SURFACE_PUB *Old = CONTAINING_RECORD(Entry, DCOMP_SURFACE_PUB, Entry);
            if (!Old->Delivered)
            {
                RemoveEntryList(Entry);
                InsertTailList(&RetiredPubs, Entry);
            }
            Entry = Next;
        }

        if (Connection != NULL && Connection->Owner != NULL)
        {
            Pub->Generation = Surface->Generation;
            Pub->UpdateId = Surface->PublishedUpdateId;
            InsertTailList(&Surface->Publications, &Pub->Entry);
            Pub = NULL;
            Surface->PendingUpdate = TRUE;
            if (Connection->Event != NULL)
                KeSetEvent(Connection->Event, IO_NO_INCREMENT, FALSE);
        }
        Status = STATUS_SUCCESS;
    }
    DCompUnlock();

    if (Pub != NULL)
    {
        if (Pub->ReadyEvent != NULL)
        {
            if (NT_SUCCESS(Status))
                KeSetEvent(Pub->ReadyEvent, IO_NO_INCREMENT, FALSE);
            ObDereferenceObject(Pub->ReadyEvent);
        }
        ExFreePoolWithTag(Pub, DCOMP_TAG);
    }
    DCompCompleteSurfacePubs(&RetiredPubs);
    return Status;
}

static NTSTATUS
DCompOpSurfaceRelease(DWM_DCOMP_EXCHANGE *Request)
{
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG SessionId = PsGetProcessSessionId(Process);
    DCOMP_CONNECTION *Connection;
    DCOMP_SURFACE *Surface;
    LIST_ENTRY RetiredPubs, FreedSurfaces;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Request->SurfaceToken == 0)
        return STATUS_INVALID_PARAMETER;

    InitializeListHead(&RetiredPubs);
    InitializeListHead(&FreedSurfaces);

    DCompLock();
    Connection = DCompFindConnectionLocked(SessionId);
    if (Connection == NULL || Connection->Owner != Process)
    {
        Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        Surface = DCompFindSurfaceLocked(Request->SurfaceToken, SessionId);
        if (Surface != NULL)
        {
            PLIST_ENTRY Entry = Surface->Publications.Flink;
            while (Entry != &Surface->Publications)
            {
                PLIST_ENTRY Next = Entry->Flink;
                DCOMP_SURFACE_PUB *Pub = CONTAINING_RECORD(Entry, DCOMP_SURFACE_PUB, Entry);
                if (Request->UpdateId == 0 || Pub->UpdateId <= Request->UpdateId)
                {
                    RemoveEntryList(Entry);
                    InsertTailList(&RetiredPubs, Entry);
                }
                Entry = Next;
            }
            if (Surface->Destroyed && !Surface->InProcessList &&
                !Surface->PendingUpdate && IsListEmpty(&Surface->Publications))
            {
                RemoveEntryList(&Surface->GlobalEntry);
                InsertTailList(&FreedSurfaces, &Surface->GlobalEntry);
            }
        }
    }
    DCompUnlock();

    DCompCompleteSurfacePubs(&RetiredPubs);
    DCompFreeSurfaces(&FreedSurfaces);
    return Status;
}

static NTSTATUS
DCompOpPullBatches(DWM_DCOMP_EXCHANGE *Request)
{
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG SessionId = PsGetProcessSessionId(Process);
    DCOMP_CONNECTION *Connection = NULL;
    UCHAR *Scratch;
    ULONG Capacity, Written = 0;
    ULONG PulledBatches = 0, PulledSurfaces = 0, PulledDetached = 0;
    ULONGLONG LastSeq = 0, SnapshotGen = 0;
    ULONG HasMore = 0;
    LIST_ENTRY FreedDetached, FreedSurfaces;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLockedExclusive());
    if (Request->Buffer == 0 || Request->Buffer > (ULONGLONG)MAXULONG_PTR || Request->BufferBytes < sizeof(DWM_DCOMP_RECORD_HEADER))
        return STATUS_INVALID_PARAMETER;

    Capacity = min(Request->BufferBytes, 512u * 1024u);
    _SEH2_TRY
    {
        ProbeForWrite((PVOID)(ULONG_PTR)Request->Buffer, Capacity, sizeof(ULONG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Scratch = ExAllocatePoolWithTag(PagedPool, Capacity, DCOMP_TAG);
    if (Scratch == NULL)
        return STATUS_NO_MEMORY;

    InitializeListHead(&FreedDetached);
    InitializeListHead(&FreedSurfaces);

    DCompLock();
    Connection = DCompFindConnectionLocked(SessionId);
    if (Connection == NULL || Connection->Owner != Process)
    {
        Connection = NULL;
        Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        PLIST_ENTRY Entry;
        ULONGLONG PreviewSeq = Connection->NextBatchSeq;

        ++Connection->References;
        SnapshotGen = Connection->Generation;

        for (Entry = Connection->Batches.Flink; Entry != &Connection->Batches; Entry = Entry->Flink)
        {
            DCOMP_BATCH *Batch = CONTAINING_RECORD(Entry, DCOMP_BATCH, ConnectionEntry);
            ULONG PayloadBytes = Batch->Type == DCompBatchCommands ? Batch->ByteCount : 0;
            ULONG RecordBytes = sizeof(DWM_DCOMP_RECORD_HEADER) + PayloadBytes;
            DWM_DCOMP_RECORD_HEADER Header;

            if (RecordBytes > Capacity - Written)
            {
                if (Written == 0)
                {
                    Request->BytesWritten = RecordBytes;
                    Status = STATUS_BUFFER_TOO_SMALL;
                }
                else
                {
                    HasMore = 1;
                }
                break;
            }

            ++PulledBatches;
            LastSeq = ++PreviewSeq;
            Header.Type = Batch->Type == DCompBatchOpen ? DWM_DCOMP_RECORD_BATCH_OPEN :
                          Batch->Type == DCompBatchClose ? DWM_DCOMP_RECORD_BATCH_CLOSE :
                          DWM_DCOMP_RECORD_BATCH_COMMANDS;
            Header.ByteCount = PayloadBytes;
            Header.ChannelId = Batch->ChannelId;
            Header.CommitId = Batch->CommitId;
            Header.Sequence = LastSeq;
            RtlCopyMemory(Scratch + Written, &Header, sizeof(Header));
            Written += sizeof(Header);
            if (PayloadBytes != 0)
            {
                RtlCopyMemory(Scratch + Written, Batch->Commands, PayloadBytes);
                Written += PayloadBytes;
            }
        }

        if (NT_SUCCESS(Status))
        {
            for (Entry = g_DCompSurfaces.Flink; Entry != &g_DCompSurfaces; Entry = Entry->Flink)
            {
                DCOMP_SURFACE *Surface = CONTAINING_RECORD(Entry, DCOMP_SURFACE, GlobalEntry);
                ULONG RecordBytes = sizeof(DWM_DCOMP_RECORD_HEADER) + sizeof(DWM_DCOMP_SURFACE_UPDATE_RECORD);

                if (Surface->SessionId == SessionId && Surface->PendingUpdate)
                {
                    DWM_DCOMP_RECORD_HEADER Header;
                    DWM_DCOMP_SURFACE_UPDATE_RECORD Rec;

                    if (RecordBytes > Capacity - Written)
                    {
                        HasMore = 1;
                        break;
                    }
                    ++PulledSurfaces;
                    RtlZeroMemory(&Header, sizeof(Header));
                    Header.Type = DWM_DCOMP_RECORD_SURFACE_UPDATE;
                    Header.ByteCount = sizeof(Rec);
                    Rec.SurfaceToken = Surface->Token;
                    Rec.AdapterLuid = Surface->AdapterLuid;
                    Rec.GlobalShare = Surface->GlobalShare;
                    Rec.Generation = Surface->Generation;
                    Rec.UpdateId = Surface->PublishedUpdateId;
                    Rec.Width = Surface->Width;
                    Rec.Height = Surface->Height;
                    Rec.Format = Surface->Format;
                    Rec.Flags = Surface->Flags;
                    Rec.SourceWidth = Surface->SourceWidth;
                    Rec.SourceHeight = Surface->SourceHeight;
                    RtlCopyMemory(Scratch + Written, &Header, sizeof(Header));
                    Written += sizeof(Header);
                    RtlCopyMemory(Scratch + Written, &Rec, sizeof(Rec));
                    Written += sizeof(Rec);
                }
            }
        }

        if (NT_SUCCESS(Status))
        {
            for (Entry = Connection->DetachedTargets.Flink; Entry != &Connection->DetachedTargets; Entry = Entry->Flink)
            {
                ULONG RecordBytes = sizeof(DWM_DCOMP_RECORD_HEADER) + sizeof(DWM_DCOMP_TARGET_DETACHED_RECORD);
                DCOMP_DETACHED_EVENT *Ev = CONTAINING_RECORD(Entry, DCOMP_DETACHED_EVENT, Entry);
                DWM_DCOMP_RECORD_HEADER Header;
                DWM_DCOMP_TARGET_DETACHED_RECORD Rec;

                if (RecordBytes > Capacity - Written)
                {
                    HasMore = 1;
                    break;
                }
                ++PulledDetached;
                RtlZeroMemory(&Header, sizeof(Header));
                Header.Type = DWM_DCOMP_RECORD_TARGET_DETACHED;
                Header.ByteCount = sizeof(Rec);
                Rec.Window = Ev->Window;
                Rec.BindingId = Ev->BindingId;
                Rec.Topmost = Ev->Topmost;
                RtlCopyMemory(Scratch + Written, &Header, sizeof(Header));
                Written += sizeof(Header);
                RtlCopyMemory(Scratch + Written, &Rec, sizeof(Rec));
                Written += sizeof(Rec);
            }
        }
    }
    DCompUnlock();

    if (NT_SUCCESS(Status) && Written != 0)
    {
        _SEH2_TRY
        {
            ProbeForWrite((PVOID)(ULONG_PTR)Request->Buffer, Written, sizeof(ULONG));
            RtlCopyMemory((PVOID)(ULONG_PTR)Request->Buffer, Scratch, Written);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    if (NT_SUCCESS(Status) && Connection != NULL &&
        (PulledBatches != 0 || PulledSurfaces != 0 || PulledDetached != 0))
    {
        ULONG i;

        DCompLock();
        if (Connection->Owner != Process || Connection->Generation != SnapshotGen)
        {
            Status = STATUS_ACCESS_DENIED;
        }
        else
        {
            for (i = 0; i < PulledBatches; ++i)
            {
                DCOMP_BATCH *Batch;

                ASSERT(!IsListEmpty(&Connection->Batches));
                Batch = CONTAINING_RECORD(RemoveHeadList(&Connection->Batches), DCOMP_BATCH, ConnectionEntry);
                ASSERT(Batch->Connection == NULL && Batch->Next == NULL);
                Batch->Connection = Connection;
                Batch->Generation = Connection->Generation;
                Batch->BatchSeq = ++Connection->NextBatchSeq;
                ++Connection->References;
                InsertTailList(&Connection->InFlightBatches, &Batch->ConnectionEntry);
            }
            ASSERT(PulledBatches == 0 || Connection->NextBatchSeq == LastSeq);

            if (PulledSurfaces != 0)
            {
                ULONG Offset = 0;

                while (Offset + sizeof(DWM_DCOMP_RECORD_HEADER) <= Written)
                {
                    const DWM_DCOMP_RECORD_HEADER *Hdr = (const DWM_DCOMP_RECORD_HEADER *)(Scratch + Offset);

                    if (Hdr->ByteCount > Written - Offset - sizeof(*Hdr))
                        break;
                    if (Hdr->Type == DWM_DCOMP_RECORD_SURFACE_UPDATE &&
                        Hdr->ByteCount >= sizeof(DWM_DCOMP_SURFACE_UPDATE_RECORD))
                    {
                        const DWM_DCOMP_SURFACE_UPDATE_RECORD *Rec =
                            (const DWM_DCOMP_SURFACE_UPDATE_RECORD *)(Scratch + Offset + sizeof(*Hdr));
                        DCOMP_SURFACE *Surface = DCompFindSurfaceLocked(Rec->SurfaceToken, SessionId);

                        if (Surface != NULL)
                        {
                            PLIST_ENTRY PubEntry;
                            BOOLEAN SnapDestroyed = (Rec->Flags & DWM_DCOMP_SURFACE_DESTROYED) != 0;

                            for (PubEntry = Surface->Publications.Flink;
                                 PubEntry != &Surface->Publications;
                                 PubEntry = PubEntry->Flink)
                            {
                                DCOMP_SURFACE_PUB *Pub = CONTAINING_RECORD(PubEntry, DCOMP_SURFACE_PUB, Entry);
                                if (Pub->UpdateId <= Rec->UpdateId)
                                    Pub->Delivered = TRUE;
                            }
                            if (Surface->PublishedUpdateId == Rec->UpdateId &&
                                Surface->Destroyed == SnapDestroyed)
                            {
                                Surface->PendingUpdate = FALSE;
                            }
                            if (!Surface->PendingUpdate && Surface->Destroyed &&
                                !Surface->InProcessList && IsListEmpty(&Surface->Publications))
                            {
                                RemoveEntryList(&Surface->GlobalEntry);
                                InsertTailList(&FreedSurfaces, &Surface->GlobalEntry);
                            }
                        }
                    }
                    Offset += sizeof(*Hdr) + Hdr->ByteCount;
                }
            }

            for (i = 0; i < PulledDetached; ++i)
            {
                DCOMP_DETACHED_EVENT *Ev;

                ASSERT(!IsListEmpty(&Connection->DetachedTargets));
                Ev = CONTAINING_RECORD(RemoveHeadList(&Connection->DetachedTargets), DCOMP_DETACHED_EVENT, Entry);
                InsertTailList(&FreedDetached, &Ev->Entry);
            }

            if (!HasMore)
            {
                if (!IsListEmpty(&Connection->Batches) || !IsListEmpty(&Connection->DetachedTargets))
                {
                    HasMore = 1;
                }
                else
                {
                    PLIST_ENTRY Entry;
                    for (Entry = g_DCompSurfaces.Flink; Entry != &g_DCompSurfaces; Entry = Entry->Flink)
                    {
                        DCOMP_SURFACE *Surface = CONTAINING_RECORD(Entry, DCOMP_SURFACE, GlobalEntry);
                        if (Surface->SessionId == SessionId && Surface->PendingUpdate)
                        {
                            HasMore = 1;
                            break;
                        }
                    }
                }
            }
        }
        DCompUnlock();
    }

    DCompFreeDetachedEvents(&FreedDetached);
    DCompFreeSurfaces(&FreedSurfaces);
    if (Connection != NULL)
        DCompDereferenceConnection(Connection);
    ExFreePoolWithTag(Scratch, DCOMP_TAG);

    if (NT_SUCCESS(Status) && Written != 0)
        W32kFullCallbacks.CompositionContentTaken();
    if (NT_SUCCESS(Status))
    {
        Request->BytesWritten = Written;
        Request->BatchSeq = LastSeq;
        Request->HasMore = HasMore;
    }
    return Status;
}

static NTSTATUS
DCompOpCompleteBatches(DWM_DCOMP_EXCHANGE *Request)
{
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG SessionId = PsGetProcessSessionId(Process);
    DCOMP_CONNECTION *Connection = NULL;
    LIST_ENTRY Completed;
    NTSTATUS Status = STATUS_SUCCESS;

    InitializeListHead(&Completed);

    DCompLock();
    Connection = DCompFindConnectionLocked(SessionId);
    if (Connection == NULL || Connection->Owner != Process)
    {
        Status = STATUS_ACCESS_DENIED;
        Connection = NULL;
    }
    else
    {
        PLIST_ENTRY Entry = Connection->InFlightBatches.Flink;
        ++Connection->References;
        while (Entry != &Connection->InFlightBatches)
        {
            PLIST_ENTRY Next = Entry->Flink;
            DCOMP_BATCH *Batch = CONTAINING_RECORD(Entry, DCOMP_BATCH, ConnectionEntry);
            if (Request->BatchSeq == 0 || Batch->BatchSeq <= Request->BatchSeq)
            {
                RemoveEntryList(Entry);
                InitializeListHead(&Batch->ConnectionEntry);
                InsertTailList(&Completed, &Batch->ConnectionEntry);
            }
            Entry = Next;
        }
    }
    DCompUnlock();

    while (!IsListEmpty(&Completed))
    {
        DCOMP_BATCH *Batch = CONTAINING_RECORD(RemoveHeadList(&Completed), DCOMP_BATCH, ConnectionEntry);
        InitializeListHead(&Batch->ConnectionEntry);
        Batch->Interface.Vtbl->ReturnToApplication(&Batch->Interface, FALSE);
    }
    if (Connection != NULL)
    {
        DCompReapReturnedBatches(Connection);
        DCompDereferenceConnection(Connection);
    }
    return Status;
}

static NTSTATUS
DCompOpSetInputRegions(DWM_DCOMP_EXCHANGE *Request)
{
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG SessionId = PsGetProcessSessionId(Process);
    ULONG Count = Request->BufferBytes / sizeof(DWM_DCOMP_INPUT_REGION), Index;
    const DWM_DCOMP_INPUT_REGION *Regions = (PVOID)(ULONG_PTR)Request->Buffer;
    DCOMP_CONNECTION *Connection;
    DCOMP_INPUT_TABLE *Table = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    if (Count > DWM_DCOMP_INPUT_MAX_REGIONS || Request->BufferBytes % sizeof(DWM_DCOMP_INPUT_REGION) != 0)
        return STATUS_INVALID_PARAMETER;

    DCompLock();
    Connection = DCompFindConnectionLocked(SessionId);
    if (Connection == NULL || Connection->Owner != Process)
        Status = STATUS_ACCESS_DENIED;
    DCompUnlock();
    if (!NT_SUCCESS(Status))
        return Status;

    if (Count != 0)
    {
        Table = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DCOMP_INPUT_TABLE, Items[Count]), DCOMP_TAG);
        if (Table == NULL)
            return STATUS_NO_MEMORY;
        Table->SessionId = SessionId;
        Table->Count = Count;
        for (Index = 0; Index < Count; ++Index)
            Table->Items[Index].Sink = NULL;

        _SEH2_TRY
        {
            ProbeForRead(Regions, Request->BufferBytes, sizeof(ULONG));
            for (Index = 0; Index < Count; ++Index)
                Table->Items[Index].Region = Regions[Index];
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; ++Index)
        {
            if (Table->Items[Index].Region.PointCount > DWM_DCOMP_INPUT_MAX_POINTS)
                Status = STATUS_INVALID_PARAMETER;
        }
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Table, DCOMP_TAG);
            return Status;
        }

        DCompLockInput();
        for (Index = 0; Index < Count; ++Index)
        {
            for (Entry = g_DCompInputSinks.Flink; Entry != &g_DCompInputSinks; Entry = Entry->Flink)
            {
                DCOMP_INPUT_SINK *Sink = CONTAINING_RECORD(Entry, DCOMP_INPUT_SINK, Entry);

                if (Sink->Identifier == Table->Items[Index].Region.Sink)
                {
                    ObReferenceObject(Sink->Object);
                    Table->Items[Index].Sink = Sink->Object;
                    break;
                }
            }
        }
        DCompUnlockInput();
    }
    DCompReplaceInputTable(SessionId, Table);
    return STATUS_SUCCESS;
}

/* A point on a left or a top edge is inside, one on a right or a bottom edge is not */
static BOOLEAN
DCompInputRegionContains(const DWM_DCOMP_INPUT_REGION *Region, LONGLONG X, LONGLONG Y)
{
    ULONG Index;

    if (Region->PointCount < 3)
        return FALSE;
    for (Index = 0; Index < Region->PointCount; ++Index)
    {
        const POINTL *A = &Region->Points[Index];
        const POINTL *B = &Region->Points[(Index + 1) % Region->PointCount];
        LONGLONG Dx = (LONGLONG)B->x - A->x, Dy = (LONGLONG)B->y - A->y;
        LONGLONG Side = Dx * (Y - A->y) - Dy * (X - A->x);

        if (Side < 0 || (Side == 0 && !(Dy < 0 || (Dy == 0 && Dx > 0))))
            return FALSE;
    }
    return TRUE;
}

BOOLEAN
NTAPI
W32kDCompositionHasInputRegions(VOID)
{
    return !IsListEmpty(&g_DCompInputTables);
}

/* The sink of the topmost visual at a point of the client area; a visual without a sink hides the ones below */
BOOLEAN
NTAPI
W32kDCompositionInputSinkLuidFromPoint(
    _In_ HWND Window,
    _In_ BOOLEAN Topmost,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ PLUID Luid)
{
    ULONG SessionId = PsGetCurrentProcessSessionId(), Index;
    BOOLEAN Found = FALSE;
    BOOLEAN HasSink = FALSE;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    RtlZeroMemory(Luid, sizeof(*Luid));
    DCompLockInput();
    for (Entry = g_DCompInputTables.Flink; Entry != &g_DCompInputTables && !Found; Entry = Entry->Flink)
    {
        const DCOMP_INPUT_TABLE *Table = CONTAINING_RECORD(Entry, DCOMP_INPUT_TABLE, Entry);

        if (Table->SessionId != SessionId)
            continue;
        for (Index = 0; Index < Table->Count && !Found; ++Index)
        {
            const DWM_DCOMP_INPUT_REGION *Region = &Table->Items[Index].Region;

            if (Region->Window != (ULONG_PTR)Window || (Region->Topmost != 0) != Topmost ||
                !DCompInputRegionContains(Region, (LONGLONG)X * DWM_DCOMP_INPUT_SCALE, (LONGLONG)Y * DWM_DCOMP_INPUT_SCALE))
            {
                continue;
            }
            Found = TRUE;
            if (Table->Items[Index].Sink != NULL)
            {
                W32kInputSinkLuid(Table->Items[Index].Sink, Luid);
                HasSink = TRUE;
            }
        }
    }
    DCompUnlockInput();
    return HasSink;
}

/* Finds the topmost visual at a point of the client area. It may be one without a sink, that hides others from input. */
BOOLEAN
NTAPI
W32kDCompositionInputFromPoint(
    _In_ HWND Window,
    _In_ BOOLEAN Topmost,
    _In_ LONG X,
    _In_ LONG Y,
    _Out_ HWND *SinkWindow,
    _Out_writes_(16) ULONG *Transform)
{
    ULONG SessionId = PsGetCurrentProcessSessionId(), Index;
    BOOLEAN Found = FALSE;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    *SinkWindow = NULL;
    DCompLockInput();
    for (Entry = g_DCompInputTables.Flink; Entry != &g_DCompInputTables && !Found; Entry = Entry->Flink)
    {
        const DCOMP_INPUT_TABLE *Table = CONTAINING_RECORD(Entry, DCOMP_INPUT_TABLE, Entry);

        if (Table->SessionId != SessionId)
            continue;
        for (Index = 0; Index < Table->Count && !Found; ++Index)
        {
            const DWM_DCOMP_INPUT_REGION *Region = &Table->Items[Index].Region;

            if (Region->Window != (ULONG_PTR)Window || (Region->Topmost != 0) != Topmost ||
                !DCompInputRegionContains(Region, (LONGLONG)X * DWM_DCOMP_INPUT_SCALE, (LONGLONG)Y * DWM_DCOMP_INPUT_SCALE))
            {
                continue;
            }
            Found = TRUE;
            if (Table->Items[Index].Sink != NULL)
                *SinkWindow = W32kInputSinkMouseWindow(Table->Items[Index].Sink);
            RtlCopyMemory(Transform, Region->Transform, sizeof(Region->Transform));
        }
    }
    DCompUnlockInput();
    return Found;
}

NTSTATUS
NTAPI
W32kDCompositionCall(_In_ PVOID pUser)
{
    DWM_DCOMP_EXCHANGE Request;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (pUser == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        ProbeForWrite(pUser, sizeof(Request), sizeof(ULONG));
        Request = *(PDWM_DCOMP_EXCHANGE)pUser;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Request.Op < DWM_DCOMP_OP_WAIT_CHANNEL || Request.Op > DWM_DCOMP_OP_SET_INPUT_REGIONS)
        return STATUS_INVALID_PARAMETER;

    W32kEnterUserExclusive();
    switch (Request.Op)
    {
        case DWM_DCOMP_OP_WAIT_CHANNEL:
            Status = DCompOpWaitChannel(&Request);
            break;
        case DWM_DCOMP_OP_BIND_TARGET:
            Status = DCompOpBindTarget(&Request);
            break;
        case DWM_DCOMP_OP_UNBIND_TARGET:
            Status = DCompOpUnbindTarget(&Request);
            break;
        case DWM_DCOMP_OP_SURFACE_CREATE:
            Status = DCompOpSurfaceCreate(&Request);
            break;
        case DWM_DCOMP_OP_SURFACE_OPEN:
            Status = DCompOpSurfaceOpen(&Request);
            break;
        case DWM_DCOMP_OP_SURFACE_DESTROY:
            Status = DCompOpSurfaceDestroy(&Request);
            break;
        case DWM_DCOMP_OP_SURFACE_PUBLISH:
            Status = DCompOpSurfacePublish(&Request);
            break;
        case DWM_DCOMP_OP_SURFACE_RELEASE:
            Status = DCompOpSurfaceRelease(&Request);
            break;
        case DWM_DCOMP_OP_PULL_BATCHES:
            Status = DCompOpPullBatches(&Request);
            break;
        case DWM_DCOMP_OP_COMPLETE_BATCHES:
            Status = DCompOpCompleteBatches(&Request);
            break;
        case DWM_DCOMP_OP_SET_INPUT_REGIONS:
            Status = DCompOpSetInputRegions(&Request);
            break;
        default:
            ASSERT(FALSE);
            Status = STATUS_INVALID_PARAMETER;
            break;
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(pUser, sizeof(Request), sizeof(ULONG));
        *(PDWM_DCOMP_EXCHANGE)pUser = Request;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (NT_SUCCESS(Status))
            Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* FIXME: the second argument is taken as the commit to wait for, 0 meaning the last one published; its meaning is not measured */
NTSTATUS
NTAPI
NtDCompositionWaitForChannel(
    _In_ UINT Identifier,
    _In_ UINT CommitId)
{
    DWM_DCOMP_EXCHANGE Request;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Op = DWM_DCOMP_OP_WAIT_CHANNEL;
    Request.ChannelId = Identifier;
    Request.CommitId = CommitId;
    W32kEnterUserExclusive();
    Status = DCompOpWaitChannel(&Request);
    W32kLeaveUser();
    return Status;
}

/* FIXME: the second argument is not measured and is ignored; every resource the channel names is released at its next commit */
NTSTATUS
NTAPI
NtDCompositionReleaseAllResources(
    _In_ UINT Identifier,
    _In_ ULONG_PTR Argument)
{
    DCOMP_RESOURCE_ENTRY *Entry;
    DCOMP_CHANNEL *Channel;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Argument);

    Channel = DCompReferenceChannel(Identifier);
    if (Channel == NULL)
        return W32kGetCurrentProcess() != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&Channel->ResourceLock);
    while (NT_SUCCESS(Status) &&
           (Entry = (DCOMP_RESOURCE_ENTRY *)RtlEnumerateGenericTableAvl(&Channel->ResourceTable, TRUE)) != NULL)
    {
        Status = DCompReleaseResource(Channel, Entry->Identifier);
        ASSERT(NT_SUCCESS(Status));
    }
    ASSERT(RtlNumberGenericTableElementsAvl(&Channel->ResourceTable) == 0);
    ExReleasePushLockExclusive(&Channel->ResourceLock);
    KeLeaveCriticalRegion();
    DCompDereferenceChannel(Channel);
    return Status;
}

/* FIXME: the third argument is not measured and is ignored; the event is set each time a commit of the channel comes back */
NTSTATUS
NTAPI
NtDCompositionSetChannelCommitCompletionEvent(
    _In_ UINT Identifier,
    _In_opt_ HANDLE EventHandle,
    _In_ ULONG_PTR Argument)
{
    DCOMP_CHANNEL *Channel;
    PKEVENT Previous;
    PKEVENT Event = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Argument);

    if (EventHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(EventHandle, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode,
                                           (PVOID *)&Event, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Channel = DCompReferenceChannel(Identifier);
    if (Channel == NULL)
    {
        if (Event != NULL)
            ObDereferenceObject(Event);
        return W32kGetCurrentProcess() != NULL ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL;
    }
    DCompLock();
    Previous = Channel->CommitCompletionEvent;
    Channel->CommitCompletionEvent = Event;
    DCompUnlock();
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    DCompDereferenceChannel(Channel);
    return STATUS_SUCCESS;
}
