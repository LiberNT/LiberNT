/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The devices start beside the boot, and the drivers are called back after them, each registration once
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The boot thread, the device action worker and the reinitialization lists are the real ones. A wait runs the work
 * that is queued, as another thread would: an event that is still not set then would never be.
 */

#include "ntos/io/iomgr/drvinit.c"
#undef NDEBUG
#define IopLoadDriverForPnp LoadDriverForPnp
#include "ntos/io/iomgr/drvobj.c"
#undef IopLoadDriverForPnp
#undef NDEBUG
#include "ntos/io/pnpmgr/pnpstate.c"
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>

VOID IopReinitializeLoadedDrivers(VOID) __attribute__((weak));
NTSTATUS NTAPI NtSerializeBoot(VOID) __attribute__((weak));

static struct _DEVICE_NODE RootNode;
static DEVICE_OBJECT RootDevice;
static struct { DRIVER_OBJECT Object; EXTENDED_DRIVER_EXTENSION Extension; } Early, Late;
PDEVICE_NODE IopRootDeviceNode = &RootNode;
LIST_ENTRY IopDeviceActionRequestList = { &IopDeviceActionRequestList, &IopDeviceActionRequestList };

static int Loads, Enumerations, LoadsAtEnumeration = -1, Unanswered, LateCalls, AgainCalls, OtherCalls;
static ULONG AgainCounts[4];
static BOOLEAN Overlap, HasTcb;
static KPROCESSOR_MODE PreviousMode = KernelMode;

const LUID SeTcbPrivilege = { SE_TCB_PRIVILEGE, 0 };

KPROCESSOR_MODE NTAPI KeGetPreviousMode(VOID) { return PreviousMode; }
BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return HasTcb; }

NTSTATUS ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    (void)DesiredAccess;
    (void)ObjectAttributes;
    *KeyHandle = (HANDLE)(ULONG_PTR)0x10;
    return STATUS_SUCCESS;
}

NTSTATUS ZwClose(HANDLE Handle)
{
    (void)Handle;
    return STATUS_SUCCESS;
}

/* One service, which starts with the system */
NTSTATUS ZwEnumerateKey(HANDLE KeyHandle, ULONG Index, KEY_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG ResultLength)
{
    PKEY_BASIC_INFORMATION Basic = Information;

    (void)KeyHandle;
    HOST_CHECK(Class == KeyBasicInformation);
    if (Index != 0)
        return STATUS_NO_MORE_ENTRIES;
    *ResultLength = sizeof(*Basic);
    HOST_CHECK(Length >= sizeof(*Basic));
    Basic->Name[0] = 'a';
    Basic->NameLength = sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopOpenRegistryKeyEx(PHANDLE KeyHandle, HANDLE ParentKey, PUNICODE_STRING Name, ACCESS_MASK DesiredAccess)
{
    (void)ParentKey;
    (void)DesiredAccess;
    HOST_CHECK(Name->Length == sizeof(WCHAR) && Name->Buffer[0] == 'a');
    *KeyHandle = (HANDLE)(ULONG_PTR)0x20;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopGetRegistryValue(HANDLE Handle, PWSTR ValueName, PKEY_VALUE_FULL_INFORMATION *Information)
{
    PKEY_VALUE_FULL_INFORMATION Value;

    (void)Handle;
    if (ValueName[0] != 'S')
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Value = ExAllocatePoolWithTag(PagedPool, sizeof(*Value) + sizeof(ULONG), 0);
    Value->Type = REG_DWORD;
    Value->DataOffset = sizeof(*Value);
    Value->DataLength = sizeof(ULONG);
    *(PULONG)((PUCHAR)Value + Value->DataOffset) = SERVICE_SYSTEM_START;
    *Information = Value;
    return STATUS_SUCCESS;
}

NTSTATUS IopLoadDriverForPnp(HANDLE ServiceHandle, PDRIVER_OBJECT *DriverObject)
{
    (void)ServiceHandle;
    *DriverObject = NULL;
    Loads++;

    /* The last allocation of the boot thread before it queues the start of the devices */
    HostPoolFailAfter = 0;
    return STATUS_SUCCESS;
}

VOID NTAPI IopBootLog(PUNICODE_STRING DriverName, BOOLEAN Success)
{
    HOST_CHECK(DriverName->Length == sizeof(WCHAR) && Success);
}

PDEVICE_NODE FASTCALL IopGetDeviceNode(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &RootDevice);
    return &RootNode;
}

BOOLEAN PiHasDispatchedRequests(VOID)
{
    return FALSE;
}

/* The end of a walk over the device tree */
NTSTATUS IopQueueDeviceInstallEvent(const GUID *EventGuid, PUNICODE_STRING InstancePath)
{
    if (LoadsAtEnumeration < 0)
        LoadsAtEnumeration = Loads;
    Enumerations++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKEVENT Event = Object;

    if (Event->Header.SignalState == 0)
        HostRunWorkItems();
    if (Event->Header.SignalState == 0)
        Unanswered++;
    return STATUS_SUCCESS;
}

static VOID NTAPI LateRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    HOST_CHECK(Count == 1);
    LateCalls++;
}

/* Another driver loads while the boot pass is here, and this one needs the device tree */
static VOID NTAPI EarlyRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    int Before = Enumerations;

    HOST_CHECK_MSG(Before >= 1, "a driver is called back before the devices have started");
    IoRegisterDriverReinitialization(&Late.Object, LateRoutine, NULL);
    if (IopReinitializeLoadedDrivers)
        IopReinitializeLoadedDrivers();
    else if (IopSystemDriversInitialized)
        IopReinitializeDrivers();

    PiPerformSyncDeviceAction(&RootDevice, PiActionEnumDeviceTree);
    HOST_CHECK_MSG(Enumerations == Before + 1, "the device action of a routine is not done");
}

static VOID NTAPI OtherRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    OtherCalls++;
}

/* Registers itself again; a second pass runs beside this one while the routine is here */
static VOID NTAPI AgainRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    if (AgainCalls < (int)RTL_NUMBER_OF(AgainCounts))
        AgainCounts[AgainCalls] = Count;
    AgainCalls++;
    if (AgainCalls < 4)
        IoRegisterDriverReinitialization(DriverObject, AgainRoutine, NULL);
    if (Overlap)
    {
        Overlap = FALSE;
        IoRegisterDriverReinitialization(&Late.Object, OtherRoutine, NULL);
        IopReinitializeDrivers();
        IoRegisterDriverReinitialization(&Late.Object, OtherRoutine, NULL);
    }
}

static sem_t SecondInside, SecondGo;
static pthread_t First, Second, NewestThread;
static int NewestCalls;

static VOID NTAPI NewestRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    NewestCalls++;
    NewestThread = pthread_self();
}

/* Keeps the second pass here until the first one has ended */
static VOID NTAPI MiddleRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    if (pthread_equal(pthread_self(), First))
        return;
    sem_post(&SecondInside);
    sem_wait(&SecondGo);
}

static void *SecondPass(void *Context)
{
    IopReinitializeDrivers();
    return NULL;
}

/* While the first pass is here, a second one begins that also has two newer registrations to run */
static VOID NTAPI OldestRoutine(PDRIVER_OBJECT DriverObject, PVOID Context, ULONG Count)
{
    IoRegisterDriverReinitialization(&Late.Object, MiddleRoutine, NULL);
    IoRegisterDriverReinitialization(&Late.Object, NewestRoutine, NULL);
    HOST_CHECK(pthread_create(&Second, NULL, SecondPass, NULL) == 0);
    sem_wait(&SecondInside);
}

int main(void)
{
    InitializeListHead(&DriverReinitListHead);
    InitializeListHead(&DriverBootReinitListHead);
    RootNode.PhysicalDeviceObject = &RootDevice;
    RootNode.State = DeviceNodeStarted;
    Early.Object.DriverExtension = (PDRIVER_EXTENSION)&Early.Extension;
    Late.Object.DriverExtension = (PDRIVER_EXTENSION)&Late.Extension;
    IoRegisterDriverReinitialization(&Early.Object, EarlyRoutine, NULL);

    HOST_CHECK_MSG(NtSerializeBoot, "there is no way to wait for the devices");
    if (NtSerializeBoot)
        HOST_CHECK(NtSerializeBoot() == STATUS_UNSUCCESSFUL && HostWaitCalls == 0);

    /* No pool is left when the boot thread queues the start */
    IopInitializeSystemDrivers();
    HostPoolFailAfter = -1;
    HOST_CHECK(PnPBootDriversInitialized && Loads == 1);
    HOST_CHECK_MSG(HostWaitCalls == 0 && Unanswered == 0, "the boot waits for the devices");
    HOST_CHECK_MSG(Enumerations == 0 && !IopSystemDriversInitialized, "the devices start in the boot thread");

    if (NtSerializeBoot)
    {
        PreviousMode = UserMode;
        HOST_CHECK(NtSerializeBoot() == STATUS_PRIVILEGE_NOT_HELD);
        HOST_CHECK(Enumerations == 0 && Unanswered == 0);
        HasTcb = TRUE;
        HOST_CHECK(NtSerializeBoot() == STATUS_SUCCESS);
        HOST_CHECK_MSG(Enumerations != 0 && IopSystemDriversInitialized, "the wait ends before the devices have started");
        HOST_CHECK(NtSerializeBoot() == STATUS_SUCCESS && Unanswered == 0);
        PreviousMode = KernelMode;
    }
    HostRunWorkItems();
    HOST_CHECK_MSG(LoadsAtEnumeration == 1, "the devices start before the system start drivers are loaded, or never");
    HOST_CHECK_MSG(Unanswered == 0, "a routine waits for a device action that nobody runs");
    HOST_CHECK(IopSystemDriversInitialized && Early.Extension.Count == 1);
    HOST_CHECK_MSG(LateCalls == 1, "a driver that loads beside the boot pass is called back %d times", LateCalls);
    HOST_CHECK(IsListEmpty(&DriverReinitListHead) && !IopDeviceActionInProgress);

    /* Two passes at once: each takes what was registered before it began */
    Overlap = TRUE;
    IoRegisterDriverReinitialization(&Early.Object, AgainRoutine, NULL);
    IopReinitializeDrivers();
    HOST_CHECK_MSG(AgainCalls == 2, "the routine that registers itself again runs %d times in two passes", AgainCalls);
    HOST_CHECK(AgainCounts[0] == 2 && AgainCounts[1] == 3);
    HOST_CHECK_MSG(OtherCalls == 1, "a pass takes a registration that is newer than itself");
    IopReinitializeDrivers();
    HOST_CHECK(AgainCalls == 3 && OtherCalls == 2);

    /* An unload in the middle of the list */
    IoRegisterDriverReinitialization(&Late.Object, OtherRoutine, NULL);
    IopRemoveDriverReinitialization(&Early.Object);
    IopReinitializeDrivers();
    HOST_CHECK(AgainCalls == 3 && OtherCalls == 3 && IsListEmpty(&DriverReinitListHead));

    /* The second pass is in a routine when the first goes on */
    sem_init(&SecondInside, 0, 0);
    sem_init(&SecondGo, 0, 0);
    First = pthread_self();
    IoRegisterDriverReinitialization(&Early.Object, OldestRoutine, NULL);
    IopReinitializeDrivers();
    HOST_CHECK_MSG(NewestCalls == 0, "the first pass takes what was registered after it began");
    sem_post(&SecondGo);
    pthread_join(Second, NULL);
    HOST_CHECK(NewestCalls == 1 && pthread_equal(NewestThread, Second));
    HOST_CHECK(IsListEmpty(&DriverReinitListHead));
    return HOST_CHECK_DONE();
}
