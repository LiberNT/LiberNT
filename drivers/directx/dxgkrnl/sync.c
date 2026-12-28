/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU synchronisation objects (fences, semaphores)
 * COPYRIGHT:   Copyright 2024-2026 LiberNT WDDM Team
 *
 * Implements D3DKMT sync object lifecycle.  For the current display-only
 * DOD path, sync objects track CPU-side fences using KEVENT and an atomic
 * fence counter.  Full GPU-fence integration requires dxgmms1 scheduler.
 */

#include "dxgkrnl_private.h"
#include "presenttrace.h"
#include "pnp.h"
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>

#define DXGK_CPU_SIGNAL_ALLOW_FENCE_REWIND 0x00000004UL

typedef struct _DXGKRNL_CPU_WAIT_REQUEST
{
    DXGK_SYNC_WAIT_CORE_REQUEST CoreRequest;
    WORK_QUEUE_ITEM CleanupWorkItem;
    volatile LONG ReferenceCount;
    volatile LONG CleanupQueued;
    KEVENT SynchronousEvent;
    PKEVENT CompletionEvent;
    BOOLEAN EventObjectReferenced;
    PDXGKRNL_DEVICE Device;
    ULONG ObjectCount;
    PDXGKRNL_SYNC_OBJECT Objects[D3DDDI_MAX_OBJECT_WAITED_ON];
    DXGK_SYNC_WAIT_CORE_TARGET Targets[D3DDDI_MAX_OBJECT_WAITED_ON];
} DXGKRNL_CPU_WAIT_REQUEST, *PDXGKRNL_CPU_WAIT_REQUEST;

typedef struct _DXGKRNL_SYNC_PUBLISH_ADMISSION
{
    PDXGKRNL_DEVICE Device;
    PDXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    PDXGKRNL_SYNC_OBJECT *Objects;
    CONST UINT64 *FenceValues;
    ULONG ObjectCount;
    BOOLEAN AllowFenceRewind;
    BOOLEAN PublicCpuSignal;
} DXGKRNL_SYNC_PUBLISH_ADMISSION, *PDXGKRNL_SYNC_PUBLISH_ADMISSION;

FORCEINLINE BOOLEAN
DxgkpIsListEntryLinked(
    _In_ PLIST_ENTRY Entry)
{
    return (Entry->Flink != Entry);
}

static BOOLEAN DxgkpReferenceSyncObject(_In_ PVOID Object);
static NTSTATUS DxgkpSyncObjectPublishRetiredFence(_In_ PDXGKRNL_SYNC_OBJECT SyncObj, _In_ UINT64 FenceValue);
static PDXGKRNL_SYNC_OBJECT DxgkpSyncResolveShared(_In_ PDXGKRNL_SYNC_OBJECT SyncObj);
static VOID DxgkpSyncUnlinkView(_Inout_ PDXGKRNL_SYNC_OBJECT View);
static VOID DxgkpSyncDestroyPeriodicNotification(_Inout_ PDXGKRNL_SYNC_OBJECT SyncObj);
static NTSTATUS DxgkpSyncMapViewPage(_Inout_ PDXGKRNL_SYNC_OBJECT View, _In_ PDXGKRNL_SYNC_OBJECT Backing);
static NTSTATUS DxgkpSyncCreateView(_In_ PDXGKRNL_SYNC_OBJECT Backing, _In_ PDXGKRNL_DEVICE Device, _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags, _In_ BOOLEAN Home, _Out_ D3DKMT_HANDLE *ViewHandle, _Out_opt_ PVOID *CpuVa, _Out_opt_ D3DGPU_VIRTUAL_ADDRESS *GpuVa);

/* ========================================================================
 * Sharing and periodic registries
 *
 * A shareable sync object is published in one global namespace keyed by its
 * share handle; an opener resolves that handle and creates an alias bound to
 * the same authoritative object.  WDDM 2.2 periodic monitored fences use a
 * separate DISPATCH-safe registry keyed by the stable KMD NotificationID.
 * ====================================================================== */

static LONG DxgkSyncShareInitialized = 0;
static FAST_MUTEX DxgkSyncShareLock;
static KSPIN_LOCK DxgkSyncPeriodicLock;
static LIST_ENTRY DxgkSyncShareListHead;
static LIST_ENTRY DxgkSyncPeriodicListHead;
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
static KSPIN_LOCK DxgkSyncMonitoredLock;
static LIST_ENTRY DxgkSyncMonitoredListHead;
static volatile LONG DxgkSyncMonitoredInterruptSequence;
#endif
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
static KSPIN_LOCK DxgkSyncKmdCpuEventLock;
static LIST_ENTRY DxgkSyncKmdCpuEventListHead;
#endif
static KSPIN_LOCK DxgkSyncViewLock;
/* Taken before the GpuVaLock of a process record. */
static FAST_MUTEX DxgkSyncFenceStorageLock;
static POBJECT_TYPE DxgkSharedSyncObjectType;

static PDXGK_SYNC_WAIT_CORE_REGISTRY
DxgkpSyncHomeRegistry(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    ASSERT(SyncObj->Device != NULL || (SyncObj->CoreAdapter != NULL && SyncObj->CoreWaitRegistry != NULL));
    return SyncObj->Device != NULL ? &SyncObj->Device->SyncWaitRegistry : SyncObj->CoreWaitRegistry;
}

static PDXGKRNL_ADAPTER
DxgkpSyncAdapterOf(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    return SyncObj->Device != NULL ? SyncObj->Device->Adapter : SyncObj->CoreAdapter;
}

BOOLEAN
DxgkSyncObjectOnAdapter(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ASSERT(Adapter != NULL);
    if (SyncObj->Device != NULL)
        return SyncObj->Device->Adapter == Adapter;
    return SyncObj->CoreAdapter == Adapter && RtlEqualLuid(&SyncObj->CoreAdapterLuid, &Adapter->AdapterLuid);
}

/* An object of the paired BasicRender is opened on the display-only device's partner there. */
static VOID
DxgkpSyncSelectOpeningDevice(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _Inout_ PDXGKRNL_DEVICE *Device)
{
    PDXGKRNL_ADAPTER Render;
    PDXGKRNL_DEVICE Partner;
    BOOLEAN Paired;

    PAGED_CODE();
    if (DxgkSyncObjectOnAdapter(SyncObj, (*Device)->Adapter))
        return;
    Render = DxgkReferenceBasicRender(&(*Device)->Adapter->AdapterLuid);
    if (Render == NULL)
        return;
    Paired = DxgkSyncObjectOnAdapter(SyncObj, Render);
    DxgkDereferenceAdapter(Render);
    if (!Paired || !NT_SUCCESS(DxgkReferenceRenderPartner(*Device, TRUE, &Partner)))
        return;
    DxgkDereferenceDevice(*Device);
    *Device = Partner;
}

BOOLEAN
DxgkSyncObjectIsHomeDevice(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ PDXGKRNL_DEVICE Device)
{
    BOOLEAN Home;
    KIRQL OldIrql;

    ASSERT(Device != NULL);
    if (SyncObj->Device != NULL)
        return SyncObj->Device == Device;
    ASSERT(SyncObj->CoreAdapter != NULL);
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    Home = SyncObj->HomeView != NULL && SyncObj->HomeView->Device == Device;
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
    return Home;
}
static volatile LONG DxgkSyncNextShareHandle = 0;
static volatile LONG DxgkSyncNextPeriodicNotificationId = 0;
static CONST ULONG DxgkSyncShareHandleCookie = 0x4E595353; /* "SSYN" */

static VOID
DxgkpSyncShareInitialize(VOID)
{
    LONG State = InterlockedCompareExchange(&DxgkSyncShareInitialized, 1, 0);

    if (State == 0)
    {
        ExInitializeFastMutex(&DxgkSyncShareLock);
        KeInitializeSpinLock(&DxgkSyncPeriodicLock);
        KeInitializeSpinLock(&DxgkSyncViewLock);
        ExInitializeFastMutex(&DxgkSyncFenceStorageLock);
        InitializeListHead(&DxgkSyncShareListHead);
        InitializeListHead(&DxgkSyncPeriodicListHead);
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
        KeInitializeSpinLock(&DxgkSyncMonitoredLock);
        InitializeListHead(&DxgkSyncMonitoredListHead);
#endif
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
        KeInitializeSpinLock(&DxgkSyncKmdCpuEventLock);
        InitializeListHead(&DxgkSyncKmdCpuEventListHead);
#endif
        InterlockedExchange(&DxgkSyncShareInitialized, 2);
        return;
    }
    while (InterlockedCompareExchange(&DxgkSyncShareInitialized, 2, 2) != 2)
        YieldProcessor();
}

static D3DKMT_HANDLE
DxgkpSyncAllocateShareHandle(VOID)
{
    D3DKMT_HANDLE Handle;

    do
    {
        Handle = (D3DKMT_HANDLE)(((ULONG)InterlockedIncrement(&DxgkSyncNextShareHandle) << 8) ^ DxgkSyncShareHandleCookie);
    } while (Handle == 0);
    return Handle;
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
static BOOLEAN
DxgkpSyncMonitoredInterruptSupported(
    _In_opt_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter != NULL &&
           Adapter->MiniportContext != NULL &&
           !Adapter->MiniportContext->UseDodLayout &&
           DxgkMonitoredInterruptCoreSupported(
               REACTOS_WDDM_TARGET_LEVEL,
               DxgkCapsCoreInterfaceVersionToLevel(
                   Adapter->MiniportContext->InitData.s.Version),
               Adapter->NodeCount);
}

static NTSTATUS
DxgkpSyncRegisterMonitoredFence(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PDXGKRNL_ADAPTER Adapter;
    KIRQL OldIrql;

    if (SyncObj == NULL ||
        SyncObj->PublicType != D3DDDI_MONITORED_FENCE ||
        SyncObj->MonitoredValueKernelVa == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Adapter = DxgkpSyncAdapterOf(SyncObj);
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!DxgkpSyncMonitoredInterruptSupported(Adapter))
        return STATUS_SUCCESS;

    DxgkpSyncShareInitialize();
    KeAcquireSpinLock(&DxgkSyncMonitoredLock, &OldIrql);
    if (InterlockedCompareExchange(&SyncObj->Destroying, 0, 0) != 0)
    {
        KeReleaseSpinLock(&DxgkSyncMonitoredLock, OldIrql);
        return STATUS_DELETE_PENDING;
    }
    if (!DxgkpIsListEntryLinked(&SyncObj->SyncObjListEntry))
        InsertTailList(&DxgkSyncMonitoredListHead,
                       &SyncObj->SyncObjListEntry);
    KeReleaseSpinLock(&DxgkSyncMonitoredLock, OldIrql);
    return STATUS_SUCCESS;
}

static VOID
DxgkpSyncUnregisterMonitoredFence(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    BOOLEAN Removed = FALSE;
    KIRQL OldIrql;

    if (SyncObj == NULL ||
        InterlockedCompareExchange(
            &DxgkSyncShareInitialized, 2, 2) != 2)
    {
        return;
    }

    KeAcquireSpinLock(&DxgkSyncMonitoredLock, &OldIrql);
    if (DxgkpIsListEntryLinked(&SyncObj->SyncObjListEntry))
    {
        RemoveEntryList(&SyncObj->SyncObjListEntry);
        InitializeListHead(&SyncObj->SyncObjListEntry);
        Removed = TRUE;
    }
    KeReleaseSpinLock(&DxgkSyncMonitoredLock, OldIrql);

    if (Removed)
        ExWaitForRundownProtectionRelease(
            &SyncObj->MonitoredInterruptRundown);
}
#endif

/* Publishes a shareable object. The caller owns a live reference. */
static NTSTATUS
DxgkpSyncPublishShare(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    DxgkpSyncShareInitialize();
    ExAcquireFastMutex(&DxgkSyncShareLock);
    for (;;)
    {
        PLIST_ENTRY Entry;
        BOOLEAN Collision = FALSE;

        SyncObj->GlobalShareHandle = DxgkpSyncAllocateShareHandle();
        for (Entry = DxgkSyncShareListHead.Flink; Entry != &DxgkSyncShareListHead; Entry = Entry->Flink)
        {
            if (CONTAINING_RECORD(Entry, DXGKRNL_SYNC_OBJECT, GlobalShareListEntry)->GlobalShareHandle == SyncObj->GlobalShareHandle)
            {
                Collision = TRUE;
                break;
            }
        }
        if (!Collision)
            break;
    }
    SyncObj->Shareable = TRUE;
    InsertTailList(&DxgkSyncShareListHead, &SyncObj->GlobalShareListEntry);
    ExReleaseFastMutex(&DxgkSyncShareLock);
    return STATUS_SUCCESS;
}

static VOID
DxgkpSyncUnpublishShare(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    if (InterlockedCompareExchange(&DxgkSyncShareInitialized, 2, 2) != 2)
        return;
    ExAcquireFastMutex(&DxgkSyncShareLock);
    if (SyncObj->Shareable && DxgkpIsListEntryLinked(&SyncObj->GlobalShareListEntry))
    {
        RemoveEntryList(&SyncObj->GlobalShareListEntry);
        InitializeListHead(&SyncObj->GlobalShareListEntry);
    }
    SyncObj->Shareable = FALSE;
    SyncObj->GlobalShareHandle = 0;
    ExReleaseFastMutex(&DxgkSyncShareLock);
}

BOOLEAN
DxgkSyncHasPeriodicFences(VOID)
{
    /*
     * Native WDDM 2.2 periodic fences are advanced only by interrupt type 14.
     * Reporting them to the generic VSync worker would make that worker also
     * advance them and double-signal one physical notification.
     */
    return FALSE;
}

/*
 * The old software VSync surrogate is deliberately inert.  A KMD-created
 * periodic notification can fire at a requested pre-VSync offset and carries
 * its exact NotificationID; a generic CRTC_VSYNC pulse proves neither.
 */
VOID
DxgkSyncAdvancePeriodicFences(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(VidPnSourceId);
}

static BOOLEAN
DxgkpSyncPeriodicCallbacksSupported(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter == NULL ||
        Adapter->MiniportContext == NULL ||
        Adapter->MiniportContext->UseDodLayout ||
        REACTOS_WDDM_TARGET_LEVEL < DXGK_CAPS_CORE_LEVEL_WDDM_2_2 ||
        !DxgkCapsCoreInterfaceVersionAtLeast(
            Adapter->MiniportContext->InitData.s.Version,
            DXGK_CAPS_CORE_LEVEL_WDDM_2_2))
    {
        return FALSE;
    }
    return DXGK_CB_FULL(
               Adapter,
               DxgkDdiCreatePeriodicFrameNotification) != NULL &&
           DXGK_CB_FULL(
               Adapter,
               DxgkDdiDestroyPeriodicFrameNotification) != NULL;
}

/*
 * Reserve a globally unique nonzero ID before calling the KMD.  CREATING
 * entries participate in collision detection but are not resolvable by the
 * interrupt path, so callback failure cannot publish a half-created object.
 */
static NTSTATUS
DxgkpSyncReservePeriodicNotification(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    KIRQL OldIrql;
    PLIST_ENTRY Entry;

    DxgkpSyncShareInitialize();
    for (;;)
    {
        ULONG NotificationId;
        BOOLEAN Collision = FALSE;
        NTSTATUS Status;
        ULONG AdapterNotificationCount = 0;

        do
        {
            NotificationId =
                (ULONG)InterlockedIncrement(
                    &DxgkSyncNextPeriodicNotificationId);
        } while (NotificationId == 0);

        KeAcquireSpinLock(&DxgkSyncPeriodicLock, &OldIrql);
        if (DxgkpIsListEntryLinked(&SyncObj->PeriodicListEntry) ||
            InterlockedCompareExchange(
                &SyncObj->PeriodicNotification.State,
                DxgkPeriodicNotificationNone,
                DxgkPeriodicNotificationNone) !=
            DxgkPeriodicNotificationNone)
        {
            KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);
            return STATUS_INVALID_DEVICE_STATE;
        }
        for (Entry = DxgkSyncPeriodicListHead.Flink;
             Entry != &DxgkSyncPeriodicListHead;
             Entry = Entry->Flink)
        {
            PDXGKRNL_SYNC_OBJECT Candidate =
                CONTAINING_RECORD(
                    Entry,
                    DXGKRNL_SYNC_OBJECT,
                    PeriodicListEntry);

            if (Candidate->PeriodicNotification.NotificationId ==
                NotificationId)
            {
                Collision = TRUE;
            }
            if (Candidate->Device != NULL &&
                SyncObj->Device != NULL &&
                Candidate->Device->Adapter ==
                    SyncObj->Device->Adapter)
            {
                ++AdapterNotificationCount;
            }
        }
        if (AdapterNotificationCount >=
            DXGKRNL_PERIODIC_NOTIFICATION_CAPACITY)
        {
            KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        if (!Collision)
        {
            Status = DxgkPeriodicNotificationCoreBeginCreate(
                &SyncObj->PeriodicNotification,
                SyncObj->PeriodicVidPnTargetId,
                NotificationId);
            if (NT_SUCCESS(Status))
                InsertTailList(
                    &DxgkSyncPeriodicListHead,
                    &SyncObj->PeriodicListEntry);
            KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);
            return Status;
        }
        KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);
    }
}

static VOID
DxgkpSyncCancelPeriodicReservation(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&DxgkSyncPeriodicLock, &OldIrql);
    if (InterlockedCompareExchange(
            &SyncObj->PeriodicNotification.State,
            DxgkPeriodicNotificationCreating,
            DxgkPeriodicNotificationCreating) ==
        DxgkPeriodicNotificationCreating)
    {
        if (DxgkpIsListEntryLinked(&SyncObj->PeriodicListEntry))
        {
            RemoveEntryList(&SyncObj->PeriodicListEntry);
            InitializeListHead(&SyncObj->PeriodicListEntry);
        }
        (VOID)DxgkPeriodicNotificationCoreCancelCreate(
            &SyncObj->PeriodicNotification);
    }
    KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);
}

static NTSTATUS
DxgkpSyncCallDestroyPeriodicNotification(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ HANDLE NotificationHandle)
{
    DXGKARG_DESTROYPERIODICFRAMENOTIFICATION DestroyArgs;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    PAGED_CODE();
    if (Adapter == NULL ||
        Adapter->MiniportContext == NULL ||
        NotificationHandle == NULL ||
        DXGK_CB_FULL(
            Adapter,
            DxgkDdiDestroyPeriodicFrameNotification) == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;

    RtlZeroMemory(&DestroyArgs, sizeof(DestroyArgs));
    DestroyArgs.hNotification = NotificationHandle;
    DestroyArgs.hAdapter = Adapter->MiniportDeviceContext;
    Status =
        DXGK_CB_FULL(
            Adapter,
            DxgkDdiDestroyPeriodicFrameNotification)(&DestroyArgs);
    DxgkReleaseKmdCall(Adapter);
    return Status;
}

static VOID
DxgkpSyncDestroyPeriodicNotification(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PDXGKRNL_ADAPTER Adapter;
    PVOID NotificationHandle = NULL;
    KIRQL OldIrql;
    BOOLEAN Claimed;
    NTSTATUS Status;

    PAGED_CODE();
    if (SyncObj == NULL || !SyncObj->Periodic)
        return;

    KeAcquireSpinLock(&DxgkSyncPeriodicLock, &OldIrql);
    Claimed = DxgkPeriodicNotificationCoreClaimDestroy(
        &SyncObj->PeriodicNotification,
        &NotificationHandle);
    if (Claimed &&
        DxgkpIsListEntryLinked(&SyncObj->PeriodicListEntry))
    {
        RemoveEntryList(&SyncObj->PeriodicListEntry);
        InitializeListHead(&SyncObj->PeriodicListEntry);
    }
    KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);
    if (!Claimed)
        return;

    /*
     * An interrupt DPC that resolved the entry before removal owns this
     * rundown reference.  Drain it before telling the KMD to destroy the
     * notification or releasing the monitored page.
     */
    ExWaitForRundownProtectionRelease(
        &SyncObj->PeriodicNotificationRundown);
    Adapter =
        SyncObj->Device != NULL ? SyncObj->Device->Adapter : NULL;
    Status = DxgkpSyncCallDestroyPeriodicNotification(
        Adapter,
        (HANDLE)NotificationHandle);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_ERR(
            "DXGKRNL: periodic notification %lu destroy failed 0x%08lX\n",
            SyncObj->PeriodicNotification.NotificationId,
            Status);
    }
}

static NTSTATUS
DxgkpSyncCreatePeriodicNotification(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    DXGKARG_CREATEPERIODICFRAMENOTIFICATION CreateArgs;
    PDXGKRNL_ADAPTER Adapter;
    PVOID RollbackHandle = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    if (SyncObj == NULL ||
        !SyncObj->Periodic ||
        SyncObj->Device == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Adapter = SyncObj->Device->Adapter;
    /* Part of the create operation, so the caller sees this as the create's
     * status: Windows 11 answers a periodic fence the adapter cannot drive
     * with STATUS_INVALID_PARAMETER. */
    if (!DxgkpSyncPeriodicCallbacksSupported(Adapter))
        return STATUS_INVALID_PARAMETER;

    Status = DxgkpSyncReservePeriodicNotification(SyncObj);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&CreateArgs, sizeof(CreateArgs));
    CreateArgs.hAdapter = Adapter->MiniportDeviceContext;
    CreateArgs.VidPnTargetId = SyncObj->PeriodicVidPnTargetId;
    CreateArgs.Time = SyncObj->PeriodicTime;
    CreateArgs.NotificationID =
        SyncObj->PeriodicNotification.NotificationId;
    if (!DxgkAcquireKmdCall(Adapter))
    {
        DxgkpSyncCancelPeriodicReservation(SyncObj);
        return STATUS_DELETE_PENDING;
    }
    Status =
        DXGK_CB_FULL(
            Adapter,
            DxgkDdiCreatePeriodicFrameNotification)(&CreateArgs);
    DxgkReleaseKmdCall(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DxgkpSyncCancelPeriodicReservation(SyncObj);
        return Status;
    }
    if (CreateArgs.hNotification == NULL)
    {
        DxgkpSyncCancelPeriodicReservation(SyncObj);
        return STATUS_DRIVER_INTERNAL_ERROR;
    }

    /*
     * Complete and publish under the registry lock.  Device teardown can set
     * Destroying while the KMD callback runs; in that case claim the newly
     * created handle for immediate rollback without ever exposing it to an
     * interrupt lookup.
     */
    KeAcquireSpinLock(&DxgkSyncPeriodicLock, &OldIrql);
    Status = DxgkPeriodicNotificationCoreCompleteCreate(
        &SyncObj->PeriodicNotification,
        CreateArgs.hNotification);
    if (NT_SUCCESS(Status) &&
        (InterlockedCompareExchange(
             &SyncObj->Destroying, 0, 0) != 0 ||
         InterlockedCompareExchange(
             &SyncObj->Device->Destroying, 0, 0) != 0 ||
         InterlockedCompareExchange(
             &SyncObj->Device->ExecutionState, 0, 0) !=
             D3DKMT_DEVICEEXECUTION_ACTIVE))
    {
        if (DxgkPeriodicNotificationCoreClaimDestroy(
                &SyncObj->PeriodicNotification,
                &RollbackHandle))
        {
            if (DxgkpIsListEntryLinked(
                    &SyncObj->PeriodicListEntry))
            {
                RemoveEntryList(&SyncObj->PeriodicListEntry);
                InitializeListHead(
                    &SyncObj->PeriodicListEntry);
            }
        }
        Status = STATUS_DELETE_PENDING;
    }
    else if (!NT_SUCCESS(Status))
    {
        if (DxgkpIsListEntryLinked(&SyncObj->PeriodicListEntry))
        {
            RemoveEntryList(&SyncObj->PeriodicListEntry);
            InitializeListHead(&SyncObj->PeriodicListEntry);
        }
        (VOID)DxgkPeriodicNotificationCoreCancelCreate(
            &SyncObj->PeriodicNotification);
    }
    KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);

    if (!NT_SUCCESS(Status))
    {
        if (RollbackHandle == NULL)
            RollbackHandle = CreateArgs.hNotification;
        (VOID)DxgkpSyncCallDestroyPeriodicNotification(
            Adapter,
            (HANDLE)RollbackHandle);
    }
    return Status;
}

/*
 * Resolve one DXGK_INTERRUPT_PERIODIC_MONITORED_FENCE_SIGNALED payload.
 * The adapter DPC calls this after copying the ISR payload into stable
 * storage.  Registry lookup and fence publication are nonpaged and safe at
 * DISPATCH_LEVEL; destruction removes the entry and drains the rundown.
 */
_IRQL_requires_max_(DISPATCH_LEVEL)
NTSTATUS
DxgkSyncNotifyPeriodicFence(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID VidPnTargetId,
    _In_ UINT NotificationId)
{
    return DxgkSyncNotifyPeriodicFenceCount(
        Adapter,
        VidPnTargetId,
        NotificationId,
        1);
}

_IRQL_requires_max_(DISPATCH_LEVEL)
NTSTATUS
DxgkSyncNotifyPeriodicFenceCount(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID VidPnTargetId,
    _In_ UINT NotificationId,
    _In_ UINT64 NotificationCount)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_NOT_FOUND;

    if (Adapter == NULL ||
        NotificationId == 0 ||
        NotificationCount == 0)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(
            &DxgkSyncShareInitialized, 2, 2) != 2)
    {
        return STATUS_NOT_FOUND;
    }

    KeAcquireSpinLock(&DxgkSyncPeriodicLock, &OldIrql);
    for (Entry = DxgkSyncPeriodicListHead.Flink;
         Entry != &DxgkSyncPeriodicListHead;
         Entry = Entry->Flink)
    {
        PDXGKRNL_SYNC_OBJECT Candidate =
            CONTAINING_RECORD(
                Entry,
                DXGKRNL_SYNC_OBJECT,
                PeriodicListEntry);

        if (Candidate->PeriodicNotification.NotificationId !=
            NotificationId)
        {
            continue;
        }
        if (Candidate->Device == NULL ||
            Candidate->Device->Adapter != Adapter ||
            Candidate->PeriodicVidPnTargetId != VidPnTargetId)
        {
            Status = STATUS_INVALID_PARAMETER;
            break;
        }
        if (!DxgkPeriodicNotificationCoreMatches(
                &Candidate->PeriodicNotification,
                VidPnTargetId,
                NotificationId))
        {
            Status = STATUS_DEVICE_NOT_READY;
            break;
        }
        if (InterlockedCompareExchange(
                &Candidate->Destroying, 0, 0) != 0 ||
            !ExAcquireRundownProtection(
                &Candidate->PeriodicNotificationRundown))
        {
            Status = STATUS_DELETE_PENDING;
            break;
        }
        SyncObj = Candidate;
        Status = STATUS_SUCCESS;
        break;
    }
    KeReleaseSpinLock(&DxgkSyncPeriodicLock, OldIrql);

    if (SyncObj != NULL)
    {
        UINT64 CurrentValue;
        UINT64 Value;

        KeAcquireSpinLock(&SyncObj->PeriodicSignalLock, &OldIrql);
        CurrentValue =
            (UINT64)InterlockedCompareExchange64(
                &SyncObj->FenceValue, 0, 0);
        if (NotificationCount > (UINT64)-1 - CurrentValue)
        {
            Status = STATUS_INTEGER_OVERFLOW;
        }
        else
        {
            Value = CurrentValue + NotificationCount;
            Status =
                DxgkpSyncObjectPublishRetiredFence(
                    SyncObj,
                    Value);
        }
        KeReleaseSpinLock(
            &SyncObj->PeriodicSignalLock,
            OldIrql);
        ExReleaseRundownProtection(
            &SyncObj->PeriodicNotificationRundown);
    }
    return Status;
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
/*
 * Type 11 carries an engine identity, not a fence handle.  Evaluate every
 * authoritative regular monitored fence mapped to this physical adapter and
 * let the wait registry compare its observed GPU-written value with pending
 * waits.  A per-interrupt sequence permits dropping the registry lock before
 * publication without an allocation or a fixed-size snapshot.
 */
_IRQL_requires_max_(DISPATCH_LEVEL)
NTSTATUS
DxgkSyncNotifyMonitoredFence(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG NodeOrdinal,
    _In_ ULONG EngineOrdinal)
{
    ULONG Sequence;
    NTSTATUS OverallStatus = STATUS_NOT_FOUND;
    PDXGKRNL_SYNC_OBJECT Previous = NULL;

    if (!DxgkpSyncMonitoredInterruptSupported(Adapter) ||
        NodeOrdinal >= Adapter->NodeCount ||
        EngineOrdinal != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (InterlockedCompareExchange(&DxgkSyncShareInitialized, 2, 2) != 2)
        return STATUS_NOT_FOUND;
    Sequence =
        (ULONG)InterlockedIncrement(
            &DxgkSyncMonitoredInterruptSequence);
    if (Sequence == 0)
    {
        Sequence =
            (ULONG)InterlockedIncrement(
                &DxgkSyncMonitoredInterruptSequence);
    }

    for (;;)
    {
        PDXGKRNL_SYNC_OBJECT SyncObj = NULL;
        PLIST_ENTRY Entry;
        KIRQL OldIrql;

        KeAcquireSpinLock(&DxgkSyncMonitoredLock, &OldIrql);
        Entry = Previous != NULL && DxgkpIsListEntryLinked(&Previous->SyncObjListEntry)
                    ? Previous->SyncObjListEntry.Flink
                    : DxgkSyncMonitoredListHead.Flink;
        for (;
             Entry != &DxgkSyncMonitoredListHead;
             Entry = Entry->Flink)
        {
            PDXGKRNL_SYNC_OBJECT Candidate =
                CONTAINING_RECORD(
                    Entry,
                    DXGKRNL_SYNC_OBJECT,
                    SyncObjListEntry);

            if (Candidate->MonitoredInterruptSequence == Sequence ||
                !DxgkSyncObjectOnAdapter(Candidate, Adapter))
            {
                continue;
            }

            Candidate->MonitoredInterruptSequence = Sequence;
            /*
             * EngineAffinity is a physical-adapter mask.  This runtime
             * currently exposes physical adapter zero only; zero means all.
             */
            if (!DxgkMonitoredInterruptCoreAffinityMatches(
                    Candidate->MonitoredEngineAffinity,
                    0))
            {
                continue;
            }
            if (InterlockedCompareExchange(
                    &Candidate->Destroying, 0, 0) != 0 ||
                !ExAcquireRundownProtection(
                    &Candidate->MonitoredInterruptRundown))
            {
                continue;
            }
            SyncObj = Candidate;
            break;
        }
        KeReleaseSpinLock(&DxgkSyncMonitoredLock, OldIrql);

        if (Previous != NULL)
            ExReleaseRundownProtection(&Previous->MonitoredInterruptRundown);
        Previous = SyncObj;
        if (SyncObj == NULL)
            break;
        if (SyncObj->MonitoredValueKernelVa != NULL &&
            !SyncObj->Flags.NoSignal)
        {
            UINT64 ObservedValue;
            NTSTATUS Status;

            /* The interrupt orders the engine's fence write before this CPU
             * observation.  Pair that device-side ordering with an acquire
             * barrier before reading the shared nonpaged value. */
            KeMemoryBarrier();
            ObservedValue =
                (UINT64)InterlockedCompareExchange64(
                    (volatile LONG64 *)
                        SyncObj->MonitoredValueKernelVa,
                    0,
                    0);
            if (ObservedValue >
                (UINT64)InterlockedCompareExchange64(
                    &SyncObj->FenceValue, 0, 0))
            {
                Status =
                    DxgkpSyncObjectPublishRetiredFence(
                        SyncObj,
                        ObservedValue);
                if (NT_SUCCESS(Status))
                    OverallStatus = STATUS_SUCCESS;
                else if (OverallStatus == STATUS_NOT_FOUND)
                    OverallStatus = Status;
            }
        }
    }

    return OverallStatus;
}
#endif

static BOOLEAN
DxgkpReferenceSyncObject(
    _In_ PVOID Object)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = Object;

    if (SyncObj == NULL || InterlockedCompareExchange(&SyncObj->Destroying, 0, 0) != 0)
        return FALSE;
    InterlockedIncrement(&SyncObj->RefCount);
    if (InterlockedCompareExchange(&SyncObj->Destroying, 0, 0) != 0)
    {
        if (InterlockedDecrement(&SyncObj->RefCount) == 0)
            KeSetEvent(&SyncObj->CpuEvent, IO_NO_INCREMENT, FALSE);
        return FALSE;
    }
    return TRUE;
}

NTSTATUS
DxgkpReferenceSyncObjectView(
    _In_ D3DKMT_HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess,
    _Out_ PDXGKRNL_SYNC_OBJECT *OutSyncObj,
    _Out_opt_ PDXGKRNL_DEVICE *ViewDevice,
    _Out_opt_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS *ViewFlags)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PVOID Object;
    NTSTATUS Status;

    *OutSyncObj = NULL;
    Status = DxgkReferenceOwnedHandle(Handle, DxgkHandleTypeSynchronizationObject, OwnerProcess, DxgkpReferenceSyncObject, &Object);
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * An opened alias carries the device and access flags of the view the
     * caller holds but none of the fence state: the created object stays
     * authoritative.  Resolve to it and hand back a reference on that object,
     * so every state operation reads and writes one fence and one value page,
     * while the view's device and flags still gate the request.
     */
    SyncObj = Object;
    if (ViewDevice != NULL)
        *ViewDevice = SyncObj->Device;
    if (ViewFlags != NULL)
        *ViewFlags = SyncObj->Flags;
    if (SyncObj->BackingSyncObject != NULL)
    {
        PDXGKRNL_SYNC_OBJECT Backing = DxgkpSyncResolveShared(SyncObj);

        if (Backing == NULL || !DxgkpReferenceSyncObject(Backing))
        {
            DxgkpDereferenceSyncObject(SyncObj);
            return STATUS_DELETE_PENDING;
        }
        DxgkpDereferenceSyncObject(SyncObj);
        SyncObj = Backing;
    }
    *OutSyncObj = SyncObj;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpReferenceSyncObjectByHandle(
    _In_ D3DKMT_HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess,
    _Out_ PDXGKRNL_SYNC_OBJECT *OutSyncObj)
{
    return DxgkpReferenceSyncObjectView(Handle, OwnerProcess, OutSyncObj, NULL, NULL);
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
static VOID
DxgkpPublishKmdCpuEventCookie(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    KIRQL OldIrql;

    DxgkpSyncShareInitialize();
    KeAcquireSpinLock(&DxgkSyncKmdCpuEventLock, &OldIrql);
    if (!DxgkpIsListEntryLinked(&SyncObj->KmdCpuEventListEntry))
    {
        InsertTailList(&DxgkSyncKmdCpuEventListHead,
                       &SyncObj->KmdCpuEventListEntry);
    }
    KeReleaseSpinLock(&DxgkSyncKmdCpuEventLock, OldIrql);
}

static VOID
DxgkpUnpublishKmdCpuEventCookie(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    KIRQL OldIrql;

    if (InterlockedCompareExchange(
            &DxgkSyncShareInitialized, 2, 2) != 2)
    {
        return;
    }

    KeAcquireSpinLock(&DxgkSyncKmdCpuEventLock, &OldIrql);
    if (DxgkpIsListEntryLinked(&SyncObj->KmdCpuEventListEntry))
    {
        RemoveEntryList(&SyncObj->KmdCpuEventListEntry);
        InitializeListHead(&SyncObj->KmdCpuEventListEntry);
    }
    KeReleaseSpinLock(&DxgkSyncKmdCpuEventLock, OldIrql);
}

static PDXGKRNL_SYNC_OBJECT
DxgkpReferenceKmdCpuEventByCookie(
    _In_ HANDLE Cookie)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = NULL;
    PLIST_ENTRY Link;
    KIRQL OldIrql;

    if (Cookie == NULL ||
        InterlockedCompareExchange(
            &DxgkSyncShareInitialized, 2, 2) != 2)
    {
        return NULL;
    }

    KeAcquireSpinLock(&DxgkSyncKmdCpuEventLock, &OldIrql);
    for (Link = DxgkSyncKmdCpuEventListHead.Flink;
         Link != &DxgkSyncKmdCpuEventListHead;
         Link = Link->Flink)
    {
        PDXGKRNL_SYNC_OBJECT Candidate =
            CONTAINING_RECORD(Link,
                              DXGKRNL_SYNC_OBJECT,
                              KmdCpuEventListEntry);

        if ((HANDLE)Candidate == Cookie &&
            ExAcquireRundownProtection(&Candidate->KmdCpuEventRundown))
        {
            SyncObj = Candidate;
            break;
        }
    }
    KeReleaseSpinLock(&DxgkSyncKmdCpuEventLock, OldIrql);
    return SyncObj;
}

static NTSTATUS
DxgkpDestroyKmdCpuEvent(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PDXGKRNL_ADAPTER Adapter;
    PDXGKDDI_DESTROYCPUEVENT Callback;
    HANDLE KmdCpuEvent;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (SyncObj == NULL)
        return STATUS_SUCCESS;
    if (InterlockedCompareExchange(
            &SyncObj->KmdCpuEventCreated, 0, 1) != 1)
    {
        DxgkpUnpublishKmdCpuEventCookie(SyncObj);
        return STATUS_SUCCESS;
    }

    /*
     * A reverse DxgkCbSignalEvent already admitted against this object owns
     * rundown protection.  Drain it before telling KMD that the opaque event
     * is gone; after this point no new signal can pass the state recheck.
     */
    DxgkpUnpublishKmdCpuEventCookie(SyncObj);
    ExWaitForRundownProtectionRelease(&SyncObj->KmdCpuEventRundown);
    KmdCpuEvent = SyncObj->hKmdCpuEvent;
    SyncObj->hKmdCpuEvent = NULL;
    Adapter = SyncObj->Device != NULL ? SyncObj->Device->Adapter : NULL;
    if (Adapter == NULL || KmdCpuEvent == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    Callback = DXGK_CB_FULL(Adapter, DxgkDdiDestroyCpuEvent);
    if (Callback == NULL)
        return STATUS_INVALID_DEVICE_STATE;
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;

    _SEH2_TRY
    {
        Status = Callback(Adapter->MiniportDeviceContext, KmdCpuEvent);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    DxgkReleaseKmdCall(Adapter);
    return Status;
}

static NTSTATUS
DxgkpCreateKmdCpuEvent(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PDXGKRNL_ADAPTER Adapter;
    PDXGKDDI_CREATECPUEVENT CreateCallback;
    PDXGKDDI_DESTROYCPUEVENT DestroyCallback;
    DXGKARG_CREATECPUEVENT Args;
    NTSTATUS CleanupStatus;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (SyncObj == NULL || SyncObj->Device == NULL)
        return STATUS_INVALID_PARAMETER;
    if (SyncObj->PublicType != D3DDDI_CPU_NOTIFICATION ||
        !SyncObj->Flags.SignalByKmd ||
        SyncObj->Device->hMiniportDevice == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Adapter = SyncObj->Device->Adapter;
    if (Adapter == NULL ||
        Adapter->MiniportContext == NULL ||
        Adapter->MiniportContext->UseDodLayout ||
        !DxgkCapsCoreInterfaceVersionAtLeast(
            Adapter->MiniportContext->InitData.s.Version,
            DXGK_CAPS_CORE_LEVEL_WDDM_3_0))
    {
        return STATUS_NOT_SUPPORTED;
    }

    CreateCallback = DXGK_CB_FULL(Adapter, DxgkDdiCreateCpuEvent);
    DestroyCallback = DXGK_CB_FULL(Adapter, DxgkDdiDestroyCpuEvent);
    if (CreateCallback == NULL || DestroyCallback == NULL)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&Args, sizeof(Args));
    Args.hKmdDevice = SyncObj->Device->hMiniportDevice;
    /*
     * This is an opaque Dxgkrnl object cookie, not the public 32-bit KMT
     * handle.  KMD must return it unchanged in DxgkCbSignalEvent.
     */
    Args.hDxgCpuEvent = (HANDLE)SyncObj;

    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;
    DxgkpPublishKmdCpuEventCookie(SyncObj);

    _SEH2_TRY
    {
        Status = CreateCallback(Adapter->MiniportDeviceContext, &Args);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    DxgkReleaseKmdCall(Adapter);

    if (NT_SUCCESS(Status) && Args.hKmdCpuEvent == NULL)
        Status = STATUS_INVALID_DEVICE_STATE;

    /*
     * A failing KMD can still have published a partial opaque object.  Claim
     * it temporarily so the normal exact-once destroy path can roll it back.
     */
    if (Args.hKmdCpuEvent != NULL)
    {
        SyncObj->hKmdCpuEvent = Args.hKmdCpuEvent;
        InterlockedExchange(&SyncObj->KmdCpuEventCreated, 1);
    }

    if (!NT_SUCCESS(Status) && Args.hKmdCpuEvent != NULL)
    {
        CleanupStatus = DxgkpDestroyKmdCpuEvent(SyncObj);
        if (!NT_SUCCESS(CleanupStatus))
        {
            DXGKRNL_ERR("DxgkDdiDestroyCpuEvent rollback failed 0x%08lX after create status 0x%08lX\n",
                        CleanupStatus, Status);
        }
    }
    else if (!NT_SUCCESS(Status))
    {
        DxgkpUnpublishKmdCpuEventCookie(SyncObj);
    }

    return Status;
}

NTSTATUS
DxgkSyncObjectReferenceKmdCpuEvent(
    _In_ D3DKMT_HANDLE Handle,
    _In_ PEPROCESS OwnerProcess,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _Out_ PDXGKRNL_SYNC_OBJECT *OutSyncObject,
    _Out_ PHANDLE OutKmdCpuEvent)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    NTSTATUS Status;

    if (OwnerProcess == NULL ||
        OutSyncObject == NULL || OutKmdCpuEvent == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    *OutSyncObject = NULL;
    *OutKmdCpuEvent = NULL;

    Status = DxgkpReferenceSyncObjectByHandle(
                 Handle, OwnerProcess, &SyncObj);
    if (!NT_SUCCESS(Status))
        return Status;
    if (SyncObj->Device == NULL ||
        (Device != NULL && SyncObj->Device != Device) ||
        SyncObj->PublicType != D3DDDI_CPU_NOTIFICATION ||
        !SyncObj->Flags.SignalByKmd ||
        !ExAcquireRundownProtection(&SyncObj->KmdCpuEventRundown))
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_PARAMETER;
    }
    if (InterlockedCompareExchange(
            &SyncObj->KmdCpuEventCreated, 1, 1) != 1 ||
        SyncObj->hKmdCpuEvent == NULL)
    {
        ExReleaseRundownProtection(&SyncObj->KmdCpuEventRundown);
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_DELETE_PENDING;
    }

    *OutKmdCpuEvent = SyncObj->hKmdCpuEvent;
    *OutSyncObject = SyncObj;
    return STATUS_SUCCESS;
}

VOID
DxgkSyncObjectDereferenceKmdCpuEvent(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObject)
{
    if (SyncObject == NULL)
        return;
    ExReleaseRundownProtection(&SyncObject->KmdCpuEventRundown);
    DxgkpDereferenceSyncObject(SyncObject);
}

NTSTATUS
APIENTRY
DxgkCbSignalEvent(
    _In_ CONST DXGKARGCB_SIGNALEVENT *Args)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    NTSTATUS Status;

    if (Args == NULL || Args->hDxgkProcess != NULL ||
        Args->hEvent == NULL || Args->Flags != 1)
    {
        return STATUS_INVALID_PARAMETER;
    }

    /* Resolve the opaque cookie without dereferencing caller-controlled data.
     * The registry and rundown are DISPATCH-safe because the Windows 11 KMD
     * CPU-event contract permits this reverse callback through DISPATCH_LEVEL. */
    SyncObj = DxgkpReferenceKmdCpuEventByCookie(Args->hEvent);
    if (SyncObj == NULL)
        return STATUS_INVALID_HANDLE;

    if (InterlockedCompareExchange(
            &SyncObj->KmdCpuEventCreated, 1, 1) != 1 ||
        SyncObj->PublicType != D3DDDI_CPU_NOTIFICATION ||
        !SyncObj->Flags.SignalByKmd ||
        SyncObj->CpuNotificationEvent == NULL)
    {
        Status = STATUS_DELETE_PENDING;
    }
    else
    {
        KeSetEvent(SyncObj->CpuNotificationEvent, IO_NO_INCREMENT, FALSE);
        KeSetEvent(&SyncObj->CpuEvent, IO_NO_INCREMENT, FALSE);
        Status = STATUS_SUCCESS;
    }

    ExReleaseRundownProtection(&SyncObj->KmdCpuEventRundown);
    return Status;
}
#endif

static VOID
DxgkpFenceStorageFreePage(
    _In_ PDXGKRNL_FENCE_STORAGE_PAGE Page,
    _In_opt_ PDXGKRNL_PROCESS Process)
{
    BOOLEAN QuarantineKernelPage = FALSE;

    PAGED_CODE();
    ASSERT(Page->UsedSlots == 0);
    ASSERT(IsListEmpty(&Page->Link));

    if (Page->GpuVa != 0)
    {
        NTSTATUS UnmapStatus = Process != NULL ? DxgkGpuVaUnmapFencePage(Process, Page->GpuVa) : STATUS_DEVICE_NOT_READY;

        if (!NT_SUCCESS(UnmapStatus))
        {
            /* A stale GPU PTE may still name the page: keep it out of the pool. */
            DXGKRNL_ERR("DXGKRNL: quarantining fence storage page %p after GPU VA 0x%I64x unmap failed 0x%08lX\n",
                        Page->KernelVa, Page->GpuVa, UnmapStatus);
            QuarantineKernelPage = TRUE;
        }
        Page->GpuVa = 0;
    }
    if (Page->UserVa != NULL)
    {
        KAPC_STATE ApcState;
        BOOLEAN Attached = FALSE;

        ASSERT(Page->Mdl != NULL);
        ASSERT(Page->UserProcess != NULL);
        if (PsGetCurrentProcess() != Page->UserProcess)
        {
            KeStackAttachProcess((PKPROCESS)Page->UserProcess, &ApcState);
            Attached = TRUE;
        }
        MmUnmapLockedPages(Page->UserVa, Page->Mdl);
        if (Attached)
            KeUnstackDetachProcess(&ApcState);
        Page->UserVa = NULL;
    }
    if (Page->Mdl != NULL)
        IoFreeMdl(Page->Mdl);
    if (Page->KernelVa != NULL && !QuarantineKernelPage)
        ExFreePoolWithTag(Page->KernelVa, TAG_DXGK_SYNC);
    if (Page->UserProcess != NULL)
        ObDereferenceObject(Page->UserProcess);
    ExFreePoolWithTag(Page, TAG_DXGK_SYNC);
}

static NTSTATUS
DxgkpFenceStorageCreatePage(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Out_ PDXGKRNL_FENCE_STORAGE_PAGE *OutPage)
{
    PDXGKRNL_FENCE_STORAGE_PAGE Page;
    D3DGPU_VIRTUAL_ADDRESS GpuVa = 0;
    ULONG MappingPriority;
    NTSTATUS Status;

    PAGED_CODE();
    *OutPage = NULL;

    Page = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Page), TAG_DXGK_SYNC);
    if (Page == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Page, sizeof(*Page));
    InitializeListHead(&Page->Link);
    Page->Process = Process;
    Page->UserProcess = PsGetCurrentProcess();
    ObReferenceObject(Page->UserProcess);

    Page->KernelVa = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, TAG_DXGK_SYNC);
    if (Page->KernelVa == NULL)
    {
        DxgkpFenceStorageFreePage(Page, Process);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ASSERT(((ULONG_PTR)Page->KernelVa & (PAGE_SIZE - 1)) == 0);
    RtlZeroMemory(Page->KernelVa, PAGE_SIZE);
    Page->Mdl = IoAllocateMdl(Page->KernelVa, PAGE_SIZE, FALSE, FALSE, NULL);
    if (Page->Mdl == NULL)
    {
        DxgkpFenceStorageFreePage(Page, Process);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    MmBuildMdlForNonPagedPool(Page->Mdl);

    MappingPriority = NormalPagePriority | MdlMappingNoExecute;
    if (sizeof(PVOID) != sizeof(ULONG) && !DxgkpIsWow64Caller())
        MappingPriority |= MdlMappingNoWrite;
    _SEH2_TRY
    {
        Page->UserVa = MmMapLockedPagesSpecifyCache(Page->Mdl, UserMode, MmCached, NULL, FALSE, MappingPriority);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Page->UserVa = NULL;
    }
    _SEH2_END;
    if (Page->UserVa == NULL)
    {
        DxgkpFenceStorageFreePage(Page, Process);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = DxgkGpuVaMapFencePage(Adapter, Process, Page->KernelVa, &GpuVa);
    if (NT_SUCCESS(Status))
    {
        ASSERT(GpuVa != 0);
        /* Publish the mapping before flushing so a rejected invalidation unmaps it through the free path. */
        Page->GpuVa = GpuVa;
        Status = DxgkGpuVaFlushPageTableUpdates(Process);
    }
    if (!NT_SUCCESS(Status))
    {
        DxgkpFenceStorageFreePage(Page, Process);
        return Status;
    }
    *OutPage = Page;
    return STATUS_SUCCESS;
}

static ULONG
DxgkpFenceStorageLowestFreeSlot(
    _In_ ULONG64 UsedSlots)
{
    ULONG Slot;

    for (Slot = 0; Slot < DXGK_FENCE_STORAGE_SLOTS; ++Slot)
    {
        if ((UsedSlots & (1ULL << Slot)) == 0)
            return Slot;
    }
    return DXGK_FENCE_STORAGE_SLOTS;
}

static NTSTATUS
DxgkpFenceStorageClaimSlot(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Out_ PDXGKRNL_FENCE_STORAGE_PAGE *OutPage,
    _Out_ PULONG OutSlot)
{
    PDXGKRNL_FENCE_STORAGE_PAGE Created = NULL;
    PDXGKRNL_FENCE_STORAGE_PAGE Page = NULL;
    ULONG Slot = DXGK_FENCE_STORAGE_SLOTS;
    NTSTATUS Status;

    PAGED_CODE();
    DxgkpSyncShareInitialize();
    *OutPage = NULL;
    *OutSlot = 0;

    while (Page == NULL)
    {
        PLIST_ENTRY Entry;

        ExAcquireFastMutex(&DxgkSyncFenceStorageLock);
        for (Entry = Process->FenceStoragePageList.Flink; Entry != &Process->FenceStoragePageList; Entry = Entry->Flink)
        {
            PDXGKRNL_FENCE_STORAGE_PAGE Candidate = CONTAINING_RECORD(Entry, DXGKRNL_FENCE_STORAGE_PAGE, Link);

            ASSERT(Candidate->Process == Process);
            if (Candidate->UserProcess == PsGetCurrentProcess() && Candidate->UsedSlots != MAXULONG64)
            {
                Page = Candidate;
                break;
            }
        }
        if (Page == NULL && Created != NULL)
        {
            InsertTailList(&Process->FenceStoragePageList, &Created->Link);
            Page = Created;
            Created = NULL;
        }
        if (Page != NULL)
        {
            Slot = DxgkpFenceStorageLowestFreeSlot(Page->UsedSlots);
            ASSERT(Slot < DXGK_FENCE_STORAGE_SLOTS);
            Page->UsedSlots |= 1ULL << Slot;
        }
        ExReleaseFastMutex(&DxgkSyncFenceStorageLock);
        if (Page == NULL)
        {
            Status = DxgkpFenceStorageCreatePage(Adapter, Process, &Created);
            if (!NT_SUCCESS(Status))
                return Status;
            ASSERT(Created != NULL);
        }
    }
    /* Another fence of the process added a page with room while this one was built. */
    if (Created != NULL)
        DxgkpFenceStorageFreePage(Created, Process);

    RtlZeroMemory((PUCHAR)Page->KernelVa + (SIZE_T)Slot * DXGK_FENCE_STORAGE_SLOT_SIZE, DXGK_FENCE_STORAGE_SLOT_SIZE);
    *OutPage = Page;
    *OutSlot = Slot;
    return STATUS_SUCCESS;
}

static VOID
DxgkpFenceStorageReleaseSlot(
    _In_ PDXGKRNL_FENCE_STORAGE_PAGE Page,
    _In_ ULONG Slot,
    _In_opt_ PDXGKRNL_PROCESS Process)
{
    PDXGKRNL_PROCESS Owner;
    BOOLEAN Empty;

    PAGED_CODE();
    ASSERT(Slot < DXGK_FENCE_STORAGE_SLOTS);
    DxgkpSyncShareInitialize();

    ExAcquireFastMutex(&DxgkSyncFenceStorageLock);
    ASSERT((Page->UsedSlots & (1ULL << Slot)) != 0);
    ASSERT(Page->Process == NULL || Process == NULL || Page->Process == Process);
    Page->UsedSlots &= ~(1ULL << Slot);
    Empty = Page->UsedSlots == 0;
    Owner = Page->Process;
    if (Empty)
    {
        RemoveEntryList(&Page->Link);
        InitializeListHead(&Page->Link);
    }
    ExReleaseFastMutex(&DxgkSyncFenceStorageLock);

    /* Only the releasing fence's device keeps the process record alive, so unmap through that record alone. */
    if (Empty)
        DxgkpFenceStorageFreePage(Page, Owner != NULL && Owner == Process ? Process : NULL);
}

VOID
DxgkSyncDetachProcessFenceStorage(
    _In_ PDXGKRNL_PROCESS Process)
{
    PAGED_CODE();
    DxgkpSyncShareInitialize();

    ExAcquireFastMutex(&DxgkSyncFenceStorageLock);
    while (!IsListEmpty(&Process->FenceStoragePageList))
    {
        PDXGKRNL_FENCE_STORAGE_PAGE Page =
            CONTAINING_RECORD(RemoveHeadList(&Process->FenceStoragePageList), DXGKRNL_FENCE_STORAGE_PAGE, Link);

        ASSERT(Page->Process == Process);
        ASSERT(Page->UsedSlots != 0);
        DXGKRNL_ERR("DXGKRNL: fence storage page %p outlives process record %p with slots 0x%I64x\n",
                    Page, Process, Page->UsedSlots);
        InitializeListHead(&Page->Link);
        Page->Process = NULL;
    }
    ExReleaseFastMutex(&DxgkSyncFenceStorageLock);
}

/*
 * Release a monitored fence's CPU-mapped value page.  The user mapping was
 * made in the creating process; unmapping must run in that context, so
 * attach when freed from elsewhere (e.g. another process's cleanup).
 */
static VOID
DxgkpSyncReleaseMonitoredPage(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    BOOLEAN QuarantineKernelPage = FALSE;

    if (SyncObj->FenceStoragePage != NULL)
    {
        ASSERT(SyncObj->MonitoredValueMdl == NULL);
        ASSERT(SyncObj->BackingSyncObject == NULL);
        DxgkpFenceStorageReleaseSlot(SyncObj->FenceStoragePage, SyncObj->FenceStorageSlot,
                                     SyncObj->Device != NULL ? SyncObj->Device->ProcessRecord : NULL);
        SyncObj->FenceStoragePage = NULL;
        SyncObj->FenceStorageSlot = 0;
        SyncObj->MonitoredValueKernelVa = NULL;
        SyncObj->MonitoredValueUserVa = NULL;
        SyncObj->MonitoredValueGpuVa = 0;
        if (SyncObj->MonitoredValueProcess != NULL)
        {
            ObDereferenceObject(SyncObj->MonitoredValueProcess);
            SyncObj->MonitoredValueProcess = NULL;
        }
        return;
    }

    if (SyncObj->MonitoredValueGpuVa != 0)
    {
        NTSTATUS UnmapStatus;

        if (SyncObj->Device != NULL &&
            SyncObj->Device->ProcessRecord != NULL)
        {
            UnmapStatus =
                DxgkGpuVaUnmapFencePage(SyncObj->Device->ProcessRecord,
                                        SyncObj->MonitoredValueGpuVa);
        }
        else
        {
            UnmapStatus = STATUS_DEVICE_NOT_READY;
        }
        if (!NT_SUCCESS(UnmapStatus))
        {
            /*
             * A stale GPU PTE may still name the nonpaged backing.  Reusing
             * that page would turn a flush failure into GPU-accessible pool
             * corruption, so deliberately quarantine it after removing the
             * CPU mappings.
             */
            DXGKRNL_ERR("DXGKRNL: quarantining monitored-fence page %p after GPU VA 0x%I64x unmap failed 0x%08lX\n",
                        SyncObj->MonitoredValueKernelVa,
                        SyncObj->MonitoredValueGpuVa,
                        UnmapStatus);
            QuarantineKernelPage = TRUE;
        }
        SyncObj->MonitoredValueGpuVa = 0;
    }

    if (SyncObj->MonitoredValueUserVa != NULL &&
        SyncObj->MonitoredValueMdl != NULL &&
        SyncObj->MonitoredValueProcess != NULL)
    {
        KAPC_STATE ApcState;
        BOOLEAN Attached = FALSE;

        if (PsGetCurrentProcess() != SyncObj->MonitoredValueProcess)
        {
            KeStackAttachProcess((PKPROCESS)SyncObj->MonitoredValueProcess,
                                 &ApcState);
            Attached = TRUE;
        }

        MmUnmapLockedPages(SyncObj->MonitoredValueUserVa,
                           SyncObj->MonitoredValueMdl);

        if (Attached)
            KeUnstackDetachProcess(&ApcState);

        SyncObj->MonitoredValueUserVa = NULL;
    }

    if (SyncObj->MonitoredValueMdl != NULL)
    {
        IoFreeMdl(SyncObj->MonitoredValueMdl);
        SyncObj->MonitoredValueMdl = NULL;
    }

    if (QuarantineKernelPage && SyncObj->BackingSyncObject != NULL)
        InterlockedExchange(&DxgkpSyncResolveShared(SyncObj)->MonitoredPageQuarantined, 1);
    if (SyncObj->MonitoredValueKernelVa != NULL)
    {
        if (!QuarantineKernelPage && InterlockedCompareExchange(&SyncObj->MonitoredPageQuarantined, 0, 0) == 0)
            ExFreePoolWithTag(SyncObj->MonitoredValueKernelVa, TAG_DXGK_SYNC);
        SyncObj->MonitoredValueKernelVa = NULL;
    }

    if (SyncObj->MonitoredValueProcess != NULL)
    {
        ObDereferenceObject(SyncObj->MonitoredValueProcess);
        SyncObj->MonitoredValueProcess = NULL;
    }
}

VOID
DxgkpDereferenceSyncObject(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    if (SyncObj != NULL &&
        InterlockedDecrement(&SyncObj->RefCount) == 0)
    {
        PDXGKRNL_DEVICE Device = SyncObj->Device;
        PDXGKRNL_SYNC_OBJECT Backing = SyncObj->BackingSyncObject;

        ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
        DxgkpSyncUnregisterMonitoredFence(SyncObj);
#endif
        ASSERT(SyncObj->HomeView == NULL);
        ASSERT(InterlockedCompareExchange(&SyncObj->ViewCount, 0, 0) == 0);
        ASSERT(SyncObj->CoreAdapter == NULL || Device == NULL);
        ASSERT(SyncObj->CoreAdapter != NULL || SyncObj->CoreWaitRegistry == NULL);
        ASSERT(SyncObj->CoreAdapter == NULL || SyncObj->CoreWaitRegistry != NULL);
        ASSERT(SyncObj->CoreAdapter == NULL || DxgkSyncWaitCoreIsEmpty(SyncObj->CoreWaitRegistry));
        DxgkpSyncUnlinkView(SyncObj);
        DxgkpSyncUnpublishShare(SyncObj);
        DxgkpSyncDestroyPeriodicNotification(SyncObj);
        DxgkpSyncReleaseMonitoredPage(SyncObj);
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
        ASSERT(InterlockedCompareExchange(
                   &SyncObj->KmdCpuEventCreated, 0, 0) == 0);
#endif
        if (SyncObj->CpuNotificationEventReferenced)
            ObDereferenceObject(SyncObj->CpuNotificationEvent);
        if (SyncObj->CoreWaitRegistry != NULL)
        {
            ExFreePoolWithTag(SyncObj->CoreWaitRegistry, TAG_DXGK_SYNC);
            SyncObj->CoreWaitRegistry = NULL;
        }
        SyncObj->BackingSyncObject = NULL;
        ExFreePoolWithTag(SyncObj, TAG_DXGK_SYNC);
        if (Backing != NULL)
            DxgkpDereferenceSyncObject(Backing);
        if (Device != NULL)
            DxgkDereferenceDevice(Device);
    }
}

static VOID
DxgkpCpuWaitRequestDereference(
    _Inout_ PDXGKRNL_CPU_WAIT_REQUEST Request)
{
    ULONG Index;

    if (InterlockedDecrement(&Request->ReferenceCount) != 0)
        return;
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (Index = 0; Index < Request->ObjectCount; ++Index)
        DxgkpDereferenceSyncObject(Request->Objects[Index]);
    if (Request->EventObjectReferenced)
        ObDereferenceObject(Request->CompletionEvent);
    ExFreePoolWithTag(Request, TAG_DXGK_SYNC);
}

static VOID
NTAPI
DxgkpCpuWaitCleanupWorker(
    _In_ PVOID Context)
{
    PDXGKRNL_CPU_WAIT_REQUEST Request = Context;

    DxgkpCpuWaitRequestDereference(Request);
}

static VOID
NTAPI
DxgkpCpuWaitComplete(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST CoreRequest,
    _In_ NTSTATUS Status,
    _In_opt_ PVOID Context)
{
    PDXGKRNL_CPU_WAIT_REQUEST Request = Context;
    LONG PreviousCleanupQueued;

    UNREFERENCED_PARAMETER(CoreRequest);
    UNREFERENCED_PARAMETER(Status);
    ASSERT(Request != NULL);
    PreviousCleanupQueued = InterlockedCompareExchange(&Request->CleanupQueued, 1, 0);
    ASSERT(PreviousCleanupQueued == 0);
    if (PreviousCleanupQueued != 0)
        return;
    KeSetEvent(Request->CompletionEvent, IO_NO_INCREMENT, FALSE);
    ExQueueWorkItem(&Request->CleanupWorkItem, DelayedWorkQueue);
}

static NTSTATUS
NTAPI
DxgkpCpuWaitAdmission(
    _In_ PDXGK_SYNC_WAIT_CORE_REQUEST CoreRequest,
    _In_opt_ PVOID Context)
{
    PDXGKRNL_CPU_WAIT_REQUEST Request = Context;
    ULONG Index;

    UNREFERENCED_PARAMETER(CoreRequest);
    if (Request == NULL || Request->Device == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Request->Device->Destroying, 0, 0) != 0 || !DxgkDeviceMemoryAvailable(Request->Device))
        return STATUS_DEVICE_REMOVED;
    for (Index = 0; Index < Request->ObjectCount; ++Index)
    {
        if (InterlockedCompareExchange(&Request->Objects[Index]->Destroying, 0, 0) != 0)
            return STATUS_DELETE_PENDING;
        if (Request->Objects[Index]->PublicType != D3DDDI_MONITORED_FENCE || Request->Objects[Index]->MonitoredValueKernelVa == NULL)
            return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

static VOID
DxgkpReleaseSyncObjectArray(
    _In_reads_(ObjectCount) PDXGKRNL_SYNC_OBJECT *Objects,
    _In_ ULONG ObjectCount)
{
    ULONG Index;

    for (Index = 0; Index < ObjectCount; ++Index)
    {
        if (Objects[Index] != NULL)
            DxgkpDereferenceSyncObject(Objects[Index]);
    }
}

static NTSTATUS
DxgkpReferenceMonitoredFenceArray(
    _In_ PDXGKRNL_DEVICE Device,
    _In_reads_(ObjectCount) CONST D3DKMT_HANDLE *ObjectHandles,
    _In_ ULONG ObjectCount,
    _In_ BOOLEAN Signal,
    _Out_writes_(ObjectCount) PDXGKRNL_SYNC_OBJECT *Objects)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS ViewFlags;
    PDXGKRNL_DEVICE ViewDevice;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    RtlZeroMemory(Objects, sizeof(*Objects) * ObjectCount);
    for (Index = 0; Index < ObjectCount; ++Index)
    {
        Status = DxgkpReferenceSyncObjectView(ObjectHandles[Index], PsGetCurrentProcess(), &Objects[Index], &ViewDevice, &ViewFlags);
        if (!NT_SUCCESS(Status))
            break;
        if (ViewDevice != Device || !DxgkSyncObjectOnAdapter(Objects[Index], Device->Adapter) ||
            Objects[Index]->PublicType != D3DDDI_MONITORED_FENCE || Objects[Index]->MonitoredValueKernelVa == NULL)
        {
            Status = STATUS_INVALID_PARAMETER;
            ++Index;
            break;
        }
        if ((Signal && ViewFlags.NoSignal) || (!Signal && ViewFlags.NoWait))
        {
            Status = STATUS_ACCESS_DENIED;
            ++Index;
            break;
        }
    }
    if (!NT_SUCCESS(Status))
        DxgkpReleaseSyncObjectArray(Objects, Index);
    return Status;
}

/*
 * DxgkSyncObjectAttachMonitoredPage
 *
 * Backs a monitored fence with a nonpaged value page and maps it read-only
 * into the current (creating) process.  Returns the user VA of the 64-bit
 * fence value; the kernel-side signal paths keep the page current
 * (documented D3DDDI_SYNCHRONIZATIONOBJECTINFO2 MonitoredFence contract).
 */
static NTSTATUS
DxgkpSyncAttachCorePage(
    _Inout_ PDXGKRNL_SYNC_OBJECT View,
    _In_ UINT64 InitialFenceValue,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags,
    _Out_ PVOID *UserVa,
    _Out_opt_ D3DGPU_VIRTUAL_ADDRESS *GpuVa)
{
    PDXGKRNL_SYNC_OBJECT Core = View->BackingSyncObject;
    PVOID Page;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Core != NULL);
    ASSERT(Core->CoreAdapter != NULL);
    ASSERT(View->Device != NULL);
    if (Core->PublicType != D3DDDI_MONITORED_FENCE ||
        View->MonitoredValueMdl != NULL ||
        InterlockedCompareExchangePointer(&Core->MonitoredValueKernelVa, NULL, NULL) != NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Page = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, TAG_DXGK_SYNC);
    if (Page == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Page, PAGE_SIZE);

    ExAcquireFastMutex(&View->Device->DeviceMutex);
    if (InterlockedCompareExchange(&View->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&View->Device->Destroying, 0, 0) != 0)
    {
        ExReleaseFastMutex(&View->Device->DeviceMutex);
        ExFreePoolWithTag(Page, TAG_DXGK_SYNC);
        return STATUS_DELETE_PENDING;
    }
    if (InterlockedCompareExchange(&Core->TdrAffected, 0, 0) != 0 && !Flags.NoSignal && !Flags.NoSignalMaxValueOnTdr)
        InterlockedExchange64(&Core->FenceValue, -1);
    else
        InterlockedExchange64(&Core->FenceValue, (LONG64)InitialFenceValue);
    *(volatile UINT64 *)Page = (UINT64)InterlockedCompareExchange64(&Core->FenceValue, 0, 0);
    if (InterlockedCompareExchangePointer(&Core->MonitoredValueKernelVa, Page, NULL) != NULL)
    {
        ExReleaseFastMutex(&View->Device->DeviceMutex);
        ExFreePoolWithTag(Page, TAG_DXGK_SYNC);
        return STATUS_INVALID_PARAMETER;
    }
    ExReleaseFastMutex(&View->Device->DeviceMutex);

    Status = DxgkpSyncMapViewPage(View, Core);
    if (!NT_SUCCESS(Status))
        return Status;
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    Status = DxgkpSyncRegisterMonitoredFence(Core);
    if (!NT_SUCCESS(Status))
        return Status;
#endif
    *UserVa = View->MonitoredValueUserVa;
    if (GpuVa != NULL)
        *GpuVa = View->MonitoredValueGpuVa;
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpSyncMapOwnMonitoredPage(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags)
{
    ULONG MappingPriority;
    NTSTATUS Status;

    PAGED_CODE();

    /* Pool allocations of PAGE_SIZE are page-aligned. */
    SyncObj->MonitoredValueKernelVa =
        ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, TAG_DXGK_SYNC);
    if (SyncObj->MonitoredValueKernelVa == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(SyncObj->MonitoredValueKernelVa, PAGE_SIZE);

    SyncObj->MonitoredValueMdl = IoAllocateMdl(
        SyncObj->MonitoredValueKernelVa, PAGE_SIZE, FALSE, FALSE, NULL);
    if (SyncObj->MonitoredValueMdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    MmBuildMdlForNonPagedPool(SyncObj->MonitoredValueMdl);

    MappingPriority = NormalPagePriority | MdlMappingNoExecute;
    if (sizeof(PVOID) != sizeof(ULONG) && !DxgkpIsWow64Caller())
        MappingPriority |= MdlMappingNoWrite;

    _SEH2_TRY
    {
        SyncObj->MonitoredValueUserVa = MmMapLockedPagesSpecifyCache(SyncObj->MonitoredValueMdl, UserMode, MmCached, NULL, FALSE, MappingPriority);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SyncObj->MonitoredValueUserVa = NULL;
    }
    _SEH2_END;

    if (SyncObj->MonitoredValueUserVa == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    SyncObj->MonitoredValueProcess = PsGetCurrentProcess();
    ObReferenceObject(SyncObj->MonitoredValueProcess);

    /* GPU-side view of the value page on CPU_VIRTUAL GpuMmu adapters.
     * NoGPUAccess deliberately keeps this address zero and permits the
     * packet-only signal/wait contract without a GPU page-table mapping. */
    SyncObj->MonitoredValueGpuVa = 0;
    if (!Flags.NoGPUAccess && (SyncObj->Device == NULL || SyncObj->Device->ProcessRecord == NULL || SyncObj->Device->Adapter == NULL))
        return STATUS_NOT_SUPPORTED;
    else if (!Flags.NoGPUAccess && SyncObj->Device->Adapter->GpuMmuCapsValid)
    {
        D3DGPU_VIRTUAL_ADDRESS FenceGpuVa = 0;

        Status = DxgkGpuVaMapFencePage(SyncObj->Device->Adapter, SyncObj->Device->ProcessRecord, SyncObj->MonitoredValueKernelVa, &FenceGpuVa);
        if (!NT_SUCCESS(Status))
            return Status;
        /*
         * Publish ownership before flushing so a rejected invalidation takes
         * the ordinary failure cleanup through UnmapFencePage.  That cleanup
         * either proves the translation gone or quarantines the backing.
         */
        SyncObj->MonitoredValueGpuVa = FenceGpuVa;
        DXGKRNL_VERBOSE("monitored fence %p: value page kva=%p gpuva=0x%I64x\n",
                        SyncObj, SyncObj->MonitoredValueKernelVa, FenceGpuVa);
        Status = DxgkGpuVaFlushPageTableUpdates(SyncObj->Device->ProcessRecord);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    return STATUS_SUCCESS;
}

static BOOLEAN
DxgkpSyncUsesFenceStorage(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags)
{
    return SyncObj->PublicType == D3DDDI_MONITORED_FENCE && !Flags.NoGPUAccess && SyncObj->Device != NULL &&
           SyncObj->Device->ProcessRecord != NULL && SyncObj->Device->Adapter != NULL &&
           SyncObj->Device->Adapter->GpuMmuCapsValid;
}

static NTSTATUS
DxgkpSyncClaimFenceStorage(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PDXGKRNL_FENCE_STORAGE_PAGE Page;
    ULONG Slot;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(SyncObj->FenceStoragePage == NULL);
    ASSERT(SyncObj->MonitoredValueMdl == NULL);

    Status = DxgkpFenceStorageClaimSlot(SyncObj->Device->Adapter, SyncObj->Device->ProcessRecord, &Page, &Slot);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Slot < DXGK_FENCE_STORAGE_SLOTS);
    ASSERT(Page->GpuVa != 0);
    SyncObj->FenceStoragePage = Page;
    SyncObj->FenceStorageSlot = Slot;
    SyncObj->MonitoredValueKernelVa = (PUCHAR)Page->KernelVa + (SIZE_T)Slot * DXGK_FENCE_STORAGE_SLOT_SIZE;
    SyncObj->MonitoredValueUserVa = (PUCHAR)Page->UserVa + (SIZE_T)Slot * DXGK_FENCE_STORAGE_SLOT_SIZE;
    SyncObj->MonitoredValueGpuVa = Page->GpuVa + (SIZE_T)Slot * DXGK_FENCE_STORAGE_SLOT_SIZE;
    SyncObj->MonitoredValueProcess = PsGetCurrentProcess();
    ObReferenceObject(SyncObj->MonitoredValueProcess);
    DXGKRNL_VERBOSE("monitored fence %p: storage page %p slot %lu gpuva=0x%I64x\n", SyncObj, Page, Slot, SyncObj->MonitoredValueGpuVa);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DxgkSyncObjectAttachMonitoredPage(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 InitialFenceValue,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags,
    _Out_ PVOID *UserVa,
    _Out_opt_ D3DGPU_VIRTUAL_ADDRESS *GpuVa)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserVa == NULL)
        return STATUS_INVALID_PARAMETER;
    *UserVa = NULL;
    if (GpuVa != NULL)
        *GpuVa = 0;

    Status = DxgkReferenceOwnedHandle(hSyncObject, DxgkHandleTypeSynchronizationObject, PsGetCurrentProcess(), DxgkpReferenceSyncObject, &Object);
    if (!NT_SUCCESS(Status))
        return Status;
    SyncObj = Object;
    if (SyncObj->BackingSyncObject != NULL)
    {
        Status = DxgkpSyncAttachCorePage(SyncObj, InitialFenceValue, Flags, UserVa, GpuVa);
        DxgkpDereferenceSyncObject(SyncObj);
        return Status;
    }
    if ((SyncObj->PublicType != D3DDDI_MONITORED_FENCE &&
         SyncObj->PublicType != D3DDDI_PERIODIC_MONITORED_FENCE) ||
        SyncObj->MonitoredValueKernelVa != NULL)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_PARAMETER;
    }

    if (DxgkpSyncUsesFenceStorage(SyncObj, Flags))
        Status = DxgkpSyncClaimFenceStorage(SyncObj);
    else
        Status = DxgkpSyncMapOwnMonitoredPage(SyncObj, Flags);
    if (!NT_SUCCESS(Status))
        goto Fail;

    ExAcquireFastMutex(&SyncObj->Device->DeviceMutex);
    if (InterlockedCompareExchange(&SyncObj->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&SyncObj->Device->Destroying, 0, 0) != 0)
    {
        ExReleaseFastMutex(&SyncObj->Device->DeviceMutex);
        Status = STATUS_DELETE_PENDING;
        goto Fail;
    }
    SyncObj->Flags = Flags;
    if (InterlockedCompareExchange(&SyncObj->TdrAffected, 0, 0) != 0 && !Flags.NoSignal && !Flags.NoSignalMaxValueOnTdr)
        InterlockedExchange64(&SyncObj->FenceValue, -1);
    else
        InterlockedExchange64(&SyncObj->FenceValue, (LONG64)InitialFenceValue);
    *(volatile UINT64 *)SyncObj->MonitoredValueKernelVa = (UINT64)SyncObj->FenceValue;
    KeMemoryBarrier();
    ExReleaseFastMutex(&SyncObj->Device->DeviceMutex);

    if (SyncObj->Periodic)
    {
        Status = DxgkpSyncCreatePeriodicNotification(SyncObj);
        if (!NT_SUCCESS(Status))
            goto Fail;
    }
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    if (SyncObj->PublicType == D3DDDI_MONITORED_FENCE)
    {
        Status = DxgkpSyncRegisterMonitoredFence(SyncObj);
        if (!NT_SUCCESS(Status))
            goto Fail;
    }
#endif

    ASSERT(!Flags.NoGPUAccess || SyncObj->MonitoredValueGpuVa == 0);
    *UserVa = SyncObj->MonitoredValueUserVa;
    if (GpuVa != NULL)
        *GpuVa = SyncObj->MonitoredValueGpuVa;
    DxgkpDereferenceSyncObject(SyncObj);
    return STATUS_SUCCESS;

Fail:
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    DxgkpSyncUnregisterMonitoredFence(SyncObj);
#endif
    DxgkpSyncDestroyPeriodicNotification(SyncObj);
    DxgkpSyncReleaseMonitoredPage(SyncObj);
    DxgkpDereferenceSyncObject(SyncObj);
    return Status;
}

static NTSTATUS
DxgkpSyncValidatePeriodicTarget(
    _In_ PDXGKRNL_ADAPTER DeviceAdapter,
    _In_ CONST D3DDDI_SYNCHRONIZATIONOBJECTINFO2 *Info)
{
    PDXGKRNL_ADAPTER TargetAdapter;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    NTSTATUS Status;

    Status = DxgkReferenceAdapterByHandle(
        Info->PeriodicMonitoredFence.hAdapter,
        PsGetCurrentProcess(), &TargetAdapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_INVALID_PARAMETER;
    if (TargetAdapter == DeviceAdapter)
    {
        /* Target IDs are miniport child UIDs, not ordinal array indices.
         * Reject a nonexistent output before allocating a GPU fence or
         * passing an invalid target to CreatePeriodicFrameNotification. */
        KeAcquireSpinLock(&TargetAdapter->ChildListLock, &OldIrql);
        for (Entry = TargetAdapter->ChildListHead.Flink;
             Entry != &TargetAdapter->ChildListHead;
             Entry = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(
                Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);
            if (Child->Present && Child->Descriptor.ChildDeviceType == TypeVideoOutput &&
                Child->Descriptor.ChildUid == Info->PeriodicMonitoredFence.VidPnTargetId)
            {
                Status = STATUS_SUCCESS;
                break;
            }
        }
        KeReleaseSpinLock(&TargetAdapter->ChildListLock, OldIrql);
    }
    DxgkDereferenceAdapter(TargetAdapter);
    return Status;
}

static NTSTATUS
DxgkpSyncCreateShared(
    _Inout_ PDXGKRNL_SYNC_OBJECT Core,
    _In_ PDXGKRNL_DEVICE Device,
    _Out_ D3DKMT_HANDLE *SyncObjectHandle)
{
    PDXGK_SYNC_WAIT_CORE_REGISTRY CoreWaitRegistry;
    NTSTATUS Status;
    LONG RefCount;

    PAGED_CODE();
    ASSERT(Core->Device == Device);
    ASSERT(Core->Flags.Shared);
    ASSERT(Core->PublicType != D3DDDI_CPU_NOTIFICATION);
    ASSERT(!Core->Periodic);
    ASSERT(Core->BackingSyncObject == NULL);
    ASSERT(Core->CoreWaitRegistry == NULL);
    ASSERT(InterlockedCompareExchange(&Core->RefCount, 0, 0) == 1);
    CoreWaitRegistry = (PDXGK_SYNC_WAIT_CORE_REGISTRY)ExAllocatePoolWithTag(NonPagedPool,
                                                                            sizeof(*CoreWaitRegistry),
                                                                            TAG_DXGK_SYNC);
    if (CoreWaitRegistry == NULL)
    {
        DxgkpDereferenceSyncObject(Core);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    DxgkSyncWaitCoreInitializeRegistry(CoreWaitRegistry);
    Core->Device = NULL;
    Core->hDevice = 0;
    Core->CoreAdapter = Device->Adapter;
    Core->CoreAdapterLuid = Device->Adapter->AdapterLuid;
    Core->CoreWaitRegistry = CoreWaitRegistry;
    RefCount = InterlockedIncrement(&Core->RefCount);
    ASSERT(RefCount == 2);
    Status = DxgkpSyncCreateView(Core, Device, Core->Flags, TRUE, SyncObjectHandle, NULL, NULL);
    if (NT_SUCCESS(Status) && !Core->Flags.NtSecuritySharing)
        (VOID)DxgkpSyncPublishShare(Core);
    DxgkpDereferenceSyncObject(Core);
    return Status;
}

static NTSTATUS
DxgkpCreateSynchronizationObjectInternal(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ CONST D3DDDI_SYNCHRONIZATIONOBJECTINFO2 *Info,
    _In_ BOOLEAN AllowMissingCpuNotificationEvent,
    _Out_ D3DKMT_HANDLE *SyncObjectHandle)
{
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_DEVICE Device;
    PDXGKRNL_SYNC_OBJECT SyncObj;
    BOOLEAN InitialEventState = FALSE;
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    BOOLEAN KmdCpuEventCreateInFlight = FALSE;
    BOOLEAN OwnsTeardown;
    NTSTATUS DestroyStatus;
#endif
    NTSTATUS Status;

    PAGED_CODE();
    if (Info == NULL || SyncObjectHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *SyncObjectHandle = 0;
    if (Info->Type != D3DDDI_SYNCHRONIZATION_MUTEX && Info->Type != D3DDDI_SEMAPHORE && Info->Type != D3DDDI_FENCE && Info->Type != D3DDDI_CPU_NOTIFICATION && Info->Type != D3DDDI_MONITORED_FENCE && Info->Type != D3DDDI_PERIODIC_MONITORED_FENCE)
        return STATUS_NOT_SUPPORTED;
    if (Info->Type == D3DDDI_SEMAPHORE && Info->Semaphore.InitialCount > Info->Semaphore.MaxCount)
        return STATUS_INVALID_PARAMETER;
    if (Info->Type == D3DDDI_CPU_NOTIFICATION && Info->CPUNotification.Event == NULL && !AllowMissingCpuNotificationEvent)
        return STATUS_INVALID_HANDLE;
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_0)
    if (Info->Flags.SignalByKmd)
    {
        if (Info->Type != D3DDDI_CPU_NOTIFICATION || Info->Flags.Shared || Info->Flags.CrossAdapter)
            return STATUS_INVALID_PARAMETER;
#if (REACTOS_WDDM_TARGET_LEVEL < 3000)
        return STATUS_NOT_SUPPORTED;
#endif
    }
#endif
    if ((Info->Type == D3DDDI_MONITORED_FENCE ||
         Info->Type == D3DDDI_PERIODIC_MONITORED_FENCE) &&
        Info->Flags.Shared &&
        (Info->Type != D3DDDI_MONITORED_FENCE || !Info->Flags.NtSecuritySharing))
    {
        /*
         * A monitored fence is shared only through an NT handle. Windows 11
         * reports Shared without NtSecuritySharing as a bad parameter.
         */
        return STATUS_INVALID_PARAMETER;
    }
    if (Info->Type == D3DDDI_PERIODIC_MONITORED_FENCE &&
        Info->PeriodicMonitoredFence.hAdapter == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    /*
     * NoGPUAccess says the fence value gets no GPU-visible address, so nothing
     * on the GPU can read or write it.
     *
     *   Periodic -- a periodic fence is advanced by the display hardware on its
     *   own vblank cadence.  That advance is a GPU-side write, so a periodic
     *   fence with no GPU access has nothing to move it and would sit at its
     *   initial value forever while looking healthy.
     */
    if (Info->Flags.NoGPUAccess && Info->Type == D3DDDI_PERIODIC_MONITORED_FENCE)
        return STATUS_INVALID_PARAMETER;
    Status = DxgkReferenceOwnedDeviceByHandle(hDevice, PsGetCurrentProcess(), &Adapter, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Info->Type == D3DDDI_PERIODIC_MONITORED_FENCE &&
        !DxgkpSyncPeriodicCallbacksSupported(Adapter))
    {
        /* Windows 11 reports a periodic monitored fence the adapter cannot
         * drive as a bad parameter rather than an unsupported operation. */
        DxgkDereferenceDevice(Device);
        return STATUS_INVALID_PARAMETER;
    }
    if (Info->Type == D3DDDI_PERIODIC_MONITORED_FENCE)
    {
        Status = DxgkpSyncValidatePeriodicTarget(Adapter, Info);
        if (!NT_SUCCESS(Status))
        {
            DxgkDereferenceDevice(Device);
            return Status;
        }
    }
    SyncObj = (PDXGKRNL_SYNC_OBJECT)ExAllocatePoolWithTag(NonPagedPool, sizeof(DXGKRNL_SYNC_OBJECT), TAG_DXGK_SYNC);
    if (SyncObj == NULL)
    {
        DxgkDereferenceDevice(Device);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(SyncObj, sizeof(*SyncObj));
    KeInitializeSpinLock(&SyncObj->SemaphoreWaitLock);
    InitializeListHead(&SyncObj->SemaphoreWaitQueue);
    SyncObj->hDevice = Device->Handle;
    SyncObj->Device = Device;
    SyncObj->OwnerProcess = PsGetCurrentProcess();
    SyncObj->Info.Type = Info->Type;
    SyncObj->PublicType = Info->Type;
    SyncObj->Flags = Info->Flags;
    SyncObj->RefCount = 1;
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    ExInitializeRundownProtection(
        &SyncObj->MonitoredInterruptRundown);
    if (Info->Type == D3DDDI_MONITORED_FENCE)
    {
        SyncObj->MonitoredEngineAffinity =
            Info->MonitoredFence.EngineAffinity;
    }
#endif
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    ExInitializeRundownProtection(&SyncObj->KmdCpuEventRundown);
    InitializeListHead(&SyncObj->KmdCpuEventListEntry);
#endif
    switch (Info->Type)
    {
        case D3DDDI_SYNCHRONIZATION_MUTEX:
            SyncObj->Info.SynchronizationMutex.InitialState = Info->SynchronizationMutex.InitialState ? TRUE : FALSE;
            /* Windows 11 creates the mutex free when InitialState is TRUE and owned by its creator when FALSE. */
            SyncObj->MutexOwned = Info->SynchronizationMutex.InitialState ? 0 : 1;
            SyncObj->MutexQueuedOwner = SyncObj->MutexOwned ? DXGK_CONTEXT_SYNC_MUTEX_CREATOR_OWNER : NULL;
            SyncObj->FenceValue = SyncObj->MutexOwned ? 0 : 1;
            InitialEventState = !SyncObj->MutexOwned;
            break;
        case D3DDDI_SEMAPHORE:
            SyncObj->Info.Semaphore.MaxCount = Info->Semaphore.MaxCount;
            SyncObj->Info.Semaphore.InitialCount = Info->Semaphore.InitialCount;
            SyncObj->SemaphoreLimit = Info->Semaphore.MaxCount;
            SyncObj->SemaphoreCount = Info->Semaphore.InitialCount;
            SyncObj->SemaphoreQueuedCount = Info->Semaphore.InitialCount;
            SyncObj->FenceValue = Info->Semaphore.InitialCount;
            InitialEventState = Info->Semaphore.InitialCount != 0;
            break;
        case D3DDDI_FENCE:
            SyncObj->FenceValue = (LONG64)Info->Fence.FenceValue;
            InitialEventState = Info->Fence.FenceValue != 0;
            break;
        case D3DDDI_MONITORED_FENCE:
            SyncObj->FenceValue = (LONG64)Info->MonitoredFence.InitialFenceValue;
            InitialEventState = Info->MonitoredFence.InitialFenceValue != 0;
            break;
        case D3DDDI_PERIODIC_MONITORED_FENCE:
            /* The fence advances once per vertical blank of its bound source
             * instead of on explicit signals, so it starts at zero. */
            SyncObj->FenceValue = 0;
            SyncObj->Periodic = TRUE;
            SyncObj->PeriodicVidPnTargetId = Info->PeriodicMonitoredFence.VidPnTargetId;
            SyncObj->PeriodicTime = Info->PeriodicMonitoredFence.Time;
            InitialEventState = FALSE;
            break;
        case D3DDDI_CPU_NOTIFICATION:
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    KeInitializeEvent(&SyncObj->CpuEvent, SynchronizationEvent, InitialEventState);
    InitializeListHead(&SyncObj->SyncObjListEntry);
    InitializeListHead(&SyncObj->DeviceSyncObjListEntry);
    InitializeListHead(&SyncObj->GlobalShareListEntry);
    InitializeListHead(&SyncObj->ViewListHead);
    InitializeListHead(&SyncObj->ViewListEntry);
    InitializeListHead(&SyncObj->StreamWaiterListHead);
    InitializeListHead(&SyncObj->PeriodicListEntry);
    DxgkPeriodicNotificationCoreInitialize(
        &SyncObj->PeriodicNotification);
    ExInitializeRundownProtection(
        &SyncObj->PeriodicNotificationRundown);
    KeInitializeSpinLock(&SyncObj->PeriodicSignalLock);
    if (Info->Type == D3DDDI_CPU_NOTIFICATION && Info->CPUNotification.Event != NULL)
    {
        Status = ObReferenceObjectByHandle(Info->CPUNotification.Event, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (PVOID *)&SyncObj->CpuNotificationEvent, NULL);
        if (!NT_SUCCESS(Status))
        {
            InterlockedExchange(&SyncObj->Destroying, 1);
            DxgkpDereferenceSyncObject(SyncObj);
            return Status;
        }
        SyncObj->CpuNotificationEventReferenced = TRUE;
    }
    if (SyncObj->Flags.Shared)
        return DxgkpSyncCreateShared(SyncObj, Device, SyncObjectHandle);
    Status = DxgkCreateOwnedHandle(DxgkHandleTypeSynchronizationObject, SyncObj, Adapter, SyncObj->OwnerProcess, &SyncObj->Destroying, &SyncObj->TeardownClaimed, &SyncObj->Handle);
    if (!NT_SUCCESS(Status))
    {
        InterlockedExchange(&SyncObj->Destroying, 1);
        DxgkpDereferenceSyncObject(SyncObj);
        return Status;
    }

    ExAcquireFastMutex(&Device->DeviceMutex);
    if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || !DxgkDeviceMemoryAvailable(Device))
    {
        Status = InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 ? STATUS_DELETE_PENDING : STATUS_DEVICE_REMOVED;
        ExReleaseFastMutex(&Device->DeviceMutex);
        DxgkRemoveOwnedHandleObject(DxgkHandleTypeSynchronizationObject, SyncObj);
        InterlockedExchange(&SyncObj->Destroying, 1);
        DxgkpDereferenceSyncObject(SyncObj);
        return Status;
    }
    InsertTailList(&Device->SyncObjListHead, &SyncObj->DeviceSyncObjListEntry);
    /*
     * Once DeviceMutex drops, device teardown can claim the object and
     * release its base reference.  The creator still reads it, and may
     * publish its share, so it holds a reference of its own to the end of
     * creation.  The final release unpublishes any share made here, so a
     * share can never outlive the object in the global list.
     */
    InterlockedIncrement(&SyncObj->RefCount);
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    if (SyncObj->PublicType == D3DDDI_CPU_NOTIFICATION &&
        SyncObj->Flags.SignalByKmd)
    {
        /*
         * Device cleanup can claim and release the published object's base
         * reference as soon as this mutex drops.  Keep the object and its
         * Device reference alive until CreateCpuEvent has either become fully
         * visible or has been rolled back.
         */
        InterlockedIncrement(&SyncObj->RefCount);
        KmdCpuEventCreateInFlight = TRUE;
    }
#endif
    ExReleaseFastMutex(&Device->DeviceMutex);
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    if (KmdCpuEventCreateInFlight)
    {
        Status = DxgkpCreateKmdCpuEvent(SyncObj);
        ExAcquireFastMutex(&Device->DeviceMutex);
        if (NT_SUCCESS(Status) &&
            (InterlockedCompareExchange(
                 &Device->Destroying, 0, 0) != 0 ||
             InterlockedCompareExchange(
                 &Device->ExecutionState, 0, 0) !=
                 D3DKMT_DEVICEEXECUTION_ACTIVE ||
             InterlockedCompareExchange(
                 &SyncObj->Destroying, 0, 0) != 0))
        {
            Status = STATUS_DELETE_PENDING;
        }
        if (!NT_SUCCESS(Status))
        {
            InterlockedExchange(&SyncObj->Destroying, 1);
            if (DxgkpIsListEntryLinked(
                    &SyncObj->DeviceSyncObjListEntry))
            {
                RemoveEntryList(&SyncObj->DeviceSyncObjListEntry);
                InitializeListHead(&SyncObj->DeviceSyncObjListEntry);
            }
            OwnsTeardown =
                DxgkTryClaimTeardown(&SyncObj->TeardownClaimed);
            ExReleaseFastMutex(&Device->DeviceMutex);

            DestroyStatus = DxgkpDestroyKmdCpuEvent(SyncObj);
            if (!NT_SUCCESS(DestroyStatus))
            {
                DXGKRNL_ERR("DxgkDdiDestroyCpuEvent create rollback "
                            "failed 0x%08lX\n",
                            DestroyStatus);
            }
            DxgkRemoveOwnedHandleObject(
                DxgkHandleTypeSynchronizationObject, SyncObj);
            if (OwnsTeardown)
                DxgkpDereferenceSyncObject(SyncObj);
            /* Release the creator and in-flight CreateCpuEvent references
             * last. */
            DxgkpDereferenceSyncObject(SyncObj);
            DxgkpDereferenceSyncObject(SyncObj);
            return Status;
        }
        ExReleaseFastMutex(&Device->DeviceMutex);
        DxgkpDereferenceSyncObject(SyncObj);
    }
#endif
    /* Creation that lost the race to teardown says so, rather than returning
     * a handle teardown has already removed or sharing a dying object. */
    if (InterlockedCompareExchange(&SyncObj->Destroying, 0, 0) != 0)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_DELETE_PENDING;
    }
    ASSERT(!SyncObj->Flags.Shared);
    *SyncObjectHandle = SyncObj->Handle;
    DXGKRNL_TRACE("DxgkCreateSynchronizationObject: handle=0x%X type=%d shared=0x%X\n", SyncObj->Handle, SyncObj->Info.Type, SyncObj->GlobalShareHandle);
    DxgkpDereferenceSyncObject(SyncObj);
    return STATUS_SUCCESS;
}

/*
 * DxgkSyncObjectQueryShareHandle
 *
 * Reports the global share handle a shareable object was published under, or
 * zero when the object is not shareable.
 */
D3DKMT_HANDLE
DxgkSyncObjectQueryShareHandle(
    _In_ D3DKMT_HANDLE hSyncObject)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    D3DKMT_HANDLE Share = 0;

    if (!NT_SUCCESS(DxgkpReferenceSyncObjectByHandle(hSyncObject, PsGetCurrentProcess(), &SyncObj)))
        return 0;
    if (SyncObj->Shareable)
        Share = SyncObj->GlobalShareHandle;
    DxgkpDereferenceSyncObject(SyncObj);
    return Share;
}

static VOID
DxgkpSyncLinkView(
    _Inout_ PDXGKRNL_SYNC_OBJECT Backing,
    _Inout_ PDXGKRNL_SYNC_OBJECT View,
    _In_ BOOLEAN Home)
{
    KIRQL OldIrql;
    LONG ViewCount;

    ASSERT(Backing->CoreAdapter != NULL);
    ASSERT(Backing->Device == NULL);
    DxgkpSyncShareInitialize();
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    InsertTailList(&Backing->ViewListHead, &View->ViewListEntry);
    ViewCount = InterlockedIncrement(&Backing->ViewCount);
    ASSERT(ViewCount > 0);
    if (Home)
    {
        ASSERT(ViewCount == 1);
        ASSERT(Backing->HomeView == NULL);
        Backing->HomeView = View;
    }
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
}

static VOID
DxgkpSyncUnlinkView(
    _Inout_ PDXGKRNL_SYNC_OBJECT View)
{
    KIRQL OldIrql;

    if (View->BackingSyncObject == NULL)
        return;
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    if (DxgkpIsListEntryLinked(&View->ViewListEntry))
    {
        LONG ViewCount;

        RemoveEntryList(&View->ViewListEntry);
        InitializeListHead(&View->ViewListEntry);
        ViewCount = InterlockedDecrement(&View->BackingSyncObject->ViewCount);
        ASSERT(ViewCount >= 0);
        if (View->BackingSyncObject->HomeView == View)
            View->BackingSyncObject->HomeView = NULL;
    }
    ASSERT(View->BackingSyncObject->HomeView != View);
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
}

/*
 * DxgkSyncWakeViews
 *
 * A state change of an object opened on other devices must reach waiters on
 * those devices as well: their CPU waits are registered with their own
 * device and their context streams are woken per device.
 *
 * IRQL: <= DISPATCH_LEVEL
 */
VOID
DxgkSyncWakeViews(
    _In_opt_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (SyncObj == NULL || InterlockedCompareExchange(&SyncObj->ViewCount, 0, 0) == 0)
        return;
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    DxgkContextOrderQueueDeviceWake(SyncObj->Device);
    for (Entry = SyncObj->ViewListHead.Flink; Entry != &SyncObj->ViewListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_SYNC_OBJECT View = CONTAINING_RECORD(Entry, DXGKRNL_SYNC_OBJECT, ViewListEntry);

        if (View->Device != SyncObj->Device)
            DxgkSyncWaitCoreReevaluate(&View->Device->SyncWaitRegistry);
        DxgkContextOrderQueueDeviceWake(View->Device);
    }
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
}

/* Its value only grows and no wait consumes it, so any device of a process that opened it may wait for it or signal it. */
BOOLEAN
DxgkSyncObjectIsSharedFence(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    return SyncObj->PublicType == D3DDDI_FENCE && SyncObj->CoreAdapter != NULL;
}

VOID
DxgkSyncLinkStreamWaiter(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ PDXGKRNL_DEVICE Device,
    _Out_ PDXGKRNL_SYNC_STREAM_WAITER Waiter)
{
    KIRQL OldIrql;

    ASSERT(DxgkSyncObjectIsSharedFence(SyncObj));
    Waiter->Device = Device;
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    InsertTailList(&SyncObj->StreamWaiterListHead, &Waiter->Link);
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
}

VOID
DxgkSyncUnlinkStreamWaiter(
    _Inout_ PDXGKRNL_SYNC_STREAM_WAITER Waiter)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    RemoveEntryList(&Waiter->Link);
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
    Waiter->Device = NULL;
}

VOID
DxgkSyncWakeStreamWaiters(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    ASSERT(DxgkSyncObjectIsSharedFence(SyncObj));
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    for (Entry = SyncObj->StreamWaiterListHead.Flink; Entry != &SyncObj->StreamWaiterListHead; Entry = Entry->Flink)
        DxgkContextOrderQueueDeviceWake(CONTAINING_RECORD(Entry, DXGKRNL_SYNC_STREAM_WAITER, Link)->Device);
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
}

static VOID
DxgkpSyncCancelViewWaits(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ NTSTATUS Status)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (InterlockedCompareExchange(&SyncObj->ViewCount, 0, 0) == 0)
        return;
    KeAcquireSpinLock(&DxgkSyncViewLock, &OldIrql);
    for (Entry = SyncObj->ViewListHead.Flink; Entry != &SyncObj->ViewListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_SYNC_OBJECT View = CONTAINING_RECORD(Entry, DXGKRNL_SYNC_OBJECT, ViewListEntry);

        if (View->Device != SyncObj->Device)
            DxgkSyncWaitCoreCancelObject(&View->Device->SyncWaitRegistry, SyncObj, Status);
    }
    KeReleaseSpinLock(&DxgkSyncViewLock, OldIrql);
}

/* Maps the backing value page read-only into the opening process and, on a
 * GpuMmu adapter, into the opening device's GPU address space. */
static NTSTATUS
DxgkpSyncMapViewPage(
    _Inout_ PDXGKRNL_SYNC_OBJECT View,
    _In_ PDXGKRNL_SYNC_OBJECT Backing)
{
    ULONG MappingPriority;
    NTSTATUS Status;

    if (Backing->MonitoredValueKernelVa == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Backing->FenceStoragePage == NULL);
    ASSERT(((ULONG_PTR)Backing->MonitoredValueKernelVa & (PAGE_SIZE - 1)) == 0);
    View->MonitoredValueMdl = IoAllocateMdl(Backing->MonitoredValueKernelVa, PAGE_SIZE, FALSE, FALSE, NULL);
    if (View->MonitoredValueMdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    MmBuildMdlForNonPagedPool(View->MonitoredValueMdl);
    MappingPriority = NormalPagePriority | MdlMappingNoExecute;
    if (sizeof(PVOID) != sizeof(ULONG) && !DxgkpIsWow64Caller())
        MappingPriority |= MdlMappingNoWrite;
    _SEH2_TRY
    {
        View->MonitoredValueUserVa = MmMapLockedPagesSpecifyCache(View->MonitoredValueMdl, UserMode, MmCached, NULL, FALSE, MappingPriority);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        View->MonitoredValueUserVa = NULL;
    }
    _SEH2_END;
    if (View->MonitoredValueUserVa == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    View->MonitoredValueProcess = PsGetCurrentProcess();
    ObReferenceObject(View->MonitoredValueProcess);

    if (View->Flags.NoGPUAccess)
        return STATUS_SUCCESS;
    if (View->Device->ProcessRecord == NULL || View->Device->Adapter == NULL)
        return STATUS_NOT_SUPPORTED;
    if (!View->Device->Adapter->GpuMmuCapsValid)
        return STATUS_SUCCESS;
    Status = DxgkGpuVaMapFencePage(View->Device->Adapter, View->Device->ProcessRecord, Backing->MonitoredValueKernelVa, &View->MonitoredValueGpuVa);
    if (!NT_SUCCESS(Status))
        return Status;
    return DxgkGpuVaFlushPageTableUpdates(View->Device->ProcessRecord);
}

/*
 * DxgkpSyncCreateView
 *
 * Creates a handle on Device for the authoritative object Backing.  The
 * caller's references on Backing and Device pass to the view, which releases
 * them when it is freed, whatever the outcome.
 */
static NTSTATUS
DxgkpSyncCreateView(
    _In_ PDXGKRNL_SYNC_OBJECT Backing,
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags,
    _In_ BOOLEAN Home,
    _Out_ D3DKMT_HANDLE *ViewHandle,
    _Out_opt_ PVOID *CpuVa,
    _Out_opt_ D3DGPU_VIRTUAL_ADDRESS *GpuVa)
{
    PDXGKRNL_SYNC_OBJECT Alias;
    NTSTATUS Status;

    *ViewHandle = 0;
    ASSERT(Backing->CoreAdapter != NULL);
    ASSERT(Backing->BackingSyncObject == NULL);
    ASSERT(Device->Adapter == Backing->CoreAdapter);
    Alias = (PDXGKRNL_SYNC_OBJECT)ExAllocatePoolWithTag(NonPagedPool, sizeof(*Alias), TAG_DXGK_SYNC);
    if (Alias == NULL)
    {
        DxgkDereferenceDevice(Device);
        DxgkpDereferenceSyncObject(Backing);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Alias, sizeof(*Alias));
    Alias->hDevice = Device->Handle;
    Alias->Device = Device;
    Alias->OwnerProcess = PsGetCurrentProcess();
    Alias->Info.Type = Backing->Info.Type;
    Alias->PublicType = Backing->PublicType;
    Alias->Flags = Flags;
    Alias->RefCount = 1;
    Alias->BackingSyncObject = Backing;
    Alias->SemaphoreLimit = Backing->SemaphoreLimit;
    Alias->Periodic = Backing->Periodic;
    Alias->PeriodicVidPnTargetId = Backing->PeriodicVidPnTargetId;
    KeInitializeEvent(&Alias->CpuEvent, SynchronizationEvent, FALSE);
    InitializeListHead(&Alias->SyncObjListEntry);
    InitializeListHead(&Alias->DeviceSyncObjListEntry);
    InitializeListHead(&Alias->GlobalShareListEntry);
    InitializeListHead(&Alias->ViewListHead);
    InitializeListHead(&Alias->ViewListEntry);
    InitializeListHead(&Alias->StreamWaiterListHead);
    InitializeListHead(&Alias->PeriodicListEntry);
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    InitializeListHead(&Alias->KmdCpuEventListEntry);
#endif
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    ExInitializeRundownProtection(
        &Alias->MonitoredInterruptRundown);
    Alias->MonitoredEngineAffinity =
        Backing->MonitoredEngineAffinity;
#endif
    DxgkpSyncLinkView(Backing, Alias, Home);

    if (Alias->PublicType == D3DDDI_MONITORED_FENCE && CpuVa != NULL)
    {
        Status = DxgkpSyncMapViewPage(Alias, Backing);
        if (!NT_SUCCESS(Status))
        {
            InterlockedExchange(&Alias->Destroying, 1);
            DxgkpDereferenceSyncObject(Alias);
            return Status;
        }
    }

    Status = DxgkCreateOwnedHandle(DxgkHandleTypeSynchronizationObject, Alias, Device->Adapter, Alias->OwnerProcess, &Alias->Destroying, &Alias->TeardownClaimed, &Alias->Handle);
    if (!NT_SUCCESS(Status))
    {
        InterlockedExchange(&Alias->Destroying, 1);
        DxgkpDereferenceSyncObject(Alias);
        return Status;
    }

    ExAcquireFastMutex(&Device->DeviceMutex);
    if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
    {
        Status = InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 ? STATUS_DELETE_PENDING : STATUS_DEVICE_REMOVED;
        ExReleaseFastMutex(&Device->DeviceMutex);
        DxgkRemoveOwnedHandleObject(DxgkHandleTypeSynchronizationObject, Alias);
        InterlockedExchange(&Alias->Destroying, 1);
        DxgkpDereferenceSyncObject(Alias);
        return Status;
    }
    InsertTailList(&Device->SyncObjListHead, &Alias->DeviceSyncObjListEntry);
    /* Device teardown may free the alias as soon as this mutex drops, so
     * take what is returned while it is still held. */
    *ViewHandle = Alias->Handle;
    if (CpuVa != NULL)
        *CpuVa = Alias->MonitoredValueUserVa;
    if (GpuVa != NULL)
        *GpuVa = Alias->MonitoredValueGpuVa;
    ExReleaseFastMutex(&Device->DeviceMutex);
    return STATUS_SUCCESS;
}

static PDXGKRNL_DEVICE
DxgkpSyncReferenceOpenerDevice(
    _In_ PDXGKRNL_SYNC_OBJECT Backing)
{
    PDXGKRNL_ADAPTER Adapter = Backing->CoreAdapter;
    PDXGKRNL_DEVICE Device = NULL;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Backing->Device == NULL);
    if (Adapter == NULL || !DxgkReferenceAdapterObject(Adapter))
        return NULL;
    if (!DxgkSyncObjectOnAdapter(Backing, Adapter))
    {
        DxgkDereferenceAdapter(Adapter);
        return NULL;
    }
    (VOID)KeWaitForSingleObject(&Adapter->AdapterMutex, Executive, KernelMode, FALSE, NULL);
    for (Entry = Adapter->DeviceListHead.Flink; Entry != &Adapter->DeviceListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_DEVICE Candidate = CONTAINING_RECORD(Entry, DXGKRNL_DEVICE, DeviceListEntry);

        if (Candidate->OwnerProcess == PsGetCurrentProcess() &&
            InterlockedCompareExchange(&Candidate->ExecutionState, 0, 0) == D3DKMT_DEVICEEXECUTION_ACTIVE &&
            DxgkReferenceDevice(Candidate))
        {
            Device = Candidate;
            break;
        }
    }
    KeReleaseMutex(&Adapter->AdapterMutex, FALSE);
    ASSERT(Device == NULL || Device->Adapter == Adapter);
    DxgkDereferenceAdapter(Adapter);
    return Device;
}

/*
 * DxgkOpenSynchronizationObject
 *
 * Opens a shared synchronization object into the calling process's device.
 * The alias holds a reference on the authoritative object and observes the
 * same state, including the single monitored value page: a monitored fence
 * alias maps that page into the opening process and, on a GpuMmu adapter,
 * into its GPU address space, so both views read one fence value.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
NTAPI
DxgkOpenSynchronizationObject(
    _Inout_ D3DKMT_OPENSYNCHRONIZATIONOBJECT *pData)
{
    PDXGKRNL_DEVICE Device;
    PDXGKRNL_SYNC_OBJECT Backing = NULL;
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
    D3DKMT_HANDLE AliasHandle;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    UINT Index;

    PAGED_CODE();
    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    if (pData->hSharedHandle == 0)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < RTL_NUMBER_OF(pData->Reserved); ++Index)
    {
        if (pData->Reserved[Index] != 0)
            return STATUS_INVALID_PARAMETER;
    }
    pData->hSyncObject = 0;

    DxgkpSyncShareInitialize();
    ExAcquireFastMutex(&DxgkSyncShareLock);
    for (Entry = DxgkSyncShareListHead.Flink; Entry != &DxgkSyncShareListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_SYNC_OBJECT Candidate = CONTAINING_RECORD(Entry, DXGKRNL_SYNC_OBJECT, GlobalShareListEntry);

        if (Candidate->Shareable && Candidate->GlobalShareHandle == pData->hSharedHandle)
        {
            LONG RefCount = InterlockedCompareExchange(&Candidate->RefCount, 0, 0);

            ASSERT(Candidate->CoreAdapter != NULL);
            while (RefCount > 0)
            {
                LONG Seen = InterlockedCompareExchange(&Candidate->RefCount, RefCount + 1, RefCount);

                if (Seen == RefCount)
                {
                    Backing = Candidate;
                    break;
                }
                RefCount = Seen;
            }
            break;
        }
    }
    ExReleaseFastMutex(&DxgkSyncShareLock);
    if (Backing == NULL)
        return STATUS_INVALID_HANDLE;

    /* The alias belongs to a device the calling process owns on the backing
     * object's adapter; a process with no such device cannot open it. */
    Device = DxgkpSyncReferenceOpenerDevice(Backing);
    if (Device == NULL)
    {
        DxgkpDereferenceSyncObject(Backing);
        return STATUS_INVALID_HANDLE;
    }

    Flags = Backing->Flags;
    Flags.Shared = 0;
    Status = DxgkpSyncCreateView(Backing, Device, Flags, FALSE, &AliasHandle, NULL, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    pData->hSyncObject = AliasHandle;
    return STATUS_SUCCESS;
}

/* ========================================================================
 * NT-handle sharing
 *
 * A sync object created with Shared and NtSecuritySharing is exported by
 * D3DKMTShareObjects as an NT object that references the authoritative sync
 * object.  D3DKMTOpenSyncObjectFromNtHandle2 opens it on a device of the
 * calling process; the access granted to the NT handle decides whether that
 * view may wait on and signal the object.
 * ====================================================================== */

#define DXGK_SYNC_OPEN_RESERVED_FLAGS 0x7FFFF800UL

typedef struct _DXGKRNL_SHARED_SYNC_OBJECT
{
    PDXGKRNL_SYNC_OBJECT SyncObject;
} DXGKRNL_SHARED_SYNC_OBJECT, *PDXGKRNL_SHARED_SYNC_OBJECT;

static VOID
NTAPI
DxgkpDeleteSharedSyncObject(
    _In_ PVOID Object)
{
    PDXGKRNL_SHARED_SYNC_OBJECT SharedObject = Object;

    if (SharedObject->SyncObject != NULL)
    {
        ASSERT(SharedObject->SyncObject->CoreAdapter != NULL);
        DxgkpDereferenceSyncObject(SharedObject->SyncObject);
        SharedObject->SyncObject = NULL;
    }
}

POBJECT_TYPE
DxgkSyncSharedObjectType(VOID)
{
    return DxgkSharedSyncObjectType;
}

NTSTATUS
DxgkSyncSharedObjectsInitialize(VOID)
{
    OBJECT_TYPE_INITIALIZER TypeInitializer;
    UNICODE_STRING TypeName;

    if (DxgkSharedSyncObjectType != NULL)
        return STATUS_SUCCESS;
    RtlZeroMemory(&TypeInitializer, sizeof(TypeInitializer));
    RtlInitUnicodeString(&TypeName, L"DxgkSharedSyncObject");
    TypeInitializer.Length = sizeof(TypeInitializer);
    TypeInitializer.InvalidAttributes = OBJ_OPENLINK;
    TypeInitializer.GenericMapping.GenericRead = STANDARD_RIGHTS_READ | D3DDDI_SYNC_OBJECT_WAIT;
    TypeInitializer.GenericMapping.GenericWrite = STANDARD_RIGHTS_WRITE | D3DDDI_SYNC_OBJECT_SIGNAL;
    TypeInitializer.GenericMapping.GenericExecute = STANDARD_RIGHTS_EXECUTE | SYNCHRONIZE;
    TypeInitializer.GenericMapping.GenericAll = D3DDDI_SYNC_OBJECT_ALL_ACCESS;
    TypeInitializer.ValidAccessMask = D3DDDI_SYNC_OBJECT_ALL_ACCESS;
    TypeInitializer.PoolType = NonPagedPool;
    TypeInitializer.DefaultNonPagedPoolCharge = sizeof(DXGKRNL_SHARED_SYNC_OBJECT);
    TypeInitializer.UseDefaultObject = TRUE;
    TypeInitializer.SecurityRequired = TRUE;
    TypeInitializer.DeleteProcedure = DxgkpDeleteSharedSyncObject;
    return ObCreateObjectType(&TypeName, &TypeInitializer, NULL, &DxgkSharedSyncObjectType);
}

/*
 * DxgkSyncReferenceNtShared
 *
 * References the authoritative object behind a handle of the calling process
 * when it was created for NT-handle sharing.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkSyncReferenceNtShared(
    _In_ D3DKMT_HANDLE hSyncObject,
    _Out_ PDXGKRNL_SYNC_OBJECT *SyncObj)
{
    PAGED_CODE();
    if (!NT_SUCCESS(DxgkpReferenceSyncObjectByHandle(hSyncObject, PsGetCurrentProcess(), SyncObj)))
        return STATUS_INVALID_PARAMETER;
    if (!(*SyncObj)->Flags.NtSecuritySharing)
    {
        DxgkpDereferenceSyncObject(*SyncObj);
        *SyncObj = NULL;
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT((*SyncObj)->BackingSyncObject == NULL);
    ASSERT((*SyncObj)->CoreAdapter != NULL);
    return STATUS_SUCCESS;
}

/*
 * DxgkSyncOpenNtShared
 *
 * Opens on hDevice the object an NT handle carries next to a resource.  The
 * NT handle keeps its own reference.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkSyncOpenNtShared(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ D3DKMT_HANDLE hDevice,
    _Out_ D3DKMT_HANDLE *hSyncObject)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_DEVICE Device;

    PAGED_CODE();
    *hSyncObject = 0;
    ASSERT(SyncObj->Flags.NtSecuritySharing);
    if (!NT_SUCCESS(DxgkReferenceOwnedDeviceByHandle(hDevice, PsGetCurrentProcess(), &Adapter, &Device)))
        return STATUS_INVALID_PARAMETER;
    DxgkpSyncSelectOpeningDevice(SyncObj, &Device);
    if (!DxgkSyncObjectOnAdapter(SyncObj, Device->Adapter) || !DxgkpReferenceSyncObject(SyncObj))
    {
        DxgkDereferenceDevice(Device);
        return STATUS_INVALID_PARAMETER;
    }
    Flags = SyncObj->Flags;
    Flags.Shared = 0;
    return DxgkpSyncCreateView(SyncObj, Device, Flags, FALSE, hSyncObject, NULL, NULL);
}

/*
 * DxgkSyncShareNtObject
 *
 * D3DKMTShareObjects for one sync object handle of the calling process.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkSyncShareNtObject(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PHANDLE NtHandle)
{
    PDXGKRNL_SHARED_SYNC_OBJECT SharedObject;
    PDXGKRNL_SYNC_OBJECT SyncObj;
    NTSTATUS Status;

    PAGED_CODE();
    *NtHandle = NULL;
    if (DxgkSharedSyncObjectType == NULL)
        return STATUS_DEVICE_NOT_READY;
    Status = DxgkSyncReferenceNtShared(hSyncObject, &SyncObj);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObCreateObject(KernelMode, DxgkSharedSyncObjectType, ObjectAttributes, KernelMode, NULL,
                            sizeof(*SharedObject), 0, 0, (PVOID *)&SharedObject);
    if (!NT_SUCCESS(Status))
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return Status;
    }
    ASSERT(SyncObj->CoreAdapter != NULL);
    SharedObject->SyncObject = SyncObj;
    return ObInsertObject(SharedObject, NULL, DesiredAccess, 0, NULL, NtHandle);
}

static NTSTATUS
DxgkpSyncReferenceNtShared(
    _In_ HANDLE NtHandle,
    _Out_ PDXGKRNL_SYNC_OBJECT *SyncObj,
    _Out_opt_ ACCESS_MASK *GrantedAccess)
{
    PDXGKRNL_SHARED_SYNC_OBJECT SharedObject;
    OBJECT_HANDLE_INFORMATION HandleInformation;
    NTSTATUS Status;

    *SyncObj = NULL;
    if (DxgkSharedSyncObjectType == NULL)
        return STATUS_DEVICE_NOT_READY;
    Status = ObReferenceObjectByHandle(NtHandle, READ_CONTROL, DxgkSharedSyncObjectType, UserMode,
                                       (PVOID *)&SharedObject, &HandleInformation);
    if (!NT_SUCCESS(Status))
        return Status;
    *SyncObj = SharedObject->SyncObject;
    if (*SyncObj != NULL && !DxgkpReferenceSyncObject(*SyncObj))
        *SyncObj = NULL;
    if (*SyncObj == NULL)
    {
        ObDereferenceObject(SharedObject);
        return STATUS_DELETE_PENDING;
    }
    if (GrantedAccess != NULL)
        *GrantedAccess = HandleInformation.GrantedAccess;
    ObDereferenceObject(SharedObject);
    return STATUS_SUCCESS;
}

/*
 * DxgkSyncOpenFromNtHandle
 *
 * D3DKMTOpenSyncObjectFromNtHandle: the device-less open.  Windows 11 refuses
 * it for monitored fences, which need the device form.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkSyncOpenFromNtHandle(
    _In_ HANDLE NtHandle,
    _Out_ D3DKMT_HANDLE *hSyncObject)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PDXGKRNL_DEVICE Device;
    ACCESS_MASK GrantedAccess;
    NTSTATUS Status;

    PAGED_CODE();
    *hSyncObject = 0;
    Status = DxgkpSyncReferenceNtShared(NtHandle, &SyncObj, &GrantedAccess);
    if (!NT_SUCCESS(Status))
        return Status;
    if (SyncObj->PublicType == D3DDDI_MONITORED_FENCE || SyncObj->PublicType == D3DDDI_PERIODIC_MONITORED_FENCE)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_PARAMETER;
    }
    Device = DxgkpSyncReferenceOpenerDevice(SyncObj);
    if (Device == NULL)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_HANDLE;
    }
    Flags = SyncObj->Flags;
    Flags.Shared = 0;
    Flags.NoSignal = (GrantedAccess & D3DDDI_SYNC_OBJECT_SIGNAL) == 0;
    Flags.NoWait = (GrantedAccess & D3DDDI_SYNC_OBJECT_WAIT) == 0;
    return DxgkpSyncCreateView(SyncObj, Device, Flags, FALSE, hSyncObject, NULL, NULL);
}

/*
 * DxgkSyncOpenFromNtHandle2
 *
 * D3DKMTOpenSyncObjectFromNtHandle2: opens the shared object on hDevice.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkSyncOpenFromNtHandle2(
    _In_ HANDLE NtHandle,
    _In_ D3DKMT_HANDLE hDevice,
    _In_ UINT FlagsValue,
    _Out_ D3DKMT_HANDLE *hSyncObject,
    _Out_ PVOID *CpuVa,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *GpuVa)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_DEVICE Device;
    ACCESS_MASK GrantedAccess;
    NTSTATUS Status;

    PAGED_CODE();
    *hSyncObject = 0;
    *CpuVa = NULL;
    *GpuVa = 0;
    if ((FlagsValue & DXGK_SYNC_OPEN_RESERVED_FLAGS) != 0)
        return STATUS_INVALID_PARAMETER;
    Status = DxgkReferenceOwnedDeviceByHandle(hDevice, PsGetCurrentProcess(), &Adapter, &Device);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_PARAMETER;
    Status = DxgkpSyncReferenceNtShared(NtHandle, &SyncObj, &GrantedAccess);
    if (!NT_SUCCESS(Status))
    {
        DxgkDereferenceDevice(Device);
        return Status;
    }
    Flags.Value = FlagsValue;
    Flags.NoSignal = (GrantedAccess & D3DDDI_SYNC_OBJECT_SIGNAL) == 0;
    Flags.NoWait = (GrantedAccess & D3DDDI_SYNC_OBJECT_WAIT) == 0;
    Flags.Shared = 0;
    Flags.NtSecuritySharing = SyncObj->Flags.NtSecuritySharing;
    DxgkpSyncSelectOpeningDevice(SyncObj, &Device);
    /* TODO: CrossAdapter opens on another adapter */
    if (!DxgkSyncObjectOnAdapter(SyncObj, Device->Adapter) ||
        Flags.NoGPUAccess != SyncObj->Flags.NoGPUAccess ||
        SyncObj->PublicType == D3DDDI_PERIODIC_MONITORED_FENCE)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        DxgkDereferenceDevice(Device);
        return STATUS_INVALID_PARAMETER;
    }
    return DxgkpSyncCreateView(SyncObj, Device, Flags, FALSE, hSyncObject, CpuVa, GpuVa);
}

/*
 * DxgkpSyncResolveShared
 *
 * An opened alias holds no fence state of its own: the object created with
 * the Shared flag remains authoritative, including the single monitored value
 * page both views observe.  Every state operation therefore runs against the
 * backing object, while admission still checks the access flags of the view
 * the caller actually holds.
 */
static PDXGKRNL_SYNC_OBJECT
DxgkpSyncResolveShared(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    while (SyncObj != NULL && SyncObj->BackingSyncObject != NULL)
        SyncObj = SyncObj->BackingSyncObject;
    return SyncObj;
}

/*
 * DxgkSyncObjectIsMonitoredFence
 *
 * TRUE when the handle names, in the calling process, a monitored fence the
 * CPU may wait on and signal.  A periodic monitored fence advances on
 * v-blank and is never signalled, so it does not qualify.
 */
BOOLEAN
DxgkSyncObjectIsMonitoredFence(
    _In_ D3DKMT_HANDLE hSyncObject)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PDXGKRNL_SYNC_OBJECT Resolved;
    BOOLEAN Result;
    PVOID Object;

    if (!NT_SUCCESS(DxgkReferenceOwnedHandle(hSyncObject, DxgkHandleTypeSynchronizationObject, PsGetCurrentProcess(), DxgkpReferenceSyncObject, &Object)))
        return FALSE;
    SyncObj = Object;
    Resolved = DxgkpSyncResolveShared(SyncObj);
    Result = Resolved != NULL &&
             Resolved->Info.Type == D3DDDI_MONITORED_FENCE &&
             !Resolved->Periodic;
    DxgkpDereferenceSyncObject(SyncObj);
    return Result;
}

NTSTATUS
NTAPI
DxgkCreateSynchronizationObject2Core(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ CONST D3DDDI_SYNCHRONIZATIONOBJECTINFO2 *Info,
    _Out_ D3DKMT_HANDLE *SyncObjectHandle)
{
    return DxgkpCreateSynchronizationObjectInternal(hDevice, Info, FALSE, SyncObjectHandle);
}

/*
 * DxgkCreateSynchronizationObject
 *
 * Creates a first-generation synchronization object while retaining the same
 * normalized lifetime and initial-state representation used by Create2.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
NTAPI
DxgkCreateSynchronizationObject(
    _Inout_ D3DKMT_CREATESYNCHRONIZATIONOBJECT *pCreateSyncObject)
{
    D3DDDI_SYNCHRONIZATIONOBJECTINFO2 Info;

    if (pCreateSyncObject == NULL)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Type = pCreateSyncObject->Info.Type;
    if (Info.Type == D3DDDI_SYNCHRONIZATION_MUTEX)
        Info.SynchronizationMutex.InitialState = pCreateSyncObject->Info.SynchronizationMutex.InitialState;
    else if (Info.Type == D3DDDI_SEMAPHORE)
    {
        Info.Semaphore.MaxCount = pCreateSyncObject->Info.Semaphore.MaxCount;
        Info.Semaphore.InitialCount = pCreateSyncObject->Info.Semaphore.InitialCount;
    }
    return DxgkpCreateSynchronizationObjectInternal(pCreateSyncObject->hDevice, &Info, TRUE, &pCreateSyncObject->hSyncObject);
}

/*
 * DxgkDestroySynchronizationObject
 *
 * Destroys a previously created sync object.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
NTAPI
DxgkDestroySynchronizationObject(
    _In_ D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *pDestroySyncObject)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PVOID Object;
    NTSTATUS DestroyStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    PAGED_CODE();

    if (pDestroySyncObject == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = DxgkDetachOwnedHandle(pDestroySyncObject->hSyncObject, DxgkHandleTypeSynchronizationObject, PsGetCurrentProcess(), &Object);
    if (!NT_SUCCESS(Status))
        return Status;
    SyncObj = Object;
    ASSERT(InterlockedCompareExchange(&SyncObj->TeardownClaimed, 1, 1) == 1);
    ExAcquireFastMutex(&SyncObj->Device->DeviceMutex);
    if (DxgkpIsListEntryLinked(&SyncObj->DeviceSyncObjListEntry))
    {
        RemoveEntryList(&SyncObj->DeviceSyncObjListEntry);
        InitializeListHead(&SyncObj->DeviceSyncObjListEntry);
    }
    ExReleaseFastMutex(&SyncObj->Device->DeviceMutex);
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    DestroyStatus = DxgkpDestroyKmdCpuEvent(SyncObj);
#endif
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    DxgkpSyncUnregisterMonitoredFence(SyncObj);
#endif
    DxgkSyncWaitCoreCancelObject(&SyncObj->Device->SyncWaitRegistry, SyncObj, STATUS_DELETE_PENDING);
    DxgkpSyncCancelViewWaits(SyncObj, STATUS_DELETE_PENDING);
    DxgkpSyncDestroyPeriodicNotification(SyncObj);
    KeSetEvent(&SyncObj->CpuEvent, IO_NO_INCREMENT, FALSE);

    DXGKRNL_TRACE("DxgkDestroySynchronizationObject: handle=0x%X\n", pDestroySyncObject->hSyncObject);

    DxgkpDereferenceSyncObject(SyncObj);
    return DestroyStatus;
}

/*
 * DxgkSignalSynchronizationObject
 *
 * Inserts a signal marker in the specified GPU context stream.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
NTAPI
DxgkSignalSynchronizationObject(
    _In_ D3DKMT_SIGNALSYNCHRONIZATIONOBJECT *pSignalSyncObject)
{
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_DEVICE Device;
    PDXGKRNL_CONTEXT Context;
    NTSTATUS Status;

    PAGED_CODE();

    if (pSignalSyncObject == NULL)
        return STATUS_INVALID_PARAMETER;

    if (pSignalSyncObject->ObjectCount == 0 || pSignalSyncObject->ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED)
        return STATUS_INVALID_PARAMETER;
    if ((pSignalSyncObject->Flags.Value & ~DXGK_CONTEXT_SYNC_SIGNAL_AT_SUBMISSION) != 0)
        return STATUS_INVALID_PARAMETER;

    Status = DxgkReferenceContextByHandle(pSignalSyncObject->hContext, PsGetCurrentProcess(), &Adapter, &Device, &Context);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Context->Device == Device && Device->Adapter == Adapter);
    Status = DxgkContextOrderAdmitSignal(&Context, 1, DxgkContextSyncOperationLegacySignal, pSignalSyncObject->ObjectHandleArray, pSignalSyncObject->ObjectCount, pSignalSyncObject->Flags.Value, 0, NULL, UserMode);
    DxgkDereferenceContext(Context);
    return Status;
}

/*
 * DxgkWaitForSynchronizationObject
 *
 * Inserts a wait marker in the specified GPU context stream.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
NTAPI
DxgkWaitForSynchronizationObject(
    _In_ D3DKMT_WAITFORSYNCHRONIZATIONOBJECT *pWaitSyncObject)
{
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_DEVICE Device;
    PDXGKRNL_CONTEXT Context;
    NTSTATUS Status;

    PAGED_CODE();

    if (pWaitSyncObject == NULL)
        return STATUS_INVALID_PARAMETER;

    if (pWaitSyncObject->ObjectCount == 0 || pWaitSyncObject->ObjectCount > D3DDDI_MAX_OBJECT_WAITED_ON)
        return STATUS_INVALID_PARAMETER;

    Status = DxgkReferenceContextByHandle(pWaitSyncObject->hContext, PsGetCurrentProcess(), &Adapter, &Device, &Context);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Context->Device == Device && Device->Adapter == Adapter);
    Status = DxgkContextOrderAdmitWait(Context, DxgkContextSyncOperationLegacyWait, pWaitSyncObject->ObjectHandleArray, pWaitSyncObject->ObjectCount, 0, NULL, UserMode);
    DxgkDereferenceContext(Context);
    return Status;
}

/*
 * DxgkSyncObjectCpuSignal / DxgkSyncObjectCpuWait
 *
 * Monitored-fence CPU signal/wait primitives backing
 * D3DKMTSignalSynchronizationObjectFromCpu / WaitForSynchronizationObjectFromCpu.
 * They operate on a single sync object by handle so the per-object array
 * marshalling (and user-pointer SEH capture) stays in the d3dkmt.c dispatch.
 *
 * IRQL: PASSIVE_LEVEL
 */
static NTSTATUS
NTAPI
DxgkpSyncPublishAdmission(
    _In_opt_ PVOID Context)
{
    PDXGKRNL_SYNC_PUBLISH_ADMISSION Admission = Context;
    ULONG Index;

    if (Admission == NULL || Admission->Registry == NULL || Admission->Objects == NULL || Admission->ObjectCount == 0)
        return STATUS_INVALID_PARAMETER;
    if (Admission->PublicCpuSignal && Admission->Device != NULL && (InterlockedCompareExchange(&Admission->Device->Destroying, 0, 0) != 0 || !DxgkDeviceMemoryAvailable(Admission->Device)))
        return STATUS_DEVICE_REMOVED;
    for (Index = 0; Index < Admission->ObjectCount; ++Index)
    {
        PDXGKRNL_SYNC_OBJECT SyncObj = Admission->Objects[Index];
        BOOLEAN InternalPeriodic =
            !Admission->PublicCpuSignal &&
            SyncObj != NULL &&
            SyncObj->PublicType == D3DDDI_PERIODIC_MONITORED_FENCE;

        if (SyncObj == NULL || DxgkpSyncHomeRegistry(SyncObj) != Admission->Registry ||
            (SyncObj->PublicType != D3DDDI_MONITORED_FENCE &&
             !InternalPeriodic) ||
            SyncObj->MonitoredValueKernelVa == NULL)
            return STATUS_INVALID_PARAMETER;
        if (Admission->PublicCpuSignal && InterlockedCompareExchange(&SyncObj->Destroying, 0, 0) != 0)
            return STATUS_DELETE_PENDING;
        if (Admission->PublicCpuSignal && !Admission->AllowFenceRewind && Admission->FenceValues != NULL)
        {
            UINT64 ObservedPage = (UINT64)InterlockedCompareExchange64((volatile LONG64 *)SyncObj->MonitoredValueKernelVa, 0, 0);

            if (Admission->FenceValues[Index] < ObservedPage)
                return STATUS_INVALID_PARAMETER;
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpSyncPublishDeviceBatch(
    _In_reads_(ObjectCount) PDXGKRNL_SYNC_OBJECT *Objects,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_ BOOLEAN AllowFenceRewind,
    _In_ BOOLEAN PublicCpuSignal)
{
    DXGK_SYNC_WAIT_CORE_UPDATE Updates[D3DDDI_MAX_OBJECT_SIGNALED];
    DXGKRNL_SYNC_PUBLISH_ADMISSION Admission;
    PDXGKRNL_DEVICE Device = Objects[0]->Device;
    PDXGK_SYNC_WAIT_CORE_REGISTRY Registry = DxgkpSyncHomeRegistry(Objects[0]);
    NTSTATUS Status;
    ULONG Index;

    C_ASSERT(DXGK_SYNC_WAIT_CORE_MAX_BATCH >= D3DDDI_MAX_OBJECT_SIGNALED);

    for (Index = 0; Index < ObjectCount; ++Index)
    {
        Updates[Index].Object = Objects[Index];
        Updates[Index].FenceValue = &Objects[Index]->FenceValue;
        Updates[Index].PublishedValue = (volatile UINT64 *)Objects[Index]->MonitoredValueKernelVa;
        Updates[Index].NewValue = FenceValues[Index];
    }
    Admission.Device = Device;
    Admission.Registry = Registry;
    Admission.Objects = Objects;
    Admission.FenceValues = FenceValues;
    Admission.ObjectCount = ObjectCount;
    Admission.AllowFenceRewind = AllowFenceRewind;
    Admission.PublicCpuSignal = PublicCpuSignal;
    Status = DxgkSyncWaitCorePublishBatch(Registry, Updates, ObjectCount, AllowFenceRewind, DxgkpSyncPublishAdmission, &Admission);
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < ObjectCount; ++Index)
        {
            if (PublicCpuSignal && AllowFenceRewind)
                InterlockedExchange64(&Objects[Index]->FenceQueuedValue, (LONG64)FenceValues[Index]);
            KeSetEvent(&Objects[Index]->CpuEvent, IO_NO_INCREMENT, FALSE);
            DxgkSyncWakeViews(Objects[Index]);
        }
        if (PublicCpuSignal && Device != NULL)
            DxgkContextOrderWakeDevice(Device);
    }
    return Status;
}

/* A fence its device's failure moved to the maximum value stays there: a later signal succeeds without an effect. */
static BOOLEAN
DxgkpSyncMovedByFailure(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj)
{
    ASSERT(SyncObj != NULL);
    return InterlockedCompareExchange(&SyncObj->TdrAffected, 0, 0) != 0 &&
           !SyncObj->Flags.NoSignal &&
           !SyncObj->Flags.NoSignalMaxValueOnTdr &&
           (UINT64)InterlockedCompareExchange64(&SyncObj->FenceValue, 0, 0) == ~0ull;
}

/*
 * A batch normally names objects of one device.  A context or CPU signal
 * through an opened view also names objects created on other devices of the
 * adapter; each device's objects publish under that device's wait registry
 * and a shared object's core under its own.
 */
NTSTATUS
DxgkSyncPublishFenceBatch(
    _In_reads_(ObjectCount) PDXGKRNL_SYNC_OBJECT *Objects,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_ BOOLEAN AllowFenceRewind,
    _In_ BOOLEAN PublicCpuSignal)
{
    PDXGKRNL_SYNC_OBJECT GroupObjects[D3DDDI_MAX_OBJECT_SIGNALED];
    UINT64 GroupValues[D3DDDI_MAX_OBJECT_SIGNALED];
    BOOLEAN Published[D3DDDI_MAX_OBJECT_SIGNALED];
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG GroupCount;
    ULONG First;
    ULONG Index;

    if (Objects == NULL || FenceValues == NULL || ObjectCount == 0 || ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED || Objects[0] == NULL)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < ObjectCount; ++Index)
    {
        if (Objects[Index] == NULL || DxgkpSyncAdapterOf(Objects[Index]) == NULL ||
            DxgkpSyncAdapterOf(Objects[Index]) != DxgkpSyncAdapterOf(Objects[0]))
            return STATUS_INVALID_PARAMETER;
        Published[Index] = DxgkpSyncMovedByFailure(Objects[Index]);
    }
    for (First = 0; First < ObjectCount; ++First)
    {
        if (Published[First])
            continue;
        GroupCount = 0;
        for (Index = First; Index < ObjectCount; ++Index)
        {
            if (Published[Index] || DxgkpSyncHomeRegistry(Objects[Index]) != DxgkpSyncHomeRegistry(Objects[First]))
                continue;
            GroupObjects[GroupCount] = Objects[Index];
            GroupValues[GroupCount] = FenceValues[Index];
            ++GroupCount;
            Published[Index] = TRUE;
        }
        /* FIXME: a refusal in a later device group leaves the earlier groups published */
        Status = DxgkpSyncPublishDeviceBatch(GroupObjects, GroupValues, GroupCount, AllowFenceRewind, PublicCpuSignal);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return Status;
}

static NTSTATUS
DxgkpSyncObjectPublishRetiredFenceMeasured(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ UINT64 FenceValue)
{
    PDXGKRNL_SYNC_OBJECT Objects[1];
    UINT64 FenceValues[1];

    Objects[0] = SyncObj;
    FenceValues[0] = FenceValue;
    return DxgkSyncPublishFenceBatch(Objects, FenceValues, RTL_NUMBER_OF(Objects), FALSE, FALSE);
}

static NTSTATUS
DxgkpSyncObjectPublishRetiredFence(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ UINT64 FenceValue)
{
    DPT_SCOPE Trace = DptBegin(&g_DxgPresentTrace, DPT_SIGNAL);
    NTSTATUS Result = DxgkpSyncObjectPublishRetiredFenceMeasured(SyncObj, FenceValue);

    if (SyncObj->MonitoredValueKernelVa != NULL)
        Result = DxgkSyncWaitCoreRetiredStatus(Result, &SyncObj->FenceValue, FenceValue);
    DptEnd(&g_DxgPresentTrace, Trace, NT_SUCCESS(Result), 0);
    /* A context stream may be parked on this fence, and nothing else may wake it. */
    if (NT_SUCCESS(Result))
        DxgkContextOrderQueueDeviceWake(SyncObj->Device);
    return Result;
}

static NTSTATUS
NTAPI
DxgkpFenceWaitAdmission(
    _In_ PDXGK_SYNC_WAIT_CORE_REQUEST CoreRequest,
    _In_opt_ PVOID Context);

VOID
NTAPI
DxgkTdrResetDeviceSynchronizationObjects(
    _In_ PDXGKRNL_DEVICE Device)
{
    PLIST_ENTRY SyncLink;

    PAGED_CODE();
    ASSERT(Device != NULL);

    ExAcquireFastMutex(&Device->DeviceMutex);
    for (SyncLink = Device->SyncObjListHead.Flink; SyncLink != &Device->SyncObjListHead; SyncLink = SyncLink->Flink)
    {
        PDXGKRNL_SYNC_OBJECT SyncObj = CONTAINING_RECORD(SyncLink, DXGKRNL_SYNC_OBJECT, DeviceSyncObjListEntry);
        PDXGKRNL_SYNC_OBJECT State = DxgkpSyncResolveShared(SyncObj);

        ASSERT(State != NULL);
        ASSERT(SyncObj->Device == Device);
        InterlockedExchange(&SyncObj->TdrAffected, 1);
        InterlockedExchange(&State->TdrAffected, 1);
        if (State->MonitoredValueKernelVa != NULL && !State->Flags.NoSignal && !State->Flags.NoSignalMaxValueOnTdr)
        {
            (VOID)DxgkpSyncObjectPublishRetiredFence(State, (UINT64)-1);
        }
        else
        {
            KeSetEvent(&State->CpuEvent, IO_NO_INCREMENT, FALSE);
            if (SyncObj->PublicType == D3DDDI_CPU_NOTIFICATION &&
                SyncObj->CpuNotificationEvent != NULL
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
                && !SyncObj->Flags.SignalByKmd
#endif
                )
                KeSetEvent(SyncObj->CpuNotificationEvent, IO_NO_INCREMENT, FALSE);
        }
    }
    /* A program's waits stay: it can still signal the fences that kept their value. */
    DxgkSyncWaitCoreCancelAdmitted(&Device->SyncWaitRegistry, DxgkpFenceWaitAdmission, STATUS_DEVICE_REMOVED);
    ExReleaseFastMutex(&Device->DeviceMutex);
    DxgkContextOrderWakeDevice(Device);
}

VOID
NTAPI
DxgkTdrResetAdapterSynchronizationObjects(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PLIST_ENTRY DeviceLink;

    PAGED_CODE();
    if (Adapter == NULL)
        return;

    (VOID)KeWaitForSingleObject(&Adapter->AdapterMutex, Executive, KernelMode, FALSE, NULL);
    for (DeviceLink = Adapter->DeviceListHead.Flink; DeviceLink != &Adapter->DeviceListHead; DeviceLink = DeviceLink->Flink)
    {
        PDXGKRNL_DEVICE Device = CONTAINING_RECORD(DeviceLink, DXGKRNL_DEVICE, DeviceListEntry);

        DxgkDeviceSetExecutionState(Device, D3DKMT_DEVICEEXECUTION_RESET);
        DxgkTdrResetDeviceSynchronizationObjects(Device);
    }
    KeReleaseMutex(&Adapter->AdapterMutex, FALSE);
}

NTSTATUS
NTAPI
DxgkSyncObjectCpuSignal(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 FenceValue)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS ViewFlags;
    PDXGKRNL_DEVICE ViewDevice;
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PDXGKRNL_SYNC_OBJECT Objects[1];
    UINT64 FenceValues[1];
    NTSTATUS Status;

    PAGED_CODE();

    Status = DxgkpReferenceSyncObjectView(hSyncObject, PsGetCurrentProcess(), &SyncObj, &ViewDevice, &ViewFlags);
    if (!NT_SUCCESS(Status))
        return Status;

    if ((hDevice != 0 && (ViewDevice == NULL || ViewDevice->Handle != hDevice)) || SyncObj->PublicType != D3DDDI_MONITORED_FENCE || SyncObj->MonitoredValueKernelVa == NULL)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_PARAMETER;
    }
    if (ViewFlags.NoSignal)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_ACCESS_DENIED;
    }
    Objects[0] = SyncObj;
    FenceValues[0] = FenceValue;
    Status = DxgkSyncPublishFenceBatch(Objects, FenceValues, RTL_NUMBER_OF(Objects), FALSE, TRUE);
    DxgkpDereferenceSyncObject(SyncObj);
    return Status;
}

NTSTATUS
NTAPI
DxgkSyncObjectCpuSignalBatch(
    _In_ PDXGKRNL_DEVICE Device,
    _In_reads_(ObjectCount) CONST D3DKMT_HANDLE *ObjectHandles,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_ D3DDDICB_SIGNALFLAGS Flags)
{
    PDXGKRNL_SYNC_OBJECT Objects[D3DDDI_MAX_OBJECT_SIGNALED];
    NTSTATUS Status;

    PAGED_CODE();
    if (Device == NULL || ObjectHandles == NULL || FenceValues == NULL || ObjectCount == 0 || ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED)
        return STATUS_INVALID_PARAMETER;
    if ((Flags.Value & ~DXGK_CPU_SIGNAL_ALLOW_FENCE_REWIND) != 0)
        return STATUS_NOT_SUPPORTED;
    Status = DxgkpReferenceMonitoredFenceArray(Device, ObjectHandles, ObjectCount, TRUE, Objects);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DxgkSyncPublishFenceBatch(Objects, FenceValues, ObjectCount, Flags.AllowFenceRewind != 0, TRUE);
    DxgkpReleaseSyncObjectArray(Objects, ObjectCount);
    return Status;
}

/*
 * DxgkSyncObjectGpuRetireSignal
 *
 * GPU-retire flavour of DxgkSyncObjectCpuSignal: monotonic (max) — tracked
 * submissions on independent nodes may retire out of global fence order and
 * must never rewind the monitored fence's CPU-visible value.
 */
NTSTATUS
NTAPI
DxgkSyncObjectGpuRetireSignal(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 FenceValue)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    NTSTATUS Status;

    PAGED_CODE();

    Status = DxgkpReferenceSyncObjectByHandle(hSyncObject, NULL, &SyncObj);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = SyncObj->Flags.NoSignal ? STATUS_ACCESS_DENIED : DxgkpSyncObjectPublishRetiredFence(SyncObj, FenceValue);
    DxgkpDereferenceSyncObject(SyncObj);
    return Status;
}

/*
 * Retain a monitored fence across an in-flight tracked submission.  The
 * public handle may be destroyed as soon as the packet is submitted; the
 * object and its value page must nevertheless survive until retire/cancel.
 */
NTSTATUS
NTAPI
DxgkSyncObjectReferenceTrackedSignal(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ PDXGKRNL_DEVICE Device,
    _Outptr_ PVOID *Reference)
{
    PDXGKRNL_SYNC_OBJECT SyncObj;
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();
    if (Device == NULL || Reference == NULL)
        return STATUS_INVALID_PARAMETER;
    *Reference = NULL;

    Status = DxgkReferenceOwnedHandle(hSyncObject, DxgkHandleTypeSynchronizationObject, PsGetCurrentProcess(), DxgkpReferenceSyncObject, &Object);
    if (!NT_SUCCESS(Status))
        return Status;
    SyncObj = Object;
    if (SyncObj->Device != Device)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_HANDLE;
    }
    if (SyncObj->PublicType != D3DDDI_MONITORED_FENCE || DxgkpSyncResolveShared(SyncObj)->MonitoredValueKernelVa == NULL)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_NOT_SUPPORTED;
    }
    if (SyncObj->Flags.NoSignal)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_ACCESS_DENIED;
    }

    *Reference = SyncObj;
    return STATUS_SUCCESS;
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
NTSTATUS
NTAPI
DxgkSyncObjectQueryTrackedSignalAddress(
    _In_ PVOID Reference,
    _In_ PDXGKRNL_DEVICE Device,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *GpuVa)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = Reference;

    PAGED_CODE();
    if (SyncObj == NULL ||
        Device == NULL ||
        GpuVa == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    *GpuVa = 0;
    if (SyncObj->Device != Device ||
        SyncObj->PublicType != D3DDDI_MONITORED_FENCE ||
        DxgkpSyncResolveShared(SyncObj)->MonitoredValueKernelVa == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }
    if (SyncObj->Flags.NoSignal)
        return STATUS_ACCESS_DENIED;
    if (SyncObj->MonitoredValueGpuVa == 0 ||
        SyncObj->Flags.NoGPUAccess)
    {
        return STATUS_NOT_SUPPORTED;
    }
    *GpuVa = SyncObj->MonitoredValueGpuVa;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DxgkSyncObjectDuplicateTrackedSignal(
    _In_ PVOID Reference,
    _In_ PDXGKRNL_DEVICE Device,
    _Outptr_ PVOID *DuplicateReference)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = Reference;

    PAGED_CODE();
    if (SyncObj == NULL ||
        Device == NULL ||
        DuplicateReference == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    *DuplicateReference = NULL;

    /*
     * Reference is already a live owner, so the object cannot reach zero
     * while this duplicate is taken.  Do not re-test Destroying here: the
     * public handle may be closed after BuildPagingBuffer captured the fence
     * address, and that close must not invalidate the packet/page lifetime.
     */
    ASSERT(InterlockedCompareExchange(
               &SyncObj->RefCount, 0, 0) > 0);
    InterlockedIncrement(&SyncObj->RefCount);
    KeMemoryBarrier();
    if (SyncObj->Device != Device ||
        SyncObj->PublicType != D3DDDI_MONITORED_FENCE ||
        DxgkpSyncResolveShared(SyncObj)->MonitoredValueKernelVa == NULL)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_HANDLE;
    }
    if (SyncObj->Flags.NoSignal)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_ACCESS_DENIED;
    }

    /*
     * A retained reference is also used by the CPU-retire fallback when the
     * monitored page has no usable GPU address.  Address suitability was
     * already established by QueryTrackedSignalAddress before a submission
     * can set SignalWrittenByGpu.
     */
    *DuplicateReference = SyncObj;
    return STATUS_SUCCESS;
}
#endif

VOID
NTAPI
DxgkSyncObjectPublishTrackedSignal(
    _In_opt_ PVOID Reference,
    _In_ UINT64 FenceValue)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = Reference;

    if (SyncObj != NULL)
        (VOID)DxgkpSyncObjectPublishRetiredFence(DxgkpSyncResolveShared(SyncObj), FenceValue);
}

VOID
NTAPI
DxgkSyncObjectReleaseTrackedSignal(
    _In_opt_ PVOID Reference,
    _In_ BOOLEAN Completed,
    _In_ UINT64 FenceValue)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = Reference;

    PAGED_CODE();
    if (SyncObj == NULL)
        return;
    if (Completed)
        DxgkSyncObjectPublishTrackedSignal(SyncObj, FenceValue);
    DxgkpDereferenceSyncObject(SyncObj);
}

static VOID
DxgkpSyncRefreshFromPage(
    _In_ PDXGKRNL_SYNC_OBJECT Object)
{
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    if (InterlockedCompareExchange(&Object->Destroying, 0, 0) == 0 &&
        ExAcquireRundownProtection(&Object->MonitoredInterruptRundown))
    {
        if (Object->MonitoredValueKernelVa != NULL &&
            !Object->Flags.NoSignal)
        {
            UINT64 ObservedValue;

            KeMemoryBarrier();
            ObservedValue = (UINT64)InterlockedCompareExchange64(
                                (volatile LONG64 *)Object->MonitoredValueKernelVa, 0, 0);
            if (ObservedValue > (UINT64)InterlockedCompareExchange64(&Object->FenceValue, 0, 0))
                (VOID)DxgkpSyncObjectPublishRetiredFence(Object, ObservedValue);
        }
        ExReleaseRundownProtection(&Object->MonitoredInterruptRundown);
    }
#else
    UNREFERENCED_PARAMETER(Object);
#endif
}

static BOOLEAN
DxgkpCpuWaitReached(
    _In_ const DXGKRNL_CPU_WAIT_REQUEST *Request,
    _In_ BOOLEAN WaitAny)
{
    ULONG Index;

    ASSERT(Request->ObjectCount != 0);
    for (Index = 0; Index < Request->ObjectCount; ++Index)
    {
        const BOOLEAN Reached = (UINT64)InterlockedCompareExchange64(&Request->Objects[Index]->FenceValue, 0, 0) >= Request->Targets[Index].TargetValue;

        if (Reached == WaitAny)
            return WaitAny;
    }
    return !WaitAny;
}

NTSTATUS
NTAPI
DxgkSyncObjectCpuWaitBatch(
    _In_ PDXGKRNL_DEVICE Device,
    _In_reads_(ObjectCount) CONST D3DKMT_HANDLE *ObjectHandles,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_opt_ HANDLE AsyncEventHandle,
    _In_ BOOLEAN WaitAny,
    _In_ KPROCESSOR_MODE WaitMode)
{
    PDXGKRNL_CPU_WAIT_REQUEST Request;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();
    if (Device == NULL || ObjectHandles == NULL || FenceValues == NULL || ObjectCount == 0 || ObjectCount > D3DDDI_MAX_OBJECT_WAITED_ON)
        return STATUS_INVALID_PARAMETER;
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), TAG_DXGK_SYNC);
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->ReferenceCount = 1;
    Request->Device = Device;
    /*
     * The event is taken first so a refused batch can still signal it: Windows
     * 11 wakes the caller's event even when it rejects the wait request, and an
     * application that waits on the event after a failed call would otherwise
     * hang here while it proceeds there.
     */
    if (AsyncEventHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(AsyncEventHandle, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (PVOID *)&Request->CompletionEvent, NULL);
        if (!NT_SUCCESS(Status))
        {
            DxgkpCpuWaitRequestDereference(Request);
            return Status;
        }
        Request->EventObjectReferenced = TRUE;
    }
    else
    {
        KeInitializeEvent(&Request->SynchronousEvent, NotificationEvent, FALSE);
        Request->CompletionEvent = &Request->SynchronousEvent;
    }
    Status = DxgkpReferenceMonitoredFenceArray(Device, ObjectHandles, ObjectCount, FALSE, Request->Objects);
    if (!NT_SUCCESS(Status))
    {
        if (Request->EventObjectReferenced)
            KeSetEvent(Request->CompletionEvent, IO_NO_INCREMENT, FALSE);
        DxgkpCpuWaitRequestDereference(Request);
        return Status;
    }
    Request->ObjectCount = ObjectCount;
    for (Index = 0; Index < ObjectCount; ++Index)
    {
        DxgkpSyncRefreshFromPage(Request->Objects[Index]);
        Request->Targets[Index].Object = Request->Objects[Index];
        Request->Targets[Index].FenceValue = &Request->Objects[Index]->FenceValue;
        Request->Targets[Index].TargetValue = FenceValues[Index];
    }
    if (DxgkpCpuWaitReached(Request, WaitAny))
    {
        if (Request->EventObjectReferenced)
            KeSetEvent(Request->CompletionEvent, IO_NO_INCREMENT, FALSE);
        DxgkpCpuWaitRequestDereference(Request);
        return STATUS_SUCCESS;
    }
    ExInitializeWorkItem(&Request->CleanupWorkItem, DxgkpCpuWaitCleanupWorker, Request);
    DxgkSyncWaitCoreInitializeRequest(&Request->CoreRequest, Request->Targets, ObjectCount, WaitAny, DxgkpCpuWaitAdmission, DxgkpCpuWaitComplete, Request);
    InterlockedIncrement(&Request->ReferenceCount);
    Status = DxgkSyncWaitCoreRegister(&Device->SyncWaitRegistry, &Request->CoreRequest);
    if (!NT_SUCCESS(Status))
    {
        if (Request->EventObjectReferenced)
            KeSetEvent(Request->CompletionEvent, IO_NO_INCREMENT, FALSE);
        DxgkpCpuWaitRequestDereference(Request);
        DxgkpCpuWaitRequestDereference(Request);
        return Status;
    }
    if (AsyncEventHandle != NULL)
    {
        DxgkpCpuWaitRequestDereference(Request);
        return STATUS_SUCCESS;
    }
    /* Wait in slices so a wait that never completes names itself: a GL
     * process that stalls silently at a scene boundary (2026-09-06, no
     * fault, no TDR, queue empty) is otherwise invisible in the log. */
    {
        LARGE_INTEGER Slice;
        ULONG Slices = 0;

        Slice.QuadPart = -50000000LL; /* 5 s */
        while ((Status = KeWaitForSingleObject(&Request->SynchronousEvent, UserRequest, WaitMode, FALSE, &Slice)) == STATUS_TIMEOUT)
        {
            Slices++;
            if (Slices == 1 || (Slices % 12) == 0)
            {
                PDXGKRNL_ADAPTER WaitAdapter = Device->Adapter;

                for (Index = 0; Index < ObjectCount; ++Index)
                {
                    PDXGKRNL_SYNC_OBJECT Object = Request->Objects[Index];

                    DXGKRNL_ERR("DxgkSyncObjectCpuWaitBatch: waiting %lu s on object %p awaiting %I64u, value %I64u (gpu page %I64u), node0 submitted=%lu completed=%lu, device state %ld\n",
                                Slices * 5, Object, Request->Targets[Index].TargetValue,
                                *Request->Targets[Index].FenceValue,
                                Object->MonitoredValueKernelVa != NULL ? *(volatile UINT64 *)Object->MonitoredValueKernelVa : 0,
                                WaitAdapter != NULL ? WaitAdapter->NodeLastSubmittedFenceId[0] : 0,
                                WaitAdapter != NULL ? WaitAdapter->NodeLastCompletedFenceId[0] : 0,
                                InterlockedCompareExchange(&Device->ExecutionState, 0, 0));
                }
            }
        }
    }
    if (Status == STATUS_SUCCESS)
        Status = Request->CoreRequest.CompletionStatus;
    DxgkpCpuWaitRequestDereference(Request);
    return Status;
}

NTSTATUS
NTAPI
DxgkSyncObjectReferenceUpdateFence(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ BOOLEAN Wait,
    _Outptr_ PVOID *Object)
{
    PDXGKRNL_SYNC_OBJECT Signal;
    PDXGKRNL_SYNC_OBJECT Waited;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(Object != NULL);
    *Object = NULL;
    Status = DxgkpReferenceMonitoredFenceArray(Device, &hSyncObject, 1, TRUE, &Signal);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Wait)
    {
        Status = DxgkpReferenceMonitoredFenceArray(Device, &hSyncObject, 1, FALSE, &Waited);
        if (!NT_SUCCESS(Status))
        {
            DxgkpDereferenceSyncObject(Signal);
            return Status;
        }
        ASSERT(Waited == Signal);
        DxgkpDereferenceSyncObject(Waited);
    }
    *Object = Signal;
    return STATUS_SUCCESS;
}

VOID
NTAPI
DxgkSyncObjectDereferenceUpdateFence(
    _In_ PVOID Object)
{
    PAGED_CODE();
    ASSERT(Object != NULL);
    DxgkpDereferenceSyncObject((PDXGKRNL_SYNC_OBJECT)Object);
}

NTSTATUS
NTAPI
DxgkSyncObjectSignalUpdateFence(
    _In_ PVOID Object,
    _In_ UINT64 FenceValue)
{
    PDXGKRNL_SYNC_OBJECT Objects[1];

    PAGED_CODE();
    ASSERT(Object != NULL);
    Objects[0] = (PDXGKRNL_SYNC_OBJECT)Object;
    if ((UINT64)InterlockedCompareExchange64(&Objects[0]->FenceValue, 0, 0) >= FenceValue)
        return STATUS_SUCCESS;
    return DxgkSyncPublishFenceBatch(Objects, &FenceValue, 1, FALSE, TRUE);
}

static NTSTATUS
NTAPI
DxgkpFenceWaitAdmission(
    _In_ PDXGK_SYNC_WAIT_CORE_REQUEST CoreRequest,
    _In_opt_ PVOID Context)
{
    PDXGKRNL_FENCE_WAIT Wait = CONTAINING_RECORD(CoreRequest, DXGKRNL_FENCE_WAIT, CoreRequest);
    PDXGKRNL_SYNC_OBJECT Object = Wait->Object;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(Wait->Device != NULL);
    ASSERT(Object != NULL);
    if (InterlockedCompareExchange(&Wait->Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Wait->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        return STATUS_DEVICE_REMOVED;
    if (InterlockedCompareExchange(&Object->Destroying, 0, 0) != 0)
        return STATUS_DELETE_PENDING;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DxgkSyncObjectArmFenceWait(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PVOID Object,
    _In_ UINT64 FenceValue,
    _Out_ PDXGKRNL_FENCE_WAIT Wait,
    _In_ PDXGK_SYNC_WAIT_CORE_COMPLETION CompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _Out_ PBOOLEAN Reached)
{
    PDXGKRNL_SYNC_OBJECT Fence = Object;

    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(Fence != NULL);
    ASSERT(Wait != NULL);
    ASSERT(CompletionRoutine != NULL);
    ASSERT(Reached != NULL);
    RtlZeroMemory(Wait, sizeof(*Wait));
    DxgkpSyncRefreshFromPage(Fence);
    *Reached = (UINT64)InterlockedCompareExchange64(&Fence->FenceValue, 0, 0) >= FenceValue;
    if (*Reached)
        return STATUS_SUCCESS;
    Wait->Device = Device;
    Wait->Object = Fence;
    Wait->Target.Object = Fence;
    Wait->Target.FenceValue = &Fence->FenceValue;
    Wait->Target.TargetValue = FenceValue;
    DxgkSyncWaitCoreInitializeRequest(&Wait->CoreRequest, &Wait->Target, 1, FALSE, DxgkpFenceWaitAdmission, CompletionRoutine, CompletionContext);
    return DxgkSyncWaitCoreRegister(&Device->SyncWaitRegistry, &Wait->CoreRequest);
}

VOID
NTAPI
DxgkSyncObjectCancelDeviceWaits(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ NTSTATUS Status,
    _In_ BOOLEAN ShutDown)
{
    if (Device == NULL)
        return;
    DxgkSyncWaitCoreCancelAll(&Device->SyncWaitRegistry, Status, ShutDown);
}

NTSTATUS
NTAPI
DxgkSyncObjectCpuWait(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 FenceValue,
    _In_ BOOLEAN NonBlocking)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS ViewFlags;
    PDXGKRNL_DEVICE ViewDevice;
    PDXGKRNL_SYNC_OBJECT SyncObj;
    NTSTATUS Status;

    PAGED_CODE();

    Status = DxgkpReferenceSyncObjectView(hSyncObject, PsGetCurrentProcess(), &SyncObj, &ViewDevice, &ViewFlags);
    if (!NT_SUCCESS(Status))
        return Status;

    if ((hDevice != 0 && (ViewDevice == NULL || ViewDevice->Handle != hDevice)) || SyncObj->PublicType != D3DDDI_MONITORED_FENCE || SyncObj->MonitoredValueKernelVa == NULL)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_INVALID_PARAMETER;
    }
    if (ViewFlags.NoWait)
    {
        DxgkpDereferenceSyncObject(SyncObj);
        return STATUS_ACCESS_DENIED;
    }
    if (NonBlocking)
    {
        BOOLEAN Reached = ((UINT64)SyncObj->FenceValue >= FenceValue);
        BOOLEAN TdrAffected = InterlockedCompareExchange(&SyncObj->TdrAffected, 0, 0) != 0;

        DxgkpDereferenceSyncObject(SyncObj);
        return Reached ? STATUS_SUCCESS : (TdrAffected ? STATUS_DEVICE_REMOVED : STATUS_TIMEOUT);
    }
    Status = DxgkSyncObjectCpuWaitBatch(ViewDevice, &hSyncObject, &FenceValue, 1, NULL, FALSE, KernelMode);
    DxgkpDereferenceSyncObject(SyncObj);
    return Status;
}

VOID
NTAPI
DxgkCleanupDeviceSynchronizationObjects(
    _In_ PDXGKRNL_DEVICE Device)
{
    PLIST_ENTRY Entry;
    ULONG Cleaned = 0;
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
    NTSTATUS Status;
#endif

    PAGED_CODE();

    if (Device == NULL)
        return;

    for (;;)
    {
        PDXGKRNL_SYNC_OBJECT SyncObj;
        BOOLEAN OwnsTeardown;

        ExAcquireFastMutex(&Device->DeviceMutex);
        if (IsListEmpty(&Device->SyncObjListHead))
        {
            ExReleaseFastMutex(&Device->DeviceMutex);
            break;
        }

        Entry = Device->SyncObjListHead.Flink;
        SyncObj = CONTAINING_RECORD(Entry, DXGKRNL_SYNC_OBJECT, DeviceSyncObjListEntry);
        OwnsTeardown = DxgkTryClaimTeardown(&SyncObj->TeardownClaimed);
        InterlockedExchange(&SyncObj->Destroying, 1);
        RemoveEntryList(Entry);
        InitializeListHead(Entry);
        ExReleaseFastMutex(&Device->DeviceMutex);
        DxgkSyncWaitCoreCancelObject(&Device->SyncWaitRegistry, SyncObj, STATUS_DELETE_PENDING);
        DxgkpSyncCancelViewWaits(SyncObj, STATUS_DELETE_PENDING);

        if (!OwnsTeardown)
        {
            /* The direct owner retains this Device until its final release. */
            continue;
        }
        ASSERT(InterlockedCompareExchange(&SyncObj->TeardownClaimed, 1, 1) == 1);
#if (REACTOS_WDDM_TARGET_LEVEL >= 3000)
        Status = DxgkpDestroyKmdCpuEvent(SyncObj);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkCleanupDeviceSynchronizationObjects: "
                        "DxgkDdiDestroyCpuEvent failed 0x%08lX\n",
                        Status);
        }
#endif
        DxgkpSyncDestroyPeriodicNotification(SyncObj);
        DxgkRemoveOwnedHandleObject(DxgkHandleTypeSynchronizationObject, SyncObj);
        KeSetEvent(&SyncObj->CpuEvent, IO_NO_INCREMENT, FALSE);
        DxgkpDereferenceSyncObject(SyncObj);
        ++Cleaned;
    }

    if (Cleaned != 0)
    {
        if (PsGetProcessExitStatus(Device->OwnerProcess) == STATUS_PENDING)
        {
            DXGKRNL_WARN("DxgkCleanupDeviceSynchronizationObjects: cleaned %lu leaked sync objects\n", Cleaned);
        }
        else
        {
            DXGKRNL_TRACE("DxgkCleanupDeviceSynchronizationObjects: released %lu sync objects during process teardown\n", Cleaned);
        }
    }
}
