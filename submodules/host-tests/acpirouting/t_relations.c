/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PnP relation list sizes, reference transfer and allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

typedef void VOID, *PVOID;
typedef int NTSTATUS, BOOLEAN, *PDEVICE_OBJECT;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
typedef struct _LIST { struct _LIST *Flink; } LIST, *PLIST_ENTRY;
typedef struct _BUS_DEVICE
{
    LIST Link, Children;
    int Fdo, Lock, Pci, Started, Absent, Reported, Missing;
    struct _BUS_DEVICE *Parent, *PciRoot;
    PDEVICE_OBJECT Self, PciOwner;
    struct _SCOPE { void *Parent; } *PciScope, *Node;
    ULONG ScopeAddress, Address;
} BUS_DEVICE, *PBUS_DEVICE;
typedef enum { BusRelations, TargetDeviceRelation } DEVICE_RELATION_TYPE;
typedef struct { struct { ULONG_PTR Information; NTSTATUS Status; } IoStatus; } IRP, *PIRP;

#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define MAXULONG UINT32_MAX
#define MAXULONG_PTR UINTPTR_MAX
#define NT_SUCCESS(s) ((s) == STATUS_SUCCESS)
#define TRUE 1
#define FALSE 0
#define LbpInsertCompanion(list,first,child,root) ASSERT(0)
#define LbpRefreshAcpi(Device) STATUS_SUCCESS
#define LbpRefreshPci(Device) ASSERT(0)
#define PAGED_CODE() ((void)0)
#define KeWaitForSingleObject(lock,...) do { ASSERT(!*(lock)); *(lock) = 1; } while (0)
#define KeReleaseMutex(lock,...) do { ASSERT(*(lock)); *(lock) = 0; } while (0)
#define ExAllocatePoolWithTag(pool,size,tag) Allocate(size)
#define ExFreePool(p) free(p)
#define RtlCopyMemory memcpy
#define ObReferenceObject(p) (++*(p))
enum { STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES, STATUS_INTEGER_OVERFLOW };

static int Fail, Calls;
static void *Allocate(size_t Size)
{
    Calls++;
    return Fail ? NULL : calloc(1, Size);
}

#include "bus_relations.h"

/* Every device is in the relations of exactly one parent, and leaves those when the firmware takes it away */
static void
TestRoots(void)
{
    BUS_DEVICE Bus = {0}, Devices[4] = {0};
    int Objects[4] = {0}, Host = 0;
    PDEVICE_RELATIONS List = calloc(1, sizeof(*List));
    IRP Irp = {0};

    ASSERT(List != NULL);
    Bus.Fdo = 1;
    Bus.Children.Flink = &Devices[0].Link;
    for (int I = 0; I < 4; ++I)
    {
        Devices[I].Link.Flink = I < 3 ? &Devices[I + 1].Link : &Bus.Children;
        Devices[I].Parent = &Bus;
        Devices[I].Self = &Objects[I];
    }
    Devices[1].PciRoot = Devices[3].PciRoot = &Devices[0];
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_SUCCESS);
    free(List);
    List = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(List->Count == 2 && List->Objects[0] == &Objects[0] && List->Objects[1] == &Objects[2]);
    ASSERT(Devices[0].Reported && !Devices[1].Reported && Devices[2].Reported && !Devices[3].Reported);
    free(List);

    /* The host bridge's own functions come first */
    List = calloc(1, sizeof(*List));
    ASSERT(List != NULL);
    List->Count = 1;
    List->Objects[0] = &Host;
    Irp.IoStatus.Information = (ULONG_PTR)List;
    ASSERT(LbpRelations(&Devices[0], &Irp, BusRelations) == STATUS_SUCCESS);
    List = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(List->Count == 3 && List->Objects[0] == &Host && List->Objects[1] == &Objects[1] && List->Objects[2] == &Objects[3]);
    ASSERT(Devices[1].Reported && Devices[3].Reported && !Bus.Lock && !Devices[0].Lock);
    free(List);

    Devices[2].Absent = Devices[3].Absent = 1;
    Irp.IoStatus.Information = 0;
    ASSERT(LbpRelations(&Devices[0], &Irp, BusRelations) == STATUS_SUCCESS);
    List = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(List->Count == 1 && List->Objects[0] == &Objects[1] && Devices[3].Missing && !Devices[2].Missing);
    free(List);
    ASSERT(Objects[0] == 1 && Objects[1] == 2 && Objects[2] == 1 && Objects[3] == 1 && !Host);
}

int main(void)
{
    BUS_DEVICE Bus = {0}, Child = {0};
    IRP Irp;
    int Existing = 1, Added = 0;
    PDEVICE_RELATIONS Old = calloc(1, sizeof(*Old)), Result;

    ASSERT(Old != NULL);
    Bus.Fdo = 1;
    Child.Self = &Added;
    Bus.Children.Flink = &Child.Link;
    Child.Link.Flink = &Bus.Children;
    Old->Objects[0] = &Existing;
    Old->Count = MAXULONG;
    Irp.IoStatus.Information = (ULONG_PTR)Old;
    Fail = 1;
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_INTEGER_OVERFLOW);
    ASSERT(!Bus.Lock && !Calls && Irp.IoStatus.Information == (ULONG_PTR)Old);
    Old->Count = 1;
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_INSUFFICIENT_RESOURCES);
    ASSERT(!Bus.Lock && Calls == 1 && Irp.IoStatus.Information == (ULONG_PTR)Old && Added == 0);
    Fail = 0;
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 2 && Result->Objects[0] == &Existing && Result->Objects[1] == &Added);
    ASSERT(!Bus.Lock && Existing == 1 && Added == 1);
    free(Result);
    ASSERT(Child.Reported && !Child.Missing);
    Child.Absent = 1;
    Irp.IoStatus.Information = 0;
    Fail = 1;
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_INSUFFICIENT_RESOURCES);
    ASSERT(!Bus.Lock && Child.Reported && !Child.Missing && Added == 1);
    Fail = 0;
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 0 && Child.Missing && Added == 1);
    free(Result);
    Child.Absent = 0;
    Irp.IoStatus.Information = 0;
    ASSERT(LbpRelations(&Bus, &Irp, BusRelations) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 0 && Child.Missing && Added == 1);
    free(Result);
    Irp.IoStatus.Information = 0;
    ASSERT(LbpRelations(&Child, &Irp, TargetDeviceRelation) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 1 && Result->Objects[0] == &Added && Added == 2 && !Child.Lock);
    free(Result);
    TestRoots();
    puts("Relation bounds, rollback and references passed");
    return 0;
}
