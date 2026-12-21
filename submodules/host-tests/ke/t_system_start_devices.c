/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The system start drivers load before their devices start, and the boot does not wait for the devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/drvinit.c"
#include <hostrt.h>

VOID IopCompleteSystemStart(VOID) __attribute__((weak));

static struct _DEVICE_NODE RootNode;
static DEVICE_OBJECT RootDevice;
PDEVICE_NODE IopRootDeviceNode = &RootNode;

static int Loads, Queued, Waited, Reinitialized, FlagAtReinitialization;
static int LoadsAtFirstAction = -1;
static DEVICE_ACTION Actions[4];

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
    return STATUS_SUCCESS;
}

VOID NTAPI IopBootLog(PUNICODE_STRING DriverName, BOOLEAN Success)
{
    HOST_CHECK(DriverName->Length == sizeof(WCHAR) && Success);
}

static void Record(DEVICE_ACTION Action)
{
    if (LoadsAtFirstAction < 0)
        LoadsAtFirstAction = Loads;
    if (Queued < (int)RTL_NUMBER_OF(Actions))
        Actions[Queued] = Action;
    Queued++;
}

NTSTATUS PiPerformSyncDeviceAction(PDEVICE_OBJECT DeviceObject, DEVICE_ACTION Action)
{
    (void)DeviceObject;
    Waited++;
    Record(Action);
    return STATUS_SUCCESS;
}

VOID PiQueueDeviceAction(PDEVICE_OBJECT DeviceObject, DEVICE_ACTION Action, PKEVENT CompletionEvent, NTSTATUS *CompletionStatus)
{
    HOST_CHECK(DeviceObject == &RootDevice);
    HOST_CHECK(CompletionEvent == NULL && CompletionStatus == NULL);
    Record(Action);
}

VOID NTAPI IopReinitializeDrivers(VOID)
{
    Reinitialized++;
    FlagAtReinitialization = IopSystemDriversInitialized;
}

int main(void)
{
    RootNode.PhysicalDeviceObject = &RootDevice;
    IopInitializeSystemDrivers();

    HOST_CHECK(PnPBootDriversInitialized);
    HOST_CHECK(Loads == 1);
    HOST_CHECK_MSG(LoadsAtFirstAction == 1, "the devices start before the system start drivers are loaded");
    HOST_CHECK_MSG(Waited == 0, "the boot waits for the devices");
    HOST_CHECK(Queued == 2 && Actions[0] == PiActionEnumDeviceTree);
    HOST_CHECK_MSG(Actions[1] != PiActionEnumDeviceTree, "nothing follows the start of the devices");

    /* The drivers are called back after the devices, not by the thread that boots */
    HOST_CHECK(Reinitialized == 0 && !IopSystemDriversInitialized);
    HOST_CHECK(IopCompleteSystemStart != NULL);
    if (IopCompleteSystemStart != NULL)
    {
        IopCompleteSystemStart();
        HOST_CHECK(Reinitialized == 1 && IopSystemDriversInitialized);

        /* A driver that loads beside the pass must find the flag set, or nobody calls it back */
        HOST_CHECK(FlagAtReinitialization);
    }
    return HOST_CHECK_DONE();
}
