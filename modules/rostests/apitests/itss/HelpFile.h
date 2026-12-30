/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build a compiled help file with one compressed member
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define FRAME_SIZE 0x8000
#define DIRECTORY_CHUNK 0x1000
#define MATCH_ELEMENT(Header) (256 + (Header))

typedef enum _HELP_CONTENT
{
    ContentRaw,
    ContentMatch,
    ContentLiterals,
} HELP_CONTENT;

typedef struct _HELP_FILE_OPTIONS
{
    HELP_CONTENT Content;
    ULONG Frames;
    ULONG Raw;
    ULONG Offset;
    ULONG LongMatch;
    ULONG Version;
    ULONG ResetInterval;
    ULONG WindowSize;
    ULONG WindowSlots;
    ULONG WindowsPerReset;
    ULONGLONG ControlLength;
    ULONGLONG BlockLength;
    ULONGLONG FirstBound;
    ULONGLONG SecondBound;
    ULONGLONG CompressedLength;
    ULONG Padding;
} HELP_FILE_OPTIONS;

typedef struct _HELP_WRITER
{
    PUCHAR Data;
    ULONG Size;
    ULONG Bits;
    ULONG BitCount;
} HELP_WRITER;


static void
PutByte(HELP_WRITER *Writer, UCHAR Value)
{
    Writer->Data[Writer->Size++] = Value;
}

static void
PutNumber(HELP_WRITER *Writer, ULONGLONG Value, ULONG Bytes)
{
    while (Bytes--)
    {
        PutByte(Writer, (UCHAR)Value);
        Value >>= 8;
    }
}

static void
PutText(HELP_WRITER *Writer, const char *Text)
{
    while (*Text)
        PutByte(Writer, *Text++);
}

static void
PutBits(HELP_WRITER *Writer, ULONG Value, ULONG Count)
{
    while (Count--)
    {
        Writer->Bits = Writer->Bits << 1 | ((Value >> Count) & 1);
        if (++Writer->BitCount == 16)
        {
            PutNumber(Writer, Writer->Bits, 2);
            Writer->Bits = Writer->BitCount = 0;
        }
    }
}

static void
AlignBits(HELP_WRITER *Writer)
{
    while (Writer->BitCount)
        PutBits(Writer, 0, 1);
}

static void
PutPretreeCode(HELP_WRITER *Writer, ULONG Symbol)
{
    if (Symbol < 12)
        PutBits(Writer, Symbol, 4);
    else
        PutBits(Writer, 24 + Symbol - 12, 5);
}

static void
PutLengths(HELP_WRITER *Writer, const UCHAR *Lengths, ULONG First, ULONG Last)
{
    ULONG i, Run;

    for (i = 0; i < 20; i++)
        PutBits(Writer, i < 12 ? 4 : 5, 4);
    while (First < Last)
    {
        for (Run = 0; First + Run < Last && Run < 51 && !Lengths[First + Run]; Run++);
        if (Run >= 20)
        {
            PutPretreeCode(Writer, 18);
            PutBits(Writer, Run - 20, 5);
            First += Run;
            continue;
        }
        PutPretreeCode(Writer, (17 - Lengths[First]) % 17);
        First++;
    }
}

static void
PutTrees(HELP_WRITER *Writer, const UCHAR *Main, ULONG Elements, const UCHAR *Length)
{
    PutLengths(Writer, Main, 0, 256);
    PutLengths(Writer, Main, 256, Elements);
    PutLengths(Writer, Length, 0, 249);
}

static UCHAR
RawByte(ULONG Index)
{
    return (UCHAR)('a' + Index % 8);
}

static void
PutRawBlock(HELP_WRITER *Writer, ULONG Start, ULONG Length, ULONG Offset)
{
    ULONG i;

    PutBits(Writer, 3, 3);
    PutBits(Writer, Length >> 8, 16);
    PutBits(Writer, Length & 0xff, 8);
    if (Writer->BitCount)
        AlignBits(Writer);
    else
        PutNumber(Writer, 0, 2);
    PutNumber(Writer, Offset, 4);
    PutNumber(Writer, 1, 4);
    PutNumber(Writer, 1, 4);
    for (i = 0; i < Length; i++)
        PutByte(Writer, RawByte(Start + i));
    if (Length & 1)
        PutByte(Writer, 0);
}

static void
PutContent(HELP_WRITER *Writer, const HELP_FILE_OPTIONS *Options, ULONGLONG *Bounds)
{
    UCHAR Main[1024], Length[256];
    ULONG Start = Writer->Size, i;

    for (i = 0; i < sizeof(Main); i++)
        Main[i] = 0;
    for (i = 0; i < sizeof(Length); i++)
        Length[i] = 0;

    if (Options->Content == ContentRaw)
    {
        for (i = 0; i < Options->Frames; i++)
        {
            Bounds[i] = Writer->Size - Start;
            if (i % Options->ResetInterval == 0)
                PutBits(Writer, 0, 1);
            PutRawBlock(Writer, i * FRAME_SIZE, FRAME_SIZE, 1);
        }
        return;
    }

    Bounds[0] = 0;
    PutBits(Writer, 0, 1);
    if (Options->Content == ContentLiterals)
    {
        /* codes of 1 to 16 bits, and the longest one is only ones */
        for (i = 0; i < 16; i++)
            Main['A' + i] = (UCHAR)(i + 1);
        Main['A' + 16] = 16;
        PutBits(Writer, 1, 3);
        PutBits(Writer, FRAME_SIZE >> 8, 16);
        PutBits(Writer, FRAME_SIZE & 0xff, 8);
        PutTrees(Writer, Main, 256 + 8 * Options->WindowSlots, Length);
        for (i = 0; i < Options->Raw; i++)
            PutBits(Writer, 0xffff, 16);
        AlignBits(Writer);
        return;
    }

    PutRawBlock(Writer, 0, Options->Raw, Options->Offset);
    PutBits(Writer, 1, 3);
    PutBits(Writer, (FRAME_SIZE - Options->Raw) >> 8, 16);
    PutBits(Writer, (FRAME_SIZE - Options->Raw) & 0xff, 8);
    Main['A'] = 1;
    Main[MATCH_ELEMENT(Options->LongMatch ? 7 : 6)] = 1;
    Length[0] = Length[248] = 1;
    PutTrees(Writer, Main, 256 + 8 * Options->WindowSlots, Length);
    PutBits(Writer, 1, 1);
    if (Options->LongMatch)
        PutBits(Writer, 1, 1);
    for (i = Options->Raw + 8; i < FRAME_SIZE; i++)
        PutBits(Writer, 0, 1);
    AlignBits(Writer);
    PutNumber(Writer, 0, 2);
}

static void
PutCompressedNumber(HELP_WRITER *Writer, ULONGLONG Value)
{
    ULONG Shift = 63;

    while (Shift && !(Value >> Shift))
        Shift -= 7;
    for (; Shift; Shift -= 7)
        PutByte(Writer, (UCHAR)(0x80 | ((Value >> Shift) & 0x7f)));
    PutByte(Writer, (UCHAR)(Value & 0x7f));
}

static void
PutEntry(HELP_WRITER *Writer, const char *Name, ULONG Section, ULONGLONG Start, ULONGLONG Length, ULONG *Count)
{
    PutCompressedNumber(Writer, strlen(Name));
    PutText(Writer, Name);
    PutCompressedNumber(Writer, Section);
    PutCompressedNumber(Writer, Start);
    PutCompressedNumber(Writer, Length);
    ++*Count;
}

static void
PutWideName(HELP_WRITER *Writer, const char *Name)
{
    PutNumber(Writer, strlen(Name), 2);
    while (*Name)
        PutNumber(Writer, *Name++, 2);
    PutNumber(Writer, 0, 2);
}

#define TRANSFORM "::DataSpace/Storage/MSCompressed/Transform/"
#define TRANSFORM_GUID "{7FC28940-9D31-11D0-9B27-00A0C91E9C7C}"

static ULONG
BuildHelpFile(PUCHAR Data, const HELP_FILE_OPTIONS *Options)
{
    static const UCHAR DirectoryGuid[2][16] =
    {
        { 0x10, 0xfd, 0x01, 0x7c, 0xaa, 0x7b, 0xd0, 0x11, 0x9e, 0x0c, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xec },
        { 0x11, 0xfd, 0x01, 0x7c, 0xaa, 0x7b, 0xd0, 0x11, 0x9e, 0x0c, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xec },
    };
    static const UCHAR HeaderGuid[16] =
        { 0x6a, 0x92, 0x02, 0x5d, 0x2e, 0x21, 0xd0, 0x11, 0x9d, 0xf9, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xec };
    HELP_WRITER Body = { Data + 0xcc + DIRECTORY_CHUNK, 0, 0, 0 }, Writer = { Data, 0, 0, 0 };
    ULONG Names, NamesSize, Control, Span, List, ListSize, Table, TableSize, Content, ContentSize;
    ULONGLONG Bounds[8], Total;
    ULONG Chunk, Count = 0, i;
    PUCHAR FreeSpace;

    Names = Body.Size;
    PutNumber(&Body, 0, 2);
    PutNumber(&Body, 2, 2);
    PutWideName(&Body, "Uncompressed");
    PutWideName(&Body, "MSCompressed");
    NamesSize = Body.Size - Names;
    Data[0xcc + DIRECTORY_CHUNK] = (UCHAR)(NamesSize / 2);

    Control = Body.Size;
    PutNumber(&Body, 6, 4);
    PutText(&Body, "LZXC");
    PutNumber(&Body, Options->Version, 4);
    PutNumber(&Body, Options->ResetInterval, 4);
    PutNumber(&Body, Options->WindowSize, 4);
    PutNumber(&Body, Options->WindowsPerReset, 4);
    PutNumber(&Body, 0, 4);
    for (i = 0x1c; i < 0x2000; i++)
        PutByte(&Body, 'A');

    Total = (ULONGLONG)Options->Frames * FRAME_SIZE;
    Span = Body.Size;
    PutNumber(&Body, Total, 8);

    List = Body.Size;
    for (i = 0; TRANSFORM_GUID[i]; i++)
        PutNumber(&Body, TRANSFORM_GUID[i], 2);
    ListSize = Body.Size - List;

    Content = Body.Size;
    PutContent(&Body, Options, Bounds);
    ContentSize = Body.Size - Content;
    for (i = 0; i < Options->Padding; i++)
        PutByte(&Body, 0xff);

    Table = Body.Size;
    PutNumber(&Body, 2, 4);
    PutNumber(&Body, Options->Frames, 4);
    PutNumber(&Body, 8, 4);
    PutNumber(&Body, 0x28, 4);
    PutNumber(&Body, Total, 8);
    PutNumber(&Body, Options->CompressedLength != ~0ULL ? Options->CompressedLength : ContentSize, 8);
    PutNumber(&Body, Options->BlockLength, 8);
    for (i = 0; i < Options->Frames; i++)
    {
        ULONGLONG Bound = Bounds[i];

        if (i == 0)
            Bound = Options->FirstBound;
        else if (i == 1 && Options->SecondBound != ~0ULL)
            Bound = Options->SecondBound;
        PutNumber(&Body, Bound, 8);
    }
    TableSize = Body.Size - Table;

    PutText(&Writer, "ITSF");
    PutNumber(&Writer, 3, 4);
    PutNumber(&Writer, 0x60, 4);
    PutNumber(&Writer, 1, 4);
    PutNumber(&Writer, 0x12345678, 4);
    PutNumber(&Writer, 0x409, 4);
    for (i = 0; i < 32; i++)
        PutByte(&Writer, DirectoryGuid[i / 16][i % 16]);
    PutNumber(&Writer, 0x60, 8);
    PutNumber(&Writer, 0x18, 8);
    PutNumber(&Writer, 0x78, 8);
    PutNumber(&Writer, 0x54 + DIRECTORY_CHUNK, 8);
    PutNumber(&Writer, 0xcc + DIRECTORY_CHUNK, 8);

    PutNumber(&Writer, 0x1fe, 4);
    PutNumber(&Writer, 0, 4);
    PutNumber(&Writer, 0xcc + DIRECTORY_CHUNK + Body.Size, 8);
    PutNumber(&Writer, 0, 8);

    PutText(&Writer, "ITSP");
    PutNumber(&Writer, 1, 4);
    PutNumber(&Writer, 0x54, 4);
    PutNumber(&Writer, 10, 4);
    PutNumber(&Writer, DIRECTORY_CHUNK, 4);
    PutNumber(&Writer, 2, 4);
    PutNumber(&Writer, 1, 4);
    PutNumber(&Writer, ~0ULL, 4);
    PutNumber(&Writer, 0, 4);
    PutNumber(&Writer, 0, 4);
    PutNumber(&Writer, ~0ULL, 4);
    PutNumber(&Writer, 1, 4);
    PutNumber(&Writer, 0x409, 4);
    for (i = 0; i < 16; i++)
        PutByte(&Writer, HeaderGuid[i]);
    PutNumber(&Writer, 0x54, 4);
    PutNumber(&Writer, ~0ULL, 8);
    PutNumber(&Writer, ~0ULL, 4);

    Chunk = Writer.Size;
    PutText(&Writer, "PMGL");
    FreeSpace = Writer.Data + Writer.Size;
    PutNumber(&Writer, 0, 4);
    PutNumber(&Writer, 0, 4);
    PutNumber(&Writer, ~0ULL, 4);
    PutNumber(&Writer, ~0ULL, 4);
    PutEntry(&Writer, "/", 0, 0, 0, &Count);
    PutEntry(&Writer, "/a.txt", 1, 0, Total, &Count);
    PutEntry(&Writer, "::DataSpace/NameList", 0, Names, NamesSize, &Count);
    PutEntry(&Writer, "::DataSpace/Storage/MSCompressed/Content", 0, Content, ContentSize, &Count);
    PutEntry(&Writer, "::DataSpace/Storage/MSCompressed/ControlData", 0, Control, Options->ControlLength, &Count);
    PutEntry(&Writer, "::DataSpace/Storage/MSCompressed/SpanInfo", 0, Span, 8, &Count);
    PutEntry(&Writer, TRANSFORM TRANSFORM_GUID "/InstanceData/", 0, 0, 0, &Count);
    PutEntry(&Writer, TRANSFORM TRANSFORM_GUID "/InstanceData/ResetTable", 0, Table, TableSize, &Count);
    PutEntry(&Writer, TRANSFORM "List", 0, List, ListSize, &Count);
    i = DIRECTORY_CHUNK - (Writer.Size - Chunk);
    FreeSpace[0] = (UCHAR)i;
    FreeSpace[1] = (UCHAR)(i >> 8);
    while (Writer.Size - Chunk < DIRECTORY_CHUNK - 2)
        PutByte(&Writer, 0);
    PutNumber(&Writer, Count, 2);

    return 0xcc + DIRECTORY_CHUNK + Body.Size;
}
