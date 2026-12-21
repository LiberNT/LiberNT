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
static size_t Used;

#define CHECK(x) do { ++Checks; if (!(x)) { ++Failures; fprintf(stderr, "%d: %s\n", __LINE__, #x); } } while (0)

static void *
Allocate(void *Heap, size_t Size)
{
    size_t Offset = Used;
    (void)Heap;
    if (Size > sizeof(Storage) - Used)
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
TestFirmware(const char *FileName)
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
    fclose(File);
    CHECK(Size > 36 && !memcmp(Data, "DSDT", 4));
    if (Size <= 36)
        return;
    if (!Load(&Context, Data + 36, Size - 36))
    {
        fprintf(stderr, "AML offset %td\n", Context.Fault ? Context.Fault - Data : -1);
        CHECK(0);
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
    if (argc > 1)
        TestFirmware(argv[1]);
    printf("AML: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
