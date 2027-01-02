/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Built-in and registered address space transfers through the NTOS operation region interface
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
typedef void VOID;
typedef int BOOLEAN;
enum { FALSE, TRUE };
typedef struct { size_t Mark; } BUS_HEAP;
typedef uint8_t UCHAR, *PUCHAR;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef int64_t LONGLONG;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct _DEVICE { AML_NODE *Node; unsigned Refs; struct _DEVICE *Parent; int Fdo; } DEVICE, *PDEVICE_OBJECT, *PBUS_DEVICE;
typedef NTSTATUS (*PACPI_OP_REGION_HANDLER)(ULONG, PVOID, ULONG, ULONG, PULONG, ULONG_PTR, PVOID, PVOID);
static unsigned Depth;
static int Fail;
#define __cdecl
#define MAXUCHAR UINT8_MAX
#define MAXULONG UINT32_MAX
#define PAGED_CODE() ((void)0)
#define ASSERT HOST_CHECK
#define LbpOurDevice(d) (d)
#define ObReferenceObject(d) (++(d)->Refs)
#define ObDereferenceObject(d) do { HOST_CHECK((d)->Refs > 0); --(d)->Refs; } while (0)
#define IoGetDeviceAttachmentBaseRef(d) (ObReferenceObject(d), (d))
#define LbpAcquireAml() (++Depth)
#define LbpReleaseAml() do { HOST_CHECK(Depth > 0); --Depth; } while (0)
#define ExAllocatePoolWithTag(pool,bytes,tag) (Fail ? NULL : malloc(bytes))
#define ExFreePoolWithTag(ptr,tag) free(ptr)
#define LbpRegionPci(...) (abort(), 0)
static AML_NODE *ControllerRegion;
static uint64_t ControllerAddress;
static unsigned ControllerWidth;
static int
LbpAccessController(AML_NODE *Region, uint64_t Address, unsigned Width, int Write, uint64_t *Value)
{
    ControllerRegion = Region;
    ControllerAddress = Address;
    ControllerWidth = Width;
    if (!Write)
        *Value = 0x5a;
    return 1;
}
#define MAXUSHORT UINT16_MAX
#define min(a,b) ((a) < (b) ? (a) : (b))
#define KeMemoryBarrier() ((void)++Barriers)
#define PCIBus 5
static _Alignas(16) uint8_t Memory[64];
static uint8_t Ports[16];
static unsigned Transfers[9], PortTransfers[9], Maps, Barriers;
static int PortWindow;

static PUCHAR
LbpMapRegister(PHYSICAL_ADDRESS Address, ULONG Size)
{
    uint64_t Offset = (uint64_t)Address.QuadPart - 0x1000;

    HOST_CHECK(Offset <= sizeof(Memory) && Size <= sizeof(Memory) - Offset && !(Offset & (Size - 1)));
    if (Offset > sizeof(Memory) || Size > sizeof(Memory) - Offset)
        return NULL;
    ++Maps;
    return Memory + Offset;
}

static uint64_t
RegisterIo(volatile void *Address, unsigned Width, int Write, uint64_t Value)
{
    HOST_CHECK(Maps && !((uintptr_t)Address & (Width - 1)));
    ++Transfers[Width];
    if (Write)
        memcpy((void *)Address, &Value, Width);
    else
        memcpy(&Value, (void *)Address, Width);
    return Value;
}

static uint64_t
PortIo(PVOID Address, unsigned Width, int Write, uint64_t Value)
{
    uintptr_t Offset = (uintptr_t)Address - 0x60;

    HOST_CHECK(!Maps && Offset <= sizeof(Ports) && Width <= sizeof(Ports) - Offset);
    if (Offset > sizeof(Ports) || Width > sizeof(Ports) - Offset)
        return 0;
    ++PortTransfers[Width];
    if (Write)
        memcpy(Ports + Offset, &Value, Width);
    else
        memcpy(&Value, Ports + Offset, Width);
    return Value;
}

static BOOLEAN
HalTranslateBusAddress(int Interface, ULONG Bus, PHYSICAL_ADDRESS Address, PULONG Space, PHYSICAL_ADDRESS *Translated)
{
    HOST_CHECK(Interface == PCIBus && !Bus && *Space == 1);
    *Translated = Address;
    if (PortWindow < 0)
        return FALSE;
    if (PortWindow)
    {
        *Space = 0;
        Translated->QuadPart = Address.QuadPart - 0x60 + 0x1020;
    }
    return TRUE;
}

#define WRITE_REGISTER_UCHAR(a,v) ((void)RegisterIo(a, 1, 1, v))
#define WRITE_REGISTER_USHORT(a,v) ((void)RegisterIo(a, 2, 1, v))
#define WRITE_REGISTER_ULONG(a,v) ((void)RegisterIo(a, 4, 1, v))
#define READ_REGISTER_UCHAR(a) ((UCHAR)RegisterIo(a, 1, 0, 0))
#define READ_REGISTER_USHORT(a) ((USHORT)RegisterIo(a, 2, 0, 0))
#define READ_REGISTER_ULONG(a) ((ULONG)RegisterIo(a, 4, 0, 0))
#define WRITE_PORT_UCHAR(a,v) ((void)PortIo(a, 1, 1, v))
#define WRITE_PORT_USHORT(a,v) ((void)PortIo(a, 2, 1, v))
#define WRITE_PORT_ULONG(a,v) ((void)PortIo(a, 4, 1, v))
#define READ_PORT_UCHAR(a) ((UCHAR)PortIo(a, 1, 0, 0))
#define READ_PORT_USHORT(a) ((USHORT)PortIo(a, 2, 0, 0))
#define READ_PORT_ULONG(a) ((ULONG)PortIo(a, 4, 0, 0))
#define KeGetCurrentThread() ((PVOID)&Depth)
#define LbpAmlMutex ((struct { PVOID OwnerThread; }){ Depth ? KeGetCurrentThread() : NULL })

static DEVICE Owner;
static uint8_t Bytes[2];
static unsigned Calls;
static PVOID Nested;
static int RegisterOther;
static uint64_t Heap[1024];
static size_t Used;
int LbpAccessRegion(AML_NODE *, uint64_t, unsigned, int, uint64_t *);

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

static void
LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap)
{
    Heap->Mark = Used;
    *Context = (AML_CONTEXT){.Root = Owner.Node, .Allocate = Allocate, .Access = LbpAccessRegion};
}

#define LbpFreeHeap(heap) (Used = (heap)->Mark)
#include "region_registration.h"
#include "regions.h"

static NTSTATUS
Cmos(ULONG Op, PVOID Handle, ULONG Address, ULONG Size, PULONG Data, ULONG_PTR Cookie, PVOID Done, PVOID Arg)
{
    ++Calls;
    HOST_CHECK(Depth == 1 && Cookie == (uintptr_t)Bytes && !Done && !Arg);
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Handle) == STATUS_DEVICE_BUSY);
    if (RegisterOther)
    {
        RegisterOther = 0;
        HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, ACPI_OPREGION_ACCESS_AS_RAW, 0x80, Cmos, Bytes, 0, &Nested) == STATUS_SUCCESS);
    }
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
    Owner.Node->Table = (AML_TABLE *)&Owner;
    Fail = 1;
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Handle && !Owner.Refs && !LbpHandlers);
    HOST_CHECK(!Owner.Node->Pins);
    Fail = 0;
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_SUCCESS);
    HOST_CHECK(Handle && Owner.Refs == 1 && !Depth);
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Other, Handle) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Owner.Node->Pins == 1);
    LbpAcquireAml();
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TEST"), &Arg, 1, &Value));
    HOST_CHECK(Value.Kind == AmlInteger && Value.Number == Arg.Number);
    HOST_CHECK(Bytes[0] == 0x7e && Bytes[1] == 0xa1 && Calls == 4);
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "WIDE"), NULL, 0, &Value));
    HOST_CHECK(Calls == 4);
    LbpReleaseAml();
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Handle) == STATUS_SUCCESS);
    HOST_CHECK(!Owner.Refs && !Depth && !LbpHandlers);
    HOST_CHECK(!Owner.Node->Pins);
    Owner.Node->Table = NULL;
    LbpAcquireAml();
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "DAT0"), NULL, 0, &Value));
    LbpReleaseAml();
    HOST_CHECK(Calls == 4);
}

static void
TestRegistration(void)
{
    static const uint8_t Table[] = {
        8,'C','N','T','0',0, 8,'S','P','A','C',0,
        0x5b,0x80,'R','T','C','0',5,0x0a,0x30,1, 0x5b,0x80,'R','T','C','1',5,0x0a,0x31,1,
        0x5b,0x81,11,'R','T','C','0',1,'D','A','T','0',8,
        20,23,'_','R','E','G',2,0x75,'C','N','T','0',0x70,0x68,'S','P','A','C',0x70,0x69,'D','A','T','0',
        20,12,'C','P','Y','1',0,0x9d,1,'R','T','C','1',
        20,12,'C','P','Y','0',0,0x9d,1,'R','T','C','0'
    };
    AML_CONTEXT Context = {.Allocate = Allocate, .Access = LbpAccessRegion};
    AML_VALUE Result;
    AML_NODE *Count, *Method;
    PVOID Handle = NULL;
    ULONG Space = ACPI_OPREGION_REGION_SPACE_CMOS_CONFIG;
    ULONG Raw = ACPI_OPREGION_ACCESS_AS_RAW;
    int Loaded;

    Used = Calls = 0;
    Bytes[0] = 0xcc;
    Loaded = AmlLoad(&Context, Table, sizeof(Table));
    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Owner.Node = Context.Root;
    Owner.Node->Table = (AML_TABLE *)&Owner;
    Count = AmlChild(Context.Root, "CNT0");
    Method = AmlChild(Context.Root, "_REG");
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_SUCCESS);
    HOST_CHECK(Handle && Owner.Refs == 1 && Owner.Node->Pins == 1 && !Depth);
    HOST_CHECK(Count->Value.Number == 1 && AmlChild(Context.Root, "SPAC")->Value.Number == Space);
    HOST_CHECK(Calls == 1 && Bytes[0] == 1);
    RegisterOther = 1;
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Handle) == STATUS_SUCCESS);
    HOST_CHECK(Count->Value.Number == 2 && Calls == 2 && Bytes[0] == 0);
    HOST_CHECK(Nested && Nested == LbpHandlers && Owner.Refs == 1 && Owner.Node->Pins == 1);
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Nested) == STATUS_SUCCESS);
    HOST_CHECK(!Owner.Refs && !Owner.Node->Pins && !LbpHandlers && !Depth);
    Method->Flags = 0;
    Handle = NULL;
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!Handle && !Owner.Refs && !Owner.Node->Pins && !Depth && !LbpHandlers);
    if (Handle)
        LntAcpiDeRegisterOpRegionHandler(&Owner, Handle);
    Method->Flags = 2;
    RegisterOther = 0;
    HOST_CHECK(LntAcpiRegisterOpRegionHandler(&Owner, Raw, Space, Cmos, Bytes, 0, &Handle) == STATUS_SUCCESS);
    HOST_CHECK(Count->Value.Number == 3 && Calls == 3 && Bytes[0] == 1);
    LbpAcquireAml();
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "CPY1"), NULL, 0, &Result));
    HOST_CHECK(Calls == 3 && AmlChild(Context.Root, "RTC1")->Value.Kind == AmlInteger);
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "CPY0"), NULL, 0, &Result));
    HOST_CHECK(Calls == 4 && Bytes[0] == 0 && AmlChild(Context.Root, "RTC0")->Value.Kind == AmlInteger);
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "DAT0"), NULL, 0, &Result));
    LbpReleaseAml();
    HOST_CHECK(LntAcpiDeRegisterOpRegionHandler(&Owner, Handle) == STATUS_SUCCESS);
    HOST_CHECK(Count->Value.Number == 4 && Calls == 4 && !Owner.Refs && !Owner.Node->Pins && !Depth && !LbpHandlers);
}

static void
TestController(void)
{
    AML_NODE Region = {.Space = 3, .Address = 0x20, .Value = {.Kind = AmlRegion, .Size = 0x10}};
    uint64_t Value = 0;

    HOST_CHECK(LbpAccessRegion(&Region, 0x0e, 2, 0, &Value) && Value == 0x5a);
    HOST_CHECK(ControllerRegion == &Region && ControllerAddress == 0x2e && ControllerWidth == 2);
    ControllerRegion = NULL;
    HOST_CHECK(!LbpAccessRegion(&Region, 0x0f, 2, 0, &Value) && !ControllerRegion);
}

static void
TestMemory(void)
{
    AML_NODE Region = {.Space = 0, .Address = 0x1000, .Value = {.Kind = AmlRegion, .Size = 0x20}};
    static const struct { uint64_t Offset; unsigned Width, Units[9]; } Cases[] = {
        {0, 1, {[1] = 1}}, {2, 2, {[2] = 1}}, {4, 4, {[4] = 1}}, {8, 8, {0}},
        {1, 2, {[1] = 2}}, {1, 4, {[1] = 4}}, {2, 4, {[2] = 2}}, {1, 8, {[1] = 8}}, {2, 8, {[2] = 4}}, {4, 8, {[4] = 2}}
    };
    const uint64_t Pattern = UINT64_C(0x8877665544332211);
    uint8_t Expected[sizeof(Memory)];
    unsigned Unit, Units;
    uint64_t Value;
    size_t I;

    for (I = 0; I < sizeof(Cases) / sizeof(Cases[0]); ++I)
    {
        unsigned Width = Cases[I].Width;
        memset(Memory, 0xcc, sizeof(Memory));
        memcpy(Expected, Memory, sizeof(Expected));
        memcpy(Expected + Cases[I].Offset, &Pattern, Width);
        memset(Transfers, 0, sizeof(Transfers));
        Value = Pattern;
        HOST_CHECK_MSG(LbpAccessRegion(&Region, Cases[I].Offset, Width, 1, &Value), "write case %zu", I);
        HOST_CHECK(!memcmp(Memory, Expected, sizeof(Memory)));
        HOST_CHECK(!memcmp(Transfers, Cases[I].Units, sizeof(Transfers)));
        memset(Transfers, 0, sizeof(Transfers));
        Value = UINT64_MAX;
        HOST_CHECK_MSG(LbpAccessRegion(&Region, Cases[I].Offset, Width, 0, &Value), "read case %zu", I);
        HOST_CHECK(Value == (Pattern & (UINT64_MAX >> (64 - Width * 8))));
        HOST_CHECK(!memcmp(Transfers, Cases[I].Units, sizeof(Transfers)));
        /* Each transfer of the write and of the read asks for its page */
        for (Units = 0, Unit = 1; Unit < 8; Unit *= 2)
            Units += Cases[I].Units[Unit];
        HOST_CHECK(Maps == 2 * (Units ? Units : 1));
        Maps = 0;
        HOST_CHECK(Barriers == (Width == 8 && !(Cases[I].Offset & 7) ? 4 : 0));
        Barriers = 0;
    }
    memset(Transfers, 0, sizeof(Transfers));
    HOST_CHECK(!LbpAccessRegion(&Region, 0x1d, 4, 0, &Value));
    HOST_CHECK(!LbpAccessRegion(&Region, 0x20, 1, 0, &Value));
    HOST_CHECK(!Transfers[1] && !Transfers[2] && !Transfers[4]);
}

static void
TestPorts(void)
{
    AML_NODE Region = {.Space = 1, .Address = 0x60, .Value = {.Kind = AmlRegion, .Size = 0x10}};
    static const struct { unsigned Offset, Width; } Cases[] = {{0, 1}, {2, 2}, {4, 4}, {1, 2}, {3, 4}};
    const uint64_t Pattern = 0x44332211;
    uint64_t Value;
    size_t I;

    for (I = 0; I < sizeof(Cases) / sizeof(Cases[0]); ++I)
    {
        unsigned Width = Cases[I].Width, Offset = Cases[I].Offset;
        uint64_t Expected = Pattern & (UINT64_MAX >> (64 - Width * 8));

        PortWindow = 0;
        memset(Ports, 0xcc, sizeof(Ports));
        memset(PortTransfers, 0, sizeof(PortTransfers));
        Value = Pattern;
        HOST_CHECK_MSG(LbpAccessRegion(&Region, Offset, Width, 1, &Value), "port write %zu", I);
        HOST_CHECK(!memcmp(Ports + Offset, &Expected, Width) && Ports[Offset + Width] == 0xcc);
        Value = UINT64_MAX;
        HOST_CHECK_MSG(LbpAccessRegion(&Region, Offset, Width, 0, &Value), "port read %zu", I);
        HOST_CHECK(Value == Expected && PortTransfers[Width] == 2);

        PortWindow = 1;
        memset(Memory, 0xcc, sizeof(Memory));
        Value = Pattern;
        HOST_CHECK_MSG(LbpAccessRegion(&Region, Offset, Width, 1, &Value), "mapped port write %zu", I);
        HOST_CHECK(!memcmp(Memory + 0x20 + Offset, &Expected, Width));
        Value = UINT64_MAX;
        HOST_CHECK_MSG(LbpAccessRegion(&Region, Offset, Width, 0, &Value), "mapped port read %zu", I);
        HOST_CHECK(Value == Expected && PortTransfers[Width] == 2 && Maps == 2 * (Offset % Width ? Width : 1));
        Maps = 0;
    }
    PortWindow = 0;
    memset(PortTransfers, 0, sizeof(PortTransfers));
    memset(Transfers, 0, sizeof(Transfers));
    HOST_CHECK(!LbpAccessRegion(&Region, 0, 8, 0, &Value));
    Region.Address = 0xfffe;
    HOST_CHECK(!LbpAccessRegion(&Region, 0, 4, 0, &Value));
    Region.Address = 0x10060;
    HOST_CHECK(!LbpAccessRegion(&Region, 0, 1, 0, &Value));
    Region.Address = 0x60;
    PortWindow = -1;
    HOST_CHECK(!LbpAccessRegion(&Region, 0, 1, 0, &Value));
    HOST_CHECK(!PortTransfers[1] && !PortTransfers[4] && !PortTransfers[8] && !Transfers[1]);
}

static void
TestBlockedPorts(void)
{
    static const uint8_t Table[] = {
        20,14,'V','2','K','0',0,0xa4,'_','O','S','I',0x0d,'x',0,
        20,25,'W','2','K','_',0,0xa4,'_','O','S','I',0x0d,'W','i','n','d','o','w','s',' ','2','0','0','0',0,
        20,25,'W','X','P','_',0,0xa4,'_','O','S','I',0x0d,'W','i','n','d','o','w','s',' ','2','0','0','1',0
    };
    static const uint16_t Always[] = {0x20, 0x21, 0xa0, 0xa1, 0x4d0, 0x4d1, 0xcf8, 0xcff};
    static const uint16_t Later[] = {0, 0xf, 0x40, 0x43, 0x48, 0x4b, 0x70, 0x71, 0x74, 0x76, 0x81, 0x83, 0x87, 0x89, 0x8b,
                                     0x8f, 0x90, 0x91, 0x93, 0x94, 0x96, 0x97, 0xc0, 0xdf};
    static const uint16_t Never[] = {0x10, 0x1f, 0x22, 0x3f, 0x44, 0x47, 0x4c, 0x60, 0x64, 0x6f, 0x72, 0x73, 0x77, 0x80, 0x84,
                                     0x86, 0x88, 0x8c, 0x92, 0x95, 0x98, 0x9f, 0xa2, 0xb2, 0xbf, 0xe0, 0x4cf, 0x4d2, 0xcf7, 0xd00, 0xffff};
    AML_CONTEXT Context = {.Allocate = Allocate};
    AML_NODE Region = {.Space = 1, .Address = 0x20, .Value = {.Kind = AmlRegion, .Size = 2}};
    AML_VALUE Result;
    uint64_t Value;
    size_t I, Step;

    Used = 0;
    HOST_CHECK(AmlLoad(&Context, Table, sizeof(Table)));
    PortWindow = 0;
    memset(PortTransfers, 0, sizeof(PortTransfers));
    for (Step = 0; Step < 3; ++Step)
    {
        static const char *const Methods[] = {"V2K0", "W2K_", "WXP_"};
        HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, Methods[Step]), NULL, 0, &Result));
        for (I = 0; I < sizeof(Always) / sizeof(*Always); ++I)
            HOST_CHECK_MSG(AmlPortBlocked(Always[I]), "port %x step %zu", Always[I], Step);
        for (I = 0; I < sizeof(Later) / sizeof(*Later); ++I)
            HOST_CHECK_MSG(AmlPortBlocked(Later[I]) == (Step == 2), "port %x step %zu", Later[I], Step);
        for (I = 0; I < sizeof(Never) / sizeof(*Never); ++I)
            HOST_CHECK_MSG(!AmlPortBlocked(Never[I]), "port %x step %zu", Never[I], Step);
    }
    Value = 0x5a;
    HOST_CHECK(LbpAccessRegion(&Region, 0, 1, 1, &Value) && Value == 0x5a);
    HOST_CHECK(LbpAccessRegion(&Region, 0, 1, 0, &Value) && !Value);
    HOST_CHECK(!PortTransfers[1]);
}

int main(void)
{
    TestController();
    TestMemory();
    TestPorts();
    TestBlockedPorts();
    TestCmos();
    TestRegistration();
    printf("%u checks, %u failures\n", HostChecks, HostCheckFailures);
    return HostCheckFailures != 0;
}
