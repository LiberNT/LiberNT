/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SystemCMOS field transfers through the NTOS operation region interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <string.h>
#include "opcodes.h"

unsigned int HostChecks, HostCheckFailures;

typedef int32_t NTSTATUS;
#include <psdk/ntstatus.h>
typedef void *PVOID;
typedef uint8_t UCHAR, *PUCHAR;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef int64_t LONGLONG;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct { AML_NODE *Node; unsigned Refs; } DEVICE, *PDEVICE_OBJECT, *PBUS_DEVICE;
typedef NTSTATUS (*PACPI_OP_REGION_HANDLER)(ULONG, PVOID, ULONG, ULONG, PULONG, ULONG_PTR, PVOID, PVOID);
static unsigned Depth;
static int Fail;
#define __cdecl
#define MAXUCHAR UINT8_MAX
#define MAXULONG UINT32_MAX
#define PAGED_CODE() ((void)0)
#define LbpOurDevice(d) (d)
#define ObReferenceObject(d) (++(d)->Refs)
#define ObDereferenceObject(d) do { HOST_CHECK((d)->Refs > 0); --(d)->Refs; } while (0)
#define IoGetDeviceAttachmentBaseRef(d) (ObReferenceObject(d), (d))
#define LbpAcquireAml() (++Depth)
#define LbpReleaseAml() do { HOST_CHECK(Depth > 0); --Depth; } while (0)
#define ExAllocatePoolWithTag(pool,bytes,tag) (Fail ? NULL : malloc(bytes))
#define ExFreePoolWithTag(ptr,tag) free(ptr)
#define LbpRegionPci(...) (abort(), 0)
#define MmMapIoSpace(address,size,type) ((void)(address), abort(), (PUCHAR)NULL)
#define MmUnmapIoSpace(...) abort()
#define WRITE_REGISTER_UCHAR(...) abort()
#define WRITE_REGISTER_USHORT(...) abort()
#define WRITE_REGISTER_ULONG(...) abort()
#define READ_REGISTER_UCHAR(...) (abort(), 0)
#define READ_REGISTER_USHORT(...) (abort(), 0)
#define READ_REGISTER_ULONG(...) (abort(), 0)
#include "regions.h"

static DEVICE Owner;
static uint8_t Bytes[2];
static unsigned Calls;
static uint64_t Heap[1024];
static size_t Used;

static void *
Allocate(void *Unused, size_t Size)
{
    size_t Offset = Used;
    (void)Unused;
    if (Size > sizeof(Heap) - Offset)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (uint8_t *)Heap + Offset;
}

static NTSTATUS
Cmos(ULONG Op, PVOID Handle, ULONG Address, ULONG Size, PULONG Data, ULONG_PTR Cookie, PVOID Done, PVOID Arg)
{
    ++Calls;
    HOST_CHECK(Depth == 1 && Cookie == (uintptr_t)Bytes && !Done && !Arg);
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Handle) == STATUS_DEVICE_BUSY);
    if (Address < 0x30 || Address > 0x31 || Size != 1)
        return STATUS_INVALID_PARAMETER;
    if (Op == ACPI_OPREGION_WRITE)
        Bytes[Address - 0x30] = (uint8_t)*Data;
    else
        *Data = Bytes[Address - 0x30];
    return STATUS_SUCCESS;
}

static void
TestCmos(void)
{
    static const uint8_t Table[] = {
        0x5b,0x80,'R','T','C','0',5,0x0a,0x30,0x0a,2,
        0x5b,0x81,11,'R','T','C','0',1,'D','A','T','0',16,
        0x5b,0x81,11,'R','T','C','0',2,'W','I','D','E',16,
        20,17,'T','E','S','T',1,0x70,0x68,'D','A','T','0',0xa4,'D','A','T','0'
    };
    AML_CONTEXT Context = {.Allocate = Allocate, .Access = LbpAccessRegion};
    AML_VALUE Arg = {AmlInteger, 0, {0xa17e}}, Value;
    DEVICE Other = {0};
    PVOID Handle = NULL;
    ULONG Space = ACPI_OPREGION_REGION_SPACE_CMOS_CONFIG;
    ULONG Raw = ACPI_OPREGION_ACCESS_AS_RAW;
    int Loaded = AmlLoad(&Context, Table, sizeof(Table));

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Owner.Node = Context.Root;
    Fail = 1;
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Handle && !Owner.Refs && !LbpHandlers);
    Fail = 0;
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_SUCCESS);
    HOST_CHECK(Handle && Owner.Refs == 1 && !Depth);
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Other, Handle) == STATUS_INVALID_PARAMETER);
    LbpAcquireAml();
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TEST"), &Arg, 1, &Value));
    HOST_CHECK(Value.Kind == AmlInteger && Value.Number == Arg.Number);
    HOST_CHECK(Bytes[0] == 0x7e && Bytes[1] == 0xa1 && Calls == 4);
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "WIDE"), NULL, 0, &Value));
    HOST_CHECK(Calls == 4);
    LbpReleaseAml();
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Handle) == STATUS_SUCCESS);
    HOST_CHECK(!Owner.Refs && !Depth && !LbpHandlers);
    LbpAcquireAml();
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "DAT0"), NULL, 0, &Value));
    LbpReleaseAml();
    HOST_CHECK(Calls == 4);
}

int main(void)
{
    TestCmos();
    printf("%u checks, %u failures\n", HostChecks, HostCheckFailures);
    return HostCheckFailures != 0;
}
