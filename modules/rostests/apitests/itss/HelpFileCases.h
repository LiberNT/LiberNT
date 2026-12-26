/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Help files whose sizes do or do not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define HELP_FILE_SIZE 0x200000

typedef struct _HELP_FILE_CASE
{
    const char *Name;
    HELP_FILE_OPTIONS Options;
    ULONG Request;
    ULONG Length;
} HELP_FILE_CASE;

#define CASE(Name, Content, Frames, Raw, Offset, Long, Version, Reset, Window, Slots, PerReset, Control, Block, First, \
             Second, Compressed, Padding, Request, Length) \
    { Name, { Content, Frames, Raw, Offset, Long, Version, Reset, Window, Slots, PerReset, Control, Block, First, \
              Second, Compressed, Padding }, Request, Length }
#define NONE (~0ULL)
#define BOTH (2 * FRAME_SIZE)

static const HELP_FILE_CASE HelpFileCases[] =
{
    CASE("two frames", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("window of 32 KB", ContentRaw, 1, 0, 1, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, FRAME_SIZE),
    CASE("window of 2 MB", ContentRaw, 1, 0, 1, 0, 2, 32, 64, 50, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, FRAME_SIZE),
    CASE("a match", ContentMatch, 1, 16, 8, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, FRAME_SIZE),
    CASE("a match at the end", ContentMatch, 1, FRAME_SIZE - 8, 8, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, FRAME_SIZE),

    CASE("control data of 23 bytes", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x17, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, 0),
    CASE("control data of 256 bytes", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x100, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("control data of 257 bytes", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x101, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("control data of 8 KB", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x2000, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("control data of 4 GB and 28 bytes", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x10000001cULL, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, BOTH),

    CASE("blocks of 0 bytes", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, 0, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("blocks of 16 KB", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, 0x4000, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("blocks of 4 GB and 32 KB", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, 0x100000000ULL + FRAME_SIZE, 0, NONE, NONE, 0, BOTH, 0),
    CASE("blocks of 4 GB", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, 0x100000000ULL, 0, NONE, NONE, 0, BOTH, 0),
    CASE("blocks larger than the window", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, 0x40000, 0, NONE, NONE, 0, BOTH, BOTH),
    CASE("first block of 1 MB", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, FRAME_SIZE, 0, 0x100000, NONE, 0x110000, BOTH, 0),
    CASE("first block of less than 0 bytes", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, FRAME_SIZE, 0x9000, 0x100, NONE, 0, BOTH, 0),
    CASE("only block of 1 MB", ContentRaw, 1, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, FRAME_SIZE, 0, NONE, 0x100000, 0x100000, FRAME_SIZE, 0),
    CASE("only block of 4 GB and 100 bytes", ContentRaw, 1, 0, 1, 0, 2, 2, 2, 32, 1, 0x1c, FRAME_SIZE, 0, NONE, 0x100000064ULL, 0, FRAME_SIZE, 0),
    CASE("never reset", ContentRaw, 2, 0, 1, 0, 2, 2, 2, 32, 0, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, BOTH),

    CASE("a match over the end of the window", ContentMatch, 1, FRAME_SIZE - 2, 8, 1, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, 0),
    CASE("a match over the end of the block", ContentMatch, 1, FRAME_SIZE - 2, 8, 1, 2, 2, 2, 32, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, 0),
    CASE("an offset of 2 GB", ContentMatch, 1, 16, 0x7fff8008, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, FRAME_SIZE),
    CASE("an offset of nearly 4 GB", ContentMatch, 1, 16, 0xffff8010, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, FRAME_SIZE),
    CASE("window of 48 KB", ContentRaw, 2, 0, 1, 0, 1, 0xc000, 0xc000, 32, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, 0),
    CASE("window of 16 KB", ContentRaw, 2, 0, 1, 0, 1, 0x4000, 0x4000, 28, 1, 0x1c, 0x4000, 0, NONE, NONE, 0, BOTH, 0),
    CASE("window of 4 MB", ContentRaw, 2, 0, 1, 0, 2, 64, 128, 50, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, BOTH, 0),
    CASE("codes that end too early", ContentLiterals, 1, 100, 1, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, NONE, 0, FRAME_SIZE, 0),
    CASE("codes that end with the buffer", ContentLiterals, 1, 19000, 1, 0, 2, 1, 1, 30, 1, 0x1c, FRAME_SIZE, 0, NONE, FRAME_SIZE + 6144, 0x1000, FRAME_SIZE, 0),
};

static BOOL
CheckContent(const HELP_FILE_CASE *Case, const UCHAR *Output, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        UCHAR Byte = RawByte(i);

        if (Case->Options.Content == ContentMatch && i >= Case->Options.Raw + 8)
            Byte = 'A';
        if (Output[i] != Byte)
            return FALSE;
    }
    return TRUE;
}
