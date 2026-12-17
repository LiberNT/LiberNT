/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A rescan of the software bus that fails keeps the device entries the bus already has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/ksfilter/ks/swenum.c"
#include <hostrt.h>

#define INTERFACE L"{DEADBEEF-0000-0000-0000-000000000001}"
#define DEVICE L"{96E080C7-143C-11D1-B40F-00A0C9223196}"

static BUS_ENUM_DEVICE_EXTENSION Bus;
static NTSTATUS OpenStatus;
static PCWSTR Keys[2];
static ULONG KeyCount, Disabled, Live;

PVOID AllocateItem(IN POOL_TYPE PoolType, IN SIZE_T NumberOfBytes)
{
    Live++;
    return calloc(1, NumberOfBytes);
}

VOID FreeItem(IN PVOID Item)
{
    HOST_CHECK(Item && Live);
    Live--;
    free(Item);
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    *KeyHandle = (HANDLE)1;
    return OpenStatus;
}

NTSTATUS NTAPI ZwQueryKey(HANDLE KeyHandle, KEY_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG ResultLength)
{
    PKEY_FULL_INFORMATION Full = Information;

    memset(Full, 0, Length);
    Full->SubKeys = KeyCount;
    Full->MaxNameLen = 64 * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwEnumerateKey(HANDLE KeyHandle, ULONG Index, KEY_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG ResultLength)
{
    PKEY_BASIC_INFORMATION Basic = Information;

    memset(Basic, 0, Length);
    Basic->NameLength = (ULONG)wcslen(Keys[Index]) * sizeof(WCHAR);
    memcpy(Basic->Name, Keys[Index], Basic->NameLength);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI RtlGUIDFromString(PUNICODE_STRING String, GUID *Guid)
{
    memset(Guid, 0, sizeof(*Guid));
    if (String->Buffer[0] != L'{')
        return STATUS_INVALID_PARAMETER;
    Guid->Data1 = String->Buffer[1];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Pdo, CONST GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Link)
{
    Link->Buffer = AllocateItem(PagedPool, 16 * sizeof(WCHAR));
    Link->Length = 2;
    Link->MaximumLength = 32;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Link, BOOLEAN Enable)
{
    Disabled += !Enable;
    return STATUS_SUCCESS;
}

static NTSTATUS Scan(NTSTATUS Open, ULONG Count, PCWSTR First, PCWSTR Second)
{
    static WCHAR DeviceId[] = DEVICE, InterfaceId[] = INTERFACE;

    OpenStatus = Open;
    KeyCount = Count;
    Keys[0] = First;
    Keys[1] = Second;
    return KspCreateDeviceReference(NULL, &Bus, NULL, InterfaceId, DeviceId);
}

static BOOLEAN StillThere(PBUS_DEVICE_ENTRY Entry, PLIST_ENTRY Interface, ULONG Blocks)
{
    return Bus.Common.Entry.Flink == &Entry->Entry && Bus.Common.Entry.Blink == &Entry->Entry &&
           Entry->DeviceInterfaceList.Flink == Interface && Live == Blocks && !Disabled;
}

int main(void)
{
    PBUS_DEVICE_ENTRY Entry;
    PLIST_ENTRY Interface;
    NTSTATUS Status;
    ULONG Blocks;

    InitializeListHead(&Bus.Common.Entry);

    Status = Scan(STATUS_OBJECT_NAME_NOT_FOUND, 0, NULL, NULL);
    HOST_CHECK(!NT_SUCCESS(Status) && IsListEmpty(&Bus.Common.Entry) && Live == 0);
    Status = Scan(STATUS_SUCCESS, 2, L"{1}", L"not a GUID");
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && IsListEmpty(&Bus.Common.Entry));
    HOST_CHECK_MSG(Live == 0, "a new device whose scan failed left %u blocks", (unsigned)Live);

    Disabled = 0;
    Status = Scan(STATUS_SUCCESS, 1, L"{1}", NULL);
    HOST_CHECK(Status == STATUS_SUCCESS && !IsListEmpty(&Bus.Common.Entry));
    Entry = CONTAINING_RECORD(Bus.Common.Entry.Flink, BUS_DEVICE_ENTRY, Entry);
    Interface = Entry->DeviceInterfaceList.Flink;
    Blocks = Live;

    Status = Scan(STATUS_OBJECT_NAME_NOT_FOUND, 0, NULL, NULL);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK_MSG(StillThere(Entry, Interface, Blocks), "a rescan that could not open the key changed the device on the bus");
    Status = Scan(STATUS_SUCCESS, 1, L"not a GUID", NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK_MSG(StillThere(Entry, Interface, Blocks), "a rescan that found a bad interface changed the device on the bus");

    RemoveEntryList(Interface);
    Status = Scan(STATUS_SUCCESS, 0, NULL, NULL);
    HOST_CHECK(Status == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK_MSG(StillThere(Entry, &Entry->DeviceInterfaceList, Blocks), "a rescan that found no interface freed the device on the bus");
    return HOST_CHECK_DONE();
}
