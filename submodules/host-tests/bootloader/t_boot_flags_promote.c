/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A service whose BootFlags match the boot scenario is loaded as a boot driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmboot.c"
#include <hostrt.h>
#include "submodules/host-tests/config/cmhive.h"

typedef struct { PCWSTR Name; ULONG Start, Type, BootFlags; BOOLEAN HasBootFlags; } SERVICE;
static const SERVICE Services[] = {
    { L"disk", 0, SERVICE_KERNEL_DRIVER, 0, FALSE },
    { L"usbehci", 3, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"usbxhci", 3, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB3_DISK_BOOT_LOAD, TRUE },
    { L"usbstor", 3, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD | CM_SERVICE_USB3_DISK_BOOT_LOAD, TRUE },
    { L"sysusb", 1, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"offusb", 4, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"usbsvc", 3, SERVICE_WIN32_OWN_PROCESS, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"plain", 3, SERVICE_KERNEL_DRIVER, 0, FALSE },
    { L"bootfs", 3, SERVICE_FILE_SYSTEM_DRIVER, 0, FALSE },
};
#define COUNT ARRAYSIZE(Services)

static CMHIVE CmHive;
static PHHIVE Hive = &CmHive.Hive;
static LONG Allocated;

PVOID NTAPI CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag)
{
    PVOID Buffer;

    Allocated++;
    return posix_memalign(&Buffer, 16, Size) ? NULL : Buffer;
}
VOID NTAPI CmpFree(PVOID Buffer, ULONG Quota)
{
    Allocated--;
    free(Buffer);
}
BOOLEAN NTAPI CmpFileFlush(PHHIVE Hive, ULONG FileType, PLARGE_INTEGER FileOffset, ULONG Length) { return TRUE; }

static HCELL_INDEX AddKey(HCELL_INDEX Parent, PCWSTR Text)
{
    UNICODE_STRING Name;
    PCM_KEY_NODE Node;
    HCELL_INDEX Cell;

    RtlInitUnicodeString(&Name, Text);
    Cell = HvAllocateCell(Hive, FIELD_OFFSET(CM_KEY_NODE, Name) + CmpNameSize(Hive, &Name), Stable, HCELL_NIL);
    HOST_CHECK(Cell != HCELL_NIL);
    Node = (PCM_KEY_NODE)HvGetCell(Hive, Cell);
    Node->Signature = CM_KEY_NODE_SIGNATURE;
    Node->Parent = Parent;
    Node->SubKeyLists[Stable] = Node->SubKeyLists[Volatile] = HCELL_NIL;
    Node->ValueList.List = Node->Security = Node->Class = HCELL_NIL;
    Node->NameLength = CmpCopyName(Hive, Node->Name, &Name);
    if (Node->NameLength < Name.Length)
        Node->Flags = KEY_COMP_NAME;
    HvMarkCellDirty(Hive, Parent, FALSE);
    HOST_CHECK(CmpAddSubKey(Hive, Parent, Cell));
    return Cell;
}

static VOID AddDword(HCELL_INDEX Key, PCWSTR Text, ULONG Data)
{
    PCM_KEY_NODE Node = (PCM_KEY_NODE)HvGetCell(Hive, Key);
    UNICODE_STRING Name;
    PCM_KEY_VALUE Value;
    HCELL_INDEX Cell;

    RtlInitUnicodeString(&Name, Text);
    Cell = HvAllocateCell(Hive, FIELD_OFFSET(CM_KEY_VALUE, Name) + CmpNameSize(Hive, &Name), Stable, HCELL_NIL);
    HOST_CHECK(Cell != HCELL_NIL);
    Value = (PCM_KEY_VALUE)HvGetCell(Hive, Cell);
    Value->Signature = CM_KEY_VALUE_SIGNATURE;
    Value->Type = REG_DWORD;
    Value->DataLength = sizeof(Data) | CM_KEY_VALUE_SPECIAL_SIZE;
    Value->Data = Data;
    Value->NameLength = CmpCopyName(Hive, Value->Name, &Name);
    Value->Flags = Value->NameLength < Name.Length ? VALUE_COMP_NAME : 0;
    HOST_CHECK(CmpAddValueToList(Hive, Cell, Node->ValueList.Count, Stable, &Node->ValueList) == STATUS_SUCCESS);
}

/* The drivers of the list, in the order of the table */
static VOID Expect(PCSTR Scenario, HCELL_INDEX ControlSet, SERVICE_LOAD_TYPE LoadType, ULONG BootFlags, PCWSTR FileSystem,
                   PCSTR Want)
{
    LONG Before = Allocated;
    ULONG Listed[COUNT] = { 0 }, Index;
    PBOOT_DRIVER_NODE Driver;
    PLIST_ENTRY Entry;
    LIST_ENTRY Head;

    InitializeListHead(&Head);
    HOST_CHECK_MSG(CmpFindDrivers(Hive, ControlSet, LoadType, BootFlags, FileSystem, &Head), "%s: no driver list", Scenario);
    for (Entry = Head.Flink; Entry != &Head; Entry = Entry->Flink)
    {
        Driver = CONTAINING_RECORD(Entry, BOOT_DRIVER_NODE, ListEntry.Link);
        for (Index = 0; Index < COUNT && wcscmp(Driver->Name.Buffer, Services[Index].Name); Index++)
            ;
        HOST_CHECK(Index < COUNT);
        Listed[Index]++;
    }
    for (Index = 0; Index < COUNT; Index++)
        HOST_CHECK_MSG(Listed[Index] == (ULONG)(Want[Index] - '0'), "%s: service %u listed %u times", Scenario, Index, Listed[Index]);
    CmpFreeDriverList(Hive, &Head);
    HOST_CHECK(Allocated == Before);
}

int main(void)
{
    HCELL_INDEX ControlSet, Key, Service;
    LIST_ENTRY Head;
    ULONG Index;

    if (!NT_SUCCESS(HvInitialize(Hive, HINIT_CREATE, HIVE_NOLAZYFLUSH, HFILE_TYPE_PRIMARY, 0, CmpAllocate, CmpFree,
                                 NULL, NULL, 1, NULL)) ||
        !CmCreateRootNode(Hive, L"SYSTEM"))
        HostFail("no hive");
    ControlSet = AddKey(Hive->BaseBlock->RootCell, L"ControlSet001");
    InitializeListHead(&Head);
    HOST_CHECK(!CmpFindDrivers(Hive, ControlSet, BootLoad, 0, NULL, &Head) && IsListEmpty(&Head));
    Key = AddKey(ControlSet, L"Services");
    for (Index = 0; Index < COUNT; Index++)
    {
        Service = AddKey(Key, Services[Index].Name);
        AddDword(Service, L"Start", Services[Index].Start);
        AddDword(Service, L"Type", Services[Index].Type);
        if (Services[Index].HasBootFlags)
            AddDword(Service, L"BootFlags", Services[Index].BootFlags);
    }

    Expect("no boot flags", ControlSet, BootLoad, 0, NULL, "100000000");
    Expect("USB disk boot", ControlSet, BootLoad, CM_SERVICE_USB_DISK_BOOT_LOAD, NULL, "110110000");
    Expect("USB 3 disk boot", ControlSet, BootLoad, CM_SERVICE_USB_DISK_BOOT_LOAD | CM_SERVICE_USB3_DISK_BOOT_LOAD, NULL, "111110000");
    Expect("boot file system", ControlSet, BootLoad, CM_SERVICE_USB3_DISK_BOOT_LOAD, L"bootfs", "101100001");
    Expect("system start", ControlSet, SystemLoad, 0, NULL, "000010000");
    return HOST_CHECK_DONE();
}
