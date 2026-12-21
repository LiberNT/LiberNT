/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI 6.6 definition blocks, method execution and invalid inputs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned Checks, Failures;
static uint64_t Storage[262144];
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

static int
Load(AML_CONTEXT *Context, const uint8_t *Data, size_t Length)
{
    Used = 0;
    memset(Context, 0, sizeof(*Context));
    Context->Allocate = Allocate;
    return AmlLoad(Context, Data, Length);
}

static unsigned Reads, Writes;
static uint8_t Register;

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
TestPackageReferences(void)
{
    static const uint8_t Table[] = {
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
        20,16,'R','E','A','D',0,0xa4,0x2e,'B','U','S','0','P','K','G','0'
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
    CHECK(Package && !AmlEvaluate(&Context, Package, NULL, 0, &Value));
    CHECK(!Context.Depth);
    CHECK(AmlLoad(&Context, Later, sizeof(Later)));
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
CheckTransfer(unsigned Access, unsigned Update, unsigned Start, unsigned Bits)
{
    uint8_t Input[16], Expected[sizeof(Registers)];
    AML_VALUE Arg = {AmlBuffer, sizeof(Input), {.Bytes = Input}}, Result = {0};
    AML_CONTEXT Context;
    unsigned I, Total, Bit;
    size_t Last;

    AccessWidth = 1u << (Access - 1);
    if (!LoadField(&Context, sizeof(Registers), Access | (Update << 5), Start, Bits))
        return 0;
    for (I = 0; I < sizeof(Input); ++I)
        Input[I] = (uint8_t)(0x71 + I * 37);
    if (!AmlEvaluate(&Context, AmlChild(Context.Root, "TEST"), &Arg, 1, &Result) || Context.Depth)
        return 0;
    Last = (Start + Bits - 1) / (AccessWidth * 8);
    if (Writes != Last + 1)
        return 0;
    memset(Expected, 0xa5, sizeof(Expected));
    if (Update)
        memset(Expected, Update == 1 ? 0xff : 0, (Last + 1) * AccessWidth);
    for (I = 0; I < Bits; ++I)
    {
        Bit = Start + I;
        if (Input[I / 8] & (1u << (I % 8)))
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
        if (Bit != (I < Bits ? (Input[I / 8] >> (I % 8)) & 1 : 0))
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
                    if (!CheckTransfer(Access, Update, Start, Bits))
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
    CHECK(!AmlEvaluate(&Context, Method, Args, 3, &Result));
    Args[2].Number = UINT64_MAX;
    CHECK(!AmlEvaluate(&Context, Method, Args, 3, &Result));
    Args[2].Number = 1;
    Args[1].Number = UINT64_MAX;
    CHECK(!AmlEvaluate(&Context, Method, Args, 3, &Result));
    CHECK(!Context.Depth && Data[0] == 0x9f && Data[1] == 0x46 && Data[2] == 0xca);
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
    CHECK(!AmlEvaluate(&Context, Int, &Arg, 1, &Result) && Context.Depth == 0);
}

static void
TestStringLengths(AML_CONTEXT *Context, AML_NODE *Method)
{
    static const struct
    {
        uint64_t Length;
        unsigned Count;
    } Cases[] = {
        {0, 0}, {UINT64_MAX, 0}, {UINT64_C(0x100000000), 0},
        {1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 5}, {6, 6}, {7, 7}, {8, 8}, {9, 9},
        {UINT32_MAX, UINT32_MAX}, {UINT64_C(0x100000001), 1}, {UINT64_C(0x100000004), 4}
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
            First = Length ? Length + 1 : 0;
            for (I = 0; I < Length; ++I)
            {
                Original[I] = (Mask & (1u << I)) ? 0 : (uint8_t)('a' + I);
                if (!Original[I] && First > I)
                    First = I;
            }
            for (I = 0; I < sizeof(Cases) / sizeof(Cases[0]); ++I)
            {
                memcpy(Bytes, Original, Length);
                Args[1].Number = Cases[I].Length;
                Count = Cases[I].Count ? Cases[I].Count : First;
                Success = AmlEvaluate(Context, Method, Args, 2, &Value);
                if (Success != (Count <= Length) || Context->Depth || (Success != (Context->Fault == NULL)) ||
                    memcmp(Bytes, Original, Length) != 0 ||
                    (Success && (Value.Kind != AmlString || Value.Size != Count + 1 || !Value.Bytes ||
                                 Value.Bytes[Count] || memcmp(Value.Bytes, Original, Count) != 0)))
                {
                    fprintf(stderr, "ToString size %u, NUL mask %x, length %llu\n",
                            Length, Mask, (unsigned long long)Cases[I].Length);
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
    CHECK(!AmlEvaluate(&Context, Size, Args, 1, &Value) && !Context.Depth);
    CHECK(!AmlEvaluate(&Context, String, Args, 2, &Value) && !Context.Depth);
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
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "DEST"), Args, 2, &Value) && Value.Number == 0);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "VOID"), Args, 2, &Value) && Value.Kind == AmlEmpty);
    CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "COPY"), Args, 2, &Value) && Value.Number == 2);
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Kind == AmlString &&
          Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[1].Number = 0;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[1].Number = UINT64_C(0x100000001);
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Size == 2 && !memcmp(Value.Bytes, "A", 2));
    Args[1].Number = sizeof(Bytes) + 1;
    CHECK(!AmlEvaluate(&Context, String, Args, 2, &Value) && Context.Fault && !Context.Depth);
    Args[1].Number = sizeof(Bytes);
    Start = Used;
    CHECK(AmlEvaluate(&Context, String, Args, 2, &Value) && Value.Kind == AmlString &&
          Value.Size == 4 && !memcmp(Value.Bytes, "A\0B", 4));
    Limit = Used - 8;
    Used = Start;
    CHECK(!AmlEvaluate(&Context, String, Args, 2, &Value) && Context.Fault && !Context.Depth);
    Limit = sizeof(Storage);
    CHECK(!memcmp(Bytes, "A\0B", 3));
    Args[1].Number = UINT64_MAX;
    Args[0].Size = 1;
    CHECK(!AmlEvaluate(&Context, String, Args, 2, &Value) && Context.Fault && !Context.Depth);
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
TestFirmware(const char *FileName, const char *Method)
{
    static uint8_t Data[1048576];
    AML_CONTEXT Context;
    AML_NODE *Root;
    AML_VALUE Result = {0}, Args[4] = {0};
    FILE *File = fopen(FileName, "rb");
    size_t Size;
    uint8_t Uuid[] = {0x5b,0x4d,0xdb,0x33,0xf7,0x1f,0x1c,0x40,0x96,0x57,0x74,0x41,0xc0,0x3d,0xd7,0x66};
    uint8_t Request[12] = {0};

    CHECK(File != NULL);
    if (!File)
        return;
    Size = fread(Data, 1, sizeof(Data), File);
    if (ferror(File) || (Size == sizeof(Data) && (fgetc(File) != EOF || ferror(File))))
    {
        fclose(File);
        CHECK(0);
        return;
    }
    fclose(File);
    CHECK(Size > 36 && !memcmp(Data, "DSDT", 4));
    if (Size <= 36 || memcmp(Data, "DSDT", 4) != 0)
        return;
    if (!Load(&Context, Data + 36, Size - 36))
    {
        fprintf(stderr, "AML offset %td\n", Context.Fault ? Context.Fault - Data : -1);
        CHECK(0);
        return;
    }
    if (Method)
    {
        AML_NODE *Entry = AmlPath(Context.Root, Method, strlen(Method));
        if (!Entry || Entry->Value.Kind != AmlMethod ||
            !AmlEvaluate(&Context, Entry, NULL, 0, &Result) || Result.Kind != AmlInteger)
        {
            fprintf(stderr, "%s failed at AML offset %td\n", Method, Context.Fault ? Context.Fault - Data : -1);
            CHECK(0);
            return;
        }
        CHECK(!Context.Depth);
        printf("%s = %llu\n", Method, (unsigned long long)Result.Number);
        return;
    }
    Root = AmlPath(Context.Root, "\\_SB.PCI0", 9);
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

    if (argc == 3)
    {
        TestFirmware(argv[1], argv[2]);
        return Failures != 0;
    }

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
    TestPackageReferences();
    TestPrivateNames();
    TestAccessUnits();
    TestFieldMatrix();
    TestCreateField();
    TestIndexTarget();
    TestLocalStore();
    TestBcd();
    TestConversions();
    TestBufferConversions();
    TestSequences();
    if (argc > 1)
        TestFirmware(argv[1], NULL);
    printf("AML: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
