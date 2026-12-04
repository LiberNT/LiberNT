/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Ordering dependencies between devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define PNP_DEPENDENCY_TYPES (PNP_DEPENDENCY_TYPE_INITIALIZATION | PNP_DEPENDENCY_TYPE_START)

typedef enum
{
    DependencyPathNone,
    DependencyPathDirect,
    DependencyPathIndirect
} PNP_DEPENDENCY_PATH_TYPE, *PPNP_DEPENDENCY_PATH_TYPE;

#define TAG_PNP_DEPENDENCY 'dPnP'
#define PIP_DEPENDENCY_DEPTH 32

/* One device waiting on another. The provider is unknown while only its name was reserved. */
typedef struct _PIP_DEPENDENCY
{
    LIST_ENTRY Link;
    PDEVICE_OBJECT Dependent;
    PDEVICE_OBJECT Provider;
    UNICODE_STRING ProviderId;
    ULONG Types;
    BOOLEAN Notified;
} PIP_DEPENDENCY, *PPIP_DEPENDENCY;

/* A name some device answered to, kept for reservations made afterwards */
typedef struct _PIP_BINDING
{
    LIST_ENTRY Link;
    PDEVICE_OBJECT Device;
    UNICODE_STRING Id;
} PIP_BINDING, *PPIP_BINDING;

static LIST_ENTRY PipDependencies = { &PipDependencies, &PipDependencies };
static LIST_ENTRY PipBindings = { &PipBindings, &PipBindings };
static FAST_MUTEX PipDependencyLock;
static LONG PipDependencyLockReady;

static
VOID
PipLockDependencies(VOID)
{
    PAGED_CODE();

    /* FIXME: the lock is made on first use instead of at PnP start, and the losers of that race spin */
    while (PipDependencyLockReady != 2)
    {
        if (InterlockedCompareExchange(&PipDependencyLockReady, 1, 0) == 0)
        {
            ExInitializeFastMutex(&PipDependencyLock);
            InterlockedExchange(&PipDependencyLockReady, 2);
        }
        else
        {
            YieldProcessor();
        }
    }

    ExAcquireFastMutex(&PipDependencyLock);
}

static
VOID
PipUnlockDependencies(VOID)
{
    ExReleaseFastMutex(&PipDependencyLock);
}

static
PPIP_DEPENDENCY
PipFindDependency(
    _In_ PDEVICE_OBJECT Dependent,
    _In_ PDEVICE_OBJECT Provider)
{
    PLIST_ENTRY Link;

    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        if (Dependency->Dependent == Dependent && Dependency->Provider == Provider)
            return Dependency;
    }

    return NULL;
}

static
NTSTATUS
PipAddDependency(
    _In_ PDEVICE_OBJECT Dependent,
    _In_opt_ PDEVICE_OBJECT Provider,
    _In_opt_ PCUNICODE_STRING ProviderId,
    _In_ ULONG Types)
{
    PPIP_DEPENDENCY Dependency;
    SIZE_T Size;

    ASSERT((Provider != NULL) != (ProviderId != NULL));

    if (Provider != NULL)
    {
        Dependency = PipFindDependency(Dependent, Provider);
        if (Dependency != NULL)
        {
            Dependency->Types |= Types;
            return STATUS_SUCCESS;
        }
    }

    Size = sizeof(*Dependency) + ((ProviderId != NULL) ? ProviderId->Length : 0);
    Dependency = ExAllocatePoolZero(PagedPool, Size, TAG_PNP_DEPENDENCY);
    if (Dependency == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Dependency->Dependent = Dependent;
    Dependency->Provider = Provider;
    Dependency->Types = Types;

    if (ProviderId != NULL)
    {
        Dependency->ProviderId.Buffer = (PWCH)(Dependency + 1);
        Dependency->ProviderId.Length = ProviderId->Length;
        Dependency->ProviderId.MaximumLength = ProviderId->Length;
        RtlCopyMemory(Dependency->ProviderId.Buffer, ProviderId->Buffer, ProviderId->Length);
    }

    InsertTailList(&PipDependencies, &Dependency->Link);
    return STATUS_SUCCESS;
}

/* The types every link of some chain from the dependent to the provider carries; none when no chain exists */
static
ULONG
PipDependencyPath(
    _In_ PDEVICE_OBJECT Dependent,
    _In_ PDEVICE_OBJECT Provider,
    _In_ ULONG Depth)
{
    PLIST_ENTRY Link;
    ULONG Types;

    if (Depth >= PIP_DEPENDENCY_DEPTH)
        return 0;

    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        if (Dependency->Dependent != Dependent || Dependency->Provider == NULL)
            continue;

        if (Dependency->Provider == Provider)
            return Dependency->Types;

        Types = Dependency->Types & PipDependencyPath(Dependency->Provider, Provider, Depth + 1);
        if (Types != 0)
            return Types;
    }

    return 0;
}

/* A device that goes away takes every relation it was part of with it */
VOID
NTAPI
PipDeleteDeviceDependencies(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PLIST_ENTRY Link, Next;

    PAGED_CODE();

    PipLockDependencies();

    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Next)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        Next = Link->Flink;
        if (Dependency->Dependent == DeviceObject || Dependency->Provider == DeviceObject)
        {
            RemoveEntryList(Link);
            ExFreePoolWithTag(Dependency, TAG_PNP_DEPENDENCY);
        }
    }

    for (Link = PipBindings.Flink; Link != &PipBindings; Link = Next)
    {
        PPIP_BINDING Binding = CONTAINING_RECORD(Link, PIP_BINDING, Link);

        Next = Link->Flink;
        if (Binding->Device == DeviceObject)
        {
            RemoveEntryList(Link);
            ExFreePoolWithTag(Binding, TAG_PNP_DEPENDENCY);
        }
    }

    PipUnlockDependencies();
}

static
BOOLEAN
PipProviderHasStarted(
    _In_ PDEVICE_OBJECT Provider)
{
    PDEVICE_NODE Node = IopGetDeviceNode(Provider);

    /* A device the PnP manager does not start cannot be waited for */
    if (Node == NULL)
        return TRUE;

    return (BOOLEAN)(Node->State == DeviceNodeStartPostWork ||
                     Node->State == DeviceNodeStarted ||
                     Node->State == DeviceNodeEnumeratePending ||
                     Node->State == DeviceNodeEnumerateCompletion);
}

/*
 * Whether a device still waits for a provider of the given dependency types.
 * A provider only reserved by name has not shown up, so it is waited for too.
 */
BOOLEAN
NTAPI
PipDeviceAwaitsProviders(
    _In_ PDEVICE_OBJECT Dependent,
    _In_ ULONG Types)
{
    BOOLEAN Waits = FALSE;
    PLIST_ENTRY Link;

    PAGED_CODE();

    /* Nearly every device has no dependency at all; the list is only locked once there is one */
    if (PipDependencyLockReady != 2)
        return FALSE;

    PipLockDependencies();

    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        if (Dependency->Dependent != Dependent || !(Dependency->Types & Types))
            continue;

        if (Dependency->Provider == NULL || !PipProviderHasStarted(Dependency->Provider))
        {
            Waits = TRUE;
            break;
        }
    }

    PipUnlockDependencies();
    return Waits;
}

#define PIP_DEPENDENTS_AT_ONCE 16

/* A provider started, or a name was bound to one that already had: its dependents are looked at again */
VOID
NTAPI
PipProviderStarted(
    _In_ PDEVICE_OBJECT Provider)
{
    PDEVICE_OBJECT Dependents[PIP_DEPENDENTS_AT_ONCE];
    PLIST_ENTRY Link;
    ULONG Count, i;
    BOOLEAN More;

    PAGED_CODE();

    if (PipDependencyLockReady != 2)
        return;

    Link = NULL;
    do
    {
        Count = 0;
        More = FALSE;

        PipLockDependencies();

        for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
        {
            PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

            if (Dependency->Provider != Provider || Dependency->Notified)
                continue;

            if (Count == PIP_DEPENDENTS_AT_ONCE)
            {
                More = TRUE;
                break;
            }

            Dependency->Notified = TRUE;
            ObReferenceObject(Dependency->Dependent);
            Dependents[Count++] = Dependency->Dependent;
        }

        PipUnlockDependencies();

        for (i = 0; i < Count; i++)
        {
            PiQueueDeviceAction(Dependents[i], PiActionEnumDeviceTree, NULL, NULL);
            ObDereferenceObject(Dependents[i]);
        }
    } while (More);

    /* The marks only keep one pass from queueing a dependent twice */
    PipLockDependencies();
    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        if (Dependency->Provider == Provider)
            Dependency->Notified = FALSE;
    }
    PipUnlockDependencies();
}

/* TODO: a provider is removed without its dependents being removed first; which provider state an initialization dependency waits for is not known, a started one is waited for */
NTSTATUS
NTAPI
IoSetDependency(
    _In_ PDEVICE_OBJECT DependentDevice,
    _In_ PDEVICE_OBJECT ProviderDevice,
    _In_ ULONG DependencyTypes)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (DependentDevice == NULL || ProviderDevice == NULL ||
        !(DependencyTypes & PNP_DEPENDENCY_TYPES) || (DependencyTypes & ~PNP_DEPENDENCY_TYPES))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (DependentDevice == ProviderDevice)
        return STATUS_UNSUCCESSFUL;

    PipLockDependencies();
    Status = PipAddDependency(DependentDevice, ProviderDevice, NULL, DependencyTypes);
    PipUnlockDependencies();
    return Status;
}

NTSTATUS
NTAPI
IoReserveDependency(
    _In_ PDEVICE_OBJECT DependentDevice,
    _In_ PCUNICODE_STRING ProviderId,
    _In_ ULONG DependencyTypes)
{
    PDEVICE_OBJECT Provider = NULL;
    PLIST_ENTRY Link;
    NTSTATUS Status;

    PAGED_CODE();

    if (DependentDevice == NULL || ProviderId == NULL || ProviderId->Length == 0 ||
        !(DependencyTypes & PNP_DEPENDENCY_TYPES) || (DependencyTypes & ~PNP_DEPENDENCY_TYPES))
    {
        return STATUS_INVALID_PARAMETER;
    }

    PipLockDependencies();

    for (Link = PipBindings.Flink; Link != &PipBindings; Link = Link->Flink)
    {
        PPIP_BINDING Binding = CONTAINING_RECORD(Link, PIP_BINDING, Link);

        if (RtlEqualUnicodeString(&Binding->Id, ProviderId, TRUE))
        {
            Provider = Binding->Device;
            break;
        }
    }

    if (Provider != NULL && Provider != DependentDevice)
        Status = PipAddDependency(DependentDevice, Provider, NULL, DependencyTypes);
    else
        Status = PipAddDependency(DependentDevice, NULL, ProviderId, DependencyTypes);

    PipUnlockDependencies();
    return Status;
}

NTSTATUS
NTAPI
IoResolveDependency(
    _In_ PCUNICODE_STRING BindingId,
    _In_ PDEVICE_OBJECT Device)
{
    PPIP_BINDING Binding;
    PLIST_ENTRY Link;

    PAGED_CODE();

    Binding = ExAllocatePoolZero(PagedPool, sizeof(*Binding) + BindingId->Length, TAG_PNP_DEPENDENCY);
    if (Binding == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Binding->Device = Device;
    Binding->Id.Buffer = (PWCH)(Binding + 1);
    Binding->Id.Length = BindingId->Length;
    Binding->Id.MaximumLength = BindingId->Length;
    RtlCopyMemory(Binding->Id.Buffer, BindingId->Buffer, BindingId->Length);

    PipLockDependencies();

    InsertTailList(&PipBindings, &Binding->Link);

    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        if (Dependency->Provider == NULL && Dependency->Dependent != Device &&
            RtlEqualUnicodeString(&Dependency->ProviderId, BindingId, TRUE))
        {
            Dependency->Provider = Device;
        }
    }

    PipUnlockDependencies();

    if (PipProviderHasStarted(Device))
        PipProviderStarted(Device);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoTestDependency(
    _In_ PDEVICE_OBJECT Dependent,
    _In_ PDEVICE_OBJECT Provider,
    _Out_ PPNP_DEPENDENCY_PATH_TYPE PathType,
    _Out_ PULONG DependencyTypes)
{
    PPIP_DEPENDENCY Direct;
    ULONG Types;

    PAGED_CODE();

    if (Dependent == NULL || Provider == NULL || Dependent == Provider)
        return STATUS_INVALID_PARAMETER;

    *PathType = DependencyPathNone;
    *DependencyTypes = 0;

    PipLockDependencies();

    Direct = PipFindDependency(Dependent, Provider);
    if (Direct != NULL)
    {
        *PathType = DependencyPathDirect;
        *DependencyTypes = Direct->Types;
    }
    else
    {
        /* TODO: which types Windows reports for a chain of several links is not known; the ones every link has are reported */
        Types = PipDependencyPath(Dependent, Provider, 0);
        if (Types != 0)
        {
            *PathType = DependencyPathIndirect;
            *DependencyTypes = Types;
        }
    }

    PipUnlockDependencies();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoDuplicateDependency(
    _In_ PDEVICE_OBJECT ProviderPdo,
    _In_ PDEVICE_OBJECT NewProviderPdo)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PLIST_ENTRY Link, Last;

    PAGED_CODE();

    if (ProviderPdo == NULL || NewProviderPdo == NULL)
        return STATUS_INVALID_PARAMETER;

    PipLockDependencies();

    Last = PipDependencies.Blink;
    for (Link = PipDependencies.Flink; Link != &PipDependencies; Link = Link->Flink)
    {
        PPIP_DEPENDENCY Dependency = CONTAINING_RECORD(Link, PIP_DEPENDENCY, Link);

        if (Dependency->Provider == ProviderPdo && Dependency->Dependent != NewProviderPdo)
        {
            Status = PipAddDependency(Dependency->Dependent, NewProviderPdo, NULL, Dependency->Types);
            if (!NT_SUCCESS(Status))
                break;
        }

        if (Link == Last)
            break;
    }

    PipUnlockDependencies();
    return Status;
}
