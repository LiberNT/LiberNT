/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive NTOS GenericSerialBus accesses with a recording I2C controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;

static uint64_t Heap[8192];
static size_t Used, Limit = sizeof(Heap);
static AML_CONTEXT Context;
static AML_NODE *Controller;
static unsigned Calls, BytesSent, BytesReceived, DescriptorSize;
static uint8_t Sent[257], Descriptor[64], Error;
static const uint8_t Response[] = {0x6a, 0x66, 0x07, 0x02, 0x29, 0x42, 0x76, 0x01};

static void *
Allocate(void *Unused, size_t Size)
{
    size_t Offset = Used;
    (void)Unused;
    if (Offset > Limit || Size > Limit - Offset)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (uint8_t *)Heap + Offset;
}

static int
Transfer(AML_CONTEXT *Interpreter, AML_NODE *Node, const uint8_t *Data, unsigned Size,
         const uint8_t *Output, unsigned Out, uint8_t *Input, unsigned In)
{
    HOST_CHECK(Interpreter == &Context && Node == Controller);
    HOST_CHECK(Size <= sizeof(Descriptor) && Size == 3u + Data[1] && Data[0] == 0x8e);
    HOST_CHECK(Out <= sizeof(Sent) && In <= sizeof(Response) && (Out || In));
    if (Size > sizeof(Descriptor) || Out > sizeof(Sent) || In > sizeof(Response))
        return -1;
    ++Calls;
    BytesSent = Out;
    BytesReceived = In;
    DescriptorSize = Size;
    memcpy(Descriptor, Data, Size);
    if (Out)
        memcpy(Sent, Output, Out);
    if (In)
        memcpy(Input, Response, In);
    return Error;
}

static int
Run(const char *Method, const AML_VALUE *Argument, AML_VALUE *Value)
{
    size_t Start = Used;
    int Success;

    Calls = BytesSent = BytesReceived = DescriptorSize = 0;
    memset(Value, 0, sizeof(*Value));
    Success = AmlEvaluate(&Context, AmlChild(Controller, Method), Argument, Argument != NULL, Value);
    HOST_CHECK(!Context.Depth && !Context.Locks);
    Used = Start;
    return Success;
}

static void
TestTransfers(void)
{
    static const struct
    {
        const char *Name;
        unsigned Write, Out, In;
        uint8_t Data[6];
    } Cases[] = {
        {"AREV", 0, 1, 4, {0x54}}, {"ASUB", 0, 1, 8, {0x55}},
        {"BYT0", 0, 1, 1, {0x10}}, {"WRD1", 0, 1, 2, {0x11}},
        {"RAW4", 0, 0, 2, {0}}, {"SND0", 0, 0, 1, {0}},
        {"WBYT", 1, 2, 0, {0x10, 1}}, {"WWRD", 1, 3, 0, {0x11, 1, 2}},
        {"WPRC", 1, 3, 2, {0x12, 1, 2}}, {"DUBL", 1, 3, 2, {0x12, 1, 2}},
        {"WBLK", 1, 4, 0, {0x13, 2, 1, 2}}, {"WRAW", 1, 2, 0, {1, 2}},
        {"WRWP", 1, 2, 4, {1, 2}}, {"WREV", 1, 5, 0, {0x54, 1, 2, 3, 4}},
        {"WSND", 1, 1, 0, {1}},
    };
    static const uint8_t Original[] = {0xab, 2, 1, 2, 3, 4};
    uint8_t Data[sizeof(Original)];
    AML_VALUE Arg = {AmlBuffer, sizeof(Data), {.Bytes = Data}}, Result;
    size_t I;
    int Success;

    for (I = 0; I < sizeof(Cases) / sizeof(*Cases); ++I)
    {
        memcpy(Data, Original, sizeof(Data));
        Success = Run(Cases[I].Name, Cases[I].Write ? &Arg : NULL, &Result);
        HOST_CHECK_MSG(Success && Result.Kind == AmlBuffer && Result.Size >= 2 + Cases[I].In, "%s", Cases[I].Name);
        if (!Success || Result.Kind != AmlBuffer || Result.Size < 2 + Cases[I].In)
            continue;
        HOST_CHECK(Calls == 1 && BytesSent == Cases[I].Out && BytesReceived == Cases[I].In);
        HOST_CHECK(!memcmp(Sent, Cases[I].Data, Cases[I].Out));
        HOST_CHECK(!Result.Bytes[0] && !memcmp(Result.Bytes + 2, Response, Cases[I].In));
        HOST_CHECK(Result.Bytes != Data && !memcmp(Data, Original, sizeof(Data)));
        if (!strcmp(Cases[I].Name, "SND0") || !strcmp(Cases[I].Name, "WSND"))
        {
            HOST_CHECK(DescriptorSize == 30 && Descriptor[7] == 1 && Descriptor[16] == 0x34 && Descriptor[17] == 2);
            HOST_CHECK(Descriptor[18] == 0xaa && Descriptor[19] == 0xbb);
        }
        else
            HOST_CHECK(DescriptorSize == 28 && Descriptor[16] == 0x4a && Descriptor[17] == 0);
    }
}

static void
TestFailures(void)
{
    static const char *Unsupported[] = {"QCK0", "BLK3", "PRC2", "RWP5"};
    static const uint8_t Errors[] = {0x07, 0x10, 0x11, 0x18, 0x19, 0x1a};
    static const uint8_t Invalid[][2] = {
        {0, 0x8c}, {1, 0xff}, {3, 3}, {5, 2}, {6, 3}, {7, 2}, {9, 0},
        {10, 5}, {11, 0xff}, {16, 0x80}, {17, 4}, {21, 0}, {26, '2'}, {27, 'x'}
    };
    uint8_t Data[] = {0xab, 3, 1, 2};
    AML_VALUE *Template = &AmlChild(Controller, "ACC1")->Value;
    AML_VALUE Arg = {AmlBuffer, sizeof(Data), {.Bytes = Data}}, Result;
    unsigned I;
    uint8_t Previous;

    for (I = 0; I < sizeof(Unsupported) / sizeof(*Unsupported); ++I)
    {
        HOST_CHECK(Run(Unsupported[I], NULL, &Result) && !Calls);
        HOST_CHECK(Result.Kind == AmlBuffer && Result.Size >= 2 && Result.Bytes[0] == 0x19);
    }
    for (I = 0; I < sizeof(Errors); ++I)
    {
        Error = Errors[I];
        HOST_CHECK(Run("WRD1", NULL, &Result) && Calls == 1);
        HOST_CHECK(Result.Kind == AmlBuffer && Result.Size >= 4 && Result.Bytes[0] == Error &&
                   !Result.Bytes[1] && !Result.Bytes[2] && !Result.Bytes[3]);
    }
    Error = 0;
    HOST_CHECK(!Run("OOB0", NULL, &Result) && !Calls);
    HOST_CHECK(!Run("WREV", &Arg, &Result) && !Calls);
    HOST_CHECK(!Run("WBLK", &Arg, &Result) && !Calls);
    Arg.Size = 1;
    HOST_CHECK(!Run("WBYT", &Arg, &Result) && !Calls);
    Limit = Used;
    HOST_CHECK(!Run("AREV", NULL, &Result) && !Calls);
    Limit = sizeof(Heap);
    for (I = 0; I < 28; ++I)
    {
        Template->Size = I;
        HOST_CHECK(!Run("AREV", NULL, &Result) && !Calls);
    }
    Template->Size = 30;
    for (I = 0; I < sizeof(Invalid) / sizeof(*Invalid); ++I)
    {
        Previous = Template->Bytes[Invalid[I][0]];
        Template->Bytes[Invalid[I][0]] = Invalid[I][1];
        HOST_CHECK_MSG(!Run("AREV", NULL, &Result) && !Calls, "byte %u", Invalid[I][0]);
        Template->Bytes[Invalid[I][0]] = Previous;
    }
    HOST_CHECK(Run("AREV", NULL, &Result) && Calls == 1);
}

int main(int argc, char **argv)
{
    uint8_t Table[4096];
    FILE *File = argc == 2 ? fopen(argv[1], "rb") : NULL;
    size_t Size;

    if (!File)
        return 2;
    Size = fread(Table, 1, sizeof(Table), File);
    fclose(File);
    Context.Allocate = Allocate;
    Context.Serial = Transfer;
    HOST_CHECK(Size > 36 && AmlLoad(&Context, Table + 36, Size - 36));
    Controller = AmlPath(Context.Root, "\\_SB.I2C1", 9);
    HOST_CHECK(Controller != NULL);
    if (Controller)
    {
        TestTransfers();
        TestFailures();
    }
    return HOST_CHECK_DONE();
}
