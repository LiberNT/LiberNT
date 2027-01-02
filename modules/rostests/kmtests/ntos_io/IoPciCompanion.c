/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Parents, order and instance paths of the devices in IoPciCompanion.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ntstrsafe.h>
#include <initguid.h>
#include <devpkey.h>

#define ID_CHARS 256

static BOOLEAN
ReadId(PDEVICE_OBJECT Pdo, const DEVPROPKEY *Key, PWSTR Id)
{
    DEVPROPTYPE Type;
    ULONG Length;
    NTSTATUS Status = IoGetDevicePropertyData(Pdo, Key, LOCALE_NEUTRAL, 0, ID_CHARS * sizeof(WCHAR), Id, &Length, &Type);

    return NT_SUCCESS(Status) && Type == DEVPROP_TYPE_STRING && Length >= sizeof(WCHAR) &&
           Length <= ID_CHARS * sizeof(WCHAR) && !(Length % sizeof(WCHAR)) && !Id[Length / sizeof(WCHAR) - 1];
}

static BOOLEAN
ReadPrefix(PCWSTR Parent, PWSTR Prefix, SIZE_T Capacity)
{
    UNICODE_STRING Name, ValueName = RTL_CONSTANT_STRING(L"ParentIdPrefix");
    WCHAR Path[ID_CHARS + 64];
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 64 * sizeof(WCHAR)];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PVOID)Buffer;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    ULONG Size;
    NTSTATUS Status;

    if (!NT_SUCCESS(RtlStringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum\\%ws", Parent)))
        return FALSE;
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer), &Size);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Value->Type != REG_SZ || Value->DataLength < sizeof(WCHAR) ||
        Value->DataLength % sizeof(WCHAR) || Value->DataLength > Capacity * sizeof(WCHAR))
        return FALSE;
    RtlCopyMemory(Prefix, Value->Data, Value->DataLength);
    return Prefix[0] && !Prefix[Value->DataLength / sizeof(WCHAR) - 1];
}

static VOID
CheckParent(PDEVICE_OBJECT Pdo, PCWSTR Id)
{
    WCHAR Parent[ID_CHARS] = {0}, Prefix[64] = {0};
    PCWSTR Expected = Id[11] <= L'2' ? L"PCI\\VEN_1B36&DEV_000C&" : L"PCI\\VEN_8086&DEV_10D3&";
    BOOLEAN Found = ReadId(Pdo, &DEVPKEY_Device_Parent, Parent);

    ok(Found && !_wcsnicmp(Parent, Expected, wcslen(Expected)), "%ws parent %ws, expected %ws\n", Id, Parent, Expected);
    if (Found && (Id[11] == L'2' || Id[11] == L'4'))
    {
        ok(ReadPrefix(Parent, Prefix, RTL_NUMBER_OF(Prefix)), "No ParentIdPrefix for %ws\n", Parent);
        ok(!_wcsicmp(Id + 13, Prefix), "%ws expected parent prefix %ws\n", Id, Prefix);
    }
}

START_TEST(IoPciCompanion)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, Size, Found = 0;
    WCHAR Id[ID_CHARS];
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Size = (Count + 16) * sizeof(*List);
    List = ExAllocatePoolWithTag(NonPagedPoolNx, Size, 'cPmK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Size, &Count) : STATUS_INSUFFICIENT_RESOURCES;
    ObDereferenceObject(Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (ULONG I = 0; NT_SUCCESS(Status) && I < Count; ++I)
    {
        if ((List[I]->Flags & DO_BUS_ENUMERATED_DEVICE) && ReadId(List[I], &DEVPKEY_Device_InstanceId, Id) &&
            !_wcsnicmp(Id, L"ACPI\\LBR530", 11) && Id[11] >= L'1' && Id[11] <= L'4' && Id[12] == L'\\')
        {
            CheckParent(List[I], Id);
            ++Found;
        }
        ObDereferenceObject(List[I]);
    }
    if (List)
        ExFreePoolWithTag(List, 'cPmK');
    ok_eq_ulong(Found, 6);
}
