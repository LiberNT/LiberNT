/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the NTOS ACPI request and result paths with the kernel test's AML
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include "gpio_events_aml.h"
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>
#include <psdk/guiddef.h>
#include <psdk/sdkddkver.h>

typedef void VOID, *PVOID;
typedef char CHAR;
typedef const char *PCSTR;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG, ULONG64;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef int32_t NTSTATUS;

#define ANYSIZE_ARRAY 1
#define _ANONYMOUS_UNION
#define DUMMYUNIONNAME
#define UNALIGNED
#define __unaligned
#define _Null_terminated_
#define _Field_size_bytes_(n)
#define _Field_size_(n)
#include <ddk/acpiioct.h>
#include <psdk/ntstatus.h>

#define FIELD_OFFSET(t,m) offsetof(t,m)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define NT_SUCCESS(s) ((s) >= 0)
#define MAXULONG UINT32_MAX
#define MAXUSHORT UINT16_MAX
#define NOTHING ((void)0)
#define min(a,b) ((a) < (b) ? (a) : (b))
#define max(a,b) ((a) > (b) ? (a) : (b))
#define PAGE_SIZE 4096
#define IoGetRemainingStackSize() StackRemaining
#include "pci_fixture.h"

unsigned int HostChecks, HostCheckFailures;
static unsigned StackRemaining = PAGE_SIZE;
static AML_CONTEXT Context;
static AML_NODE *Scope;
static uint64_t Heap[(size_t)16 * 1024 * 1024 / sizeof(uint64_t)];
static size_t Used, FailAt, Allocations, TemporaryStart;

static int
Temporary(void *Unused, const void *Address)
{
    (void)Unused;
    return (uintptr_t)Address - ((uintptr_t)Heap + TemporaryStart) < Used - TemporaryStart;
}

static uint64_t
Timer(void)
{
    return UINT64_C(0x123456789ab);
}

static void *
Allocate(void *Unused, size_t Size)
{
    size_t Start = Used;

    (void)Unused;
    if (++Allocations == FailAt || Size > sizeof(Heap) - Start)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (uint8_t *)Heap + Start;
}

static void
Rewind(void *Unused, void *Mark)
{
    size_t Offset = (uint8_t *)Mark - (uint8_t *)Heap;
    (void)Unused;
    if (Offset >= Used)
        abort();
    memset(Mark, 0xcc, Used - Offset);
    Used = Offset;
}

#include "eval.h"

static NTSTATUS
Evaluate(BOOLEAN Extended, PVOID Input, ULONG In, PVOID Output, ULONG Out, PULONG_PTR Information)
{
    size_t Start = Used;
    NTSTATUS Status;

    *Information = 0;
    Allocations = 0;
    TemporaryStart = Start;
    Status = LbpEvaluate(&Context, Scope, Extended, Input, In, Output, Out, Information);
    HOST_CHECK(!Context.Depth);
    HOST_CHECK(!Context.Locks);
    if (Context.Tables)
        AmlReclaimTables(Context.Tables);
    memset((uint8_t *)Heap + Start, 0xcc, Used - Start);
    Used = Start;
    return Status;
}

static unsigned ConversionChecks;

static NTSTATUS
SendBuffered(PVOID Input, ULONG In, PVOID Output, ULONG Out, PULONG_PTR Information)
{
    ACPI_EVAL_INPUT_BUFFER_EX Buffer;
    NTSTATUS Status;

    if (In > sizeof(Buffer) || Out > sizeof(Buffer))
        return STATUS_INVALID_PARAMETER;
    memcpy(&Buffer, Input, In);
    Status = Evaluate(1, &Buffer, In, &Buffer, Out, Information);
    HOST_CHECK(*Information <= Out);
    if (*Information <= Out)
        memcpy(Output, &Buffer, *Information);
    return Status;
}

#define Send(code,...) SendBuffered(__VA_ARGS__)
#define ok(test,...) do { ++ConversionChecks; HOST_CHECK_MSG(test, "%s", Case->Name); } while (0)
static ULONG SharedPage[PAGE_SIZE / sizeof(ULONG)];
#undef KI_USER_SHARED_DATA
#define KI_USER_SHARED_DATA ((uintptr_t)SharedPage)
#define skip(test,...) (!(test))
#define HasFirmwareControl() 1
#include "conversions.h"

static void
TestMethodAllocations(void)
{
    static const char Names[][5] = {
        "LCII", "LCBT", "LCKS", "LMAT", "LCRY", "LCRF", "LRIX", "LRIK",
        "LIDX", "LIDP", "LCPG", "LALS", "LMDY", "LREC", "LRCN", "LOSI"
    };
    ACPI_EVAL_INPUT_BUFFER_EX Input = {0};
    ULONG Expected[16], Output[16];
    ULONG_PTR Length, Information;
    size_t I, Count, Allocation;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    for (I = 0; I < RTL_NUMBER_OF(Names); ++I)
    {
        memcpy(Input.MethodName, Names[I], sizeof(Names[I]));
        memset(Expected, 0, sizeof(Expected));
        HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Expected, sizeof(Expected), &Length) == STATUS_SUCCESS);
        Count = Allocations;
        HOST_CHECK(Count && Length && Length <= sizeof(Expected));
        for (Allocation = 1; Allocation <= Count; ++Allocation)
        {
            FailAt = Allocation;
            memset(Output, 0xcc, sizeof(Output));
            HOST_CHECK_MSG(!NT_SUCCESS(Evaluate(1, &Input, sizeof(Input), Output, sizeof(Output), &Information)),
                           "%s allocation %zu", Names[I], Allocation);
            HOST_CHECK(!Information && Output[0] == 0xcccccccc);
            FailAt = 0;
            memset(Output, 0, sizeof(Output));
            HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Output, sizeof(Output), &Information) == STATUS_SUCCESS);
            HOST_CHECK(Information == Length && !memcmp(Output, Expected, sizeof(Output)));
        }
    }
}

static size_t
ReadTable(const char *FileName, uint8_t *Table, size_t Capacity, const char *Signature)
{
    uint8_t Sum = 0;
    FILE *File = fopen(FileName, "rb");
    size_t Size, I;

    HOST_CHECK(File != NULL);
    if (!File)
        return 0;
    Size = fread(Table, 1, Capacity, File);
    HOST_CHECK(!ferror(File) && feof(File));
    fclose(File);
    HOST_CHECK(Size > 36 && !memcmp(Table, Signature, 4));
    if (Size <= 36)
        return 0;
    for (I = 0; I < Size; ++I)
        Sum += Table[I];
    HOST_CHECK(Sum == 0);
    return Size;
}

static const uint8_t *
FirmwareFind(unsigned Index, size_t *Size)
{
    static const uint8_t Tables[][36] = {"DSDT", "FACP", "SSDT", "FACS"};

    *Size = sizeof(Tables[0]);
    return Index < RTL_NUMBER_OF(Tables) ? Tables[Index] : NULL;
}

static void
TestTable(const char *FileName, int Aslts)
{
    static uint8_t Table[65536];
    AML_TABLES Tables = {.Allocate = malloc, .Free = free, .Find = FirmwareFind};
    size_t Size = ReadTable(FileName, Table, sizeof(Table), "SSDT");
    if (!Size)
        return;
    HOST_CHECK(AmlLoad(&Context, Table + 36, Size - 36));
    Scope = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    Context.Tables = &Tables;
    Context.Temporary = Temporary;
    HOST_CHECK(AmlInitializeDevices(&Context));
    TestConversions();
    HOST_CHECK(ConversionChecks == (Aslts ? 42 : 1537));
    if (!Aslts)
        TestMethodAllocations();
    AmlFreeValues(&Tables);
    HOST_CHECK(!Tables.Bytes && !Tables.Saved);
    Context.Tables = NULL;
}

static uint8_t FieldPage[256];
static unsigned FieldWrites, FieldFail;

static void
TestPci(const char *FileName)
{
    static const uint8_t Firmware[] = {
        0x10,58,'\\',0x2e,'_','S','B','_','P','C','I','0',
        0x5b,0x82,15,'S','E','8','_', 8,'_','A','D','R',12,0,0,29,0,
        0x5b,0x82,28,'S','F','0','_', 8,'_','A','D','R',12,0,0,30,0,
        0x5b,0x82,11,'S','0','0','_', 8,'_','A','D','R',0
    };
    static uint8_t Table[8192];
    size_t Size = ReadTable(FileName, Table, sizeof(Table), "SSDT");
    PCI_BINDING Bound[3] = {0};
    int Loaded;

    if (!Size)
        return;
    Loaded = AmlLoad(&Context, Firmware, sizeof(Firmware)) && AmlLoad(&Context, Table + 36, Size - 36);
    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Scope = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    Bound[0].Node = AmlChild(Scope, "SF0_");
    Bound[0].SlotNumber.u.bits.DeviceNumber = 30;
    Bound[0].NextFunction = &Bound[1];
    Bound[1].Node = AmlChild(Bound[0].Node, "S00_");
    Bound[1].BusNumber = 1;
    Bound[1].NextFunction = &Bound[2];
    Bound[2].Node = AmlChild(Scope, "SE8_");
    Bound[2].SlotNumber.u.bits.DeviceNumber = 29;
    HOST_CHECK(Bound[0].Node && Bound[1].Node && Bound[2].Node);
    LbpFunctions = Bound;
    AddFunction(0, 0, 30, 0, 0x000c1b36, PCI_BRIDGE_TYPE, 1);
    AddFunction(0, 1, 0, 0, 0x00051b36, PCI_DEVICE_TYPE, 0);
    AddFunction(0, 0, 29, 0, 0x00051b36, PCI_DEVICE_TYPE, 0);
    Context.Access = AccessConfig;
    TestConversions();
    HOST_CHECK(ConversionChecks == 36);
    HOST_CHECK(!Devices[2].Data[0x0c] && !Devices[2].Data[0x3c]);
    LbpFunctions = NULL;
}

static void
TestPartial(const char *FileName)
{
    static uint8_t Table[4096];
    static const uint8_t Next[] = {8,'L','A','T','E',1};
    size_t Size = ReadTable(FileName, Table, sizeof(Table), "SSDT");
    if (!Size)
        return;
    HOST_CHECK(AmlLoad(&Context, Table + 36, Size - 36));
    HOST_CHECK(!Context.Depth && !Context.Locks);
    HOST_CHECK(AmlLoad(&Context, Next, sizeof(Next)));
    HOST_CHECK(!Context.Error && !Context.Fault && AmlChild(Context.Root, "LATE"));
    Scope = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    HOST_CHECK(Scope != NULL);
    if (Scope)
        TestConversions();
    HOST_CHECK(ConversionChecks == 21);
}

static int
AccessField(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    Offset += Node->Address - 0x10000;
    if (Node->Space || Width > sizeof(*Data) || Offset > sizeof(FieldPage) - Width)
        return 0;
    if (!Write)
    {
        *Data = 0;
        memcpy(Data, FieldPage + Offset, Width);
    }
    else if (++FieldWrites == FieldFail)
        return 0;
    else
        memcpy(FieldPage + Offset, Data, Width);
    return 1;
}

static void
TestFields(const char *FileName)
{
    static const uint8_t Marker[8] = {0xfe, 0xce, 0xfe, 0xca, 0xde, 0xc0, 0xed, 0xfe};
    static const uint8_t Address[8] = {0, 0, 1};
    static uint8_t Table[4096];
    size_t I, Size = ReadTable(FileName, Table, sizeof(Table), "SSDT");
    AML_VALUE Result;

    for (I = 36; I + sizeof(Marker) <= Size; ++I)
        if (!memcmp(Table + I, Marker, sizeof(Marker)))
            break;
    HOST_CHECK(I + sizeof(Marker) <= Size);
    if (I + sizeof(Marker) > Size)
        return;
    memcpy(Table + I, Address, sizeof(Address));
    Context.Access = AccessField;
    HOST_CHECK(AmlLoad(&Context, Table + 36, Size - 36));
    Scope = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    TestConversions();
    HOST_CHECK(ConversionChecks == 108);
    HOST_CHECK(!AmlChild(Scope, "UI06") && !AmlChild(Scope, "UBAN") && !AmlChild(Scope, "UR17"));
    FieldWrites = 0;
    FieldFail = 3;
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Scope, "UX00"), NULL, 0, &Result));
    HOST_CHECK(FieldWrites == FieldFail && FieldPage[0x44] == 'e' && !Context.Depth);
    FieldWrites = 0;
    FieldFail = 0;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Scope, "UX00"), NULL, 0, &Result));
    HOST_CHECK(FieldWrites == 6 && Result.Kind == AmlInteger && Result.Number == '!');
}

static uint8_t Vendor[4096], Nvs[4096];
static size_t VendorSize, NvsSize, TableCalls, TableFail;
static int TableBusy;

static void *
TableAllocate(size_t Size)
{
    return ++TableCalls == TableFail ? NULL : malloc(Size);
}

static const uint8_t *
TableFind(unsigned Index, size_t *Size)
{
    *Size = VendorSize;
    return Index ? NULL : Vendor;
}

static int
TableRead(uint64_t Address, uint8_t *Data, uint32_t Size)
{
    if (Address != UINT64_C(0xFEEDC0DECAFECEFE) || Size > NvsSize)
        return 0;
    memcpy(Data, Nvs, Size);
    return 1;
}

static int
CanUnload(AML_CONTEXT *Caller)
{
    HOST_CHECK(Caller == &Context);
    return !TableBusy;
}

static int
Unload(uint64_t Id)
{
    static uint8_t Body[] = {0x5b, 0x2a, 0x68};
    AML_NODE Node = {.Value = {AmlMethod, sizeof(Body), {.Bytes = Body}}, .Flags = 1, .Parent = Scope};
    AML_VALUE Arg = {AmlDdb, 0, {Id}}, Result;
    return AmlEvaluate(&Context, &Node, &Arg, 1, &Result);
}

static int
TableMethod(const char *Name)
{
    AML_VALUE Result;
    size_t Start = Used;
    int Success = AmlEvaluate(&Context, AmlChild(Scope, Name), NULL, 0, &Result);

    Used = Start;
    HOST_CHECK(!Context.Depth && !Context.Locks);
    return Success;
}

static int
WriteValue(uint8_t *Code, unsigned Length, AML_VALUE *Value)
{
    unsigned Count = Value != NULL;
    AML_NODE Node = {.Value = {AmlMethod, Length, {.Bytes = Code}}, .Flags = Count, .Parent = Scope};
    AML_VALUE Result;
    int Success;

    TemporaryStart = Used;
    Success = AmlEvaluate(&Context, &Node, Value, Count, &Result);
    HOST_CHECK(!Context.Depth && !Context.Locks);
    AmlReclaimTables(Context.Tables);
    memset((uint8_t *)Heap + TemporaryStart, 0xcc, Used - TemporaryStart);
    Used = TemporaryStart;
    return Success;
}

static void
TestSavedValues(void)
{
    static const uint8_t Table[] = {
        8,'S','L','O','T',0, 8,'L','I','N','K',0,
        20,8,'F','U','N','C',9,0xa4,0x68,
        20,16,'T','Y','P','E',0,0x70,0x71,'F','L','D','0',0x60,0xa4,0x8e,0x60,
        0x5b,0x80,'R','E','G','0',0,0,1,
        0x5b,0x81,11,'R','E','G','0',1,'F','L','D','0',8
    };
    static uint8_t Copy[] = {0x9d,0x68,'S','L','O','T'};
    static uint8_t Set[] = {0x70,0x68,0x88,'S','L','O','T',0,0};
    static uint8_t Alias[] = {0x9d,0x88,'S','L','O','T',0,0,'L','I','N','K'};
    static uint8_t Clear[] = {0x9d,0,'L','I','N','K'};
    static uint8_t Clone[] = {0x9d,0x83,0x71,'F','U','N','C','S','L','O','T'};
    static uint8_t Replace[] = {0x9d,0,'F','U','N','C'};
    static uint8_t Detach[] = {0x9d,0x68,'R','E','G','0'};
    static uint8_t ToField[] = {0x70,1,'F','L','D','0'};
    uint8_t Data[] = {0x15,0x28};
    AML_VALUE Buffer = {AmlBuffer, sizeof(Data), {.Bytes = Data}};
    AML_VALUE Items[] = {{AmlInteger, 0, {3}}, {AmlPackage, 1, {.Items = &Buffer}}};
    AML_VALUE Package = {AmlPackage, 2, {.Items = Items}};
    AML_VALUE Zero = {AmlInteger, 0, {0}}, Empty = {AmlBuffer, 0, {.Bytes = Data}}, Result;
    AML_TABLES Tables = {.Allocate = TableAllocate, .Free = free};
    AML_NODE *Slot, *Link;
    AML_VALUE *Original;
    size_t Calls, Bytes;
    unsigned I;

    HOST_CHECK(AmlLoad(&Context, Table, sizeof(Table)));
    Slot = AmlChild(Scope, "SLOT");
    Link = AmlChild(Scope, "LINK");
    HOST_CHECK(Slot && Link);
    Context.Tables = &Tables;
    Context.Temporary = Temporary;
    for (I = 0; I < 4; ++I)
    {
        HOST_CHECK(WriteValue(Copy, sizeof(Copy), &Empty));
        HOST_CHECK(Slot->Value.Kind == Empty.Kind && !Slot->Value.Size && !Slot->Value.Number);
        HOST_CHECK(!Tables.Bytes && !Tables.Saved);
        if (I == 1)
            Empty.Kind = AmlPackage;
    }
    TableCalls = 0;
    HOST_CHECK(WriteValue(Copy, sizeof(Copy), &Package));
    Calls = TableCalls;
    Bytes = Tables.Bytes;
    Original = Slot->Value.Items;
    HOST_CHECK(Calls >= 4 && Bytes && Original != Items);
    HOST_CHECK(Original[1].Items != &Buffer && Original[1].Items[0].Bytes != Data);
    for (TableFail = 1; TableFail <= Calls; ++TableFail)
    {
        TableCalls = 0;
        HOST_CHECK(!WriteValue(Copy, sizeof(Copy), &Package) && Context.Error == AmlNoMemory);
        HOST_CHECK(TableCalls == TableFail && Tables.Bytes == Bytes);
        HOST_CHECK(Slot->Value.Items == Original && !memcmp(Original[1].Items[0].Bytes, Data, sizeof(Data)));
    }
    TableFail = 0;
    for (I = 0; I < 16; ++I)
    {
        HOST_CHECK(WriteValue(Copy, sizeof(Copy), &Package));
        HOST_CHECK(Tables.Bytes == Bytes);
    }
    HOST_CHECK(WriteValue(Set, sizeof(Set), &Buffer));
    HOST_CHECK(Tables.Bytes > Bytes);
    HOST_CHECK(WriteValue(Alias, sizeof(Alias), NULL));
    HOST_CHECK(Link->Value.Kind == AmlIndirect);
    Bytes = Tables.Bytes;
    Data[0] = 0;
    HOST_CHECK(WriteValue(Copy, sizeof(Copy), &Zero));
    HOST_CHECK(Tables.Bytes == Bytes);
    HOST_CHECK(AmlEvaluate(&Context, Link, NULL, 0, &Result));
    HOST_CHECK(Result.Kind == AmlBuffer && Result.Size == 2 && Result.Bytes[0] == 0x15);
    HOST_CHECK(WriteValue(Clear, sizeof(Clear), NULL));
    HOST_CHECK(!Tables.Bytes && !Tables.Saved);
    for (TableFail = 1; TableFail <= 2; ++TableFail)
    {
        TableCalls = 0;
        HOST_CHECK(!WriteValue(Clone, sizeof(Clone), NULL) && Context.Error == AmlNoMemory);
        HOST_CHECK(Slot->Value.Kind == AmlInteger && !Tables.Bytes && !Tables.Saved);
    }
    TableFail = 0;
    HOST_CHECK(WriteValue(Clone, sizeof(Clone), NULL));
    HOST_CHECK(Slot->Value.Kind == AmlMethod && Slot->Flags == 9);
    HOST_CHECK(WriteValue(Replace, sizeof(Replace), NULL));
    HOST_CHECK(AmlChild(Scope, "FUNC")->Value.Kind == AmlInteger);
    HOST_CHECK(AmlEvaluate(&Context, Slot, Items, 1, &Result));
    HOST_CHECK(Result.Kind == AmlInteger && Result.Number == 3 && !Slot->Owner && Tables.Bytes);
    HOST_CHECK(WriteValue(Copy, sizeof(Copy), &Zero));
    HOST_CHECK(!Tables.Bytes && !Tables.Saved);
    HOST_CHECK(WriteValue(Detach, sizeof(Detach), &Buffer));
    HOST_CHECK(!WriteValue(ToField, sizeof(ToField), NULL));
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Scope, "TYPE"), NULL, 0, &Result));
    HOST_CHECK(Result.Kind == AmlInteger && Result.Number == 5);
    HOST_CHECK(AmlChild(Scope, "REG0")->Value.Kind == AmlBuffer &&
               !memcmp(AmlChild(Scope, "REG0")->Value.Bytes, Data, sizeof(Data)));
    AmlFreeValues(&Tables);
    Context.Tables = NULL;
}

static void
TestTableRollback(AML_TABLES *Tables)
{
    AML_NODE *Last = Scope->Last;
    size_t Calls;

    TableCalls = 0;
    HOST_CHECK(TableMethod("ZULT"));
    Calls = TableCalls;
    HOST_CHECK(Calls >= 4);
    AmlReclaimTables(Tables);
    for (TableFail = 1; TableFail <= Calls; ++TableFail)
    {
        TableCalls = 0;
        HOST_CHECK(!TableMethod("ZLDT") && Context.Error == AmlNoMemory);
        AmlReclaimTables(Tables);
        HOST_CHECK(!Tables->Active && !Tables->Retired && !Tables->Bytes);
        HOST_CHECK(Scope->Last == Last && !Last->Next);
        HOST_CHECK(!AmlChild(Scope, "ZNUM") && !AmlChild(Scope, "ZDYN"));
    }
    TableFail = 0;
    Vendor[9] ^= 1;
    HOST_CHECK(!TableMethod("ZLDT") && Context.Error == AmlInvalidTable);
    Vendor[9] ^= 1;
    --VendorSize;
    HOST_CHECK(!TableMethod("ZLDT") && Context.Error == AmlInvalidTable);
    ++VendorSize;
    Nvs[9] ^= 1;
    HOST_CHECK(!TableMethod("ZREG") && Context.Error == AmlInvalidTable);
    Nvs[9] ^= 1;
    --NvsSize;
    HOST_CHECK(!TableMethod("ZREG") && Context.Error == AmlInvalidTable);
    ++NvsSize;
    HOST_CHECK(!AmlChild(Context.Root, "ZTST"));
    HOST_CHECK(!Tables->Bytes && !Tables->Active && !Tables->Retired);
    HOST_CHECK(Scope->Last == Last && !Last->Next);
}

static void
TestTableOwnership(AML_TABLES *Tables)
{
    static uint8_t Replace[] = {0x9d,0x68,'\\','Z','T','S','T'};
    static uint8_t Text[] = "dynamic";
    AML_VALUE String = {AmlString, sizeof(Text), {.Bytes = Text}};
    static const uint8_t Alias[] = {6, '\\', 'Z','T','S','T', 'T','A','L','S'};
    static const uint8_t Duplicate[] = {8,'N','E','W','0',1, 8,'Z','T','S','T',0};
    static const uint8_t Regions[] = {0x5b,0x80,'Z','S','P','C',3,0,1, 20,8,'_','R','E','G',2,0xa4,0};
    uint8_t Saved[sizeof(Vendor)], Sum = 0;
    size_t Size = VendorSize, I, Bytes;
    uint64_t Id;
    AML_NODE *Node, *Last = Context.Root->Last;

    HOST_CHECK(TableMethod("ZREG"));
    Id = Tables->Sequence;
    Node = AmlChild(Context.Root, "ZTST");
    HOST_CHECK(Node && Node->Value.Number == 0x4321 && Node->Table != NULL);
    if (!Node)
        return;
    Bytes = Tables->Bytes;
    TableBusy = 1;
    HOST_CHECK(!Unload(Id) && Context.Error == AmlBusy);
    TableBusy = 0;
    Node->Owner = &Context;
    HOST_CHECK(!Unload(Id) && Context.Error == AmlBusy);
    Node->Owner = NULL;
    ++Node->PowerUsers;
    HOST_CHECK(!Unload(Id) && Context.Error == AmlBusy);
    --Node->PowerUsers;
    ++Node->Pins;
    HOST_CHECK(!Unload(Id) && Context.Error == AmlBusy);
    --Node->Pins;
    memcpy(Saved, Vendor, Size);
    VendorSize = 36 + sizeof(Duplicate);
    Vendor[4] = (uint8_t)VendorSize;
    memcpy(Vendor + 36, Duplicate, sizeof(Duplicate));
    for (I = 0; I < VendorSize; ++I)
        Sum += Vendor[I];
    Vendor[9] -= Sum;
    HOST_CHECK(TableMethod("ZLDT"));
    HOST_CHECK(AmlChild(Context.Root, "NEW0") && AmlChild(Context.Root, "ZTST") == Node);
    HOST_CHECK(Unload(Tables->Sequence));
    AmlReclaimTables(Tables);
    HOST_CHECK(!AmlChild(Context.Root, "NEW0") && AmlChild(Context.Root, "ZTST") == Node);
    HOST_CHECK(Tables->Bytes == Bytes && !Node->Next && Context.Root->Last == Node);
    VendorSize = 36 + sizeof(Alias);
    Vendor[4] = (uint8_t)VendorSize;
    memcpy(Vendor + 36, Alias, sizeof(Alias));
    Sum = 0;
    for (I = 0; I < VendorSize; ++I)
        Sum += Vendor[I];
    Vendor[9] -= Sum;
    HOST_CHECK(TableMethod("ZLDT"));
    HOST_CHECK(AmlChild(Context.Root, "TALS") == Node);
    HOST_CHECK(!Unload(Id) && Context.Error == AmlBusy);
    HOST_CHECK(Unload(Tables->Sequence));
    HOST_CHECK(!AmlChild(Context.Root, "TALS"));
    HOST_CHECK(Unload(Id));
    HOST_CHECK(!AmlChild(Context.Root, "ZTST") && Context.Root->Last == Last && !Last->Next);
    HOST_CHECK(Node->Value.Number == 0x4321 && Tables->Retired);
    AmlReclaimTables(Tables);
    HOST_CHECK(!Tables->Bytes);
    HOST_CHECK(TableMethod("ZREG"));
    HOST_CHECK(!Unload(Id) && Context.Error == AmlInvalidTable);
    HOST_CHECK(WriteValue(Replace, sizeof(Replace), &String));
    HOST_CHECK(Tables->Saved && AmlChild(Context.Root, "ZTST")->Value.Kind == AmlString);
    HOST_CHECK(Unload(Tables->Sequence));
    AmlReclaimTables(Tables);
    HOST_CHECK(!Tables->Bytes && !Tables->Saved);
    VendorSize = 36 + sizeof(Regions);
    Vendor[4] = (uint8_t)VendorSize;
    memcpy(Vendor + 36, Regions, sizeof(Regions));
    Sum = 0;
    for (I = 0; I < VendorSize; ++I)
        Sum += Vendor[I];
    Vendor[9] -= Sum;
    HOST_CHECK(TableMethod("ZLDT"));
    HOST_CHECK(AmlRegisterSpace(&Context, Context.Root, 3, 1));
    HOST_CHECK(AmlChild(Context.Root, "ZSPC")->Registered);
    HOST_CHECK(Unload(Tables->Sequence));
    HOST_CHECK(!AmlChild(Context.Root, "ZSPC") && !AmlChild(Context.Root, "_REG"));
    AmlReclaimTables(Tables);
    HOST_CHECK(!Tables->Bytes && Context.Root->Last == Last);
    VendorSize = Size;
    memcpy(Vendor, Saved, Size);
}

static void
TestDynamicTables(char **Files)
{
    static uint8_t Table[4096];
    size_t Size = ReadTable(Files[0], Table, sizeof(Table), "SSDT");
    AML_TABLES Tables = {.Allocate = TableAllocate, .Free = free, .Find = TableFind,
                         .Read = TableRead, .CanUnload = CanUnload};
    AML_VALUE Result;
    unsigned I;

    VendorSize = ReadTable(Files[1], Vendor, sizeof(Vendor), "OEM1");
    NvsSize = ReadTable(Files[2], Nvs, sizeof(Nvs), "SSDT");
    if (!Size || !VendorSize || !NvsSize)
        return;
    Context.Tables = &Tables;
    HOST_CHECK(AmlLoad(&Context, Table + 36, Size - 36));
    Scope = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    TestTableRollback(&Tables);
    TestTableOwnership(&Tables);
    for (I = 0; I < 2; ++I)
    {
        HOST_CHECK(AmlEvaluate(&Context, AmlChild(Scope, "ZULR"), NULL, 0, &Result) &&
                   Result.Kind == AmlInteger && !Result.Number);
        HOST_CHECK(!AmlChild(Context.Root, "ZTST"));
        HOST_CHECK(AmlEvaluate(&Context, AmlChild(Scope, "ZULT"), NULL, 0, &Result) &&
                   Result.Kind == AmlInteger && !Result.Number);
        HOST_CHECK(!AmlChild(Scope, "ZNUM") && !AmlChild(Scope, "ZDYN"));
        AmlReclaimTables(&Tables);
        HOST_CHECK(!Tables.Bytes && !Tables.Active && !Tables.Retired);
    }
    TestConversions();
    HOST_CHECK(ConversionChecks == 30);
    HOST_CHECK(Unload(Tables.Sequence - 1));
    HOST_CHECK(Unload(Tables.Sequence));
    AmlReclaimTables(&Tables);
    HOST_CHECK(!Tables.Bytes && !Tables.Active && !Tables.Retired);
    Context.Tables = NULL;
}

static void
TestBuffers(void)
{
    ACPI_EVAL_INPUT_BUFFER_EX Input = {ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX, "DATA"};
    _Alignas(ULONG) UCHAR Storage[40] = {0};
    ULONG Length;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    ULONG_PTR Information;
    NTSTATUS Status;

    for (Length = 0; Length <= sizeof(Storage); ++Length)
    {
        memset(Storage, 0xcc, sizeof(Storage));
        Status = Evaluate(1, &Input, sizeof(Input), Storage, Length, &Information);
        if (!Length)
            HOST_CHECK(Status == STATUS_SUCCESS && !Information);
        else if (Length < sizeof(*Output))
            HOST_CHECK(Status == STATUS_BUFFER_TOO_SMALL && !Information);
        else if (Length < 24)
            HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Information == sizeof(*Output) && Output->Length == 24);
        else
        {
            HOST_CHECK(Status == STATUS_SUCCESS && Information == 24 && Output->Length == 24);
            HOST_CHECK(Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count == 1);
            HOST_CHECK(Output->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER && Output->Argument[0].DataLength == 8);
            HOST_CHECK(!memcmp(Output->Argument[0].Data, "\1\2\3\4\5\6\7\10", 8));
        }
        HOST_CHECK(Storage[Length < 24 ? Length : 24] == 0xcc);
    }
    StackRemaining = PAGE_SIZE - 1;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_STACK_OVERFLOW);
    HOST_CHECK(!Information);
    StackRemaining = PAGE_SIZE;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == 24);
}

static void
TestSharedBuffer(void)
{
    union
    {
        ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_EX Long;
        ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Short;
        ACPI_EVAL_INPUT_BUFFER_COMPLEX Complex;
        ACPI_EVAL_OUTPUT_BUFFER Output;
    } Buffer = {0};
    PACPI_METHOD_ARGUMENT Arg = Buffer.Output.Argument;
    ULONG_PTR Information;
    NTSTATUS Status;

    Buffer.Short.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    memcpy(Buffer.Short.MethodName, "ECHO", 4);
    Buffer.Short.IntegerArgument = 0x88776655;
    Status = Evaluate(0, &Buffer, sizeof(Buffer.Short), &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == sizeof(Buffer.Output));
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_INTEGER && Arg->DataLength == 4 && Arg->Argument == 0x88776655);

    Buffer.Long.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE_EX;
    memcpy(Buffer.Long.MethodName, "ECHO", 5);
    Buffer.Long.IntegerArgument = UINT64_C(0x8877665544332211);
    Status = Evaluate(1, &Buffer, sizeof(Buffer.Long) - 1, &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_INFO_LENGTH_MISMATCH && !Information);
    Status = Evaluate(1, &Buffer, sizeof(Buffer.Long), &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == 24);
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_INTEGER && Arg->DataLength == 8);
    HOST_CHECK(!memcmp(Arg->Data, "\x11\x22\x33\x44\x55\x66\x77\x88", 8));

    Buffer.Complex.Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
    memcpy(Buffer.Complex.MethodName, "ECHO", 4);
    Buffer.Complex.Size = sizeof(Buffer.Complex);
    Buffer.Complex.ArgumentCount = 1;
    Buffer.Complex.Argument->Type = ACPI_METHOD_ARGUMENT_BUFFER;
    Buffer.Complex.Argument->DataLength = 4;
    Buffer.Complex.Argument->Argument = 0x64636261;
    Status = Evaluate(0, &Buffer, sizeof(Buffer.Complex), &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == sizeof(Buffer.Output));
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == 4 && !memcmp(Arg->Data, "abcd", 4));
}

static int
ReadCounter(const char *Name, ULONG Expected)
{
    ACPI_EVAL_INPUT_BUFFER Input = {0};
    ACPI_EVAL_OUTPUT_BUFFER Output = {0};
    ULONG_PTR Information;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    memcpy(Input.MethodName, Name, 4);
    if (Evaluate(0, &Input, sizeof(Input), &Output, sizeof(Output), &Information) != STATUS_SUCCESS)
        return 0;
    return Information == sizeof(Output) && Output.Count == 1 &&
           Output.Argument->Type == ACPI_METHOD_ARGUMENT_INTEGER && Output.Argument->DataLength == sizeof(ULONG) &&
           Output.Argument->Argument == Expected;
}

static void
TestEventMethods(void)
{
    /* Match GpioCxEvaluateAcpiEventInformation's initial, header-sized request. */
    static const USHORT Pins[] = {0x59, 0x23, 0x10, 0x77, 0x1234, 0x24, 0x25};
    const ULONG TemplateLength = RTL_NUMBER_OF(Pins) * 35 + 2;
    ACPI_EVAL_INPUT_BUFFER Input = {0};
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Event = {0};
    _Alignas(ULONG) UCHAR Storage[320];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    PACPI_METHOD_ARGUMENT Arg = Output->Argument;
    ULONG Length, I, Offset = 0;
    ULONG_PTR Information;
    NTSTATUS Status;
    int Loaded = AmlLoad(&Context, GpioEventsAml + 36, sizeof(GpioEventsAml) - 36);

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Scope = AmlPath(Context.Root, "\\_SB.GPIO", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    memcpy(Input.MethodName, "_AEI", 4);
    memset(Storage, 0xcc, sizeof(Storage));
    Status = Evaluate(0, &Input, sizeof(Input), Storage, sizeof(*Output), &Information);
    HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Information == sizeof(*Output));
    HOST_CHECK(Storage[sizeof(*Output)] == 0xcc);
    Length = Output->Length;
    HOST_CHECK(Length == FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + ACPI_METHOD_ARGUMENT_LENGTH(TemplateLength));
    if (Length >= sizeof(Storage))
        return;
    Status = Evaluate(0, &Input, sizeof(Input), Storage, Length, &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == Length && Storage[Length] == 0xcc);
    HOST_CHECK(Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count == 1);
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == TemplateLength);
    if (Status != STATUS_SUCCESS || Arg->DataLength != TemplateLength)
        return;
    for (I = 0; I < RTL_NUMBER_OF(Pins); ++I)
    {
        const UCHAR *Data = Arg->Data + Offset;
        HOST_CHECK(Data[0] == 0x8c && Data[1] == 32 && !Data[2]);
        HOST_CHECK(Data[4] == (I == 6) && Data[14] == 23 && Data[17] == 25);
        HOST_CHECK((Data[23] | (Data[24] << 8)) == Pins[I]);
        HOST_CHECK(!memcmp(Data + 25, I == 5 ? "\\_SB.GPI2" : "\\_SB.GPIO", 10));
        Offset += 35;
    }
    HOST_CHECK(Arg->Data[Offset] == 0x79 && !Arg->Data[Offset + 1]);

    memcpy(Input.MethodName, "_L23", 4);
    HOST_CHECK(Evaluate(0, &Input, sizeof(Input), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(!Information && ReadCounter("LV23", 1));
    memcpy(Input.MethodName, "_E10", 4);
    HOST_CHECK(Evaluate(0, &Input, sizeof(Input), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(!Information && ReadCounter("EV10", 1));
    memcpy(Input.MethodName, "_E77", 4);
    HOST_CHECK(Evaluate(0, &Input, sizeof(Input), NULL, 0, &Information) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(!Information && ReadCounter("LV77", 0));
    Event.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    memcpy(Event.MethodName, "_EVT", 4);
    Event.IntegerArgument = 0x1234;
    HOST_CHECK(Evaluate(0, &Event, sizeof(Event), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(!Information && ReadCounter("EVTN", 1));
    HOST_CHECK(ReadCounter("EVTP", 0x1234));
}

static void
TestArguments(void)
{
    ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX Input = {ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE_EX, "ECHO", 0, 1, {{0}}};
    PACPI_METHOD_ARGUMENT Arg = Input.Argument;
    ULONG Storage[10] = {0}, Length;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    ULONG_PTR Information;
    size_t I, Count;

    Input.Size = sizeof(Input);
    Arg->Type = ACPI_METHOD_ARGUMENT_BUFFER;
    Arg->DataLength = 4;
    memcpy(Arg->Data, "abcd", 4);
    for (Length = 0; Length < sizeof(Input); ++Length)
    {
        HOST_CHECK(Evaluate(1, &Input, Length, Storage, sizeof(Storage), &Information) == STATUS_INFO_LENGTH_MISMATCH);
        HOST_CHECK(!Information);
    }
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(*Output) && Output->Argument[0].Type == Arg->Type);
    HOST_CHECK(Output->Argument[0].DataLength == 4 && !memcmp(Output->Argument[0].Data, "abcd", 4));
    Count = Allocations;
    HOST_CHECK(Count > 1);
    for (I = 1; I <= Count; ++I)
    {
        FailAt = I;
        memset(Storage, 0xcc, sizeof(Storage));
        HOST_CHECK(!NT_SUCCESS(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information)));
        HOST_CHECK(!Information && Storage[0] == 0xcccccccc && !memcmp(Arg->Data, "abcd", 4));
        FailAt = 0;
        HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
        HOST_CHECK(Information == sizeof(*Output) && !memcmp(Output->Argument[0].Data, "abcd", 4));
    }
    Arg->Type = ACPI_METHOD_ARGUMENT_STRING;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_ACPI_INVALID_DATA);
    Arg->Data[3] = 0;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Output->Argument[0].Type == Arg->Type && !memcmp(Output->Argument[0].Data, "abc", 4));
}

static ULONG
PutArgument(UCHAR *Buffer, USHORT Type, const void *Data, USHORT Length)
{
    ACPI_METHOD_ARGUMENT Header = {0};
    ULONG Size = ACPI_METHOD_ARGUMENT_LENGTH(Length);

    Header.Type = Type;
    Header.DataLength = Length;
    memset(Buffer, 0, Size);
    memcpy(Buffer, &Header, FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data));
    if (Length)
        memmove(Buffer + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data), Data, Length);
    return Size;
}

static NTSTATUS
EvaluatePackage(USHORT Type, const void *Data, USHORT Length, PVOID Output, ULONG OutputLength, ULONG_PTR *Information)
{
    ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX Input = {ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE_EX, "ECHO", 0, 1, {{0}}};
    ULONG Offset = FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX, Argument), Size;
    UCHAR *Buffer = malloc(Offset + ACPI_METHOD_ARGUMENT_LENGTH(Length));
    NTSTATUS Status;

    Size = Offset + PutArgument(Buffer + Offset, Type, Data, Length);
    Input.Size = Size;
    memcpy(Buffer, &Input, Offset);
    Status = Evaluate(1, Buffer, Size, Output, OutputLength, Information);
    free(Buffer);
    return Status;
}

/* A plain package, like any other unknown type, reaches the method as its bytes; an extended package as a package of its items */
static void
TestPackageArguments(void)
{
    static const ULONG Number = 7, Zero = 0;
    static const USHORT Raw[] = {ACPI_METHOD_ARGUMENT_PACKAGE, ACPI_METHOD_ARGUMENT_PACKAGE_EX + 1, 0xffff};
    ULONG Storage[64] = {0}, Length, First, Second, I, J, Count;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    PACPI_METHOD_ARGUMENT Arg = Output->Argument;
    UCHAR Items[64], Inner[16], Deep[1024];
    ULONG_PTR Information;
    NTSTATUS Status, Expected;

    HOST_CHECK(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, NULL, 0, Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count == 0);

    First = PutArgument(Items, ACPI_METHOD_ARGUMENT_INTEGER, &Number, sizeof(Number));
    Second = First + PutArgument(Items + First, ACPI_METHOD_ARGUMENT_BUFFER, "abcde", 5);
    I = PutArgument(Inner, ACPI_METHOD_ARGUMENT_STRING, "xyz", 4);
    Length = Second + PutArgument(Items + Second, ACPI_METHOD_ARGUMENT_PACKAGE, Inner, (USHORT)I);

    /* The request of a HID over I2C driver: a package of one zero without an item header */
    HOST_CHECK(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE, &Zero, sizeof(Zero), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Output->Count == 1 && Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == 4 && !memcmp(Arg->Data, &Zero, 4));
    for (J = 0; J < RTL_NUMBER_OF(Raw); ++J)
    {
        for (I = 0; I <= Length; ++I)
        {
            HOST_CHECK(EvaluatePackage(Raw[J], Items, (USHORT)I, Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
            HOST_CHECK(Output->Count == 1 && Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == I && !memcmp(Arg->Data, Items, I));
        }
    }

    HOST_CHECK(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, Items, (USHORT)Length, Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    Count = Allocations;
    HOST_CHECK(Output->Count == 3);
    if (Output->Count == 3)
    {
        HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_INTEGER && Arg->Argument == Number);
        Arg = ACPI_METHOD_NEXT_ARGUMENT(Arg);
        HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == 5 && !memcmp(Arg->Data, "abcde", 5));
        PutArgument(Deep, ACPI_METHOD_ARGUMENT_BUFFER, Inner, 8);
        HOST_CHECK(!memcmp((PUCHAR)Arg + ACPI_METHOD_ARGUMENT_LENGTH(5), Deep, ACPI_METHOD_ARGUMENT_LENGTH(8)));
        Arg = Output->Argument;
    }
    for (I = 1; I < Length; ++I)
    {
        Expected = I < 8 ? STATUS_INVALID_PARAMETER : I == First || I == Second ? STATUS_SUCCESS : STATUS_OBJECT_TYPE_MISMATCH;
        Status = EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, Items, (USHORT)I, Storage, sizeof(Storage), &Information);
        HOST_CHECK(Status == Expected);
    }
    for (I = 1; I <= Count; ++I)
    {
        FailAt = I;
        HOST_CHECK(!NT_SUCCESS(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, Items, (USHORT)Length, Storage, sizeof(Storage), &Information)));
        FailAt = 0;
    }

    PutArgument(Items, ACPI_METHOD_ARGUMENT_PACKAGE_EX + 1, &Number, sizeof(Number));
    HOST_CHECK(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, Items, 8, Storage, sizeof(Storage), &Information) == STATUS_OBJECT_TYPE_MISMATCH);
    PutArgument(Items, ACPI_METHOD_ARGUMENT_PACKAGE_EX, &Number, sizeof(Number));
    HOST_CHECK(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, Items, 8, Storage, sizeof(Storage), &Information) == STATUS_INVALID_PARAMETER);

    Length = PutArgument(Deep, ACPI_METHOD_ARGUMENT_PACKAGE_EX, NULL, 0);
    for (I = 0; I < 100; ++I)
        Length = PutArgument(Deep, ACPI_METHOD_ARGUMENT_PACKAGE_EX, Deep, (USHORT)Length);
    HOST_CHECK(!NT_SUCCESS(EvaluatePackage(ACPI_METHOD_ARGUMENT_PACKAGE_EX, Deep, (USHORT)Length, Storage, sizeof(Storage), &Information)));
}

int main(int argc, char **argv)
{
    static const uint8_t Table[] = {
        8,'D','A','T','A',14,1,2,3,4,5,6,7,8,
        0x5b,0x82,11,'\\',0x2e,'_','S','B','_','P','C','I','0',
        20,8,'E','C','H','O',1,0xa4,0x68
    };

    Context.Allocate = Allocate;
    Context.Rewind = Rewind;
    Context.Timer = Timer;
    SharedPage[RTL_NUMBER_OF(SharedPage) - 1] = 0x8eac705;
    HOST_CHECK(AmlLoad(&Context, Table, sizeof(Table)));
    Scope = Context.Root;
    if (argc == 3 && !strcmp(argv[1], "conversions"))
        TestTable(argv[2], 0);
    else if (argc == 3 && !strcmp(argv[1], "aslts"))
        TestTable(argv[2], 1);
    else if (argc == 5 && !strcmp(argv[1], "tables"))
        TestDynamicTables(argv + 2);
    else if (argc == 3 && !strcmp(argv[1], "fields"))
        TestFields(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "partial"))
        TestPartial(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "pci"))
        TestPci(argv[2]);
    else if (argc == 2 && !strcmp(argv[1], "buffers"))
        TestBuffers();
    else if (argc == 2 && !strcmp(argv[1], "shared"))
        TestSharedBuffer();
    else if (argc == 2 && !strcmp(argv[1], "events"))
        TestEventMethods();
    else if (argc == 2 && !strcmp(argv[1], "arguments"))
        TestArguments();
    else if (argc == 2 && !strcmp(argv[1], "packages"))
        TestPackageArguments();
    else if (argc == 2 && !strcmp(argv[1], "retained"))
        TestSavedValues();
    else
        return 2;
    return HOST_CHECK_DONE();
}
