/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCI interrupt links get their settings back after a sleep
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <string.h>

int HostTestFailures;
static int HostTestChecks;

#define CHECK(Condition, ...) \
    do \
    { \
        HostTestChecks++; \
        if (!(Condition)) \
        { \
            HostTestFailures++; \
            printf("FAIL line %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

/* ACPI 6.5, 6.2.13 and 6.2.16: _CRS tells the setting in use and _SRS makes one. A link that is off reports interrupt 0. */
typedef struct _FAKE_LINK
{
    const char *Name;
    UINT32 Interrupt;
    UINT8 Extended;
    UINT8 Fixed;
    UINT8 Polarity;
    UINT8 Triggering;
    UINT32 Hardware;
    int Programmed;
    int Fail;
} FAKE_LINK;

static FAKE_LINK Links[] =
{
    { "LNKA", 10, 1, 0, ACPI_ACTIVE_HIGH, ACPI_LEVEL_SENSITIVE, 0, 0, 0 },
    { "LNKB", 5, 0, 0, ACPI_ACTIVE_LOW, ACPI_LEVEL_SENSITIVE, 0, 0, 0 },
    { "LNKC", 0, 1, 0, ACPI_ACTIVE_HIGH, ACPI_LEVEL_SENSITIVE, 0, 0, 0 },
    { "LNKS", 9, 1, 1, ACPI_ACTIVE_HIGH, ACPI_LEVEL_SENSITIVE, 0, 0, 0 },
    { "LNKD", 11, 1, 0, ACPI_ACTIVE_HIGH, ACPI_LEVEL_SENSITIVE, 0, 0, 0 },
};

/* The source of each interrupt pin of devices 1 to 3; NULL is an interrupt without a link */
static const char *const Pins[3][4] =
{
    { "LNKA", "LNKB", "LNKC", "LNKD" },
    { "LNKB", "LNKA", "LNKD", "LNKS" },
    { NULL, "LNKA", "GONE", NULL },
};

static int Root;
static PHAL_ACPI_PCI_ROUTE_QUERY Provider;
static int Allocations;

static FAKE_LINK *FindLink(ACPI_HANDLE Handle)
{
    size_t Index;

    for (Index = 0; Index < ACPI_ARRAY_LENGTH(Links); Index++)
    {
        if (Handle == (ACPI_HANDLE)&Links[Index])
            return &Links[Index];
    }
    return NULL;
}

KIRQL KeGetCurrentIrql(VOID)
{
    return PASSIVE_LEVEL;
}

PVOID ExAllocatePoolWithTag(int PoolType, size_t Size, ULONG Tag)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);
    Allocations++;
    return malloc(Size);
}

VOID ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    Allocations--;
    free(Block);
}

void AcpiOsFree(void *Memory)
{
    Allocations--;
    free(Memory);
}

VOID NTAPI HalpRegisterPciRouteQuery(PHAL_ACPI_PCI_ROUTE_QUERY NewProvider)
{
    Provider = NewProvider;
}

ACPI_STATUS BuspGetCurrentResources(ACPI_HANDLE Handle, ACPI_BUFFER *Buffer)
{
    const FAKE_LINK *Link = FindLink(Handle);
    ACPI_RESOURCE *Resource;

    if (Link == NULL)
        return AE_NOT_FOUND;
    Buffer->Length = 2 * sizeof(*Resource);
    Resource = calloc(1, Buffer->Length);
    Allocations++;
    Buffer->Pointer = Resource;
    Resource->Length = sizeof(*Resource);
    if (Link->Extended)
    {
        Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
        Resource->Data.ExtendedIrq.Polarity = Link->Polarity;
        Resource->Data.ExtendedIrq.Triggering = Link->Triggering;
        Resource->Data.ExtendedIrq.InterruptCount = 1;
        Resource->Data.ExtendedIrq.Interrupts[0] = Link->Hardware;
    }
    else
    {
        Resource->Type = ACPI_RESOURCE_TYPE_IRQ;
        Resource->Data.Irq.Polarity = Link->Polarity;
        Resource->Data.Irq.Triggering = Link->Triggering;
        Resource->Data.Irq.InterruptCount = Link->Hardware ? 1 : 0;
        Resource->Data.Irq.Interrupts[0] = (UINT8)Link->Hardware;
    }
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = sizeof(*Resource);
    return AE_OK;
}

ACPI_STATUS BuspSetCurrentResources(ACPI_HANDLE Handle, ACPI_BUFFER *Buffer)
{
    const ACPI_RESOURCE *Resource = Buffer->Pointer;
    FAKE_LINK *Link = FindLink(Handle);
    UINT32 Interrupt;

    CHECK(Link != NULL, "_SRS of something that is no link");
    CHECK(Resource != NULL && Buffer->Length == 2 * sizeof(*Resource), "%s: %u bytes of resources",
          Link->Name, (unsigned)Buffer->Length);
    if (Link->Fixed)
        return AE_NOT_FOUND;
    Link->Programmed++;
    if (Link->Fail)
        return AE_ERROR;
    if (Link->Extended)
    {
        CHECK(Resource->Type == ACPI_RESOURCE_TYPE_EXTENDED_IRQ && Resource->Data.ExtendedIrq.InterruptCount == 1 &&
              Resource->Data.ExtendedIrq.Polarity == Link->Polarity &&
              Resource->Data.ExtendedIrq.Triggering == Link->Triggering, "%s: another kind of interrupt", Link->Name);
        Interrupt = Resource->Data.ExtendedIrq.Interrupts[0];
    }
    else
    {
        CHECK(Resource->Type == ACPI_RESOURCE_TYPE_IRQ && Resource->Data.Irq.InterruptCount == 1 &&
              Resource->Data.Irq.Polarity == Link->Polarity && Resource->Data.Irq.Triggering == Link->Triggering,
              "%s: another kind of interrupt", Link->Name);
        Interrupt = Resource->Data.Irq.Interrupts[0];
    }
    CHECK(Interrupt != 0, "%s: interrupt 0 is no setting", Link->Name);
    Link->Hardware = Interrupt;
    return AE_OK;
}

ACPI_STATUS BuspGetIrqRoutingTable(ACPI_HANDLE Handle, ACPI_BUFFER *Buffer)
{
    UINT32 Length = (UINT32)((offsetof(ACPI_PCI_ROUTING_TABLE, Source) + 5 + 7) & ~(size_t)7);
    ACPI_PCI_ROUTING_TABLE *Route;
    UINT32 Index;
    UINT8 *Table;

    if (Handle != (ACPI_HANDLE)&Root)
        return AE_NOT_FOUND;
    Table = calloc(13, Length);
    Allocations++;
    for (Index = 0; Index < 12; Index++)
    {
        const char *Source = Pins[Index / 4][Index % 4];

        Route = (ACPI_PCI_ROUTING_TABLE *)(Table + Index * Length);
        Route->Length = Length;
        Route->Pin = Index % 4;
        Route->Address = ((UINT64)(Index / 4 + 1) << 16) | 0xFFFF;
        Route->SourceIndex = Source ? 0 : 20 + Index;
        if (Source)
            strcpy(Route->Source, Source);
    }
    Buffer->Pointer = Table;
    Buffer->Length = 13 * Length;
    return AE_OK;
}

ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Pathname, ACPI_HANDLE *RetHandle)
{
    size_t Index;

    if (Parent != (ACPI_HANDLE)&Root)
        return AE_NOT_FOUND;
    for (Index = 0; Index < ACPI_ARRAY_LENGTH(Links); Index++)
    {
        if (!strcmp(Links[Index].Name, Pathname))
        {
            *RetHandle = (ACPI_HANDLE)&Links[Index];
            return AE_OK;
        }
    }
    return AE_NOT_FOUND;
}

ACPI_STATUS AcpiGetObjectInfo(ACPI_HANDLE Object, ACPI_DEVICE_INFO **ReturnBuffer)
{
    UNREFERENCED_PARAMETER(Object);
    Allocations++;
    *ReturnBuffer = calloc(1, sizeof(ACPI_DEVICE_INFO));
    return AE_OK;
}

ACPI_STATUS AcpiEvaluateObjectTyped(ACPI_HANDLE Object, ACPI_STRING Pathname, ACPI_OBJECT_LIST *ParameterObjects,
                                    ACPI_BUFFER *ReturnObjectBuffer, ACPI_OBJECT_TYPE ReturnType)
{
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Pathname);
    UNREFERENCED_PARAMETER(ParameterObjects);
    UNREFERENCED_PARAMETER(ReturnObjectBuffer);
    UNREFERENCED_PARAMETER(ReturnType);
    return AE_NOT_FOUND;
}

ACPI_STATUS AcpiGetNextObject(ACPI_OBJECT_TYPE Type, ACPI_HANDLE Parent, ACPI_HANDLE Child, ACPI_HANDLE *OutHandle)
{
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Parent);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(OutHandle);
    return AE_NOT_FOUND;
}

ACPI_STATUS AcpiOsReadPciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 *Value, UINT32 Width)
{
    UNREFERENCED_PARAMETER(PciId);
    UNREFERENCED_PARAMETER(Reg);
    UNREFERENCED_PARAMETER(Value);
    UNREFERENCED_PARAMETER(Width);
    return AE_NOT_FOUND;
}

ACPI_STATUS AcpiGetDevices(char *Hid, ACPI_WALK_CALLBACK UserFunction, void *Context, void **ReturnValue)
{
    if (strcmp(Hid, "PNP0A03") != 0)
        return AE_OK;
    return UserFunction((ACPI_HANDLE)&Root, 1, Context, ReturnValue);
}

ACPI_STATUS AcpiWalkNamespace(ACPI_OBJECT_TYPE Type, ACPI_HANDLE StartObject, UINT32 MaxDepth,
                              ACPI_WALK_CALLBACK DescendingCallback, ACPI_WALK_CALLBACK AscendingCallback,
                              void *Context, void **ReturnValue)
{
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(StartObject);
    UNREFERENCED_PARAMETER(MaxDepth);
    UNREFERENCED_PARAMETER(DescendingCallback);
    UNREFERENCED_PARAMETER(AscendingCallback);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(ReturnValue);
    return AE_OK;
}

ACPI_STATUS AcpiEvaluateObject(ACPI_HANDLE Object, ACPI_STRING Pathname, ACPI_OBJECT_LIST *ParameterObjects,
                               ACPI_BUFFER *ReturnObjectBuffer)
{
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Pathname);
    UNREFERENCED_PARAMETER(ParameterObjects);
    UNREFERENCED_PARAMETER(ReturnObjectBuffer);
    return AE_NOT_FOUND;
}

static void Boot(void)
{
    size_t Index;

    for (Index = 0; Index < ACPI_ARRAY_LENGTH(Links); Index++)
        Links[Index].Hardware = Links[Index].Interrupt;
}

/* The chipset forgets the settings that _SRS makes */
static void Sleep(void)
{
    size_t Index;

    for (Index = 0; Index < ACPI_ARRAY_LENGTH(Links); Index++)
    {
        Links[Index].Programmed = 0;
        if (!Links[Index].Fixed)
            Links[Index].Hardware = 0;
    }
}

static void CheckRoute(UCHAR Device, UCHAR Pin, ULONG Expected)
{
    ULONG Gsi = 0;
    BOOLEAN Found = Provider(0, 0, Device, 0, Pin, &Gsi, NULL, NULL);

    CHECK(Expected ? Found && Gsi == Expected : !Found || Gsi == 0, "device %u pin %u: found %d, interrupt %lu, expected %lu",
          Device, Pin, Found, (unsigned long)Gsi, (unsigned long)Expected);
}

static void CheckRoutes(void)
{
    CheckRoute(1, 1, 10);
    CheckRoute(1, 2, 5);
    CheckRoute(1, 3, 0);
    CheckRoute(1, 4, 11);
    CheckRoute(2, 4, 9);
    CheckRoute(3, 1, 28);
    CheckRoute(3, 3, 0);
}

static void CheckAwake(int Round)
{
    size_t Index;

    for (Index = 0; Index < ACPI_ARRAY_LENGTH(Links); Index++)
    {
        const FAKE_LINK *Link = &Links[Index];
        int Expected = Link->Interrupt != 0 && !Link->Fixed;

        CHECK(Link->Hardware == (Link->Fail ? 0 : Link->Interrupt), "round %d: %s is at interrupt %u, not %u",
              Round, Link->Name, Link->Hardware, Link->Interrupt);
        CHECK(Link->Programmed == Expected, "round %d: %s was programmed %d times, not %d",
              Round, Link->Name, Link->Programmed, Expected);
    }
}

int main(void)
{
    int Round, Before;

    Boot();
    acpi_pci_link_init();
    if (Provider == NULL)
    {
        printf("FAIL no routing provider registered\n");
        return 1;
    }
    CheckRoutes();

    for (Round = 0; Round < 3; Round++)
    {
        Links[0].Fail = Round == 1;
        Before = Allocations;
        Sleep();
        acpi_pci_link_resume();
        CheckAwake(Round);
        CheckRoutes();
        CHECK(Allocations == Before, "round %d: %d allocations, not %d", Round, Allocations, Before);
    }

    /* A second start reads the settings again */
    Links[4].Interrupt = 7;
    Boot();
    acpi_pci_link_init();
    CheckRoute(1, 4, 7);
    Sleep();
    acpi_pci_link_resume();
    CheckAwake(3);

    acpi_pci_link_exit();
    CHECK(Provider == NULL && Allocations == 0, "exit left provider %p, %d allocations", (void *)Provider, Allocations);
    Sleep();
    acpi_pci_link_resume();
    CHECK(Links[0].Programmed == 0 && Allocations == 0, "a link was programmed after the exit");

    printf("%d checks, %d failures\n", HostTestChecks, HostTestFailures);
    return HostTestFailures != 0;
}
