/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify every record and selected rankings in the packaged LiberPy dictionary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static unsigned char Data[1342788 + 1];

static uint32_t Read16(const unsigned char *Ptr)
{
    return Ptr[0] | ((uint32_t)Ptr[1] << 8);
}

static uint32_t Read32(const unsigned char *Ptr)
{
    return Read16(Ptr) | (Read16(Ptr + 2) << 16);
}

int main(int argc, char **argv)
{
    static const struct
    {
        const char *Key;
        uint16_t First[5];
    } Samples[] =
    {
        { "caozuoxitong", { 0x64cd, 0x4f5c, 0x7cfb, 0x7edf } },
        { "jishiben",     { 0x8bb0, 0x4e8b, 0x672c } },
        { "nh",           { 0x4f60, 0x597d } },
        { "nihao",        { 0x4f60, 0x597d } },
        { "shi",          { 0x662f } },
        { "srf",          { 0x8f93, 0x5165, 0x6cd5 } },
        { "zheli",        { 0x8fd9, 0x91cc } },
        { "zhongwen",     { 0x4e2d, 0x6587 } }
    };

    FILE *File;
    uint32_t Keys, Values, Count, Total = 0;
    size_t Key = 0, Value = 0, Sample = 0;
    const char *Previous = "";

    CHECK(argc == 2);
    File = fopen(argv[1], "rb");
    CHECK(File != NULL);
    size_t Size = fread(Data, 1, sizeof(Data), File);
    int End = feof(File);
    int Error = ferror(File);
    int Closed = fclose(File);
    CHECK(Size == sizeof(Data) - 1 && End && !Error && Closed == 0);
    CHECK(memcmp(Data, "LBPY", 4) == 0 && Read32(Data + 4) == 1);
    Count = Read32(Data + 8);
    Keys = Read32(Data + 16);
    Values = Read32(Data + 24);
    CHECK(Count == 43499 && Read32(Data + 12) == 32);
    CHECK(Keys == 32 + Count * 12 && Keys < Values && Values < Size);
    CHECK(Values % 4 == 0 && Read32(Data + 20) == Values - Keys);
    CHECK(Read32(Data + 28) == Size - Values);

    for (size_t i = 0; i < Count; i++)
    {
        const unsigned char *Record = Data + 32 + i * 12;
        size_t Length = Read16(Record + 8);
        size_t Units = Read16(Record + 10);
        unsigned int Word = 0, Candidates = 1;
        CHECK(Read32(Record) == Key && Read32(Record + 4) == Value);
        CHECK(Length > 0 && Length <= 32 && Key + Length < Values - Keys);
        CHECK(Units > 0 && Value + 2 * (Units + 1) <= Size - Values);
        const char *Name = (const char *)(Data + Keys + Key);
        const unsigned char *Text = Data + Values + Value;
        CHECK(Name[Length] == 0 && Read16(Text + 2 * Units) == 0);
        CHECK(strspn(Name, "abcdefghijklmnopqrstuvwxyz") == Length);
        CHECK(strcmp(Previous, Name) < 0);

        for (size_t j = 0; j < Units; j++)
        {
            uint32_t Ch = Read16(Text + 2 * j);
            if (Ch == '\t')
            {
                CHECK(Word != 0);
                Word = 0;
                Candidates++;
            }
            else
            {
                CHECK(Ch >= 0x4e00 && Ch <= 0x9fff);
                Word++;
                CHECK(Word <= 6);
            }
        }
        CHECK(Word != 0 && Candidates <= 64);
        Total += Candidates;

        if (Sample < sizeof(Samples) / sizeof(Samples[0]) && strcmp(Name, Samples[Sample].Key) == 0)
        {
            size_t j = 0;
            while (Samples[Sample].First[j])
            {
                CHECK(j < Units && Read16(Text + 2 * j) == Samples[Sample].First[j]);
                j++;
            }
            CHECK(j == Units || Read16(Text + 2 * j) == '\t');
            Sample++;
        }
        Previous = Name;
        Key += Length + 1;
        Value += 2 * (Units + 1);
    }
    CHECK(Values - Keys - Key < 4);
    while (Key < Values - Keys)
    {
        CHECK(Data[Keys + Key] == 0);
        Key++;
    }
    CHECK(Value == Size - Values && Total == 76794);
    CHECK(Sample == sizeof(Samples) / sizeof(Samples[0]));
    printf("%u keys, %u candidates, %zu ranking samples passed\n", Count, Total, Sample);
    return 0;
}
