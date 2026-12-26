/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI catalog boundaries and direct UEFI runtime calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef const char *PCSTR;
typedef char CHAR, *PCHAR;
typedef size_t SIZE_T;
typedef unsigned char UCHAR, BOOLEAN;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef ULONG_PTR (*PHALP_EFI_RUNTIME_SERVICE)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);
typedef struct
{
    UCHAR BaseClass, SubClass, HeaderType;
    uint16_t VendorID, DeviceID;
    union { struct { uint16_t SubVendorID, SubSystemID; } type0; } u;
} PCI_COMMON_CONFIG;

#define _snprintf snprintf
#define NTAPI
#define TRUE 1
#define HALP_EFI_ARGUMENTS 5
#define PCI_MULTIFUNCTION 0x80
#define PCI_DEVICE_TYPE 0
#define _In_
#define _In_z_
#define _Out_
#define _In_reads_(n)
#define _Out_writes_z_(n)
#define CODE_SEG(s)
#define ASSERT assert
#define RtlCopyMemory memcpy
#define min(a, b) ((a) < (b) ? (a) : (b))
#define CHECK(x) do { if (!(x)) { printf("Failed line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static const UCHAR ClassTable[] = "C 01  Storage\n\t08  NVMe\nC 02  Network\n\t00  Ethernet";
static const UCHAR VendorTable[] =
    "1234  Vendor\n# comment\n\t0001  Product\n\t\t0002 0003  Board\n"
    "\t0004  Other\n\t\t0002 0005  Sibling\n5678  Another\n\t0006  Last";
#define ClassTable_SIZE (sizeof(ClassTable) - 1)
#define VendorTable_SIZE (sizeof(VendorTable) - 1)

#include "pci_name_types.h"
#include "pci_names.h"
#include "efi_call.h"

static ULONG_PTR
Service(ULONG_PTR A, ULONG_PTR B, ULONG_PTR C, ULONG_PTR D, ULONG_PTR E)
{
    return A + 2 * B + 3 * C + 4 * D + 5 * E;
}

int main(void)
{
    PCI_COMMON_CONFIG Config = {1, 8, PCI_MULTIFUNCTION, 0x1234, 1, {{2, 3}}};
    HALP_PCI_NAMES Names;
    CHAR Short[3];
    ULONG_PTR Arguments[5] = {1, 2, 3, 4, 5}, Status;

    HalpPciLookupNames(&Config, &Names);
    CHECK(!strcmp(Names.Class, "NVMe"));
    CHECK(!strcmp(Names.Vendor, "Vendor"));
    CHECK(!strcmp(Names.Product, "Product"));
    CHECK(!strcmp(Names.Subsystem, "Board"));
    Config.u.type0.SubSystemID = 5;
    Config.SubClass = 0;
    HalpPciLookupNames(&Config, &Names);
    CHECK(!strcmp(Names.Class, "Storage"));
    CHECK(!strcmp(Names.Subsystem, "Unknown"));
    Config.DeviceID = 6;
    HalpPciLookupNames(&Config, &Names);
    CHECK(!strcmp(Names.Product, "Unknown device"));
    Config.VendorID = 0x5678;
    HalpPciLookupNames(&Config, &Names);
    CHECK(!strcmp(Names.Product, "Last"));
    HalpPciFindName(ClassTable, ClassTable + ClassTable_SIZE, "C 01  ", Short, sizeof(Short));
    CHECK(!strcmp(Short, "St"));
    CHECK(HalpArchCallEfiRuntime(Service, Arguments, &Status));
    CHECK(Status == 55);
    return 0;
}
