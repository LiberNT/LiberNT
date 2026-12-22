/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IoGetDeviceInterfaces lists the present interfaces of a class in the order they were registered, an unchanged state is reported, the instances of a device share the link named without their reference strings, an alias keeps the reference string, enabling an interface writes no Linked value, and IoUnregisterPlugPlayNotificationEx waits for a running notification, and the link of an interface is made for every logon session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <wdmguid.h>

/* ok_eq_hex evaluates its value twice: a call with an effect goes through this once */
#define ok_once(call, expected) \
    do { NTSTATUS Once_ = (call); ok(Once_ == (expected), #call " = 0x%08lx, expected 0x%08lx\n", Once_, (NTSTATUS)(expected)); } while (0)

#define RESULT_KEY L"\\Registry\\Machine\\SOFTWARE\\KmtIoInterfaceOrder"

static const GUID TestInterface = {0x8f6d2a43, 0x61c4, 0x4bd8, {0x9a, 0x35, 0x2b, 0x9e, 0x0f, 0x5c, 0x7d, 0x11}};
static const GUID AliasInterface = {0x3b0e6c21, 0x9a47, 0x4f15, {0x8d, 0x2e, 0x6c, 0x1f, 0x0b, 0x7a, 0x9e, 0x52}};
static const DEVPROPKEY TestProperty = {{0x6a1d3c58, 0x2e4f, 0x4b91, {0x8c, 0x07, 0x5d, 0x3e, 0x9a, 0x41, 0xf2, 0x6b}}, 2};
static const GUID NotifyInterface = {0x9c4e1b27, 0x5d83, 0x4a6f, {0xb1, 0x2e, 0x7f, 0x05, 0xc9, 0x3a, 0x68, 0xd4}};
static const GUID UnregisterInterface = {0x2d7f4a90, 0x13b6, 0x4c5e, {0xa8, 0x41, 0x6e, 0x2c, 0x9b, 0x07, 0xf3, 0x5d}};
static const GUID DisableInterface = {0x5e81c3a6, 0x0f27, 0x4d94, {0xb6, 0x1a, 0x93, 0x4c, 0x2d, 0x7e, 0x58, 0x0b}};
static const GUID DirectoryInterface = {0x71d40c8b, 0x35ae, 0x4e02, {0x9f, 0x63, 0xa8, 0x1c, 0x57, 0xd2, 0x0e, 0xb9}};
static const GUID OrderInterface = {0x6c2f9b14, 0x8e3a, 0x4d71, {0x95, 0x0b, 0x3f, 0x7a, 0x1d, 0x62, 0xc8, 0x4e}};

typedef struct _NOTIFY_STATE
{
    PUNICODE_STRING Link;
    LONG Depth;
    LONG MaxDepth;
    ULONG Count;
    GUID Events[4];
    NTSTATUS Changed[3];
    KEVENT Done;
} NOTIFY_STATE, *PNOTIFY_STATE;

/* The first arrival disables, enables and disables the interface again from inside the notification */
static
NTSTATUS
NTAPI
InterfaceNotified(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;
    PNOTIFY_STATE State = Context;
    LONG Depth;

    if (State == NULL || !RtlEqualUnicodeString(Notification->SymbolicLinkName, State->Link, TRUE)) return STATUS_SUCCESS;

    Depth = InterlockedIncrement(&State->Depth);
    if (Depth > State->MaxDepth) State->MaxDepth = Depth;
    if (State->Count < RTL_NUMBER_OF(State->Events)) State->Events[State->Count] = Notification->Event;
    State->Count++;

    if (State->Count == 1 && IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
    {
        State->Changed[0] = IoSetDeviceInterfaceState(State->Link, FALSE);
        State->Changed[1] = IoSetDeviceInterfaceState(State->Link, TRUE);
        State->Changed[2] = IoSetDeviceInterfaceState(State->Link, FALSE);
    }

    InterlockedDecrement(&State->Depth);
    if (State->Count == RTL_NUMBER_OF(State->Events)) KeSetEvent(&State->Done, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

typedef struct _LINKED_WRITES
{
    PETHREAD Thread;
    ULONG Writes;
} LINKED_WRITES, *PLINKED_WRITES;

static
NTSTATUS
NTAPI
LinkedWritten(
    _In_ PVOID CallbackContext,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    static const UNICODE_STRING Linked = RTL_CONSTANT_STRING(L"Linked");
    PREG_SET_VALUE_KEY_INFORMATION Information = Argument2;
    PLINKED_WRITES Writes = CallbackContext;

    if ((REG_NOTIFY_CLASS)(ULONG_PTR)Argument1 != RegNtPreSetValueKey || Information == NULL ||
        PsGetCurrentThread() != Writes->Thread || !RtlEqualUnicodeString(Information->ValueName, &Linked, TRUE))
    {
        return STATUS_SUCCESS;
    }

    Writes->Writes++;
    return STATUS_SUCCESS;
}

/* Enabling and disabling an interface writes no Linked value: the PnP manager keeps the state */
static
VOID
CheckLinkedWrite(
    _In_ PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING Reference = RTL_CONSTANT_STRING(L"L");
    UNICODE_STRING Altitude = RTL_CONSTANT_STRING(L"426789.17");
    UNICODE_STRING Link = { 0 };
    LINKED_WRITES Writes = { 0 };
    LARGE_INTEGER Cookie;
    NTSTATUS Status;

    Writes.Thread = PsGetCurrentThread();

    Status = IoRegisterDeviceInterface(Pdo, &TestInterface, &Reference, &Link);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = CmRegisterCallbackEx(LinkedWritten, &Altitude, KmtDriverObject, &Writes, &Cookie, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_once(IoSetDeviceInterfaceState(&Link, TRUE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
        ok_once(CmUnRegisterCallback(Cookie), STATUS_SUCCESS);
        ok_eq_ulong(Writes.Writes, 0UL);
    }

    RtlFreeUnicodeString(&Link);
}

typedef struct _UNREGISTER_STATE
{
    PUNICODE_STRING Link;
    PVOID Entry;
    KAFFINITY Affinity;
    KEVENT Entered;
    KEVENT Release;
    KEVENT Calling;
    volatile LONG Finished;
    LONG SawFinished;
    NTSTATUS Unregistered;
    NTSTATUS Enabled;
} UNREGISTER_STATE, *PUNREGISTER_STATE;

static
NTSTATUS
NTAPI
UnregisterNotified(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;
    PUNREGISTER_STATE State = Context;
    LARGE_INTEGER Timeout;

    if (State == NULL || !IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL) ||
        !RtlEqualUnicodeString(Notification->SymbolicLinkName, State->Link, TRUE))
    {
        return STATUS_SUCCESS;
    }

    KeSetEvent(&State->Entered, IO_NO_INCREMENT, FALSE);
    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    KeWaitForSingleObject(&State->Release, Executive, KernelMode, FALSE, &Timeout);
    InterlockedExchange(&State->Finished, TRUE);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
EnableInterfaceThread(
    _In_ PVOID Context)
{
    PUNREGISTER_STATE State = Context;

    State->Enabled = IoSetDeviceInterfaceState(State->Link, TRUE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Runs above the starting thread on its processor, so without a wait inside the call it returns before the callback is let go */
static
VOID
NTAPI
UnregisterThread(
    _In_ PVOID Context)
{
    PUNREGISTER_STATE State = Context;

    KeSetSystemAffinityThread(State->Affinity);
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    KeSetEvent(&State->Calling, IO_NO_INCREMENT, FALSE);
    State->Unregistered = IoUnregisterPlugPlayNotificationEx(State->Entry);
    State->SawFinished = InterlockedCompareExchange(&State->Finished, 0, 0);
    KeRevertToUserAffinityThread();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
PKTHREAD
StartThread(
    _In_ PKSTART_ROUTINE Routine,
    _In_ PVOID Context)
{
    PKTHREAD Thread = NULL;
    HANDLE Handle;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, NULL, NULL, NULL, Routine, Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return NULL;

    Status = ObReferenceObjectByHandle(Handle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(Handle);
    return NT_SUCCESS(Status) ? Thread : NULL;
}

static
BOOLEAN
JoinThread(
    _In_opt_ PKTHREAD Thread)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    if (Thread == NULL) return TRUE;

    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObDereferenceObject(Thread);
    return Status == STATUS_SUCCESS;
}

/* IoUnregisterPlugPlayNotificationEx returns once the callback another thread is running has returned */
static
VOID
CheckUnregisterWaits(
    _In_ PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING Reference = RTL_CONSTANT_STRING(L"U");
    UNICODE_STRING Link = { 0 };
    PUNREGISTER_STATE State;
    PKTHREAD Enabler, Unregisterer = NULL;
    LARGE_INTEGER Timeout;
    BOOLEAN Joined;
    NTSTATUS Status;

    State = ExAllocatePoolZero(NonPagedPool, sizeof(*State), 'rUmK');
    ok(State != NULL, "no memory for the state\n");
    if (State == NULL) return;

    KeInitializeEvent(&State->Entered, NotificationEvent, FALSE);
    KeInitializeEvent(&State->Release, NotificationEvent, FALSE);
    KeInitializeEvent(&State->Calling, NotificationEvent, FALSE);
    State->Link = &Link;
    State->Unregistered = STATUS_PENDING;

    Status = IoRegisterDeviceInterface(Pdo, &UnregisterInterface, &Reference, &Link);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange, 0, (PVOID)&UnregisterInterface,
                                                KmtDriverObject, UnregisterNotified, State, &State->Entry);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(&Link);
        ExFreePoolWithTag(State, 'rUmK');
        return;
    }

    KeSetSystemAffinityThread((KAFFINITY)1);
    State->Affinity = (KAFFINITY)1;

    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    Enabler = StartThread(EnableInterfaceThread, State);
    ok_once(KeWaitForSingleObject(&State->Entered, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
    if (Enabler != NULL) Unregisterer = StartThread(UnregisterThread, State);
    if (Unregisterer != NULL)
        ok_once(KeWaitForSingleObject(&State->Calling, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
    KeSetEvent(&State->Release, IO_NO_INCREMENT, FALSE);

    Joined = JoinThread(Unregisterer);
    Joined = JoinThread(Enabler) && Joined;
    KeRevertToUserAffinityThread();

    if (Enabler != NULL) ok_eq_hex(State->Enabled, STATUS_SUCCESS);
    if (Unregisterer != NULL)
    {
        ok_eq_hex(State->Unregistered, STATUS_SUCCESS);
        ok(State->SawFinished, "IoUnregisterPlugPlayNotificationEx returned while the callback still ran\n");
    }
    else
    {
        IoUnregisterPlugPlayNotificationEx(State->Entry);
    }

    ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
    RtlFreeUnicodeString(&Link);
    if (Joined) ExFreePoolWithTag(State, 'rUmK');
}

static
BOOLEAN
ReadDeviceName(
    _Out_writes_(Chars) PWCHAR Name,
    _In_ ULONG Chars)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(RESULT_KEY);
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Pdo");
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 128 * sizeof(WCHAR)];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG Length;
    NTSTATUS Status;
    HANDLE Key;

    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return FALSE;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer) - sizeof(WCHAR), &Length);
    ZwClose(Key);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Value->Type != REG_SZ || Value->DataLength >= Chars * sizeof(WCHAR)) return FALSE;

    RtlCopyMemory(Name, Value->Data, Value->DataLength);
    Name[Value->DataLength / sizeof(WCHAR)] = UNICODE_NULL;
    return TRUE;
}

/* A device object cannot be referenced by name without an open, so the root bus's own list is searched */
static
PDEVICE_OBJECT
ReferenceRootDevice(
    _In_opt_ PCUNICODE_STRING Name)
{
    UNICODE_STRING RootName = RTL_CONSTANT_STRING(L"\\Driver\\PnpManager");
    UCHAR Buffer[sizeof(OBJECT_NAME_INFORMATION) + 128 * sizeof(WCHAR)];
    POBJECT_NAME_INFORMATION NameInfo = (POBJECT_NAME_INFORMATION)Buffer;
    PDEVICE_OBJECT Found = NULL;
    PDEVICE_OBJECT *List = NULL;
    PDRIVER_OBJECT RootDriver;
    ULONG Count = 0, Index, Length;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&RootName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&RootDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return NULL;

    Status = IoEnumerateDeviceObjectList(RootDriver, NULL, 0, &Count);
    if (Status == STATUS_BUFFER_TOO_SMALL && Count != 0)
    {
        List = ExAllocatePoolWithTag(NonPagedPool, Count * sizeof(PDEVICE_OBJECT), 'kDtK');
        if (List != NULL) Status = IoEnumerateDeviceObjectList(RootDriver, List, Count * sizeof(PDEVICE_OBJECT), &Count);
    }

    for (Index = 0; List != NULL && NT_SUCCESS(Status) && Index < Count; Index++)
    {
        if (Found == NULL &&
            (Name == NULL ||
             (NT_SUCCESS(ObQueryNameString(List[Index], NameInfo, sizeof(Buffer), &Length)) &&
              RtlEqualUnicodeString(&NameInfo->Name, Name, TRUE))))
        {
            Found = List[Index];
            ObReferenceObject(Found);
        }

        ObDereferenceObject(List[Index]);
    }

    if (List != NULL) ExFreePoolWithTag(List, 'kDtK');
    ObDereferenceObject(RootDriver);

    ok(Found != NULL, "no root device object is named %wZ\n", Name != NULL ? Name : &RootName);
    return Found;
}

/* An interface path is the link to the device followed by the reference string, which reaches the driver as the file name */
static
NTSTATUS
LinkStatus(
    _In_ PCUNICODE_STRING Interface,
    _In_ PCUNICODE_STRING Reference,
    _In_ PCUNICODE_STRING DeviceName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Suffix;
    UNICODE_STRING Target;
    UNICODE_STRING Link;
    WCHAR Buffer[128];
    NTSTATUS Status;
    HANDLE Handle;

    if (Interface->Length <= Reference->Length + sizeof(WCHAR)) return STATUS_OBJECT_NAME_INVALID;

    Link = *Interface;
    Link.Length = Interface->Length - Reference->Length - sizeof(WCHAR);
    Suffix.Buffer = &Interface->Buffer[Link.Length / sizeof(WCHAR) + 1];
    Suffix.Length = Suffix.MaximumLength = Reference->Length;
    ok(Interface->Buffer[Link.Length / sizeof(WCHAR)] == OBJ_NAME_PATH_SEPARATOR && RtlEqualUnicodeString(&Suffix, Reference, FALSE),
       "%wZ does not end with its reference string %wZ\n", Interface, Reference);

    InitializeObjectAttributes(&ObjectAttributes, &Link, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    RtlInitEmptyUnicodeString(&Target, Buffer, sizeof(Buffer));
    Status = ZwQuerySymbolicLinkObject(Handle, &Target, NULL);
    ZwClose(Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(RtlEqualUnicodeString(&Target, DeviceName, TRUE), "%wZ links to %wZ, expected %wZ\n", &Link, &Target, DeviceName);

    return Status;
}

static
VOID
CheckParametersKey(
    _In_ PUNICODE_STRING Interface)
{
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"\\#{C}\\Device Parameters");
    UCHAR Buffer[sizeof(KEY_NAME_INFORMATION) + 512 * sizeof(WCHAR)];
    PKEY_NAME_INFORMATION Info = (PKEY_NAME_INFORMATION)Buffer;
    UNICODE_STRING Name;
    ULONG Length;
    NTSTATUS Status;
    HANDLE Key;

    Status = IoOpenDeviceInterfaceRegistryKey(Interface, KEY_READ, &Key);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ZwQueryKey(Key, KeyNameInformation, Info, sizeof(Buffer), &Length);
    ZwClose(Key);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Info->NameLength < Expected.Length) return;

    Name.Buffer = &Info->Name[(Info->NameLength - Expected.Length) / sizeof(WCHAR)];
    Name.Length = Name.MaximumLength = Expected.Length;
    ok(RtlEqualUnicodeString(&Name, &Expected, TRUE), "the parameters key of %wZ ends with %wZ\n", Interface, &Name);
}

static
VOID
CheckListedOrder(
    _In_ const GUID *Class,
    _In_reads_(Count) PUNICODE_STRING *Expected,
    _In_ ULONG Count)
{
    UNICODE_STRING Entry;
    PZZWSTR List;
    PWSTR Next;
    NTSTATUS Status;
    ULONG Index;

    Status = IoGetDeviceInterfaces(Class, NULL, 0, &List);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Next = List;
    for (Index = 0; Index < Count; Index++)
    {
        RtlInitUnicodeString(&Entry, Next);
        ok(RtlEqualUnicodeString(&Entry, Expected[Index], TRUE), "listed %wZ at %lu, expected %wZ\n", &Entry, Index, Expected[Index]);
        if (Entry.Length == 0) break;
        Next += Entry.Length / sizeof(WCHAR) + 1;
    }
    if (Index == Count)
    {
        RtlInitUnicodeString(&Entry, Next);
        ok(Entry.Length == 0, "listed %wZ past the expected entries\n", &Entry);
    }
    ExFreePool(List);
}

static
VOID
CheckOrderOfThree(
    _In_ PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING ReferenceA = RTL_CONSTANT_STRING(L"A");
    UNICODE_STRING ReferenceB = RTL_CONSTANT_STRING(L"B");
    UNICODE_STRING ReferenceC = RTL_CONSTANT_STRING(L"{C}");
    UNICODE_STRING OrderA = { 0 };
    UNICODE_STRING OrderB = { 0 };
    UNICODE_STRING OrderC = { 0 };
    PUNICODE_STRING Expected[] = { &OrderB, &OrderC, &OrderA };
    NTSTATUS Status;

    /* Registered B, {C}, A and enabled {C}, A, B: the names, the registrations and the enables each give another order */
    Status = IoRegisterDeviceInterface(Pdo, &OrderInterface, &ReferenceB, &OrderB);
    if (NT_SUCCESS(Status)) Status = IoRegisterDeviceInterface(Pdo, &OrderInterface, &ReferenceC, &OrderC);
    if (NT_SUCCESS(Status)) Status = IoRegisterDeviceInterface(Pdo, &OrderInterface, &ReferenceA, &OrderA);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_once(IoSetDeviceInterfaceState(&OrderC, TRUE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&OrderA, TRUE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&OrderB, TRUE), STATUS_SUCCESS);
        CheckListedOrder(&OrderInterface, Expected, RTL_NUMBER_OF(Expected));

        ok_once(IoSetDeviceInterfaceState(&OrderB, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&OrderB, TRUE), STATUS_SUCCESS);
        CheckListedOrder(&OrderInterface, Expected, RTL_NUMBER_OF(Expected));

        ok_once(IoSetDeviceInterfaceState(&OrderA, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&OrderB, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&OrderC, FALSE), STATUS_SUCCESS);
    }
    RtlFreeUnicodeString(&OrderA);
    RtlFreeUnicodeString(&OrderB);
    RtlFreeUnicodeString(&OrderC);
}

START_TEST(IoInterfaceOrderCheck)
{
    UNICODE_STRING ReferenceA = RTL_CONSTANT_STRING(L"A");
    UNICODE_STRING ReferenceB = RTL_CONSTANT_STRING(L"B");
    UNICODE_STRING ReferenceC = RTL_CONSTANT_STRING(L"{C}");
    UNICODE_STRING ReferenceN = RTL_CONSTANT_STRING(L"N");
    UNICODE_STRING Notified = { 0 };
    LARGE_INTEGER Timeout;
    NOTIFY_STATE State;
    PVOID NotifyEntry = NULL;
    UNICODE_STRING Backslash = RTL_CONSTANT_STRING(L"a\\b");
    UNICODE_STRING Slash = RTL_CONSTANT_STRING(L"a/b");
    UNICODE_STRING Long;
    UNICODE_STRING Again;
    UNICODE_STRING First = { 0 };
    UNICODE_STRING Second = { 0 };
    UNICODE_STRING Third = { 0 };
    UNICODE_STRING AliasA = { 0 };
    UNICODE_STRING Alias;
    DEVPROPTYPE Type;
    ULONG Required;
    ULONG Value;
    UNICODE_STRING Entry;
    UNICODE_STRING DeviceName;
    PDEVICE_OBJECT Pdo;
    WCHAR Name[128];
    PZZWSTR List;
    ULONG Index;
    NTSTATUS Status, LongStatus;

    if (!ReadDeviceName(Name, RTL_NUMBER_OF(Name))) return;

    RtlInitUnicodeString(&DeviceName, Name);
    Pdo = ReferenceRootDevice(&DeviceName);
    if (Pdo == NULL) return;

    Status = IoRegisterDeviceInterface(Pdo, &TestInterface, &ReferenceA, &First);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        /* The interface's properties hang from its class, the GUID that ends its device's link */
        Value = 0x5a5a;
        ok_once(IoSetDeviceInterfacePropertyData(&First, &TestProperty, 0, 0, DEVPROP_TYPE_UINT32, sizeof(Value), &Value),
                STATUS_SUCCESS);
        Value = 0;
        ok_once(IoGetDeviceInterfacePropertyData(&First, &TestProperty, 0, 0, sizeof(Value), &Value, &Required, &Type),
                STATUS_SUCCESS);
        ok_eq_ulong(Value, 0x5a5aUL);
    }
    if (NT_SUCCESS(Status))
    {
        /* A second registration of an instance succeeds and gives its name */
        ok_once(IoRegisterDeviceInterface(Pdo, &TestInterface, &ReferenceA, &Again), STATUS_SUCCESS);
        ok(RtlEqualUnicodeString(&Again, &First, TRUE), "registered again as %wZ, expected %wZ\n", &Again, &First);
        RtlFreeUnicodeString(&Again);
    }

    /* A reference string is one path component */
    ok_once(IoRegisterDeviceInterface(Pdo, &TestInterface, &Backslash, &Again), STATUS_INVALID_DEVICE_REQUEST);
    RtlFreeUnicodeString(&Again);
    ok_once(IoRegisterDeviceInterface(Pdo, &TestInterface, &Slash, &Again), STATUS_INVALID_DEVICE_REQUEST);
    RtlFreeUnicodeString(&Again);

    /* A reference string that leaves no room in a counted string for the link name is refused */
    Long.Length = Long.MaximumLength = MAXUSHORT & ~1;
    Long.Buffer = ExAllocatePoolWithTag(PagedPool, Long.Length, 'kDtK');
    ok(Long.Buffer != NULL, "no memory for the long reference string\n");
    if (Long.Buffer != NULL)
    {
        for (Index = 0; Index < Long.Length / sizeof(WCHAR); Index++) Long.Buffer[Index] = L'x';
        RtlInitEmptyUnicodeString(&Again, NULL, 0);
        LongStatus = IoRegisterDeviceInterface(Pdo, &TestInterface, &Long, &Again);
        ok(!NT_SUCCESS(LongStatus), "a reference string of %u bytes was registered as %wZ\n", Long.Length, &Again);
        if (NT_SUCCESS(LongStatus)) RtlFreeUnicodeString(&Again);
        ExFreePoolWithTag(Long.Buffer, 'kDtK');
    }

    if (NT_SUCCESS(Status)) Status = IoRegisterDeviceInterface(Pdo, &TestInterface, &ReferenceB, &Second);
    ok_eq_hex(Status, STATUS_SUCCESS);

    if (NT_SUCCESS(Status))
    {
        ok_once(IoSetDeviceInterfaceState(&Second, TRUE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&First, TRUE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&First, TRUE), STATUS_OBJECT_NAME_EXISTS);
        ok_once(LinkStatus(&First, &ReferenceA, &DeviceName), STATUS_SUCCESS);

        Status = IoGetDeviceInterfaces(&TestInterface, NULL, 0, &List);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            RtlInitUnicodeString(&Entry, List);
            ok(RtlEqualUnicodeString(&Entry, &First, TRUE), "first listed %wZ, expected %wZ\n", &Entry, &First);
            if (Entry.Length != 0)
            {
                RtlInitUnicodeString(&Entry, List + Entry.Length / sizeof(WCHAR) + 1);
                ok(RtlEqualUnicodeString(&Entry, &Second, TRUE), "second listed %wZ, expected %wZ\n", &Entry, &Second);
            }
            ExFreePool(List);
        }

        ok_once(IoSetDeviceInterfaceState(&First, FALSE), STATUS_SUCCESS);
        ok_once(LinkStatus(&Second, &ReferenceB, &DeviceName), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&First, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Second, FALSE), STATUS_SUCCESS);
        ok_once(LinkStatus(&Second, &ReferenceB, &DeviceName), STATUS_OBJECT_NAME_NOT_FOUND);
    }

    CheckOrderOfThree(Pdo);

    Status = IoRegisterDeviceInterface(Pdo, &TestInterface, &ReferenceC, &Third);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_once(IoSetDeviceInterfaceState(&Third, TRUE), STATUS_SUCCESS);
        ok_once(LinkStatus(&Third, &ReferenceC, &DeviceName), STATUS_SUCCESS);
        CheckParametersKey(&Third);
        ok_once(IoSetDeviceInterfaceState(&Third, FALSE), STATUS_SUCCESS);
        ok_once(LinkStatus(&Third, &ReferenceC, &DeviceName), STATUS_OBJECT_NAME_NOT_FOUND);
    }

    /* Instances of two classes on one device are aliases when their reference strings are the same */
    Status = IoRegisterDeviceInterface(Pdo, &AliasInterface, &ReferenceA, &AliasA);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && First.Buffer != NULL && Second.Buffer != NULL)
    {
        Status = IoGetDeviceInterfaceAlias(&First, &AliasInterface, &Alias);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(RtlEqualUnicodeString(&Alias, &AliasA, TRUE), "alias %wZ, expected %wZ\n", &Alias, &AliasA);
            RtlFreeUnicodeString(&Alias);
        }

        Status = IoGetDeviceInterfaceAlias(&Second, &AliasInterface, &Alias);
        ok(Status == STATUS_NOINTERFACE, "IoGetDeviceInterfaceAlias for reference string B returned 0x%lx\n", Status);
        if (NT_SUCCESS(Status)) RtlFreeUnicodeString(&Alias);
    }

    /* Each change of an interface is notified, in order, and never inside the notification of another */
    RtlZeroMemory(&State, sizeof(State));
    KeInitializeEvent(&State.Done, NotificationEvent, FALSE);
    State.Link = &Notified;
    Status = IoRegisterDeviceInterface(Pdo, &NotifyInterface, &ReferenceN, &Notified);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange, 0, (PVOID)&NotifyInterface,
                                                KmtDriverObject, InterfaceNotified, &State, &NotifyEntry);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (NT_SUCCESS(Status))
    {
        ok_once(IoSetDeviceInterfaceState(&Notified, TRUE), STATUS_SUCCESS);
        Timeout.QuadPart = -10LL * 1000 * 1000;
        ok_once(KeWaitForSingleObject(&State.Done, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        ok_eq_hex(State.Changed[0], STATUS_SUCCESS);
        ok_eq_hex(State.Changed[1], STATUS_SUCCESS);
        ok_eq_hex(State.Changed[2], STATUS_SUCCESS);
        ok_eq_long(State.MaxDepth, 1L);
        ok_eq_ulong(State.Count, 4UL);
        ok(IsEqualGUID(&State.Events[0], &GUID_DEVICE_INTERFACE_ARRIVAL) &&
           IsEqualGUID(&State.Events[1], &GUID_DEVICE_INTERFACE_REMOVAL) &&
           IsEqualGUID(&State.Events[2], &GUID_DEVICE_INTERFACE_ARRIVAL) &&
           IsEqualGUID(&State.Events[3], &GUID_DEVICE_INTERFACE_REMOVAL),
           "the notifications did not come as arrival, removal, arrival, removal\n");
        IoUnregisterPlugPlayNotification(NotifyEntry);
    }

    CheckLinkedWrite(Pdo);
    CheckUnregisterWaits(Pdo);

    RtlFreeUnicodeString(&First);
    RtlFreeUnicodeString(&Second);
    RtlFreeUnicodeString(&Third);
    RtlFreeUnicodeString(&AliasA);
    RtlFreeUnicodeString(&Notified);
    ObDereferenceObject(Pdo);
}

START_TEST(IoInterfaceDisable)
{
    UNICODE_STRING Reference = RTL_CONSTANT_STRING(L"Disable");
    UNICODE_STRING Missing = RTL_CONSTANT_STRING(L"\\??\\ROOT#KmtMissing#0000#{5e81c3a6-0f27-4d94-b61a-934c2d7e580b}");
    UNICODE_STRING Link = { 0 };
    PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    ok_once(IoSetDeviceInterfaceState(&Missing, FALSE), STATUS_SUCCESS);

    Pdo = ReferenceRootDevice(NULL);
    if (Pdo == NULL) return;

    Status = IoRegisterDeviceInterface(Pdo, &DisableInterface, &Reference, &Link);
    ok(NT_SUCCESS(Status), "IoRegisterDeviceInterface returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Link, TRUE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
        RtlFreeUnicodeString(&Link);
    }

    ObDereferenceObject(Pdo);
}

/* The link of an interface without a reference string, in the directory that all logon sessions share */
static
NTSTATUS
GlobalLinkStatus(
    _In_ PCUNICODE_STRING Interface)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name = *Interface;
    WCHAR Buffer[256];
    UNICODE_STRING Link;
    NTSTATUS Status;
    HANDLE Handle;

    Name.Buffer += RTL_NUMBER_OF(L"\\??\\") - 1;
    Name.Length -= sizeof(L"\\??\\") - sizeof(WCHAR);
    RtlInitEmptyUnicodeString(&Link, Buffer, sizeof(Buffer));
    RtlAppendUnicodeToString(&Link, L"\\GLOBAL??\\");
    Status = RtlAppendUnicodeStringToString(&Link, &Name);
    if (!NT_SUCCESS(Status)) return Status;

    InitializeObjectAttributes(&ObjectAttributes, &Link, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    if (NT_SUCCESS(Status)) ZwClose(Handle);
    return Status;
}

typedef NTSTATUS (NTAPI *PIMPERSONATE_ANONYMOUS)(HANDLE);

/* The anonymous token belongs to a logon session of its own */
static
NTSTATUS
SetStateAsAnonymous(
    _In_ PIMPERSONATE_ANONYMOUS pImpersonate,
    _In_ PUNICODE_STRING Link,
    _In_ BOOLEAN Enable)
{
    NTSTATUS Status;

    Status = pImpersonate(ZwCurrentThread());
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IoSetDeviceInterfaceState(Link, Enable);
    PsRevertToSelf();
    return Status;
}

START_TEST(IoInterfaceDirectory)
{
    UNICODE_STRING Link = { 0 };
    UNICODE_STRING RoutineName = RTL_CONSTANT_STRING(L"ZwImpersonateAnonymousToken");
    PIMPERSONATE_ANONYMOUS pImpersonate;
    PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    pImpersonate = MmGetSystemRoutineAddress(&RoutineName);

    Pdo = ReferenceRootDevice(NULL);
    if (Pdo == NULL) return;

    Status = IoRegisterDeviceInterface(Pdo, &DirectoryInterface, NULL, &Link);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_once(GlobalLinkStatus(&Link), STATUS_OBJECT_NAME_NOT_FOUND);
        ok_once(IoSetDeviceInterfaceState(&Link, TRUE), STATUS_SUCCESS);
        ok_once(GlobalLinkStatus(&Link), STATUS_SUCCESS);
        ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
        ok_once(GlobalLinkStatus(&Link), STATUS_OBJECT_NAME_NOT_FOUND);

        if (pImpersonate)
        {
            ok_once(SetStateAsAnonymous(pImpersonate, &Link, TRUE), STATUS_SUCCESS);
            ok_once(GlobalLinkStatus(&Link), STATUS_SUCCESS);
            ok_once(IoSetDeviceInterfaceState(&Link, FALSE), STATUS_SUCCESS);
            ok_once(GlobalLinkStatus(&Link), STATUS_OBJECT_NAME_NOT_FOUND);

            ok_once(IoSetDeviceInterfaceState(&Link, TRUE), STATUS_SUCCESS);
            ok_once(SetStateAsAnonymous(pImpersonate, &Link, FALSE), STATUS_SUCCESS);
            ok_once(GlobalLinkStatus(&Link), STATUS_OBJECT_NAME_NOT_FOUND);
        }
        else
        {
            skip(FALSE, "ZwImpersonateAnonymousToken missing\n");
        }
        RtlFreeUnicodeString(&Link);
    }

    ObDereferenceObject(Pdo);
}
