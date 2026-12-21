/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PnP relation list sizes, reference transfer and allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

typedef void VOID, *PVOID;
typedef int NTSTATUS, *PDEVICE_OBJECT;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
typedef struct _LIST { struct _LIST *Flink; } LIST, *PLIST_ENTRY;
typedef struct { LIST Link, Children; int Fdo, Lock, Pci, Absent, Reported, Missing; PDEVICE_OBJECT Self; } BUS_DEVICE, *PBUS_DEVICE;
typedef struct { struct { ULONG_PTR Information; } IoStatus; } IRP, *PIRP;

#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define MAXULONG UINT32_MAX
#define MAXULONG_PTR UINTPTR_MAX
#define NT_SUCCESS(s) ((s) == STATUS_SUCCESS)
#define TRUE 1
#define LbpRefreshAcpi(Device) STATUS_SUCCESS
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
    ASSERT(LbpRelations(&Bus, &Irp) == STATUS_INTEGER_OVERFLOW);
    ASSERT(!Bus.Lock && !Calls && Irp.IoStatus.Information == (ULONG_PTR)Old);
    Old->Count = 1;
    ASSERT(LbpRelations(&Bus, &Irp) == STATUS_INSUFFICIENT_RESOURCES);
    ASSERT(!Bus.Lock && Calls == 1 && Irp.IoStatus.Information == (ULONG_PTR)Old && Added == 0);
    Fail = 0;
    ASSERT(LbpRelations(&Bus, &Irp) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 2 && Result->Objects[0] == &Existing && Result->Objects[1] == &Added);
    ASSERT(!Bus.Lock && Existing == 1 && Added == 1);
    free(Result);
    ASSERT(Child.Reported && !Child.Missing);
    Child.Absent = 1;
    Irp.IoStatus.Information = 0;
    Fail = 1;
    ASSERT(LbpRelations(&Bus, &Irp) == STATUS_INSUFFICIENT_RESOURCES);
    ASSERT(!Bus.Lock && Child.Reported && !Child.Missing && Added == 1);
    Fail = 0;
    ASSERT(LbpRelations(&Bus, &Irp) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 0 && Child.Missing && Added == 1);
    free(Result);
    Child.Absent = 0;
    Irp.IoStatus.Information = 0;
    ASSERT(LbpRelations(&Bus, &Irp) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 0 && Child.Missing && Added == 1);
    free(Result);
    Irp.IoStatus.Information = 0;
    ASSERT(LbpRelations(&Child, &Irp) == STATUS_SUCCESS);
    Result = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    ASSERT(Result->Count == 1 && Result->Objects[0] == &Added && Added == 2 && !Child.Lock);
    free(Result);
    puts("Relation bounds, rollback and references passed");
    return 0;
}
