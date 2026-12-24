/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI 6.6 definition blocks, method execution and invalid inputs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pci_fixture.h"

static unsigned Checks, Failures;
static uint64_t Storage[(size_t)16 * 1024 * 1024 / sizeof(uint64_t)];
static size_t Used, Limit = sizeof(Storage);

#define CHECK(x) do { ++Checks; if (!(x)) { ++Failures; fprintf(stderr, "%d: %s\n", __LINE__, #x); } } while (0)

static void *
Allocate(void *Heap, size_t Size)
{
    size_t Offset = Used;
    (void)Heap;
    if (Used > Limit || Size > Limit - Used)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (unsigned char *)Storage + Offset;
}

static void
Rewind(void *Heap, void *Mark)
{
    size_t Offset = (uint8_t *)Mark - (uint8_t *)Storage;
    (void)Heap;
    if (Offset >= Used)
        abort();
    memset(Mark, 0xcc, Used - Offset);
    Used = Offset;
}

static int
Temporary(void *Heap, const void *Address)
{
    size_t Start = *(size_t *)Heap;
    return (uintptr_t)Address - ((uintptr_t)Storage + Start) < Used - Start;
}

static void
Initialize(AML_CONTEXT *Context)
{
    Used = 0;
    memset(Context, 0, sizeof(*Context));
    Context->Allocate = Allocate;
    Context->Rewind = Rewind;
}

static int
Load(AML_CONTEXT *Context, const uint8_t *Data, size_t Length)
{
    Initialize(Context);
    return AmlLoad(Context, Data, Length);
}

static unsigned Reads, Writes;
static uint8_t Register;
static uint64_t Clock;

static uint64_t
Timer(void)
{
    return Clock;
}

static void
Stall(unsigned Microseconds)
{
    CHECK(Microseconds <= 100);
    Clock += (uint64_t)Microseconds * 10;
}

static AML_WAIT_RESULT
WaitForTimeout(AML_CONTEXT *Context, AML_NODE *Object, unsigned Milliseconds)
{
    if (Object && Milliseconds == UINT16_MAX)
    {
        Context->Error = AmlUnsupported;
        return AmlWaitFailed;
    }
    Clock += (uint64_t)Milliseconds * 10000;
    return AmlWaitTimedOut;
}

static int
Access(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    CHECK(Node->Space == 2 && Node->Address == 0x40 && Offset == 0 && Width == 1);
    if (Write)
    {
        Writes++;
        Register = (uint8_t)*Data;
    }
    else
    {
        Reads++;
        *Data = Register;
    }
    return 1;
}

static int
NoStack(void)
{
    return 0;
}

static void
TestRegion(void)
{
    /* ByteAcc, Preserve. NIBL occupies bits 2..5. OOB_ starts after REG_. */
    const uint8_t Code[] = {
        0x5b,0x80,'R','E','G','_',2,0x0a,0x40,1,
        0x5b,0x81,20,'R','E','G','_',1,0,2,'N','I','B','L',4,0,2,'O','O','B','_',8,
        0x14,12,'T','F','L','D',0,0xa4,0x8e,'N','I','B','L',
        0x14,12,'T','R','E','G',0,0xa4,0x8e,'R','E','G','_',
        0x14,17,'S','E','T','_',1,0x70,0x68,'N','I','B','L',0xa4,'N','I','B','L'
    };
    AML_VALUE Arg = {AmlInteger, 0, {3}}, Value = {0};
    AML_CONTEXT Context;
    AML_NODE *Method;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Method = AmlChild(Context.Root, "SET_");
    CHECK(Method && Method->Value.Kind == AmlMethod);
    CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Value));
    Context.Access = Access;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TFLD"), NULL, 0, &Value) && Value.Number == 5);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TREG"), NULL, 0, &Value) && Value.Number == 10);
    CHECK(!Reads && !Writes);
    Register = 0xc3;
    CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Value));
    CHECK(Value.Kind == AmlInteger && Value.Number == 3 && Register == 0xcf);
    CHECK(Reads == 2 && Writes == 1);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "OOB_"), NULL, 0, &Value));
    Context.StackAvailable = NoStack;
    CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Value));
    CHECK(Context.Depth == 0 && Reads == 2 && Writes == 1);
    Context.StackAvailable = NULL;
    Used = sizeof(Storage);
    CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Value));
    CHECK(Context.Depth == 0 && Reads == 2 && Writes == 1);
}

static void
TestRegionReplacement(void)
{
    static const uint8_t Table[] = {
        8,'C','N','T','0',0, 0x5b,0x80,'R','E','G','0',3,0,1,
        20,28,'_','R','E','G',2,0x75,'C','N','T','0',0xa0,4,0x69,0xa4,0,
            0x9d,0,'R','E','G','0',0x9d,1,'R','E','G','0',
        20,13,'T','E','S','T',0,0x9d,10,42,'R','E','G','0'
    };
    AML_CONTEXT Context;
    AML_VALUE Result;
    AML_NODE *Count, *Region;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Count = AmlChild(Context.Root, "CNT0");
    Region = AmlChild(Context.Root, "REG0");
    CHECK(Count && Region);
    if (!Count || !Region)
        return;
    CHECK(AmlRegisterSpace(&Context, Context.Root, 3, 1));
    CHECK(AmlRegisterSpace(&Context, Context.Root, 3, 1));
    CHECK(Count->Value.Number == 1 && Region->Registered && !Region->Owner);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TEST"), NULL, 0, &Result));
    CHECK(Count->Value.Number == 2 && !Region->Registered && !Region->Owner);
    CHECK(Region->Value.Kind == AmlInteger && Region->Value.Number == 42);
    CHECK(AmlRegisterSpace(&Context, Context.Root, 3, 0));
    CHECK(Count->Value.Number == 2 && !Context.Depth && !Context.Locks);
}

static void
TestPackageReferences(void)
{
    static const uint8_t Table[] = {
        0x5b,0x82,5,'B','U','S','0',
        8,'V','A','L','0',10,42,
        20,16,'M','T','H','0',0,0x75,'V','A','L','0',0xa4,'V','A','L','0',
        8,'R','E','F','0',0x12,6,1,'M','T','H','0'
    };
    static const uint8_t Links[] = {
        0x10,34,'B','U','S','0',
        8,'P','K','G','0',0x12,23,1,0x12,20,5,0,0x5c,'L','N','K','0','V','A','L','0','M','T','H','0','L','N','K','0'
    };
    static const uint8_t Later[] = {
        0x5b,0x82,5,'L','N','K','0',
        20,17,'R','E','A','D',0,0xa4,'^',0x2e,'B','U','S','0','P','K','G','0',
        20,19,'S','E','E','S',0,0xa4,0x5b,0x12,0x2e,'B','U','S','0','P','K','G','0',0
    };
    static const uint8_t Cycle[] = {
        8,'P','K','G','A',0x12,6,1,'P','K','G','B',
        8,'P','K','G','B',0x12,6,1,'P','K','G','A'
    };
    static const uint8_t BadPath[] = {8,'B','A','D','0',0x12,7,1,0x2e,'G','O','O','D'};
    AML_CONTEXT Context;
    AML_VALUE Value = {0}, *Row;
    AML_NODE *Method, *Package, *Link;
    char Path[8];
    unsigned I;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Method = AmlChild(Context.Root, "MTH0");
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "VAL0"), NULL, 0, &Value) && Value.Number == 42);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "REF0"), NULL, 0, &Value) &&
          Value.Kind == AmlPackage && Value.Size == 1 && Value.Items[0].Kind == AmlReference &&
          Value.Items[0].Object == Method);
    CHECK(AmlLoad(&Context, Links, sizeof(Links)));
    Package = AmlPath(Context.Root, "BUS0.PKG0", 9);
    CHECK(Package && AmlEvaluate(&Context, Package, NULL, 0, &Value) && Value.Kind == AmlPackage && Value.Size == 1);
    Row = Value.Items[0].Items;
    CHECK(Value.Items[0].Kind == AmlPackage && Value.Items[0].Size == 5);
    CHECK(Row[1].Kind == AmlString && !strcmp((char *)Row[1].Bytes, "\\LNK0") && Row[2].Kind == AmlInteger && Row[2].Number == 42);
    CHECK(Row[3].Kind == AmlReference && Row[3].Object == Method && Row[4].Kind == AmlString && !strcmp((char *)Row[4].Bytes, "LNK0"));
    CHECK(!Context.Depth);
    CHECK(AmlLoad(&Context, Later, sizeof(Later)));
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "SEES"), NULL, 0, &Value) &&
          Value.Kind == AmlInteger && Value.Number == 0);
    Link = AmlChild(Context.Root, "LNK0");
    CHECK(Link && Link->Value.Kind == AmlDevice);
    for (I = 0; I < 2; I++)
    {
        int Ok = AmlEvaluate(&Context, AmlChild(Context.Root, "READ"), NULL, 0, &Value);
        CHECK(Ok && Value.Kind == AmlPackage && Value.Size == 1 &&
              Value.Items[0].Kind == AmlPackage && Value.Items[0].Size == 5);
        if (Ok && Value.Kind == AmlPackage && Value.Size == 1 &&
            Value.Items[0].Kind == AmlPackage && Value.Items[0].Size == 5)
        {
            Row = Value.Items[0].Items;
            CHECK(Row[0].Kind == AmlInteger && Row[0].Number == 0);
            CHECK(Row[1].Kind == AmlReference && Row[1].Object == Link && Row[1].Size == 0);
            CHECK(Row[2].Kind == AmlInteger && Row[2].Number == 42 + I);
            CHECK(Row[3].Kind == AmlReference && Row[3].Object == Method);
            CHECK(Row[4].Kind == AmlReference && Row[4].Object == Link && Row[4].Size == sizeof(Link->Name));
            CHECK(AmlFormatReference(&Row[1], Path, sizeof(Path)) == 6 && !strcmp(Path, "\\LNK0"));
            CHECK(AmlFormatReference(&Row[4], Path, 5) == 5 && !strcmp(Path, "LNK0"));
            CHECK(!AmlFormatReference(&Row[4], Path, 4));
            CHECK(AmlFormatPath(Link, Path, sizeof(Path)) == 6 && !strcmp(Path, "\\LNK0"));
        }
        CHECK(AmlEvaluate(&Context, Method, NULL, 0, &Value) && Value.Number == 43 + I);
    }
    Used = sizeof(Storage);
    CHECK(!AmlEvaluate(&Context, Package, NULL, 0, &Value) && !Context.Depth);
    CHECK(Load(&Context, Cycle, sizeof(Cycle)));
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "PKGA"), NULL, 0, &Value) && !Context.Depth);
    CHECK(!Load(&Context, BadPath, sizeof(BadPath)));
}

static void
TestDeepPackages(void)
{
    enum { Levels = 257 };
    static uint8_t Table[5 + 4 * Levels + 2] = {8,'P','K','G','0'};
    static const uint8_t Body[] = {0x70,0x68,0x60,0xa4,0x60};
    AML_NODE Copy = {.Value = {AmlMethod, sizeof(Body), {.Bytes = (uint8_t *)Body}}, .Flags = 1};
    AML_NODE Package = {0};
    AML_CONTEXT Context;
    AML_VALUE Items[Levels + 1], Value, *Item;
    size_t I, Start;
    int Ok;

    for (I = 0; I < Levels; ++I)
    {
        uint8_t *Op = Table + 5 + 4 * I;
        size_t Length = sizeof(Table) - (Op + 1 - Table);
        Op[0] = 0x12 + (I & 1);
        Op[1] = 0x40 | (Length & 15);
        Op[2] = (uint8_t)(Length >> 4);
        Op[3] = 1;
        Items[I] = (AML_VALUE){AmlPackage, 1, {.Items = Items + I + 1}};
    }
    Table[sizeof(Table) - 2] = 10;
    Table[sizeof(Table) - 1] = 0x42;
    Items[Levels] = (AML_VALUE){AmlInteger, 0, {0x42}};
    Ok = Load(&Context, Table, sizeof(Table));
    CHECK(Ok && !Context.Depth);
    if (Ok)
        CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "PKG0"), NULL, 0, &Value));
    Initialize(&Context);
    Package.Value = Items[0];
    CHECK(AmlEvaluate(&Context, &Package, NULL, 0, &Value) && !Context.Depth);
    Start = Used;
    Ok = AmlEvaluateRequest(&Context, &Copy, Items, 1, &Value);
    CHECK(Ok && !Context.Depth);
    if (Ok)
    {
        Item = &Value;
        for (I = 0; I < Levels && Item->Kind == AmlPackage && Item->Size == 1 && Item->Items; ++I)
        {
            CHECK(Item->Items != Items[I].Items);
            Item = Item->Items;
        }
        CHECK(I == Levels && Item->Kind == AmlInteger && Item->Number == 0x42);
        Limit = Used - 1;
        Used = Start;
        CHECK(!AmlEvaluateRequest(&Context, &Copy, Items, 1, &Value) && !Context.Depth);
        CHECK(Context.Error == AmlNoMemory && !Context.Locks);
        Used = Start;
        Limit = sizeof(Storage);
        CHECK(AmlEvaluateRequest(&Context, &Copy, Items, 1, &Value) && !Context.Depth);
    }
    Items[Levels] = Items[0];
    CHECK(!AmlEvaluate(&Context, &Package, NULL, 0, &Value) && !Context.Depth);
    CHECK(!AmlEvaluate(&Context, &Copy, Items, 1, &Value) && !Context.Depth);
    Table[sizeof(Table) - 3] = 0;
    CHECK(!Load(&Context, Table, sizeof(Table)) && !Context.Depth);
}

static void
TestPrivateNames(void)
{
    static const uint8_t Code[] = {
        8,'R','B','U','F',1,
        20,38,'_','C','R','S',1,
        8,'R','B','U','F',0x11,5,10,2,0xaa,0xbb,
        0x8c,'R','B','U','F',1,'F','L','D','0',
        0x70,0x68,'F','L','D','0',0xa4,'R','B','U','F'
    };
    static const uint8_t Duplicate[] = {
        20,18,'D','U','P','0',0,8,'D','A','T','A',0,8,'D','A','T','A',1
    };
    AML_CONTEXT Context;
    AML_VALUE Arg = {AmlInteger, 0, {3}}, First = {0}, Second = {0};
    AML_NODE *Method;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Method = AmlChild(Context.Root, "_CRS");
    CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &First));
    Arg.Number = 4;
    CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Second));
    CHECK(First.Kind == AmlBuffer && First.Size == 2 && First.Bytes[0] == 0xaa && First.Bytes[1] == 3);
    CHECK(Second.Kind == AmlBuffer && Second.Size == 2 && Second.Bytes[0] == 0xaa && Second.Bytes[1] == 4);
    CHECK(!AmlChild(Context.Root, "FLD0") && !AmlChild(Method, "RBUF"));
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "RBUF"), NULL, 0, &Second) && Second.Number == 1);
    CHECK(AmlLoad(&Context, Duplicate, sizeof(Duplicate)));
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "DUP0"), NULL, 0, &Second));
}

static uint8_t Registers[24];
static unsigned AccessWidth, FailWrite;

static int
AccessUnits(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    unsigned I;
    if (Node->Space != 0 || Node->Address != 0x1000 || Width != AccessWidth ||
        Offset % AccessWidth || Offset > sizeof(Registers) - Width)
        return 0;
    if (Write)
    {
        if (++Writes == FailWrite)
            return 0;
        for (I = 0; I < Width; ++I)
            Registers[Offset + I] = (uint8_t)(*Data >> (8 * I));
    }
    else
    {
        Reads++;
        *Data = 0;
        for (I = 0; I < Width; ++I)
            *Data |= (uint64_t)Registers[Offset + I] << (8 * I);
    }
    return 1;
}

static int
LoadField(AML_CONTEXT *Context, unsigned RegionSize, unsigned Flags, unsigned Start, unsigned Bits)
{
    const uint8_t Definition[] = {
        0x5b,0x80,'R','E','G','0',0,0x0b,0,0x10,0x0a,(uint8_t)RegionSize,
        0x5b,0x81,14,'R','E','G','0',(uint8_t)Flags,0,(uint8_t)Start,
        'D','A','T','0',(uint8_t)(0x40 | (Bits & 15)),(uint8_t)(Bits >> 4),
        20,17,'T','E','S','T',1,0x70,0x68,'D','A','T','0',0xa4,'D','A','T','0'
    };
    static uint8_t Table[sizeof(Definition)];

    memcpy(Table, Definition, sizeof(Table));
    Reads = Writes = 0;
    memset(Registers, 0xa5, sizeof(Registers));
    if (!Load(Context, Table, sizeof(Table)))
        return 0;
    Context->Access = AccessUnits;
    return 1;
}

static int
CheckTransfer(unsigned Access, unsigned Update, unsigned Start, unsigned Bits, unsigned Size)
{
    uint8_t Input[16], Final[16] = {0}, Expected[sizeof(Registers)];
    AML_VALUE Arg = {AmlBuffer, Size, {.Bytes = Input}}, Result = {0};
    AML_CONTEXT Context;
    unsigned I, Total, Bit, Chunk = (Bits + 7) / 8;
    unsigned StartByte = ((Size - 1) / Chunk) * Chunk;
    size_t Last;

    AccessWidth = 1u << (Access - 1);
    if (!LoadField(&Context, sizeof(Registers), Access | (Update << 5), Start, Bits))
        return 0;
    for (I = 0; I < sizeof(Input); ++I)
        Input[I] = (uint8_t)(0x71 + I * 37);
    memcpy(Final, Input + StartByte, Size - StartByte);
    if (!AmlEvaluate(&Context, AmlChild(Context.Root, "TEST"), &Arg, 1, &Result) || Context.Depth)
        return 0;
    Last = (Start + Bits - 1) / (AccessWidth * 8);
    if (Writes != (Last + 1) * (StartByte / Chunk + 1))
        return 0;
    memset(Expected, 0xa5, sizeof(Expected));
    if (Update)
        memset(Expected, Update == 1 ? 0xff : 0, (Last + 1) * AccessWidth);
    for (I = 0; I < Bits; ++I)
    {
        Bit = Start + I;
        if (Final[I / 8] & (1u << (I % 8)))
            Expected[Bit / 8] |= 1u << (Bit % 8);
        else
            Expected[Bit / 8] &= ~(1u << (Bit % 8));
    }
    if (memcmp(Expected, Registers, sizeof(Expected)) != 0)
        return 0;
    if (Bits <= 64 ? Result.Kind != AmlInteger : Result.Kind != AmlBuffer || Result.Size != (Bits + 7) / 8)
        return 0;
    Total = Bits <= 64 ? 64 : Result.Size * 8;
    for (I = 0; I < Total; ++I)
    {
        Bit = Bits <= 64 ? (Result.Number >> I) & 1 : (Result.Bytes[I / 8] >> (I % 8)) & 1;
        if (Bit != (I < Bits ? (Final[I / 8] >> (I % 8)) & 1 : 0))
            return 0;
    }
    return 1;
}

static void
TestFieldMatrix(void)
{
    unsigned Access, Update, Start, Bits, Cases = 0;
    for (Access = 1; Access <= 4; ++Access)
        for (Update = 0; Update < 3; ++Update)
            for (Start = 0; Start < (8u << (Access - 1)); ++Start)
                for (Bits = 1; Bits <= 128; ++Bits)
                {
                    if (!CheckTransfer(Access, Update, Start, Bits, (Bits + 7) / 8) ||
                        !CheckTransfer(Access, Update, Start, Bits, 16))
                    {
                        fprintf(stderr, "Access %u, update %u, start %u, width %u\n", Access, Update, Start, Bits);
                        CHECK(0);
                        return;
                    }
                    ++Cases;
                }
    printf("AML field transfers: %u combinations passed\n", Cases);
}

static void
TestAccessUnits(void)
{
    static const struct
    {
        uint8_t Flags, Offset, Bits, Width, Reads, Writes;
        uint64_t Value;
        uint8_t Expected[12];
    } Cases[] = {
        {1, 5, 14, 1, 5, 3, 0x1234, {0x85,0x46,0xa2}},
        {0x22, 13, 21, 2, 3, 3, 0x13579b, {0xff,0x7f,0xf3,0x6a,0xfe,0xff}},
        {0x43, 31, 64, 4, 3, 3, UINT64_C(0x8123456789abcdef), {0,0,0,0x80,0xf7,0xe6,0xd5,0xc4,0xb3,0xa2,0x91,0x40}},
        {4, 0, 64, 8, 1, 1, UINT64_MAX, {255,255,255,255,255,255,255,255}}
    };
    uint8_t Input[] = {1,2,3,4,5,6,7,8,255};
    AML_VALUE Arg = {AmlInteger, 0, {0}}, Result = {0};
    AML_CONTEXT Context;
    AML_NODE *Method;
    unsigned I, End;

    for (I = 0; I < sizeof(Cases) / sizeof(Cases[0]); ++I)
    {
        AccessWidth = Cases[I].Width;
        Arg.Number = Cases[I].Value;
        CHECK(LoadField(&Context, sizeof(Registers), Cases[I].Flags, Cases[I].Offset, Cases[I].Bits));
        Method = AmlChild(Context.Root, "TEST");
        CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Result));
        CHECK(Result.Kind == AmlInteger && Result.Number == Arg.Number);
        CHECK(Reads == Cases[I].Reads && Writes == Cases[I].Writes);
        End = Cases[I].Writes * AccessWidth;
        CHECK(!memcmp(Registers, Cases[I].Expected, End));
        while (End < sizeof(Registers))
            CHECK(Registers[End++] == 0xa5);
    }
    AccessWidth = 1;
    CHECK(LoadField(&Context, sizeof(Registers), 1, 3, 69));
    Method = AmlChild(Context.Root, "TEST");
    Arg.Kind = AmlBuffer;
    Arg.Bytes = Input;
    Arg.Size = sizeof(Input);
    memset(Registers, 0xa5, sizeof(Registers));
    CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Result));
    CHECK(Result.Kind == AmlBuffer && Result.Size == 9 && !memcmp(Result.Bytes, Input, 8) && Result.Bytes[8] == 31);
    CHECK(Reads == 10 && Writes == 9 && Registers[0] == 0x0d && Registers[8] == 0xf8 && Registers[9] == 0xa5);
    FailWrite = 2;
    Reads = Writes = 0;
    memset(Registers, 0xa5, sizeof(Registers));
    CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result));
    CHECK(!Context.Depth && Reads == 1 && Writes == 2);
    CHECK(Registers[0] == 0x0d && Registers[1] == 0xa5 && Registers[2] == 0xa5);
    FailWrite = 0;
    CHECK(LoadField(&Context, 8, 1, 3, 69));
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "TEST"), &Arg, 1, &Result));
    CHECK(!Reads && !Writes);
    CHECK(!LoadField(&Context, 8, 0x61, 3, 8));
    CHECK(!LoadField(&Context, 8, 0x81, 3, 8));
}

static void
TestCreateField(void)
{
    static const uint8_t Code[] = {
        20,21,'T','Y','P','B',3,0x5b,0x13,0x68,0x69,0x6a,'D','A','T','0',
        0xa4,0x8e,'D','A','T','0',
        20,28,'B','I','T','S',3,0x5b,0x13,0x68,0x69,0x6a,'D','A','T','0',
        0x70,11,0x34,0x12,'D','A','T','0',0xa4,'D','A','T','0'
    };
    uint8_t Data[] = {0xff,0,0xcc};
    AML_VALUE Args[] = {{AmlBuffer, 3, {.Bytes = Data}}, {AmlInteger, 0, {5}}, {AmlInteger, 0, {14}}};
    AML_CONTEXT Context;
    AML_VALUE Result = {0};
    AML_NODE *Method;

    CHECK(Load(&Context, Code, sizeof(Code)));
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TYPB"), Args, 3, &Result) && Result.Number == 14);
    CHECK(Data[0] == 0xff && !Data[1] && Data[2] == 0xcc);
    Method = AmlChild(Context.Root, "BITS");
    CHECK(AmlEvaluate(&Context, Method, Args, 3, &Result));
    CHECK(Result.Kind == AmlBuffer && Result.Size == 2 && Result.Bytes[0] == 0x34 && Result.Bytes[1] == 0x12);
    CHECK(Data[0] == 0x9f && Data[1] == 0x46 && Data[2] == 0xca);
    Args[2].Number = 20;
    CHECK(!AmlEvaluate(&Context, Method, Args, 3, &Result));
    Args[2].Number = 0;
    CHECK(AmlEvaluate(&Context, Method, Args, 3, &Result));
    CHECK(Result.Kind == AmlBuffer && !Result.Size && Data[0] == 0x9f && Data[1] == 0x46 && Data[2] == 0xca);
    Args[2].Number = UINT64_MAX;
    CHECK(!AmlEvaluate(&Context, Method, Args, 3, &Result));
    Args[2].Number = 1;
    Args[1].Number = UINT64_MAX;
    CHECK(!AmlEvaluate(&Context, Method, Args, 3, &Result));
    CHECK(!Context.Depth && Data[0] == 0x9f && Data[1] == 0x46 && Data[2] == 0xca);
}

static void
TestReferencePaths(void)
{
    static const uint8_t Table[] = {
        0x10,5,'_','S','B','_',
        8,'V','A','L','0',1,
        6,'V','A','L','0','A','L','S','0',
        6,'A','L','S','0','A','L','S','1',
        20,12,'T','Y','P','0',0,0xa4,0x8e,'_','S','B','_',
        20,16,'T','Y','P','1',0,0x70,0x71,'A','L','S','1',0x60,0xa4,0x8e,0x60,
        20,15,'W','R','I','T',0,0x70,1,0x5c,'_','R','E','V',0xa4,0,
        20,12,'C','Y','C','L',0,0x70,0x71,0x60,0x60,0x8e,0x60
    };
    AML_CONTEXT Context;
    AML_VALUE Result = {0};
    AML_NODE *Object;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Object = AmlChild(Context.Root, "VAL0");
    CHECK(Object && AmlChild(Context.Root, "ALS0") == Object && AmlChild(Context.Root, "ALS1") == Object);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TYP0"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 0);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TYP1"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 1);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "WRIT"), NULL, 0, &Result));
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "_REV"), NULL, 0, &Result) && Result.Number == 2);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "CYCL"), NULL, 0, &Result));
    CHECK(!Context.Depth && Context.Fault);
    CHECK(AmlEvaluate(&Context, Object, NULL, 0, &Result) && Result.Number == 1);
    CHECK(!Context.Fault && !Context.Depth);
}

static void
TestResourceTemplates(void)
{
    static const uint8_t Table[] = {20,11,'J','O','I','N',2,0xa4,0x84,0x68,0x69,0};
    uint8_t Descriptor[] = {0x86,9,0,1,0x79,2,0,0,0,4,0,0,0x79,0};
    uint8_t End[] = {0x79,0};
    AML_VALUE Args[2] = {{AmlBuffer, 0, {.Bytes = Descriptor}}, {AmlBuffer, sizeof(End), {.Bytes = End}}};
    AML_CONTEXT Context;
    AML_VALUE Result = {0};
    AML_NODE *Join;
    unsigned I;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Join = AmlChild(Context.Root, "JOIN");
    for (I = 0; I < sizeof(Descriptor); ++I)
    {
        Args[0].Size = I;
        CHECK(!AmlEvaluate(&Context, Join, Args, 2, &Result));
        CHECK(Context.Error == AmlFatal && !Context.Depth);
    }
    Args[0].Size = sizeof(Descriptor);
    CHECK(AmlEvaluate(&Context, Join, Args, 2, &Result));
    CHECK(Result.Kind == AmlBuffer && Result.Size == sizeof(Descriptor) &&
          !memcmp(Result.Bytes, Descriptor, sizeof(Descriptor)));
    CHECK(!Descriptor[13] && !End[1]);
    Descriptor[1] = Descriptor[2] = 0xff;
    CHECK(!AmlEvaluate(&Context, Join, Args, 2, &Result));
    CHECK(Context.Error == AmlFatal && !Context.Depth);
}

static unsigned Breaks, Fatals, Notifications;
static uint8_t FatalType;
static uint32_t FatalCode;
static uint64_t FatalArg, NotifyCode;
static AML_NODE *Notified;

static void
BreakPoint(void)
{
    ++Breaks;
}

static int
ReportFatal(uint8_t Type, uint32_t Code, uint64_t Arg)
{
    ++Fatals;
    FatalType = Type;
    FatalCode = Code;
    FatalArg = Arg;
    return 1;
}

static int
Notify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code)
{
    CHECK(Context->Root && Context->Depth);
    ++Notifications;
    Notified = Node;
    NotifyCode = Code;
    return 1;
}

static int
RunnerInterface(const AML_VALUE *Name, int Supported)
{
    static const char *const Features[] = {
        "TestRunner", "Windows 2006 SP2", "Module Device", "3.0 Thermal Model", "Extended Address Space Descriptor"
    };
    unsigned I;
    if (Name->Size == sizeof("Windows 2006") && !memcmp(Name->Bytes, "Windows 2006", Name->Size))
        return 0;
    for (I = 0; I < sizeof(Features) / sizeof(Features[0]); ++I)
        if (Name->Size == strlen(Features[I]) + 1 && !memcmp(Name->Bytes, Features[I], Name->Size))
            return 1;
    return Supported;
}

static void
TestRequests(void)
{
    static const uint8_t Table[] = {
        0x5b,0x82,5,'D','E','V','0',
        20,12,'N','O','T','0',1,0x86,'D','E','V','0',0x68,
        20,9,'B','R','K','0',0,0xcc,0xa4,1,
        20,16,'F','A','T','0',1,0x5b,0x32,0xfa,0x78,0x56,0x34,0x12,0x68,0xa4,1,
        20,12,'B','A','D','0',0,0x5b,0x32,0xfa,0x78,0x56,0x34
    };
    AML_CONTEXT Context;
    AML_VALUE Arg = {AmlInteger, 0, {UINT64_C(0x0123456789abcdef)}}, Result;
    AML_NODE *Fatal;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Fatal = AmlChild(Context.Root, "FAT0");
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "BRK0"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 1);
    CHECK(!AmlEvaluate(&Context, Fatal, &Arg, 1, &Result) && Context.Error == AmlFatal);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "BAD0"), NULL, 0, &Result) && Context.Error != AmlFatal);
    Context.BreakPoint = BreakPoint;
    Context.Fatal = ReportFatal;
    Context.Notify = Notify;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "BRK0"), NULL, 0, &Result));
    CHECK(Breaks == 1 && !Fatals);
    CHECK(AmlEvaluate(&Context, Fatal, &Arg, 1, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 1);
    CHECK(Fatals == 1 && FatalType == 0xfa && FatalCode == 0x12345678 && FatalArg == Arg.Number);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "BAD0"), NULL, 0, &Result));
    CHECK(Fatals == 1 && Breaks == 1 && !Notifications);
    Arg.Number = 0x81;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NOT0"), &Arg, 1, &Result));
    CHECK(Notifications == 1 && Notified == AmlChild(Context.Root, "DEV0") && NotifyCode == Arg.Number);
    Arg = (AML_VALUE){AmlString, sizeof("TestRunner"), {.Bytes = (uint8_t *)"TestRunner"}};
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "_OSI"), &Arg, 1, &Result) && !Result.Number);
    Context.Interface = RunnerInterface;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "_OSI"), &Arg, 1, &Result) && Result.Number == UINT64_MAX);
    Arg = (AML_VALUE){AmlString, sizeof("Windows 2006"), {.Bytes = (uint8_t *)"Windows 2006"}};
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "_OSI"), &Arg, 1, &Result) && !Result.Number);
    Context.Interface = NULL;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "_OSI"), &Arg, 1, &Result) && Result.Number == UINT64_MAX);
    CHECK(!Context.Depth && !Context.Locks);
}

static void
TestStoppedTable(void)
{
    static const uint8_t Missing[] = {0x10,5,'M','I','S','S', 8,'L','A','T','E',1};
    static const uint8_t Orphan[] = {8,'K','E','E','P',1, 8,0x2e,'M','I','S','S','N','A','M','E',1, 8,'L','A','T','E',1};
    static const uint8_t Alias[] = {6,'M','I','S','S','A','L','I','A'};
    static const uint8_t Duplicate[] = {8,'K','E','E','P',1, 8,'K','E','E','P',0, 8,'L','A','T','E',1};
    static const uint8_t Fields[] = {
        0x5b,0x80,'R','E','G','0',0,0,1,
        0x5b,0x81,21,'R','E','G','0',1,'F','L','D','0',1,'F','L','D','0',2,'F','L','D','1',3
    };
    static const uint8_t Incomplete[] = {20,8,'C','A','L','L',1,0xa4,0x68,'C','A','L','L'};
    static const uint8_t DataTable[] = {
        8,'K','E','E','P',1, 0x5b,0x88,'R','E','G','0',13,'D','S','D','T',0,13,0,13,0,
        8,'L','A','T','E',1
    };
    AML_CONTEXT Context;
    AML_NODE *Node;

    /* IoAcpiFaults pins that a table ends at the first statement that fails */
    CHECK(!Load(&Context, Missing, sizeof(Missing)) && Context.Fault == Missing);
    CHECK(!AmlChild(Context.Root, "MISS") && !AmlChild(Context.Root, "LATE"));
    CHECK(!Load(&Context, Orphan, sizeof(Orphan)) && Context.Fault == Orphan + 6);
    CHECK(AmlChild(Context.Root, "KEEP") && !AmlChild(Context.Root, "MISS") && !AmlChild(Context.Root, "LATE"));
    CHECK(!Load(&Context, Alias, sizeof(Alias)));
    CHECK(!AmlChild(Context.Root, "ALIA"));
    CHECK(!Load(&Context, Duplicate, sizeof(Duplicate)) && Context.Fault == Duplicate + 6);
    Node = AmlChild(Context.Root, "KEEP");
    CHECK(Node && Node->Value.Number == 1 && !AmlChild(Context.Root, "LATE"));
    CHECK(Load(&Context, Fields, sizeof(Fields)));
    Node = AmlChild(Context.Root, "FLD0");
    CHECK(Node && Node->Value.Size == 1 && AmlChild(Context.Root, "FLD1"));
    CHECK(!AmlLoad(&Context, Fields, 0) && Context.Error != AmlNamespaceStopped && !Context.Fault);
    CHECK(!Load(&Context, Incomplete, sizeof(Incomplete)));
    CHECK(Context.Error != AmlNamespaceStopped && Context.Fault == Incomplete + sizeof(Incomplete));
    CHECK(!Load(&Context, DataTable, sizeof(DataTable)));
    CHECK(Context.Error == AmlMissing && Context.Fault == DataTable + 6);
    CHECK(AmlChild(Context.Root, "KEEP") && !AmlChild(Context.Root, "REG0") && !AmlChild(Context.Root, "LATE"));
    CHECK(!Context.Depth && !Context.Locks);
}

static void
TestModule(void)
{
    static const uint8_t Table[] = {
        8,'A','L','I','A',0, 8,'K','E','P','T',0,
        0x70,0x0a,0x27,0x60, 0x9d,0x71,0x60,'A','L','I','A',
        0x75,0x60, 0x70,'A','L','I','A','K','E','P','T'
    };
    static const uint8_t Invalid[] = {0x70,1,0x60, 0x72,0x60};
    static const char Scopes[][5] = {"_GPE", "_PR_", "_SB_", "_SI_", "_TZ_"};
    AML_TABLES Tables = {.Allocate = malloc, .Free = free};
    AML_CONTEXT Context;
    AML_VALUE Result;
    unsigned I;

    /* ALIA refers to a local of the table, which only a store keeps after the load */
    Initialize(&Context);
    Context.Tables = &Tables;
    CHECK(AmlLoad(&Context, Table, sizeof(Table)));
    CHECK(!Context.Fault && !Context.Depth && !Context.Locks);
    for (I = 0; I < sizeof(Scopes) / sizeof(Scopes[0]); ++I)
        CHECK(AmlChild(Context.Root, Scopes[I]) != NULL);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "KEPT"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 0x28);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "ALIA"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 0x28);
    CHECK(!AmlLoad(&Context, Invalid, sizeof(Invalid)));
    CHECK(Context.Fault == Invalid + sizeof(Invalid) && !Context.Depth && !Context.Locks);
    AmlFreeValues(&Tables);
    CHECK(!Tables.Bytes);
}

static void
TestSynchronization(void)
{
    static const uint8_t Table[] = {
        0x5b,1,'M','T','X','0',0, 0x5b,2,'E','V','T','0',
        20,12,'S','I','G','0',0,0x5b,0x24,'E','V','T','0',
        20,12,'R','S','T','0',0,0x5b,0x26,'E','V','T','0',
        20,19,'R','E','P','L',0,0xa4,0x5b,0x25,'E','V','T','0',0x9d,1,'E','V','T','0',
        20,14,'W','A','I','T',1,0xa4,0x5b,0x25,'E','V','T','0',0x68,
        20,12,'R','E','L','0',0,0x5b,0x27,'M','T','X','0',
        20,15,'F','A','I','L',0,0x5b,0x23,'M','T','X','0',0,0,0x02,
        20,20,'L','O','C','K',0,0x5b,0x23,'M','T','X','0',0,0,0x5b,0x27,'M','T','X','0'
    };
    AML_CONTEXT Context;
    AML_VALUE Arg = {AmlInteger, 0, {1}}, Result = {0};
    AML_NODE *Signal, *Reset, *Wait, *Release, *Lock, *Event;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Signal = AmlChild(Context.Root, "SIG0");
    Reset = AmlChild(Context.Root, "RST0");
    Wait = AmlChild(Context.Root, "WAIT");
    Event = AmlChild(Context.Root, "EVT0");
    Release = AmlChild(Context.Root, "REL0");
    Lock = AmlChild(Context.Root, "LOCK");
    CHECK(Event && Event->Value.Kind == AmlEvent);
    if (!Event)
        return;
    CHECK(AmlEvaluate(&Context, Signal, NULL, 0, &Result));
    CHECK(AmlEvaluate(&Context, Signal, NULL, 0, &Result));
    CHECK(Event->Value.Number == 2);
    CHECK(AmlEvaluate(&Context, Wait, &Arg, 1, &Result));
    CHECK(Event->Value.Number == 1 && Result.Kind == AmlInteger && !Result.Number);
    CHECK(AmlEvaluate(&Context, Reset, NULL, 0, &Result));
    CHECK(!Event->Value.Number);
    CHECK(!AmlEvaluate(&Context, Wait, &Arg, 1, &Result) && Context.Error == AmlUnsupported);
    Arg.Number = 0;
    CHECK(AmlEvaluate(&Context, Wait, &Arg, 1, &Result));
    CHECK(!Event->Value.Number && Result.Kind == AmlInteger && Result.Number == UINT64_MAX);
    CHECK(!AmlEvaluate(&Context, Release, NULL, 0, &Result) && Context.Error == AmlMutexNotOwned);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "FAIL"), NULL, 0, &Result));
    CHECK(!Context.Depth && !Context.Locks);
    CHECK(!AmlEvaluate(&Context, Release, NULL, 0, &Result) && Context.Error == AmlMutexNotOwned);
    CHECK(AmlEvaluate(&Context, Lock, NULL, 0, &Result));
    CHECK(!Context.Depth && !Context.Fault);
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "REPL"), NULL, 0, &Result));
    CHECK(!Event->Pins && Event->Value.Kind == AmlInteger && Event->Value.Number == 1);
}

static void
TestControlFlow(void)
{
    enum { Levels = 64 };
    static const uint8_t Body[] = {0x75, 0x60, 0xa0, 6, 0x95, 0x60, 10, 3, 0x9f, 0xa5};
    static uint8_t Count[] = {0x70, 0x0b, 0, 0x80, 0x60, 0xa2, 4, 0x60, 0x76, 0x60, 0xa4, 0x60};
    static uint8_t Forever[] = {0xa2, 3, 1, 0xa3};
    uint8_t Code[3 + (Levels + 1) * 4 + sizeof(Body) + 2] = {0x70, 0, 0x60};
    AML_CONTEXT Context = {0};
    AML_NODE Node = {0};
    AML_VALUE Result = {0};
    unsigned I, Offset = 3, Length;
    size_t End;

    Used = 0;
    Context.Allocate = Allocate;
    for (I = 0; I <= Levels; ++I)
    {
        Length = sizeof(Code) - 2 - Offset - 1;
        Code[Offset++] = I ? 0xa0 : 0xa2;
        Code[Offset++] = 0x40 | (Length & 15);
        Code[Offset++] = (uint8_t)(Length >> 4);
        Code[Offset++] = 1;
    }
    memcpy(Code + Offset, Body, sizeof(Body));
    Code[sizeof(Code) - 2] = 0xa4;
    Code[sizeof(Code) - 1] = 0x60;
    Node.Value.Kind = AmlMethod;
    Node.Value.Bytes = Code;
    Node.Value.Size = sizeof(Code);
    CHECK(AmlEvaluate(&Context, &Node, NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 3);
    CHECK(!Context.Depth);
    End = Used;
    Used = 0;
    Limit = End ? End - 1 : 0;
    CHECK(!AmlEvaluate(&Context, &Node, NULL, 0, &Result));
    CHECK(!Context.Depth);
    Limit = sizeof(Storage);
    Node.Value.Bytes = Count;
    Node.Value.Size = sizeof(Count);
    CHECK(AmlEvaluate(&Context, &Node, NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && !Result.Number);
    CHECK(!Context.Depth);
    Node.Value.Bytes = Forever;
    Node.Value.Size = sizeof(Forever);
    CHECK(!AmlEvaluate(&Context, &Node, NULL, 0, &Result));
    CHECK(!Context.Depth && !Context.Budget);
}

static void
TestDelays(void)
{
    static const uint8_t Code[] = {
        20,22,'T','I','M','E',2,0x70,0x5b,0x33,0x60,0x5b,0x21,0x68,0x5b,0x22,0x69,
        0xa4,0x74,0x5b,0x33,0x60,0,
    };
    AML_CONTEXT Context;
    AML_VALUE Args[2] = {{AmlInteger, 0, {100}}, {AmlInteger, 0, {2}}}, Result;
    AML_NODE *Method;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Method = AmlChild(Context.Root, "TIME");
    Context.Timer = Timer;
    Context.Stall = Stall;
    Context.Wait = WaitForTimeout;
    Clock = UINT64_MAX - 900;
    CHECK(AmlEvaluate(&Context, Method, Args, 2, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 21000);
    CHECK(Clock == 20099);
    Args[1].Number = UINT16_MAX;
    Args[0].Number = 0;
    CHECK(AmlEvaluate(&Context, Method, Args, 2, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 655350000);
    Args[0].Number = 101;
    CHECK(!AmlEvaluate(&Context, Method, Args, 2, &Result));
    Args[0].Number = 0;
    Args[1].Number = UINT64_MAX;
    CHECK(!AmlEvaluate(&Context, Method, Args, 2, &Result));
    CHECK(Clock == 655370099 && !Context.Depth);
    Args[1].Number = 1;
    Context.Wait = NULL;
    CHECK(!AmlEvaluate(&Context, Method, Args, 2, &Result));
    CHECK(Clock == 655370099 && !Context.Depth);
}

static void
TestCallLifetime(void)
{
    static const uint8_t Table[] = {
        0x5b,1,'M','T','X','0',0,
        20,12,'G','E','T','0',1,0xa4,0x83,0x88,0x68,0,0,
        20,25,'M','A','N','Y',2,0x70,0x68,0x60,0xa2,9,0x60,'G','E','T','0',0x69,
        0x76,0x60,0xa4,'G','E','T','0',0x69,
        20,27,'S','U','M','0',2,0x70,0x68,0x60,0x70,0,0x61,0xa2,12,0x60,
        0x72,0x61,0x83,0x88,0x69,0,0,0x61,0x76,0x60,0xa4,0x61,
        20,24,'B','U','F','0',1,0x70,0x68,0x60,0xa2,12,0x60,
        0x70,0x11,5,11,0,1,0x41,0x61,0x76,0x60,0xa4,0x61,
        20,16,'S','E','T','0',1,0x70,0x11,4,10,1,0x42,0x83,0x68,0xa4,1,
        20,22,'S','A','V','E',0,0x70,0,0x60,'S','E','T','0',0x71,0x60,
        'G','E','T','0',0x60,0xa4,0x60,
        20,13,'R','E','F','0',0,0x70,10,42,0x60,0xa4,0x71,0x60,
        20,16,'K','E','E','P',0,0x70,'R','E','F','0',0x60,0xa4,0x83,0x60,0xa3,
        20,14,'H','O','L','D',0,0x5b,0x23,'M','T','X','0',0,0,
        20,18,'F','R','E','E',0,'H','O','L','D',0x5b,0x27,'M','T','X','0',0xa4,1
    };
    uint8_t Byte = 51;
    AML_VALUE Args[] = {{AmlInteger, 0, {0x20001}}, {AmlBuffer, 1, {.Bytes = &Byte}}}, Result = {0};
    AML_CONTEXT Context;

    CHECK(Load(&Context, Table, sizeof(Table)));
    Limit = Used + 4096;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "MANY"), Args, 2, &Result));
    CHECK(!Context.Depth && Result.Kind == AmlInteger && Result.Number == Byte);
    Limit = Used + 4096;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "SUM0"), Args, 2, &Result));
    CHECK(!Context.Depth && Result.Kind == AmlInteger && Result.Number == Byte * Args[0].Number);
    Args[0].Number = 4097;
    Limit = Used + 4096;
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "BUF0"), Args, 1, &Result));
    CHECK(!Context.Depth && Result.Kind == AmlBuffer && Result.Size == 256 && Result.Bytes[0] == 0x41 && !Result.Bytes[255]);
    Limit = sizeof(Storage);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "SAVE"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlBuffer && Result.Size == 1 && Result.Bytes[0] == 0x42);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "KEEP"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlInteger && Result.Number == 42);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "FREE"), NULL, 0, &Result));
    CHECK(!Context.Depth && !Context.Locks && Result.Kind == AmlInteger && Result.Number == 1);
}

static void
TestIndexTarget(void)
{
    static const uint8_t Code[] = {
        8,'C','N','T','R',0,
        8,'P','K','G','0',0x12,8,3,10,0xaa,10,0xbb,10,0xcc,
        20,12,'N','E','X','T',0,0xa4,0x75,'C','N','T','R',
        20,22,'I','N','C','0',0,0x75,0x88,'P','K','G','0','N','E','X','T',0,0xa4,'P','K','G','0',
        20,22,'D','E','C','0',0,0x76,0x88,'P','K','G','0','N','E','X','T',0,0xa4,'P','K','G','0'
    };
    AML_CONTEXT Context;
    AML_VALUE Result = {0};
    AML_NODE *Counter;
    unsigned I;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Counter = AmlChild(Context.Root, "CNTR");
    for (I = 0; I < 2; I++)
    {
        AML_NODE *Method = AmlChild(Context.Root, I ? "DEC0" : "INC0");
        CHECK(AmlEvaluate(&Context, Method, NULL, 0, &Result));
        CHECK(Result.Kind == AmlPackage && Result.Size == 3 && Result.Items[0].Number == 0xaa &&
              Result.Items[1].Number == 0xbc && Result.Items[2].Number == 0xcc - I);
        CHECK(Counter && Counter->Value.Number == I + 1);
    }
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "INC0"), NULL, 0, &Result));
    CHECK(!Context.Depth && Counter && Counter->Value.Number == 3);
}

static void
TestLocalStore(void)
{
    static const uint8_t Code[] = {
        20,13,'T','R','C','E',1,0x70,0x75,0x68,0x5b,0x31,0xa4,0x68,
        20,18,'C','O','P','Y',1,0x70,0x68,0x60,0x70,10,9,0x88,0x60,0,0,0xa4,0x60,
        20,19,'S','L','O','T',1,0x70,0x12,2,1,0x60,0x70,0x68,0x88,0x60,0,0,0xa4,0x60
    };
    AML_CONTEXT Context;
    AML_VALUE Arg = {AmlInteger, 0, {7}}, Result = {0};
    AML_VALUE Item = {AmlInteger, 0, {1}};
    uint8_t Bytes[] = {0x30, 0x33};
    AML_NODE *Copy, *Slot;
    size_t Start;

    CHECK(Load(&Context, Code, sizeof(Code)));
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TRCE"), &Arg, 1, &Result) &&
          Result.Kind == AmlInteger && Result.Number == 8);
    Copy = AmlChild(Context.Root, "COPY");
    Arg.Kind = AmlPackage;
    Arg.Size = 1;
    Arg.Items = &Item;
    CHECK(AmlEvaluate(&Context, Copy, &Arg, 1, &Result) && Result.Kind == AmlPackage &&
          Result.Items[0].Number == 9 && Item.Number == 1);
    Arg.Kind = AmlBuffer;
    Arg.Size = sizeof(Bytes);
    Arg.Bytes = Bytes;
    CHECK(AmlEvaluate(&Context, Copy, &Arg, 1, &Result) && Result.Kind == AmlBuffer &&
          Result.Bytes[0] == 9 && Result.Bytes[1] == 0x33 && Bytes[0] == 0x30);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "SLOT"), &Arg, 1, &Result) &&
          Result.Kind == AmlPackage && Result.Size == 1 && Result.Items[0].Kind == AmlBuffer &&
          Result.Items[0].Bytes != Bytes && !memcmp(Result.Items[0].Bytes, Bytes, sizeof(Bytes)));
    Item = Arg;
    Arg.Kind = AmlPackage;
    Arg.Size = 1;
    Arg.Items = &Item;
    Slot = AmlChild(Context.Root, "SLOT");
    Start = Used;
    CHECK(AmlEvaluate(&Context, Slot, &Arg, 1, &Result) &&
          Result.Kind == AmlPackage && Result.Items[0].Kind == AmlPackage &&
          Result.Items[0].Items != &Item && Result.Items[0].Items[0].Kind == AmlBuffer &&
          Result.Items[0].Items[0].Bytes != Bytes && Result.Items[0].Items[0].Bytes[1] == 0x33);
    CHECK(!Context.Depth);
    Limit = Used - 8;
    Used = Start;
    CHECK(!AmlEvaluate(&Context, Slot, &Arg, 1, &Result));
    CHECK(!Context.Depth && Context.Fault && Item.Bytes == Bytes && Bytes[0] == 0x30);
    Limit = sizeof(Storage);
    CHECK(AmlEvaluate(&Context, Slot, &Arg, 1, &Result) && !Context.Fault);
}

static void
TestBcd(void)
{
    static const uint8_t Code[] = {
        20,11,'P','A','C','K',1,0xa4,0x5b,0x29,0x68,0,
        20,12,'R','E','A','D',1,0x5b,0x28,0x68,0x60,0xa4,0x60
    };
    AML_CONTEXT Context;
    AML_NODE *Pack, *Read;
    AML_VALUE Arg = {AmlInteger, 0, {0}}, Result = {0};

    CHECK(Load(&Context, Code, sizeof(Code)));
    Pack = AmlChild(Context.Root, "PACK");
    Read = AmlChild(Context.Root, "READ");
    CHECK(AmlEvaluate(&Context, Pack, &Arg, 1, &Result) && Result.Number == 0);
    Arg.Number = UINT64_C(9999999999999999);
    CHECK(AmlEvaluate(&Context, Pack, &Arg, 1, &Result) && Result.Number == UINT64_C(0x9999999999999999));
    ++Arg.Number;
    CHECK(!AmlEvaluate(&Context, Pack, &Arg, 1, &Result) && !Context.Depth);
    Arg.Number = 0x1a;
    CHECK(!AmlEvaluate(&Context, Read, &Arg, 1, &Result) && !Context.Depth);
    Arg.Number = UINT64_C(0x9999999999999999);
    CHECK(AmlEvaluate(&Context, Read, &Arg, 1, &Result) && Result.Number == UINT64_C(9999999999999999));
    CHECK(!Context.Fault);
}

static void
TestConversions(void)
{
    static const uint8_t Code[] = {
        20,10,'I','N','T','0',1,0xa4,0x99,0x68,0,
        20,10,'D','E','C','0',1,0xa4,0x97,0x68,0,
        20,10,'H','E','X','0',1,0xa4,0x98,0x68,0,
        20,11,'L','E','F','T',1,0x81,0x68,0x60,0xa4,0x60,
        20,10,'R','G','H','T',1,0xa4,0x82,0x68,0
    };
    uint8_t Bytes[] = {1, 10, 0, 255, 4, 5, 6, 7, 8};
    uint8_t Hex[] = "0X0000fEdC";
    uint8_t Decimal[] = "18446744073709551615";
    AML_CONTEXT Context;
    AML_VALUE Arg = {AmlInteger, 0, {0}}, Result = {0};
    AML_NODE *Int, *Dec, *Fmt, *Left, *Right;
    unsigned I;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Int = AmlChild(Context.Root, "INT0");
    Dec = AmlChild(Context.Root, "DEC0");
    Fmt = AmlChild(Context.Root, "HEX0");
    Left = AmlChild(Context.Root, "LEFT");
    Right = AmlChild(Context.Root, "RGHT");
    CHECK(AmlEvaluate(&Context, Left, &Arg, 1, &Result) && Result.Number == 0);
    CHECK(AmlEvaluate(&Context, Right, &Arg, 1, &Result) && Result.Number == 0);
    for (I = 0; I < 64; ++I)
    {
        Arg.Number = (UINT64_C(1) << I) | 1;
        CHECK(AmlEvaluate(&Context, Left, &Arg, 1, &Result) && Result.Number == I + 1);
        Arg.Number = UINT64_MAX << I;
        CHECK(AmlEvaluate(&Context, Right, &Arg, 1, &Result) && Result.Number == I + 1);
    }
    Arg.Number = UINT64_MAX;
    CHECK(AmlEvaluate(&Context, Int, &Arg, 1, &Result) && Result.Number == UINT64_MAX);
    CHECK(AmlEvaluate(&Context, Dec, &Arg, 1, &Result) && Result.Kind == AmlString &&
          Result.Size == sizeof(Decimal) && !memcmp(Result.Bytes, Decimal, sizeof(Decimal)));
    Arg.Number = 27;
    CHECK(AmlEvaluate(&Context, Fmt, &Arg, 1, &Result) && Result.Kind == AmlString &&
          Result.Size == 5 && !memcmp(Result.Bytes, "0x1B", 5));
    Arg.Kind = AmlString;
    Arg.Bytes = Decimal;
    Arg.Size = sizeof(Decimal);
    CHECK(AmlEvaluate(&Context, Int, &Arg, 1, &Result) && Result.Number == UINT64_MAX);
    Arg.Bytes = Hex;
    Arg.Size = sizeof(Hex);
    CHECK(AmlEvaluate(&Context, Int, &Arg, 1, &Result) && Result.Number == 0xfedc);
    Arg.Kind = AmlBuffer;
    Arg.Bytes = Bytes;
    Arg.Size = sizeof(Bytes);
    CHECK(AmlEvaluate(&Context, Int, &Arg, 1, &Result) && Result.Number == UINT64_C(0x07060504ff000a01));
    Arg.Size = 4;
    CHECK(AmlEvaluate(&Context, Dec, &Arg, 1, &Result) && Result.Kind == AmlString &&
          Result.Size == 11 && !memcmp(Result.Bytes, "1,10,0,255", 11));
    CHECK(AmlEvaluate(&Context, Fmt, &Arg, 1, &Result) && Result.Kind == AmlString &&
          Result.Size == 20 && !memcmp(Result.Bytes, "0x01,0x0A,0x00,0xFF", 20));
    Arg.Size = 0;
    CHECK(AmlEvaluate(&Context, Dec, &Arg, 1, &Result) && Result.Kind == AmlString &&
          Result.Size == 1 && !Result.Bytes[0]);
    CHECK(AmlEvaluate(&Context, Int, &Arg, 1, &Result) && Result.Kind == AmlInteger && !Result.Number && !Context.Depth);
}

static void
TestStringLengths(AML_CONTEXT *Context, AML_NODE *Method)
{
    static const uint64_t Cases[] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, UINT32_MAX, UINT64_C(0x100000000), UINT64_C(0x100000001), UINT64_MAX
    };
    uint8_t Bytes[8], Original[8] = {0};
    AML_VALUE Args[] = {{AmlBuffer, 0, {.Bytes = Bytes}}, {AmlInteger, 0, {0}}}, Value;
    unsigned Length, Mask, First, I, Count, Runs = 0;
    size_t Start = Used;
    int Success;

    for (Length = 0; Length <= sizeof(Bytes); ++Length)
    {
        Args[0].Size = Length;
        for (Mask = 0; Mask < (1u << Length); ++Mask)
        {
            First = Length;
            for (I = 0; I < Length; ++I)
            {
                Original[I] = (Mask & (1u << I)) ? 0 : (uint8_t)('a' + I);
                if (!Original[I] && First > I)
                    First = I;
            }
            for (I = 0; I < sizeof(Cases) / sizeof(Cases[0]); ++I)
            {
                memcpy(Bytes, Original, Length);
                Args[1].Number = Cases[I];
                Count = Cases[I] < First ? (unsigned)Cases[I] : First;
                Success = AmlEvaluate(Context, Method, Args, 2, &Value);
                if (!Success || Context->Depth || Context->Fault || memcmp(Bytes, Original, Length) != 0 ||
                    Value.Kind != AmlString || Value.Size != Count + 1 || !Value.Bytes ||
                    Value.Bytes[Count] || memcmp(Value.Bytes, Original, Count) != 0)
                {
                    fprintf(stderr, "ToString size %u, NUL mask %x, length %llu\n",
                            Length, Mask, (unsigned long long)Cases[I]);
                    CHECK(0);
                    Used = Start;
                    return;
                }
                Used = Start;
                ++Runs;
            }
        }
    }
    CHECK(Runs == ((1u << (sizeof(Bytes) + 1)) - 1) * (sizeof(Cases) / sizeof(Cases[0])));
    printf("AML ToString: %u combinations passed\n", Runs);
}

static void
TestBufferConversions(void)
{
    static const uint8_t Code[] = {
        20,10,'B','U','F','0',1,0xa4,0x96,0x68,0,
        20,11,'S','T','R','0',2,0xa4,0x9c,0x68,0x69,0,
        20,9,'S','I','Z','E',1,0xa4,0x87,0x68,
        20,9,'T','Y','P','E',1,0xa4,0x8e,0x68,
        20,12,'M','T','H','D',0,0xa4,0x8e,'B','U','F','0',
        20,10,'D','B','U','G',0,0xa4,0x8e,0x5b,0x31,
        20,16,'D','E','S','T',2,0x70,1,0x60,0x9c,0x68,0x69,0x60,0xa4,0x8e,0x60,
        20,15,'V','O','I','D',2,0x70,1,0x60,0x9c,0x68,0x69,0x60,0xa4,0x60,
        20,15,'C','O','P','Y',2,0x70,0x9c,0x68,0x69,0,0x60,0xa4,0x8e,0x60
    };
    static const uint8_t Little[] = {1,2,3,4,5,6,7,8};
    uint8_t Bytes[] = {'A',0,'B'}, Text[] = "text";
    AML_VALUE Args[2] = {{AmlInteger, 0, {UINT64_C(0x0807060504030201)}}, {AmlInteger, 0, {UINT64_MAX}}};
    AML_VALUE Value = {0};
    AML_CONTEXT Context;
    AML_NODE *Buffer, *String, *Size, *Type;
    size_t Start;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Buffer = AmlChild(Context.Root, "BUF0");
    String = AmlChild(Context.Root, "STR0");
    Size = AmlChild(Context.Root, "SIZE");
    Type = AmlChild(Context.Root, "TYPE");
    TestStringLengths(&Context, String);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "MTHD"), NULL, 0, &Value) && Value.Number == 8);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "DBUG"), NULL, 0, &Value) && Value.Number == 16);
    CHECK(AmlEvaluate(&Context, Type, Args, 1, &Value) && Value.Number == 1);
    CHECK(AmlEvaluate(&Context, Size, Args, 1, &Value) && Value.Number == 8);
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Kind == AmlString &&
          Value.Size == sizeof(Little) + 1 && !memcmp(Value.Bytes, Little, sizeof(Little)));
    CHECK(AmlEvaluate(&Context, Buffer, Args, 1, &Value) && Value.Kind == AmlBuffer &&
          Value.Size == sizeof(Little) && !memcmp(Value.Bytes, Little, sizeof(Little)));
    Args[0] = (AML_VALUE){AmlString, sizeof(Text), {.Bytes = Text}};
    CHECK(AmlEvaluate(&Context, Type, Args, 1, &Value) && Value.Number == 2);
    CHECK(AmlEvaluate(&Context, Buffer, Args, 1, &Value) && Value.Kind == AmlBuffer &&
          Value.Size == sizeof(Text) && Value.Bytes != Text && !memcmp(Value.Bytes, Text, sizeof(Text)));
    Args[0].Bytes = Text + sizeof(Text) - 1;
    Args[0].Size = 1;
    CHECK(AmlEvaluate(&Context, Buffer, Args, 1, &Value) && Value.Size == 1 && !Value.Bytes[0]);
    Args[0] = (AML_VALUE){AmlPackage, 0, {0}};
    CHECK(AmlEvaluate(&Context, Type, Args, 1, &Value) && Value.Number == 4);
    CHECK(!AmlEvaluate(&Context, Buffer, Args, 1, &Value) && !Context.Depth);
    Args[0] = (AML_VALUE){AmlBuffer, sizeof(Bytes), {.Bytes = Bytes}};
    CHECK(AmlEvaluate(&Context, Type, Args, 1, &Value) && Value.Number == 3);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "DEST"), Args, 2, &Value) && Value.Number == 2);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "VOID"), Args, 2, &Value) && Value.Kind == AmlString &&
          Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "COPY"), Args, 2, &Value) && Value.Number == 2);
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Kind == AmlString &&
          Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[1].Number = 0;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Size == 1 && !Value.Bytes[0]);
    Args[1].Number = UINT64_C(0x100000001);
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[1].Number = sizeof(Bytes) + 1;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[1].Number = sizeof(Bytes);
    Bytes[1] = 'C';
    Start = Used;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Kind == AmlString &&
          Value.Size == 4 && !memcmp(Value.Bytes, "ACB", 4));
    Limit = Used - 8;
    Used = Start;
    CHECK(!AmlEvaluate(&Context, String, Args, 2, &Value) && Context.Fault && !Context.Depth);
    Limit = sizeof(Storage);
    CHECK(!memcmp(Bytes, "ACB", 3));
    Args[1].Number = UINT64_MAX;
    Args[0].Size = 1;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[0].Size = 0;
    Args[0].Bytes = NULL;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && !Context.Fault && !Context.Depth &&
          Value.Kind == AmlString && Value.Size == 1 && !Value.Bytes[0]);
    CHECK(AmlEvaluate(&Context, Buffer, Args, 1, &Value) && Value.Kind == AmlBuffer && !Value.Size);
}

static void
TestSequences(void)
{
    static const uint8_t Code[] = {
        20,10,'L','E','S','S',2,0xa4,0x95,0x68,0x69,
        20,10,'M','O','R','E',2,0xa4,0x94,0x68,0x69,
        20,13,'P','A','R','T',3,0x9e,0x68,0x69,0x6a,0x60,0xa4,0x60
    };
    uint8_t A[] = {'A',0,0x80}, B[] = {'A',0,0x7f,0xff}, Text[] = "ABC", Prefix[] = "AB";
    AML_VALUE Args[3] = {{AmlBuffer, sizeof(A), {.Bytes = A}}, {AmlBuffer, sizeof(B), {.Bytes = B}},
                         {AmlInteger, 0, {UINT64_MAX}}}, Result = {0};
    AML_CONTEXT Context;
    AML_NODE *Less, *More, *Part;

    CHECK(Load(&Context, Code, sizeof(Code)));
    Less = AmlChild(Context.Root, "LESS");
    More = AmlChild(Context.Root, "MORE");
    Part = AmlChild(Context.Root, "PART");
    CHECK(AmlEvaluate(&Context, More, Args, 2, &Result) && Result.Number == UINT64_MAX);
    CHECK(AmlEvaluate(&Context, Less, Args, 2, &Result) && Result.Number == 0);
    Args[1] = (AML_VALUE){AmlInteger, 0, {1}};
    CHECK(AmlEvaluate(&Context, Part, Args, 3, &Result) && Result.Kind == AmlBuffer &&
          Result.Size == 2 && Result.Bytes[0] == 0 && Result.Bytes[1] == 0x80);
    Args[1].Number = sizeof(A);
    CHECK(AmlEvaluate(&Context, Part, Args, 3, &Result) && Result.Kind == AmlBuffer && !Result.Size);
    Args[0] = (AML_VALUE){AmlString, sizeof(Prefix), {.Bytes = Prefix}};
    Args[1] = (AML_VALUE){AmlString, sizeof(Text), {.Bytes = Text}};
    CHECK(AmlEvaluate(&Context, Less, Args, 2, &Result) && Result.Number == UINT64_MAX);
    Args[0] = Args[1];
    CHECK(AmlEvaluate(&Context, More, Args, 2, &Result) && Result.Number == 0);
    Args[1] = (AML_VALUE){AmlInteger, 0, {1}};
    CHECK(AmlEvaluate(&Context, Part, Args, 3, &Result) && Result.Kind == AmlString &&
          Result.Size == 3 && !memcmp(Result.Bytes, "BC", 3));
    Args[1].Number = UINT64_MAX;
    CHECK(AmlEvaluate(&Context, Part, Args, 3, &Result) && Result.Kind == AmlString &&
          Result.Size == 1 && !Result.Bytes[0]);
    CHECK(!Context.Depth);
}

static void
TestPciObjects(AML_CONTEXT *Context, AML_NODE *Root, unsigned *Evaluations)
{
    static const char *Names[] = {"_HID", "_UID", "_BBN", "_SEG", "_PRT"};
    size_t I;

    if (!Root)
        return;
    CHECK(Root->Value.Kind == AmlDevice);
    for (I = 0; I < sizeof(Names) / sizeof(Names[0]); ++I)
    {
        AML_NODE *Node = AmlChild(Root, Names[I]);
        AML_VALUE Result = {0};
        unsigned Before = Failures;

        if (!Node)
            continue;
        ++*Evaluations;
        CHECK(AmlEvaluate(Context, Node, NULL, 0, &Result));
        CHECK(!Context->Depth);
        CHECK(!Context->Locks);
        if (!strcmp(Names[I], "_PRT"))
            CHECK(Result.Kind == AmlPackage);
        else if (!strcmp(Names[I], "_HID") || !strcmp(Names[I], "_UID"))
            CHECK(Result.Kind == AmlInteger || Result.Kind == AmlString);
        else
            CHECK(Result.Kind == AmlInteger);
        if (Before != Failures)
            fprintf(stderr, "Failed to evaluate PCI0.%s\n", Names[I]);
    }
}

static int
SimulateMemory(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    static struct
    {
        uint64_t Address;
        uint8_t Space, Occupied, Data[4096];
    } Pages[64];
    unsigned I, Index;
    uint64_t Address, Page;

    if (!Width || Width > 8 || Offset > Node->Value.Size || Width > Node->Value.Size - Offset)
        return 0;
    if (!Write)
        *Data = 0;
    for (I = 0; I < Width; ++I)
    {
        Address = Node->Address + Offset + I;
        Page = Address & ~UINT64_C(4095);
        for (Index = 0; Index < sizeof(Pages) / sizeof(*Pages); ++Index)
        {
            if (!Pages[Index].Occupied)
            {
                Pages[Index].Address = Page;
                Pages[Index].Space = Node->Space;
                Pages[Index].Occupied = 1;
            }
            if (Pages[Index].Address == Page && Pages[Index].Space == Node->Space)
                break;
        }
        if (Index == sizeof(Pages) / sizeof(*Pages))
            return 0;
        if (Write)
            Pages[Index].Data[Address - Page] = (uint8_t)(*Data >> (8 * I));
        else
            *Data |= (uint64_t)Pages[Index].Data[Address - Page] << (8 * I);
    }
    return 1;
}

static int
SimulateRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    if (!Width || Width > 8 || Offset > Node->Value.Size || Width > Node->Value.Size - Offset)
        return 0;
    if (Node->Space == 2)
        return AccessConfig(Node, Offset, Width, Write, Data);
    if (Node->Space == 1 && AmlPortBlocked(Node->Address + Offset))
    {
        if (!Write)
            *Data = 0;
        return 1;
    }
    return SimulateMemory(Node, Offset, Width, Write, Data);
}

static int
ReadSimulatedMemory(uint64_t Address, uint8_t *Data, uint32_t Size)
{
    AML_NODE Region = {.Value = {.Kind = AmlRegion, .Size = Size}, .Address = Address};
    uint64_t Value;
    uint32_t I;

    for (I = 0; I < Size; ++I)
    {
        if (!SimulateRegion(&Region, I, 1, 0, &Value))
            return 0;
        Data[I] = (uint8_t)Value;
    }
    return 1;
}

static void
PrintDebug(AML_CONTEXT *Context, const AML_VALUE *Value)
{
    uint32_t I;

    (void)Context;
    fprintf(stderr, "Debug: ");
    if (Value->Kind == AmlInteger)
        fprintf(stderr, "%llx\n", (unsigned long long)Value->Number);
    else if (Value->Kind == AmlString)
        fprintf(stderr, "%s\n", (const char *)Value->Bytes);
    else if (Value->Kind == AmlBuffer)
    {
        for (I = 0; I < Value->Size && I < 32; ++I)
            fprintf(stderr, "%02x ", Value->Bytes[I]);
        fprintf(stderr, "(%u bytes)\n", Value->Size);
    }
    else
        fprintf(stderr, "object kind %u\n", (unsigned)Value->Kind);
}

/* Operands: T term, S target or object, N new name, B W D Q constants, Z string, P package length */
static const char *
OperandFormat(unsigned Op)
{
    static const struct { uint16_t First, Last; const char *Format; } Formats[] = {
        {0x00,0x01,""}, {0x06,0x06,"NN"}, {0x08,0x08,"NT"}, {0x0a,0x0a,"B"}, {0x0b,0x0b,"W"}, {0x0c,0x0c,"D"},
        {0x0d,0x0d,"Z"}, {0x0e,0x0e,"Q"}, {0x10,0x14,"P"}, {0x15,0x15,"NBB"}, {0x60,0x6e,""}, {0x70,0x70,"TS"},
        {0x71,0x71,"S"}, {0x72,0x74,"TTS"}, {0x75,0x76,"S"}, {0x77,0x77,"TTS"}, {0x78,0x78,"TTSS"}, {0x79,0x7f,"TTS"},
        {0x80,0x82,"TS"}, {0x83,0x83,"T"}, {0x84,0x85,"TTS"}, {0x86,0x86,"ST"}, {0x87,0x87,"S"}, {0x88,0x88,"TTS"},
        {0x89,0x89,"TBTBTT"}, {0x8a,0x8d,"TTN"}, {0x8e,0x8e,"S"}, {0x8f,0x8f,"TTN"}, {0x90,0x91,"TT"}, {0x92,0x92,"T"},
        {0x93,0x95,"TT"}, {0x96,0x99,"TS"}, {0x9c,0x9c,"TTS"}, {0x9d,0x9d,"TS"}, {0x9e,0x9e,"TTTS"}, {0x9f,0x9f,""},
        {0xa0,0xa2,"P"}, {0xa3,0xa3,""}, {0xa4,0xa4,"T"}, {0xa5,0xa5,""}, {0xcc,0xcc,""}, {0xff,0xff,""},
        {0x5b01,0x5b01,"NB"}, {0x5b02,0x5b02,"N"}, {0x5b12,0x5b12,"SS"}, {0x5b13,0x5b13,"TTTN"}, {0x5b1f,0x5b1f,"TTTTTT"},
        {0x5b20,0x5b20,"SS"}, {0x5b21,0x5b22,"T"}, {0x5b23,0x5b23,"SW"}, {0x5b24,0x5b24,"S"}, {0x5b25,0x5b25,"ST"},
        {0x5b26,0x5b27,"S"}, {0x5b28,0x5b29,"TS"}, {0x5b2a,0x5b2a,"S"}, {0x5b30,0x5b31,""}, {0x5b32,0x5b32,"BDT"},
        {0x5b33,0x5b33,""}, {0x5b80,0x5b80,"NBTT"}, {0x5b81,0x5b87,"P"}, {0x5b88,0x5b88,"NTTT"}
    };
    unsigned I;
    for (I = 0; I < sizeof(Formats) / sizeof(Formats[0]); ++I)
        if (Op >= Formats[I].First && Op <= Formats[I].Last)
            return Formats[I].Format;
    return NULL;
}

static int
SkipTerm(AML_FRAME *Frame, AML_STREAM *Stream, int Object)
{
    const char *Format;
    AML_STREAM Body;
    AML_PATH Path;
    AML_NODE *Node;
    unsigned Op, Count;

    if (Stream->At == Stream->End)
        return 0;
    Op = *Stream->At;
    if (AmlLead(Op) || Op == 0x5c || Op == '^' || Op == 0x2e || Op == 0x2f)
    {
        if (!AmlParsePath(Frame, Stream, &Path, 0))
            return 0;
        Node = Path.Count ? AmlLookup(Frame->Context, &Path) : NULL;
        Count = !Object && Node && Node->Value.Kind == AmlMethod ? Node->Flags & 7 : 0;
        while (Count--)
            if (!SkipTerm(Frame, Stream, 0))
                return 0;
        return 1;
    }
    ++Stream->At;
    if (Op == 0x5b)
    {
        if (Stream->At == Stream->End)
            return 0;
        Op = 0x5b00 | *Stream->At++;
    }
    Format = OperandFormat(Op);
    if (!Format)
        return 0;
    for (; *Format; ++Format)
    {
        Count = *Format == 'B' ? 1 : *Format == 'W' ? 2 : *Format == 'D' ? 4 : *Format == 'Q' ? 8 : 0;
        if (Count > (size_t)(Stream->End - Stream->At))
            return 0;
        Stream->At += Count;
        if (*Format == 'Z')
        {
            const uint8_t *End = memchr(Stream->At, 0, Stream->End - Stream->At);
            if (!End)
                return 0;
            Stream->At = End + 1;
        }
        else if ((*Format == 'P' && !AmlBody(Stream, &Body)) || (*Format == 'N' && !AmlParsePath(Frame, Stream, &Path, 1)) ||
                 ((*Format == 'T' || *Format == 'S') && !SkipTerm(Frame, Stream, *Format == 'S')))
            return 0;
    }
    return 1;
}

static uint8_t Definition[1048576];

/* acpiexec hands every run-time error to the table's _ERR method and goes on when the method maps it to AE_OK. */
static const uint8_t *
Override(AML_FRAME *Frame, const uint8_t *Start, const uint8_t *End)
{
    static const struct { AML_ERROR Error; unsigned Code; const char *Name; } Names[] = {
        {AmlNoError, 0x3001, "AE_AML_ERROR"}, {AmlInvalidArgType, 0x3003, "AE_AML_OPERAND_TYPE"},
        {AmlInvalidObjectType, 0x3003, "AE_AML_OPERAND_TYPE"}, {AmlInvalidTargetType, 0x3003, "AE_AML_OPERAND_TYPE"},
        {AmlMissing, 0x0005, "AE_NOT_FOUND"}, {AmlInvalidMutexLevel, 0x3015, "AE_AML_MUTEX_ORDER"},
        {AmlMutexNotOwned, 0x3016, "AE_AML_MUTEX_NOT_ACQUIRED"}, {AmlBadSignature, 0x2001, "AE_BAD_SIGNATURE"},
        {AmlBadPath, 0x1003, "AE_BAD_PATHNAME"}
    };
    AML_CONTEXT *Context = Frame->Context;
    AML_NODE *Handler = AmlChild(Context->Root, "_ERR");
    AML_STREAM Stream = {Start, End};
    AML_VALUE Args[3], Result;
    AML_ERROR Error = Context->Error;
    unsigned I;

    if (!Handler || Frame->Module || Error == AmlNoMemory || Error == AmlCancelled || !Context->Budget)
        return NULL;
    Context->Error = AmlNoError;
    if (!SkipTerm(Frame, &Stream, 0))
    {
        Context->Error = Error;
        return NULL;
    }
    for (I = sizeof(Names) / sizeof(Names[0]) - 1; I && Names[I].Error != Error; --I)
        ;
    if (Context->Debug)
        fprintf(stderr, "Exception: %s (error %u) at AML offset %td\n", Names[I].Name, (unsigned)Error, Start - Definition);
    Args[0] = AmlInt(Names[I].Code);
    Args[1] = (AML_VALUE){AmlString, (uint32_t)strlen(Names[I].Name) + 1, {.Bytes = (uint8_t *)Names[I].Name}};
    Args[2] = AmlInt(*Start);
    Context->Fault = NULL;
    if (!AmlCall(Context, Handler, Args, 3, &Result) || Result.Kind != AmlInteger || Result.Number)
        return NULL;
    ASSERT(Context->Error == AmlNoError);
    return Stream.At;
}

static struct
{
    const uint8_t *Data;
    size_t Size;
} Firmware[16];
static unsigned FirmwareCount;
static uint32_t Facs[16];

static const uint8_t *
FindFirmware(unsigned Index, size_t *Size)
{
    if (Index >= FirmwareCount)
        return NULL;
    *Size = Firmware[Index].Size;
    return Firmware[Index].Data;
}

static int
WriteFirmware(const uint8_t *Address, uint64_t Value, unsigned Width)
{
    unsigned I;
    for (I = 0; I < Width; ++I)
        ((uint8_t *)Address)[I] = (uint8_t)(Value >> (8 * I));
    return 1;
}

static const uint8_t *
ReplaceFirmware(const uint8_t *Header, size_t *Size)
{
    static uint8_t Table[52] = {
        'S','S','D','T',52,0,0,0,2,0,'L','B','R','N','T',0,'R','E','P','L','A','C','E','D',1,0,0,0,'L','B','R','N',1,0,0,0,
        8,'V','A','L','_',13,'T','e','s','t','R','u','n','n','e','r'
    };
    static uint8_t Image[53];
    uint8_t Sum = 0;
    size_t I;

    if (!memcmp(Header + 16, "DENYTABL", 8))
        return NULL;
    if (memcmp(Header + 16, "OVERTABL", 8))
        return Header;
    memcpy(Image, Table, sizeof(Table));
    Image[4] = sizeof(Image);
    for (I = 0; I < sizeof(Image); ++I)
        Sum += Image[I];
    Image[9] = (uint8_t)-Sum;
    *Size = sizeof(Image);
    return Image;
}

static AML_WAIT_RESULT
FirmwareLock(AML_CONTEXT *Context, int Acquire, unsigned Timeout)
{
    (void)Context;
    (void)Timeout;
    if (!Acquire)
        Facs[4] &= ~3u;
    else if (Facs[4] & 2)
        return AmlWaitTimedOut;
    else
        Facs[4] |= 2;
    return AmlWaitGranted;
}

static int
SimulatePins(AML_NODE *Controller, const uint8_t *Data, unsigned Size, unsigned Index, unsigned Count, int Write, uint64_t *Bits)
{
    static uint8_t Pins[256];
    unsigned I, Table = Data[14] | (Data[15] << 8);

    (void)Controller;
    CHECK(Table + 2 * (Index + Count) <= Size);
    if (!Write)
        *Bits = 0;
    for (I = 0; I < Count; ++I)
    {
        uint8_t Pin = Data[Table + 2 * (Index + I)];
        if (Write)
            Pins[Pin] = (*Bits >> I) & 1;
        else
            *Bits |= (uint64_t)Pins[Pin] << I;
    }
    return 1;
}

/* acpiexec answers a PCC command by writing the offset of every byte into the channel. */
static int
AccessSuiteRegion(AML_NODE *Region, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    uint64_t I, Byte;

    if (!SimulateMemory(Region, Offset, Width, Write, Value))
        return 0;
    if (Region->Space == 10 && Write && Offset < 16 && Offset + Width == 16)
        for (I = 0; I < Region->Value.Size; ++I)
        {
            Byte = I;
            CHECK(SimulateMemory(Region, I, 1, 1, &Byte));
        }
    return 1;
}

static int
SpaceAvailable(const AML_NODE *Region, unsigned Space)
{
    (void)Region;
    return Space == 2 || Space == 3;
}

static void
RegisterSpaces(AML_CONTEXT *Context)
{
    AML_NODE *Node = Context->Root;
    unsigned Space;

    while (Node)
    {
        if (AmlChild(Node, "_REG"))
            for (Space = 2; Space <= UINT8_MAX; ++Space)
                CHECK(AmlRegisterSpace(Context, Node, Space, 1));
        if (Node->Child)
        {
            Node = Node->Child;
            continue;
        }
        while (Node && !Node->Next)
            Node = Node->Parent;
        if (Node)
            Node = Node->Next;
    }
}

static int
EverySpaceAvailable(const AML_NODE *Region, unsigned Space)
{
    (void)Region;
    (void)Space;
    return 1;
}

/* The answers of the SMBus and IPMI devices that acpiexec emulates */
static int
Transfer(AML_CONTEXT *Context, AML_NODE *Field, int Write, uint8_t *Buffer, unsigned Size)
{
    unsigned I, Length = 0, Smbus = Field->Value.Object->Space;

    (void)Context;
    switch (Field->Attribute)
    {
        case 0x04: case 0x06: Length = Write && Smbus != 4 ? 0 : 1; break;
        case 0x08: Length = Write && Smbus != 4 ? 0 : 2; break;
        case 0x0a: Length = Write && Smbus != 4 ? 0 : 32; break;
        case 0x0c: Length = 2; break;
        case 0x0d: Length = 32; break;
    }
    if (Field->Value.Object->Space == 7)
        Length = 4;
    CHECK(Size >= Length + 2);
    Buffer[0] = 0;
    Buffer[1] = (uint8_t)Length;
    for (I = 0; I < Length; ++I)
        Buffer[I + 2] = (uint8_t)(0xa0 + I);
    return 1;
}

static void
RegisterTestDevices(AML_CONTEXT *Context)
{
    static const char *Ids[] = {"_HID", "_CID"};
    AML_VALUE Args[2] = {{AmlInteger, 0, {3}}, {AmlInteger, 0, {1}}}, Value;
    AML_NODE *Node = Context->Root, *Child, *Method;
    unsigned I, J, Count;

    DeviceCount = 0;
    AddFunction(0xcafe, 0x10, 0, 0, 0xa0000000, PCI_DEVICE_TYPE, 0);
    AddFunction(0xcafe, 0x10, 2, 0, 0xa0000002, PCI_DEVICE_TYPE, 0);
    AddFunction(0xcafe, 0x10, 3, 0, 0xa0000003, PCI_DEVICE_TYPE, 0);
    AddFunction(0xcafe, 0x10, 0x18, 0, 0xa0000018, PCI_BRIDGE_TYPE, 0);
    AddFunction(0xcafe, 0x10, 0x19, 0, 0xa0000019, PCI_BRIDGE_TYPE, 0x1b);
    AddFunction(0xcafe, 0x10, 0x1c, 0, 0xa000001c, PCI_BRIDGE_TYPE, 0x15);
    AddFunction(0xcafe, 0x10, 0x1d, 0, 0xa000001d, PCI_BRIDGE_TYPE, 0);
    AddFunction(0xcafe, 0x10, 0x1f, 0, 0xa000001f, PCI_CARDBUS_BRIDGE_TYPE, 0x19);
    AddFunction(0xcafe, 0x15, 0, 0, 0xa0001500, PCI_DEVICE_TYPE, 0);
    AddFunction(0xcafe, 0x15, 1, 0, 0xa0001501, PCI_BRIDGE_TYPE, 0x16);
    AddFunction(0xcafe, 0x16, 2, 3, 0xa0001623, PCI_DEVICE_TYPE, 0);
    AddFunction(0xcafe, 0x19, 0, 0, 0xa0001900, PCI_DEVICE_TYPE, 0);
    AddFunction(0xcafe, 0x1a, 0, 0, 0xa0001a00, PCI_DEVICE_TYPE, 0);
    while (Node)
    {
        Method = AmlChild(Node, "_REG");
        if (Method)
        {
            CHECK(AmlRegisterSpace(Context, Node, 2, 1));
            CHECK(AmlRegisterSpace(Context, Node, 3, 1));
            for (Child = Node->Child; Child; Child = Child->Next)
            {
                if (Child->Value.Kind == AmlRegion && Child->Space == 3)
                    break;
            }
            for (I = 0; !Child && I < 2; ++I)
            {
                AML_NODE *Id = AmlChild(Node, Ids[I]);
                if (!Id || !AmlEvaluate(Context, Id, NULL, 0, &Value))
                    continue;
                Count = Value.Kind == AmlPackage ? Value.Size : 1;
                for (J = 0; J < Count; ++J)
                {
                    AML_VALUE *Item = Value.Kind == AmlPackage ? &Value.Items[J] : &Value;
                    if ((Item->Kind == AmlInteger && Item->Number == 0x090cd041) ||
                        (Item->Kind == AmlString && Item->Size == 8 && !memcmp(Item->Bytes, "PNP0C09", 8)))
                    {
                        CHECK(AmlEvaluate(Context, Method, Args, 2, &Value));
                        Child = Id;
                        break;
                    }
                }
            }
        }
        if (Node->Child)
        {
            Node = Node->Child;
            continue;
        }
        while (Node && !Node->Next)
            Node = Node->Parent;
        if (Node)
            Node = Node->Next;
    }
}

static size_t
ReadFirmware(const char *FileName, uint8_t *Data, size_t Capacity, int AllowSsdt)
{
    FILE *File = fopen(FileName, "rb");
    size_t Size;
    int SignatureValid;

    CHECK(File != NULL);
    if (!File)
        return 0;
    Size = fread(Data, 1, Capacity, File);
    if (ferror(File) || (Size == Capacity && (fgetc(File) != EOF || ferror(File))))
    {
        fclose(File);
        CHECK(0);
        return 0;
    }
    fclose(File);
    CHECK(Size > 36);
    if (Size <= 36)
        return 0;
    SignatureValid = !memcmp(Data, "DSDT", 4) || (AllowSsdt && !memcmp(Data, "SSDT", 4)) ||
                     (AllowSsdt == 2 && !memcmp(Data, "OEM", 3));
    CHECK(SignatureValid);
    if (!SignatureValid)
        return 0;
    if (AllowSsdt)
    {
        uint32_t Length = Data[4] | (uint32_t)Data[5] << 8 | (uint32_t)Data[6] << 16 | (uint32_t)Data[7] << 24;
        uint8_t Sum = 0;
        size_t I;
        for (I = 0; I < Size; ++I)
            Sum += Data[I];
        CHECK(Length == Size);
        CHECK(Sum == 0);
        if (Length != Size || Sum)
            return 0;
    }
    return Size;
}

static const char *
Signature(const char *FileName)
{
    static char Text[4];
    FILE *File = fopen(FileName, "rb");

    memset(Text, 0, sizeof(Text));
    if (File)
    {
        CHECK(fread(Text, 1, sizeof(Text), File) == sizeof(Text));
        fclose(File);
    }
    return Text;
}

static void
TestFirmware(char **Files, int Count, const char *Method, unsigned *Evaluations, char **Expected)
{
    uint8_t *const Data = Definition;
    AML_CONTEXT Context;
    AML_TABLES Tables = {.Allocate = malloc, .Free = free, .Read = ReadSimulatedMemory, .Find = FindFirmware,
                         .Write = WriteFirmware, .Replace = ReplaceFirmware};
    AML_NODE *Root;
    AML_VALUE Result = {0}, Args[4] = {0};
    size_t Offset = 0, Size, Start = 0;
    int I;
    uint8_t Uuid[] = {0x5b,0x4d,0xdb,0x33,0xf7,0x1f,0x1c,0x40,0x96,0x57,0x74,0x41,0xc0,0x3d,0xd7,0x66};
    uint8_t Request[12] = {0};

    Initialize(&Context);
    if (Method)
    {
        Context.Access = SimulateRegion;
        Context.Timer = Timer;
        Context.Stall = Stall;
        Context.Wait = WaitForTimeout;
        Context.FirmwareLock = FirmwareLock;
        if (!Expected)
        {
            Context.Exception = Override;
            Context.Available = EverySpaceAvailable;
            Context.Transfer = Transfer;
            Context.Access = AccessSuiteRegion;
            Context.Gpio = SimulatePins;
            Context.Allowance = UINT32_MAX;
        }
        Context.Debug = getenv("AML_DEBUG") ? PrintDebug : NULL;
        Context.Tables = &Tables;
        memset(Facs, 0, sizeof(Facs));
        memcpy(Facs, "FACS", 4);
        Facs[1] = sizeof(Facs);
        if (!FirmwareCount)
            FirmwareCount = 1;
        Firmware[0].Data = (const uint8_t *)Facs;
        Firmware[0].Size = sizeof(Facs);
    }
    if (Expected)
    {
        Context.Interface = RunnerInterface;
        Context.BreakPoint = BreakPoint;
        Context.Fatal = ReportFatal;
        Context.Notify = Notify;
    }
    for (I = 0; I < Count && Method && memcmp(Signature(Files[I]), "DSDT", 4); ++I)
        ;
    if (I == Count && Method)
    {
        static uint8_t Dsdt[36] = {'D','S','D','T',36,0,0,0,2,0,'L','B','R','N','T',0,'E','M','P','T','Y',0,0,0,1};
        Dsdt[9] = 0;
        for (I = 0; I < (int)sizeof(Dsdt); ++I)
            Result.Number += I == 9 ? 0 : Dsdt[I];
        Dsdt[9] = (uint8_t)-Result.Number;
        Firmware[FirmwareCount].Data = Dsdt;
        Firmware[FirmwareCount++].Size = sizeof(Dsdt);
    }
    for (I = 0; I < Count; ++I)
    {
        Size = ReadFirmware(Files[I], Data + Offset, sizeof(Definition) - Offset, Evaluations || Method);
        if (!Size)
            return;
        if (Method && FirmwareCount < sizeof(Firmware) / sizeof(Firmware[0]))
        {
            Firmware[FirmwareCount].Data = Data + Offset;
            Firmware[FirmwareCount++].Size = Size;
        }
        if (!AmlLoad(&Context, Data + Offset + 36, Size - 36))
        {
            fprintf(stderr, "%s AML offset %td (error %u)\n", Files[I], Context.Fault ? Context.Fault - (Data + Offset) : -1,
                    (unsigned)Context.Error);
            CHECK(0);
            goto Release;
        }
        Offset += Size;
    }
    if (Method)
    {
        AML_NODE *Entry = AmlPath(Context.Root, Method, strlen(Method));
        Start = Used;
        Context.Heap = &Start;
        Context.Temporary = Temporary;
        if (!Expected)
            RegisterSpaces(&Context);
        else
        {
            RegisterTestDevices(&Context);
            Context.Available = SpaceAvailable;
        }
        if (!Entry || !AmlEvaluate(&Context, Entry, NULL, 0, &Result))
        {
            if (Context.Debug)
                fprintf(stderr, "Budget left %u, heap %zu of %zu\n", Context.Budget, Used, Limit);
            fprintf(stderr, "%s failed at AML offset %td (error %u)\n", Method, Context.Fault ? Context.Fault - Data : -1,
                    (unsigned)Context.Error);
            CHECK(0);
            goto Done;
        }
        CHECK(!Context.Depth);
        if (Expected && !strcmp(Expected[0], "str"))
        {
            CHECK(Result.Kind == AmlString && Result.Size == strlen(Expected[1]) + 1 &&
                  !memcmp(Result.Bytes, Expected[1], Result.Size));
            goto Done;
        }
        CHECK(Result.Kind == AmlInteger);
        if (Result.Kind != AmlInteger)
            goto Done;
        printf("%s = %llu\n", Method, (unsigned long long)Result.Number);
        if (Expected)
        {
            char *End;
            uint64_t Number = strtoull(Expected[1], &End, 0);
            CHECK(!strcmp(Expected[0], "int") && End != Expected[1] && !*End && Result.Number == Number);
        }
Done:
        AmlReclaimTables(&Tables);
Release:
        AmlFreeValues(&Tables);
        CHECK((Tables.Active || !Tables.Bytes) && !Tables.Saved);
        return;
    }
    Root = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    if (Evaluations)
    {
        TestPciObjects(&Context, Root, Evaluations);
        return;
    }
    CHECK(Root && Root->Value.Kind == AmlDevice);
    CHECK(AmlEvaluate(&Context, AmlChild(Root, "_PRT"), NULL, 0, &Result));
    CHECK(Result.Kind == AmlPackage && Result.Size == 128);
    CHECK(AmlEvaluate(&Context, AmlChild(Root, "_CBA"), NULL, 0, &Result) && Result.Number != 0);
    Args[0].Kind = Args[3].Kind = AmlBuffer;
    Args[0].Bytes = Uuid;
    Args[0].Size = sizeof(Uuid);
    Args[1].Kind = Args[2].Kind = AmlInteger;
    Args[1].Number = 1;
    Args[2].Number = 3;
    Args[3].Bytes = Request;
    Args[3].Size = sizeof(Request);
    Request[8] = 0xff;
    CHECK(AmlEvaluate(&Context, AmlChild(Root, "_OSC"), Args, 4, &Result));
    CHECK(Result.Kind == AmlBuffer && Request[8] == 0x1f && Request[0] == 0x10);
}

int main(int argc, char **argv)
{
    const uint8_t Program[] = {
        8,'A','B','C','_',10,42,
        20,14,'S','U','M','_',1,0xa4,0x72,0x68,'A','B','C','_',0,
        20,10,'L','O','O','P',0,0xa2,3,1,0xa3,
        8,'B','U','F','_',0x11,5,10,2,1,2
    };
    const uint8_t Invalid[] = {0x10,0x40,0};
    const uint8_t Truncated[] = {8,'A','A','A','A',0x0d,'X'};
    AML_CONTEXT Context;
    AML_NODE *Node;
    AML_VALUE Arg = {AmlInteger, 0, {3}}, Value = {0};
    char Path[32];
    size_t I;

    if (argc >= 2 && !strcmp(argv[1], "--tables"))
    {
        unsigned Evaluations = 0;
        if (argc == 2)
        {
            fprintf(stderr, "Usage: %s --tables DSDT [SSDT ...]\n", argv[0]);
            return 1;
        }
        for (I = 2; I < (size_t)argc; ++I)
        {
            unsigned Before = Failures;
            TestFirmware(argv + I, 1, NULL, &Evaluations, NULL);
            if (Before != Failures)
                fprintf(stderr, "Failed table %s\n", argv[I]);
        }
        printf("AML: %d tables, %u PCI evaluations, %u checks, %u failures\n", argc - 2, Evaluations, Checks, Failures);
        return Failures != 0;
    }
    while (argc >= 3 && !strcmp(argv[1], "--firmware"))
    {
        static uint8_t Tables[4][256];
        size_t Size;
        CHECK(FirmwareCount < 4);
        FirmwareCount += !FirmwareCount;
        Size = ReadFirmware(argv[2], Tables[FirmwareCount - 1], sizeof(Tables[0]), 2);
        Firmware[FirmwareCount].Data = Tables[FirmwareCount - 1];
        Firmware[FirmwareCount++].Size = Size;
        argv[2] = argv[0];
        argv += 2;
        argc -= 2;
    }
    if (argc >= 4 && !strcmp(argv[1], "--method"))
    {
        TestFirmware(argv + 3, argc - 3, argv[2], NULL, NULL);
        return Failures != 0;
    }
    if (argc == 3)
    {
        TestFirmware(argv + 1, 1, argv[2], NULL, NULL);
        return Failures != 0;
    }
    if (argc == 5 && !strcmp(argv[2], "--expect"))
    {
        TestFirmware(argv + 1, 1, "MAIN", NULL, argv + 3);
        return Failures != 0;
    }
    if (argc > 2)
        return 2;

    CHECK(Load(&Context, Program, sizeof(Program)));
    Node = AmlPath(Context.Root, "SUM", 3);
    CHECK(Node && Node->Value.Kind == AmlMethod);
    CHECK(AmlFormatPath(Node, Path, sizeof(Path)) == 5 && !strcmp(Path, "\\SUM"));
    CHECK(!AmlFormatPath(Node, Path, 4));
    CHECK(AmlEvaluate(&Context, Node, &Arg, 1, &Value) && Value.Number == 45);
    CHECK(!AmlEvaluate(&Context, Node, NULL, 0, &Value));
    CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "LOOP"), NULL, 0, &Value));
    CHECK(!Context.Depth);
    CHECK(!Load(&Context, Invalid, sizeof(Invalid)));
    CHECK(!Load(&Context, Truncated, sizeof(Truncated)));
    for (I = 1; I < sizeof(Program); ++I)
        CHECK(Load(&Context, Program, I) == (I == 7 || I == 22 || I == 33));
    TestRegion();
    TestRegionReplacement();
    TestPackageReferences();
    TestDeepPackages();
    TestPrivateNames();
    TestAccessUnits();
    TestFieldMatrix();
    TestCreateField();
    TestReferencePaths();
    TestResourceTemplates();
    TestRequests();
    TestModule();
    TestStoppedTable();
    TestSynchronization();
    TestControlFlow();
    TestDelays();
    TestCallLifetime();
    TestIndexTarget();
    TestLocalStore();
    TestBcd();
    TestConversions();
    TestBufferConversions();
    TestSequences();
    if (argc > 1)
        TestFirmware(argv + 1, 1, NULL, NULL, NULL);
    printf("AML: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
