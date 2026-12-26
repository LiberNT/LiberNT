/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI hardwired and link-device interrupt routes on overlapping buses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <string.h>

typedef void *PVOID;
typedef const char *PCSTR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef uint64_t ULONGLONG;
typedef uint16_t USHORT;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef size_t SIZE_T;
typedef struct { AML_NODE *Node; ULONG Segment, BusNumber; } BUS_DEVICE, *PBUS_DEVICE;
typedef struct
{
    ULONG Segment;
    UCHAR Bus, Device, Pin;
    ULONG Gsi;
    UCHAR Polarity, TriggerMode;
} HAL_ACPI_PCI_ROUTE_ENTRY;

#define TRUE 1
#define FALSE 0
#define MAXULONG UINT32_MAX
#define PCI_MAX_DEVICES 32
#define NTAPI
#define ASSERT HOST_CHECK
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define ReadAcquire(x) (*(x))
#define ExAllocatePoolWithTag(pool,bytes,tag) (Fail ? NULL : malloc(bytes))
#define ExFreePoolWithTag(p,tag) free(p)
#define DPRINT1(...) (++Warnings)
enum { STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES, STATUS_ACPI_INVALID_DATA };
enum { HAL_ACPI_POLARITY_HIGH, HAL_ACPI_POLARITY_LOW };
enum { HAL_ACPI_TRIGGER_EDGE, HAL_ACPI_TRIGGER_LEVEL };

unsigned int HostChecks, HostCheckFailures;
static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static LONG LbpRouteCount;
static int Fail, Updates, Warnings;

static void
HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger)
{
    HOST_CHECK((Gsi == 303 && Polarity == HAL_ACPI_POLARITY_LOW && Trigger == HAL_ACPI_TRIGGER_LEVEL) ||
               (Gsi == 11 && Polarity == HAL_ACPI_POLARITY_HIGH && Trigger == HAL_ACPI_TRIGGER_EDGE));
    ++Updates;
}

#define LbpPlanLink(Context, Node, Index, Route) FALSE
static AML_NODE *Remembered;

/* Only a link that gave a route is asked to be set again */
static void
LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings)
{
    HOST_CHECK(Settings->Kind == AmlBuffer && Settings->Bytes == Node->Child->Value.Bytes && Settings->Size == Node->Child->Value.Size);
    Remembered = Node;
}

#include "routing.h"

int main(void)
{
    uint8_t Template[] = {0x22, 0x00, 0x08, 0x79, 0};
    AML_NODE Root = {0}, Table = {0}, Link = {0}, Crs = {0};
    AML_NODE Sta = {.Name = {'_', 'S', 'T', 'A'}, .Value = {.Kind = AmlInteger}};
    AML_CONTEXT Context = {0};
    AML_VALUE Fields[4] = {0}, Rows[2] = {0}, Value = {0};
    BUS_DEVICE Bus = {&Root, 0, 3};
    HAL_ACPI_PCI_ROUTE_ENTRY *Old;
    ULONG Count = 0, Gsi = 0;
    UCHAR Polarity = UINT8_MAX, Trigger = UINT8_MAX;

    Root.Child = &Table;
    memcpy(Table.Name, "_PRT", 4);
    Table.Value.Kind = AmlPackage;
    Table.Value.Items = Rows;
    Table.Value.Size = 2;
    Rows[0].Kind = AmlPackage;
    Rows[0].Size = 4;
    Rows[0].Items = Fields;
    Rows[1].Kind = AmlPackage;
    Rows[1].Size = 3;
    Fields[0].Kind = Fields[1].Kind = Fields[2].Kind = Fields[3].Kind = AmlInteger;
    Fields[0].Number = 0x5ffff;
    Fields[1].Number = 1;
    Fields[3].Number = 303;
    HOST_CHECK(!AmlEvaluate(&Context, &Table, NULL, 0, &Value));
    HOST_CHECK(!Context.Depth && !LbpRoutes && !Count && !Updates);
    Rows[1].Items = Fields;
    HOST_CHECK(LbpBusRoutes(&Context, &Table.Value, Bus.Segment, Bus.BusNumber, &LbpRoutes, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 1 && Updates == 1);
    Old = LbpRoutes;
    Bus.Segment = 1;
    Link.Child = &Crs;
    memcpy(Crs.Name, "_CRS", 4);
    Crs.Value.Kind = AmlBuffer;
    Crs.Value.Bytes = Template;
    Crs.Value.Size = sizeof(Template);
    Fields[2].Kind = AmlReference;
    Fields[2].Object = &Link;
    Fields[3].Number = 0;
    Fail = 1;
    HOST_CHECK(LbpBusRoutes(&Context, &Table.Value, Bus.Segment, Bus.BusNumber, &LbpRoutes, &Count) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Count == 1 && Old == LbpRoutes && Updates == 1);
    Fail = 0;
    HOST_CHECK(LbpBusRoutes(&Context, &Table.Value, Bus.Segment, Bus.BusNumber, &LbpRoutes, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 2 && Updates == 2 && Remembered == &Link);
    Remembered = NULL;
    if (!LbpRoutes || Count != 2)
    {
        free(LbpRoutes);
        return HOST_CHECK_DONE();
    }
    LbpRouteCount = Count;
    HOST_CHECK(LbpRoute(0, 3, 5, 0, 2, &Gsi, NULL, NULL) && Gsi == 303);
    HOST_CHECK(LbpRoute(1, 3, 5, 2, 2, &Gsi, &Polarity, &Trigger) && Gsi == 11);
    HOST_CHECK(Polarity == HAL_ACPI_POLARITY_HIGH && Trigger == HAL_ACPI_TRIGGER_EDGE);
    HOST_CHECK(!LbpRoute(1, 3, 5, 2, 3, &Gsi, NULL, NULL));
    HOST_CHECK(!LbpRoute(1, 4, 5, 2, 2, &Gsi, NULL, NULL));
    HOST_CHECK(!LbpRoute(2, 3, 5, 2, 2, &Gsi, NULL, NULL));
    Crs.Next = &Sta;
    HOST_CHECK(!LbpLink(&Context, &Link, 0, LbpRoutes) && !Remembered);
    Crs.Next = NULL;
    Crs.Value.Size = 2;
    HOST_CHECK(!LbpLink(&Context, &Link, 0, LbpRoutes) && !Remembered);
    HOST_CHECK(LbpRoutes[0].Gsi == 303);
    free(LbpRoutes);
    LbpRoutes = NULL;
    LbpRouteCount = 0;
    return HOST_CHECK_DONE();
}
