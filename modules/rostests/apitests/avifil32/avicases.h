/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Video files with short headers, missing streams or foreign chunks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define FRAME_SIZE 64

#define ANY 0xFFFFFFFF
#define NO_BITS 0xFFFF
#define MOTION_JPEG mmioFOURCC('M', 'J', 'P', 'G')
#define LONG_NAME "0123456789012345678901234567890123456789012345678901234567890123456789"

typedef struct _AVI_CASE
{
    PCSTR Name;
    DWORD StreamType;
    DWORD HeaderSize;
    DWORD FormatSize;
    HRESULT Open;
    DWORD Rate;
    PCSTR IndexChunk;
    PCSTR ListType;
    PCSTR Before;
    PCSTR Chunk;
    WORD BitCount;
    DWORD Streams;
    DWORD Lists;
    DWORD Colors;
    DWORD Compression;
    DWORD ExtraFormat;
    DWORD BeforeSize;
    PCSTR StreamName;
    DWORD StreamNameSize;
    DWORD PaletteChanges;
    DWORD Flags;
    HRESULT Read;
    DWORD Length;
    LONG Position;
} AVI_CASE;

static const AVI_CASE Cases[] =
{
    { "video", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db" },
    { "video without an index", streamtypeVIDEO, 56, 40, AVIERR_OK, 10 },
    { "header without a frame", streamtypeVIDEO, 48, 40, AVIERR_OK, 10, "00db" },
    { "header without a rate", streamtypeVIDEO, 20, 40, AVIERR_OK, ANY, "00db" },
    { "header with a type only", streamtypeVIDEO, 4, 40, AVIERR_OK, ANY, "00db" },
    { "video format of 39 bytes", streamtypeVIDEO, 56, 39, AVIERR_FILEREAD, 0, "00db" },
    { "video format of 16 bytes", streamtypeVIDEO, 56, 16, AVIERR_FILEREAD, 0, "00db" },
    { "video format of 4 bytes", streamtypeVIDEO, 56, 4, AVIERR_FILEREAD, 0, "00db" },
    { "video format without its palette", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 8 },
    { "video format with a full palette", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 8, .ExtraFormat = 1024 },
    { "video format with two of 256 colors", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 8, .ExtraFormat = 8 },
    { "video format with two colors", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 8, .Colors = 2, .ExtraFormat = 8 },
    { "video format with one of two colors", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 8, .Colors = 2, .ExtraFormat = 4 },
    { "video format with 257 colors", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 8, .Colors = 257, .ExtraFormat = 1028 },
    { "compressed video format without its palette", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 8, .Compression = BI_RLE8 },
    { "true color format with a missing palette", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 24, .Colors = 2 },
    { "named stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .StreamName = "camera", .StreamNameSize = 7 },
    { "stream name without its end", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .StreamName = "camera", .StreamNameSize = 6 },
    { "empty stream name", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .StreamName = "", .StreamNameSize = 1 },
    { "long stream name", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .StreamName = LONG_NAME, .StreamNameSize = sizeof(LONG_NAME) },
    { "chunk of odd size before the stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .Before = "abcd", .BeforeSize = 5 },
    { "video longer than its data", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .Length = 9, .Position = 1, .Read = AVIERR_FILEREAD },
    { "video longer than its data, no index", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, .Length = 9, .Position = 8, .Read = AVIERR_FILEREAD },
    { "sound longer than its data", streamtypeAUDIO, 56, 16, AVIERR_OK, 8000, "00wb", .Length = 99, .Position = 16, .Read = AVIERR_FILEREAD },
    { "sound longer than its data, last sample", streamtypeAUDIO, 56, 16, AVIERR_OK, 8000, "00wb", .Length = 99, .Position = 98, .Read = AVIERR_FILEREAD },
    { "sound with an index of a missing stream", streamtypeAUDIO, 56, 16, AVIERR_OK, 8000, "01wb", .Read = AVIERR_FILEREAD },
    { "compressed video without a bit count", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = NO_BITS, .Compression = MOTION_JPEG },
    { "compressed video with 8 bits and no palette", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .BitCount = 8, .Compression = MOTION_JPEG },
    { "video format with more than its header", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 24, .Compression = MOTION_JPEG, .ExtraFormat = 7 },
    { "text", streamtypeTEXT, 56, 40, AVIERR_OK, 10, "00db" },
    { "text with a format of 4 bytes", streamtypeTEXT, 56, 4, AVIERR_OK, 10, "00db" },
    { "text without a format", streamtypeTEXT, 56, 0, AVIERR_BADFORMAT, 0, "00db" },
    { "video without a format", streamtypeVIDEO, 56, 0, AVIERR_BADFORMAT, 0, "00db" },
    { "sound", streamtypeAUDIO, 56, 16, AVIERR_OK, 8000, "00wb" },
    { "sound format of 14 bytes", streamtypeAUDIO, 56, 14, AVIERR_OK, 8000, "00wb" },
    { "sound format of 13 bytes", streamtypeAUDIO, 56, 13, AVIERR_BADFORMAT, 0, "00wb" },
    { "sound format of 8 bytes", streamtypeAUDIO, 56, 8, AVIERR_BADFORMAT, 0, "00wb" },
    { "sound without a format", streamtypeAUDIO, 56, 0, AVIERR_BADFORMAT, 0, "00wb" },
    { "other list in place of the stream", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .ListType = "odml" },
    { "other list before the stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .Before = "LIST" },
    { "padding before the stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .Before = "JUNK" },
    { "other chunk before the stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .Before = "abcd" },
    { "one stream of two", streamtypeVIDEO, 56, 40, AVIERR_FILEREAD, 0, "00db", .Streams = 2 },
    { "two streams", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .Streams = 2, .Lists = 2, .Read = AVIERR_FILEREAD },
    { "data of a missing stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, .Chunk = "01db" },
    { "data of a far stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, .Chunk = "09db" },
    { "padding in the data", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, .Chunk = "JUNK" },
    { "index of a missing stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "01db", .Read = AVIERR_FILEREAD },
    { "palette changes", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 8, .ExtraFormat = 1024, .PaletteChanges = 3, .Flags = AVISF_VIDEO_PALCHANGES },
    { "palette changes without their flag", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 8, .ExtraFormat = 1024, .PaletteChanges = 1 },
    { "palette changes without an index", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, .BitCount = 8, .ExtraFormat = 1024, .PaletteChanges = 2, .Flags = AVISF_VIDEO_PALCHANGES },
    { "palette flag without a change", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 8, .ExtraFormat = 1024, .Flags = AVISF_VIDEO_PALCHANGES },
    { "index of a far stream", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "09db", .Read = AVIERR_FILEREAD },
};

static BYTE Image[8192];
static DWORD ImageSize;

static VOID
Append(const void *Data, DWORD Size)
{
    memcpy(Image + ImageSize, Data, Size);
    ImageSize += Size;
}

static VOID
AppendDword(DWORD Value)
{
    Append(&Value, sizeof(Value));
}

static DWORD
OpenChunk(PCSTR Id, PCSTR Type)
{
    DWORD Start = ImageSize;

    Append(Id, 4);
    AppendDword(0);
    if (Type)
        Append(Type, 4);
    return Start;
}

static VOID
CloseChunk(DWORD Start)
{
    DWORD Size = ImageSize - Start - 8;

    memcpy(Image + Start + 4, &Size, sizeof(Size));
    if (Size & 1)
        Append("", 1);
}

static VOID
AppendFrame(PCSTR Id, DWORD Size)
{
    BYTE Frame[FRAME_SIZE] = { 0 };
    DWORD Start = OpenChunk(Id, NULL);

    Append(Frame, Size);
    CloseChunk(Start);
}

static VOID
AppendEntry(PCSTR Id, DWORD Flags, DWORD Offset, DWORD Size)
{
    Append(Id, 4);
    AppendDword(Flags);
    AppendDword(Offset);
    AppendDword(Size);
}

static VOID
AppendHeader(const AVI_CASE *Case, const void *Header)
{
    DWORD Chunk = OpenChunk("strh", NULL);

    Append(Header, Case->HeaderSize);
    CloseChunk(Chunk);
}

static DWORD
GetLength(const AVI_CASE *Case)
{
    if (Case->Length)
        return Case->Length;
    return Case->StreamType == streamtypeAUDIO ? FRAME_SIZE / 4 : 1;
}

static VOID
BuildFile(const AVI_CASE *Case)
{
    const DWORD MainHeader[14] = { 100000, 640, 0, Case->IndexChunk ? 0x10 : 0, 1, 0,
                                   Case->Streams ? Case->Streams : 1, 0, 4, 4 };
    const BOOL Audio = Case->StreamType == streamtypeAUDIO;
    const DWORD StreamHeader[14] = { Case->StreamType, 0, Case->Flags, 0, 0,
                                     1, Audio ? 8000 : 10, 0, GetLength(Case),
                                     FRAME_SIZE, 0, Audio ? 4 : 0, 0, 0x00040004 };
    const BITMAPINFOHEADER Video = { sizeof(Video), 4, 4, 1,
                                     Case->BitCount == NO_BITS ? 0 : Case->BitCount ? Case->BitCount : 32, Case->Compression,
                                     FRAME_SIZE, 0, 0, Case->Colors };
    const BYTE Palette[1028] = { 0 };
    const WAVEFORMATEX Sound = { WAVE_FORMAT_PCM, 2, 8000, 32000, 4, 16 };
    DWORD Riff, Headers, Stream, Movie, Chunk, i;

    ImageSize = 0;
    Riff = OpenChunk("RIFF", "AVI ");
    Headers = OpenChunk("LIST", "hdrl");
    Chunk = OpenChunk("avih", NULL);
    Append(MainHeader, sizeof(MainHeader));
    CloseChunk(Chunk);
    if (Case->Before)
        AppendFrame(Case->Before, Case->BeforeSize ? Case->BeforeSize : FRAME_SIZE);
    for (i = 0; i < (Case->Lists ? Case->Lists : 1); i++)
    {
        Stream = OpenChunk("LIST", Case->ListType ? Case->ListType : "strl");
        AppendHeader(Case, StreamHeader);
        if (Case->FormatSize)
        {
            Chunk = OpenChunk("strf", NULL);
            if (Audio)
                Append(&Sound, Case->FormatSize);
            else
                Append(&Video, Case->FormatSize);
            Append(Palette, Case->ExtraFormat);
            CloseChunk(Chunk);
        }
        if (Case->StreamName)
        {
            Chunk = OpenChunk("strn", NULL);
            Append(Case->StreamName, Case->StreamNameSize);
            CloseChunk(Chunk);
        }
        CloseChunk(Stream);
    }
    CloseChunk(Headers);

    Movie = OpenChunk("LIST", "movi");
    for (i = 0; i < Case->PaletteChanges; i++)
        AppendFrame("00pc", 8);
    AppendFrame(Audio ? "00wb" : "00db", FRAME_SIZE);
    if (Case->Chunk)
        AppendFrame(Case->Chunk, FRAME_SIZE);
    CloseChunk(Movie);

    if (Case->IndexChunk)
    {
        Chunk = OpenChunk("idx1", NULL);
        for (i = 0; i < Case->PaletteChanges; i++)
            AppendEntry("00pc", AVIIF_NOTIME, 4 + 16 * i, 8);
        AppendEntry(Case->IndexChunk, AVIIF_KEYFRAME, 4 + 16 * i, FRAME_SIZE);
        CloseChunk(Chunk);
    }
    CloseChunk(Riff);
}
