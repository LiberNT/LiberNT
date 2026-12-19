/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A service whose BootFlags match the boot scenario is loaded as a boot driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define TRUE 1
#define FALSE 0
#define NTAPI
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
#define HCELL_NIL ((HCELL_INDEX)-1)
#define SERVICE_KERNEL_DRIVER 1
#define SERVICE_FILE_SYSTEM_DRIVER 2
#define SERVICE_RECOGNIZER_DRIVER 8
#define SERVICE_WIN32_OWN_PROCESS 0x10
#define CM_SERVICE_USB_DISK_BOOT_LOAD 0x4
#define CM_SERVICE_USB3_DISK_BOOT_LOAD 0x10
#define RTL_CONSTANT_STRING(s) { 0, 0, s }
#define RtlInitUnicodeString(u, s) ((u)->Buffer = (s))
#define _In_
#define _In_opt_
#define _Inout_
#define CODE_SEG(s)
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG, *PULONG;
typedef ULONG HCELL_INDEX;
typedef const wchar_t *PCWSTR;
typedef struct { unsigned short Length, MaximumLength; PCWSTR Buffer; } UNICODE_STRING, *PCUNICODE_STRING;
typedef struct { int Unused; } HHIVE, *PHHIVE, LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Index; } CM_KEY_NODE, *PCM_KEY_NODE;
typedef enum { BootLoad, SystemLoad, AutoLoad, DemandLoad, DisableLoad } SERVICE_LOAD_TYPE;

typedef struct { const wchar_t *Name; ULONG Start, Type, BootFlags; BOOLEAN HasBootFlags; } SERVICE;
static const SERVICE Services[] = {
    { L"disk", 0, SERVICE_KERNEL_DRIVER, 0, FALSE },
    { L"usbehci", 3, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"usbxhci", 3, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB3_DISK_BOOT_LOAD, TRUE },
    { L"usbstor", 3, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD | CM_SERVICE_USB3_DISK_BOOT_LOAD, TRUE },
    { L"sysusb", 1, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"offusb", 4, SERVICE_KERNEL_DRIVER, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"usbsvc", 3, SERVICE_WIN32_OWN_PROCESS, CM_SERVICE_USB_DISK_BOOT_LOAD, TRUE },
    { L"plain", 3, SERVICE_KERNEL_DRIVER, 0, FALSE },
};
#define COUNT (sizeof(Services) / sizeof(Services[0]))
#define SERVICES_CELL 1000
#define CONTROL_CELL 1001
static CM_KEY_NODE Nodes[COUNT + 2];
static BOOLEAN Listed[COUNT];
static int Failures;

static PCM_KEY_NODE HvGetCell(PHHIVE Hive, HCELL_INDEX Cell)
{
    (void)Hive;
    if (Cell == SERVICES_CELL) return &Nodes[COUNT];
    if (Cell == CONTROL_CELL) return &Nodes[COUNT + 1];
    return Cell < COUNT ? &Nodes[Cell] : NULL;
}
static void HvReleaseCell(PHHIVE Hive, HCELL_INDEX Cell) { (void)Hive; (void)Cell; }
static HCELL_INDEX CmpFindSubKeyByName(PHHIVE Hive, PCM_KEY_NODE Node, PCUNICODE_STRING Name)
{
    ULONG i;
    (void)Hive;
    if (Node == &Nodes[COUNT])
    {
        for (i = 0; i < COUNT; i++)
            if (!wcscmp(Services[i].Name, Name->Buffer)) return i;
        return HCELL_NIL;
    }
    return (Node == &Nodes[COUNT + 1] && !wcscmp(Name->Buffer, L"Services")) ? SERVICES_CELL : HCELL_NIL;
}
static HCELL_INDEX CmpFindSubKeyByNumber(PHHIVE Hive, PCM_KEY_NODE Node, ULONG Number)
{
    (void)Hive; (void)Node;
    return Number < COUNT ? Number : HCELL_NIL;
}
static BOOLEAN CmpReadDword(PHHIVE Hive, PCM_KEY_NODE Node, PCWSTR Name, PULONG Result)
{
    const SERVICE *Service = &Services[Node->Index];
    (void)Hive;
    *Result = 0;
    if (!wcscmp(Name, L"Start")) *Result = Service->Start;
    else if (!wcscmp(Name, L"Type")) *Result = Service->Type;
    else if (!wcscmp(Name, L"BootFlags") && Service->HasBootFlags) *Result = Service->BootFlags;
    else return FALSE;
    return TRUE;
}
static BOOLEAN CmpAddDriverToList(PHHIVE Hive, HCELL_INDEX Cell, PLIST_ENTRY Head)
{
    (void)Hive; (void)Head;
    if (Cell >= COUNT || Listed[Cell]) { printf("FAIL: cell %lu listed twice or out of range\n", Cell); Failures++; return FALSE; }
    Listed[Cell] = TRUE;
    return TRUE;
}

#include "boot_flags_promote.h"

static void Expect(const char *Scenario, SERVICE_LOAD_TYPE LoadType, ULONG BootFlags, const char *Want)
{
    HHIVE Hive;
    LIST_ENTRY Head;
    ULONG i;

    memset(Listed, 0, sizeof(Listed));
    for (i = 0; i < COUNT + 2; i++) Nodes[i].Index = (int)i;
    if (!CmpFindDrivers(&Hive, CONTROL_CELL, LoadType, BootFlags, NULL, &Head))
    {
        printf("FAIL %s: the driver list was not built\n", Scenario);
        Failures++;
        return;
    }
    for (i = 0; i < COUNT; i++)
    {
        if (Listed[i] != (Want[i] == '1'))
        {
            printf("FAIL %s: %ls %s\n", Scenario, Services[i].Name, Listed[i] ? "was listed" : "was not listed");
            Failures++;
        }
    }
}

int main(void)
{
    Expect("no boot flags", BootLoad, 0, "10000000");
    Expect("USB disk boot", BootLoad, CM_SERVICE_USB_DISK_BOOT_LOAD, "11011000");
    Expect("USB 3 disk boot", BootLoad, CM_SERVICE_USB_DISK_BOOT_LOAD | CM_SERVICE_USB3_DISK_BOOT_LOAD, "11111000");
    Expect("system start", SystemLoad, 0, "00001000");
    if (Failures) return 1;
    printf("PASS\n");
    return 0;
}
