/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Video files with palette changes and records, and edited streams made of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define FRAME_BYTES 16
#define RECORDS 3
#define SOUND_SAMPLES 40
#define VIDEO_INDEX "00db 00pc 00pc 00db 00dc 00pc 00db"
#define UPDATED_INDEX VIDEO_INDEX " 00db 00pc 00db"
#define RECORD_INDEX "00db 01wb rec  00pc 00db 01wb rec  00pc 00db 01wb"

typedef struct _PALETTE_FORMAT
{
    BITMAPINFOHEADER Header;
    RGBQUAD Colors[4];
} PALETTE_FORMAT;

typedef struct _PARTIAL_CHANGE
{
    BYTE First;
    BYTE Count;
    BYTE Red[4];
} PARTIAL_CHANGE;

typedef struct _HEADER_CASE
{
    DWORD Size;
    DWORD Colors;
    HRESULT Open;
} HEADER_CASE;

typedef struct _FOUND_SAMPLE
{
    LONG Position;
    LONG Flags;
    LONG Found;
} FOUND_SAMPLE;

typedef struct _EDIT_STEP
{
    CHAR Action;
    LONG Start;
    LONG Length;
    LONG From;
    PCSTR Frames;
    PCSTR Part;
    LONG Edits;
    LONG Formats;
} EDIT_STEP;

/* The last change of the video sets some of the four colors */
static const PARTIAL_CHANGE PartialChanges[] =
{
    { 0, 4, { 0xA0, 0xA1, 0xA2, 0xA3 } },
    { 1, 2, { 0x70, 0xA0, 0xA1, 0x73 } },
    { 0, 1, { 0xA0, 0x71, 0x72, 0x73 } },
    { 3, 200, { 0x70, 0x71, 0x72, 0x73 } },
    { 200, 4, { 0x70, 0x71, 0x72, 0x73 } },
    { 0, 0, { 0x70, 0x71, 0x72, 0x73 } },
};

/* What a file may say about the header in front of its palette */
static const HEADER_CASE HeaderCases[] =
{
    { 44, 3, AVIERR_OK },
    { 48, 2, AVIERR_OK },
    { 0, 4, AVIERR_FILEREAD },
    { 12, 4, AVIERR_FILEREAD },
    { 36, 4, AVIERR_FILEREAD },
    { 44, 4, AVIERR_FILEREAD },
    { sizeof(PALETTE_FORMAT), 4, AVIERR_FILEREAD },
    { 0x100, 1, AVIERR_FILEREAD },
    { 0x7FFFFFF0, 4, AVIERR_FILEREAD },
    { 0xFFFFFFF0, 4, AVIERR_FILEREAD },
};

static BOOL Plain;

static LONG
FormatSize(VOID)
{
    return Plain ? sizeof(BITMAPINFOHEADER) : sizeof(PALETTE_FORMAT);
}

static VOID
SetPalette(PALETTE_FORMAT *Format, BYTE Base)
{
    ULONG i;

    memset(Format, 0, sizeof(*Format));
    Format->Header.biSize = sizeof(Format->Header);
    Format->Header.biWidth = Format->Header.biHeight = 4;
    Format->Header.biPlanes = 1;
    Format->Header.biBitCount = 8;
    Format->Header.biSizeImage = FRAME_BYTES;
    if (Plain)
    {
        Format->Header.biWidth = 1;
        Format->Header.biBitCount = 24;
        return;
    }
    Format->Header.biClrUsed = ARRAYSIZE(Format->Colors);
    for (i = 0; i < ARRAYSIZE(Format->Colors); i++)
    {
        Format->Colors[i].rgbRed = (BYTE)(Base + i);
        Format->Colors[i].rgbGreen = (BYTE)(Base + 0x10 + i);
        Format->Colors[i].rgbBlue = (BYTE)(Base + 0x20 + i);
    }
}

static VOID
WritePalette(PAVISTREAM Stream, LONG Position, BYTE Base)
{
    PALETTE_FORMAT Format;
    HRESULT Result;

    SetPalette(&Format, Base);
    Result = AVIStreamSetFormat(Stream, Position, &Format, FormatSize());
    CHECK(Result == AVIERR_OK, "palette %#x at %d: 0x%x\n", Base, (int)Position, (unsigned)Result);
}

static VOID
WriteFrame(PAVISTREAM Stream, LONG Position, CHAR Letter, DWORD Flags)
{
    BYTE Frame[FRAME_BYTES];
    HRESULT Result;

    memset(Frame, Letter, sizeof(Frame));
    Result = AVIStreamWrite(Stream, Position, 1, Frame, sizeof(Frame), Flags, NULL, NULL);
    CHECK(Result == AVIERR_OK, "frame %c: 0x%x\n", Letter, (unsigned)Result);
}

static VOID
CheckFormat(PCSTR Name, PAVISTREAM Stream, LONG Position, BYTE Base, HRESULT Expected)
{
    PALETTE_FORMAT Format, Wanted;
    LONG Size = sizeof(Format);
    HRESULT Result;

    memset(&Format, 0xEE, sizeof(Format));
    SetPalette(&Wanted, Base);
    Result = AVIStreamReadFormat(Stream, Position, &Format, &Size);
    CHECK(Result == Expected, "%s: format %d returned 0x%x\n", Name, (int)Position, (unsigned)Result);
    if (FAILED(Expected))
        return;
    CHECK(Size == FormatSize(), "%s: format %d has %d bytes\n", Name, (int)Position, (int)Size);
    CHECK(!memcmp(&Format, &Wanted, FormatSize()), "%s: format %d has the colors %02x %02x %02x %02x, not %02x\n", Name,
          (int)Position, Format.Colors[0].rgbRed, Format.Colors[1].rgbRed, Format.Colors[2].rgbRed, Format.Colors[3].rgbRed, Base);
}

static VOID
CheckChange(PCSTR Name, PAVISTREAM Stream, LONG Position, LONG Next, LONG Previous)
{
    LONG Found;

    Found = AVIStreamFindSample(Stream, Position, FIND_NEXT | FIND_FORMAT);
    CHECK(Found == Next, "%s: change %d after %d, not %d\n", Name, (int)Found, (int)Position, (int)Next);
    Found = AVIStreamFindSample(Stream, Position, FIND_PREV | FIND_FORMAT);
    CHECK(Found == Previous, "%s: change %d before %d, not %d\n", Name, (int)Found, (int)Position, (int)Previous);
}

static VOID
CheckFound(PCSTR Name, PAVISTREAM Stream, const FOUND_SAMPLE *Samples, ULONG Count)
{
    LONG Found;

    for (; Count; Count--, Samples++)
    {
        Found = AVIStreamFindSample(Stream, Samples->Position, Samples->Flags);
        CHECK(Found == Samples->Found, "%s: flags %#x at %d: found %d, not %d\n", Name, (unsigned)Samples->Flags,
              (int)Samples->Position, (int)Found, (int)Samples->Found);
    }
}

static VOID
CheckIndex(PCSTR Name, const BYTE *Data, DWORD Size, PCSTR Expected)
{
    DWORD i, Id, Length, Movie = 0, Count = 0;
    const DWORD *Entry;

    for (i = 12; i + 8 <= Size; i += 8 + ((Length + 1) & ~1))
    {
        memcpy(&Id, Data + i, sizeof(Id));
        memcpy(&Length, Data + i + 4, sizeof(Length));
        if (Id == mmioFOURCC('L', 'I', 'S', 'T') && !memcmp(Data + i + 8, "movi", 4))
            Movie = i + 8;
        if (Id != mmioFOURCC('i', 'd', 'x', '1'))
            continue;
        for (Entry = (const DWORD *)(Data + i + 8); Count < Length / 16; Count++, Entry += 4)
        {
            CHECK(strlen(Expected) >= Count * 5 + 4 && !memcmp(Entry, Expected + Count * 5, 4), "%s: entry %u is %.4s\n", Name,
                  (unsigned)Count, (const char *)Entry);
            CHECK(Entry[2] < Size && Movie + Entry[2] + 8 <= Size && !memcmp(Data + Movie + Entry[2], *Entry == listtypeAVIRECORD ? "LI" : (const char *)Entry, 2) &&
                  !memcmp(Data + Movie + Entry[2] + 4, &Entry[3], 4), "%s: entry %u: offset %u, size %u\n", Name, (unsigned)Count,
                  (unsigned)Entry[2], (unsigned)Entry[3]);
        }
        CHECK(Count == (strlen(Expected) + 1) / 5, "%s: %u entries\n", Name, (unsigned)Count);
        return;
    }
    CHECK(0, "%s: no index\n", Name);
}

static PAVISTREAM
CreateVideo(PAVIFILE File)
{
    AVISTREAMINFOW Info = { streamtypeVIDEO };
    PAVISTREAM Stream = NULL;
    HRESULT Result;

    Info.dwScale = 1;
    Info.dwRate = 25;
    Info.dwSuggestedBufferSize = FRAME_BYTES;
    Result = AVIFileCreateStreamW(File, &Stream, &Info);
    CHECK(Result == AVIERR_OK, "video stream: 0x%x\n", (unsigned)Result);
    return Stream;
}

/* Frame a has palette 10, b and c have palette 70, d has palette a0 */
static VOID
WriteVideo(PAVIFILE File, BOOL Delta)
{
    PAVISTREAM Stream = CreateVideo(File);
    LONG i;

    if (!Stream)
        return;
    WritePalette(Stream, 0, 0x10);
    WriteFrame(Stream, 0, 'a', AVIIF_KEYFRAME);
    WritePalette(Stream, 1, 0x40);
    WritePalette(Stream, 1, 0x70);
    WriteFrame(Stream, 1, 'b', AVIIF_KEYFRAME);
    WriteFrame(Stream, 2, 'c', Delta ? 0 : AVIIF_KEYFRAME);
    WritePalette(Stream, 3, 0xA0);
    WriteFrame(Stream, 3, 'd', AVIIF_KEYFRAME);
    for (i = 0; i <= 4; i++)
    {
        CheckFormat("while writing", Stream, i, 0x10, AVIERR_OK);
        CheckChange("while writing", Stream, i, i ? -1 : 0, i < 4 ? 0 : -1);
    }
    AVIStreamRelease(Stream);
}

static VOID
CheckReadVideo(PAVISTREAM Stream)
{
    static const FOUND_SAMPLE KeyFrames[] =
    {
        { 2, FIND_PREV | FIND_KEY, 1 },
        { 2, FIND_NEXT | FIND_KEY, 3 },
        { 2, FIND_PREV | FIND_ANY, 2 },
        { 3, 0, 3 },
        { 2, 0, 1 },
    };
    static const struct { BYTE Base; LONG Next, Previous; } Expected[] =
    {
        { 0x10, 1, -1 },
        { 0x70, 3, 1 },
        { 0x70, 3, 1 },
        { 0xA0, -1, 3 },
        { 0x10, -1, -1 },
    };
    LONG i;

    for (i = 0; i < (LONG)ARRAYSIZE(Expected); i++)
    {
        CheckFormat("read file", Stream, i, Expected[i].Base, AVIERR_OK);
        CheckChange("read file", Stream, i, Expected[i].Next, Expected[i].Previous);
    }
    CheckFound("video", Stream, KeyFrames, ARRAYSIZE(KeyFrames));
}

static VOID
UpdateVideo(PAVISTREAM Stream)
{
    WriteFrame(Stream, 4, 'e', AVIIF_KEYFRAME);
    WritePalette(Stream, 5, 0xD0);
    WriteFrame(Stream, 5, 'f', AVIIF_KEYFRAME);
    CheckChange("updated file", Stream, 3, 5, 3);
    CheckChange("updated file", Stream, 5, -1, 5);
}

static VOID
CheckUpdatedVideo(PAVISTREAM Stream)
{
    CHECK(AVIStreamLength(Stream) == 6, "updated file: %d frames\n", (int)AVIStreamLength(Stream));
    CheckFormat("updated file", Stream, 0, 0x10, AVIERR_OK);
    CheckFormat("updated file", Stream, 4, 0xA0, AVIERR_OK);
    CheckFormat("updated file", Stream, 5, 0xD0, AVIERR_OK);
    CheckChange("updated file", Stream, 4, 5, 3);
}

static VOID
SetPartialChange(PBYTE Data, DWORD Size, const PARTIAL_CHANGE *Change)
{
    DWORD i, Found = 0;

    for (i = 0; i + 10 <= Size && memcmp(Data + i, "idx1", 4); i++)
        if (!memcmp(Data + i, "00pc", 4))
            Found = i + 8;
    CHECK(Found != 0, "no palette change\n");
    Data[Found] = Change->First;
    Data[Found + 1] = Change->Count;
}

static VOID
CheckPartialChange(PAVISTREAM Stream, const PARTIAL_CHANGE *Change)
{
    PALETTE_FORMAT Format;
    LONG Size = sizeof(Format);
    HRESULT Result;

    CheckFormat("partial change", Stream, 2, 0x70, AVIERR_OK);
    Result = AVIStreamReadFormat(Stream, 3, &Format, &Size);
    CHECK(Result == AVIERR_OK, "partial change: format returned 0x%x\n", (unsigned)Result);
    CHECK(Format.Colors[0].rgbRed == Change->Red[0] && Format.Colors[1].rgbRed == Change->Red[1] &&
          Format.Colors[2].rgbRed == Change->Red[2] && Format.Colors[3].rgbRed == Change->Red[3],
          "change of %u colors from %u: %02x %02x %02x %02x\n", Change->Count, Change->First, Format.Colors[0].rgbRed,
          Format.Colors[1].rgbRed, Format.Colors[2].rgbRed, Format.Colors[3].rgbRed);
    Size = sizeof(Format) - 1;
    Result = AVIStreamReadFormat(Stream, 3, &Format, &Size);
    CHECK(Result == AVIERR_BUFFERTOOSMALL && Size == sizeof(Format), "short buffer: 0x%x, %d bytes\n", (unsigned)Result, (int)Size);
}

static VOID
SetHeader(PBYTE Data, DWORD Size, const HEADER_CASE *Case)
{
    DWORD i;

    for (i = 0; i + 8 + sizeof(PALETTE_FORMAT) <= Size && memcmp(Data + i, "strf", 4); i++)
        ;
    CHECK(i + 8 + sizeof(PALETTE_FORMAT) <= Size, "no format\n");
    memcpy(Data + i + 8, &Case->Size, sizeof(Case->Size));
    memcpy(Data + i + 8 + FIELD_OFFSET(BITMAPINFOHEADER, biClrUsed), &Case->Colors, sizeof(Case->Colors));
    SetPartialChange(Data, Size, &PartialChanges[1]);
}

static VOID
CheckHeader(PAVISTREAM Stream, const HEADER_CASE *Case)
{
    BYTE Data[sizeof(PALETTE_FORMAT) + 0x200];
    LONG Size = sizeof(PALETTE_FORMAT);
    const RGBQUAD *Colors = (const RGBQUAD *)(Data + Case->Size);
    HRESULT Result;
    ULONG i;

    memset(Data, 0xEE, sizeof(Data));
    Result = AVIStreamReadFormat(Stream, 3, Data, &Size);
    CHECK(Result == AVIERR_OK, "header of %u bytes: format returned 0x%x\n", (unsigned)Case->Size, (unsigned)Result);
    CHECK(Size == sizeof(PALETTE_FORMAT), "header of %u bytes: %d bytes of format\n", (unsigned)Case->Size, (int)Size);
    for (i = sizeof(PALETTE_FORMAT); i < sizeof(Data) && Data[i] == 0xEE; i++)
        ;
    CHECK(i == sizeof(Data), "header of %u bytes: byte %u changed\n", (unsigned)Case->Size, (unsigned)i);
    CHECK((Colors[1].rgbRed == 0xA0) == (Case->Colors == 3), "header of %u bytes: color %02x\n", (unsigned)Case->Size, Colors[1].rgbRed);
}

static VOID
WriteRecords(PAVIFILE File, BOOL Close)
{
    static const PCMWAVEFORMAT Sound = { { WAVE_FORMAT_PCM, 1, 1000, 2000, 2 }, 16 };
    AVISTREAMINFOW Info = { streamtypeAUDIO };
    PAVISTREAM Video = CreateVideo(File), Audio = NULL;
    BYTE Data[SOUND_SAMPLES * 2] = { 0 };
    HRESULT Result;
    LONG i;

    Info.dwScale = Info.dwSampleSize = 2;
    Info.dwRate = 2000;
    Info.dwSuggestedBufferSize = sizeof(Data);
    Result = AVIFileCreateStreamW(File, &Audio, &Info);
    CHECK(Result == AVIERR_OK, "sound stream: 0x%x\n", (unsigned)Result);
    if (!Video || !Audio)
        return;
    WritePalette(Video, 0, 0x10);
    Result = AVIStreamSetFormat(Audio, 0, (LPVOID)&Sound, sizeof(Sound));
    CHECK(Result == AVIERR_OK, "sound format: 0x%x\n", (unsigned)Result);
    for (i = 0; i < RECORDS; i++)
    {
        if (i)
            WritePalette(Video, i, (BYTE)(0x30 * i));
        WriteFrame(Video, i, (CHAR)('a' + i), AVIIF_KEYFRAME);
        Result = AVIStreamWrite(Audio, i * SOUND_SAMPLES, SOUND_SAMPLES, Data, sizeof(Data), AVIIF_KEYFRAME, NULL, NULL);
        CHECK(Result == AVIERR_OK, "sound %d: 0x%x\n", (int)i, (unsigned)Result);
        if (i < RECORDS - 1 || Close)
        {
            Result = AVIFileEndRecord(File);
            CHECK(Result == AVIERR_OK, "record %d: 0x%x\n", (int)i, (unsigned)Result);
        }
    }
    AVIStreamRelease(Video);
    AVIStreamRelease(Audio);
}

static VOID
CheckReadSound(PAVISTREAM Stream)
{
    static const FOUND_SAMPLE Samples[] =
    {
        { 50, FIND_PREV | FIND_KEY, 50 },
        { 50, FIND_NEXT | FIND_KEY, 50 },
        { 50, FIND_PREV | FIND_ANY, 50 },
        { 119, FIND_PREV | FIND_KEY, 119 },
    };

    CHECK(AVIStreamLength(Stream) == RECORDS * SOUND_SAMPLES, "sound: %d samples\n", (int)AVIStreamLength(Stream));
    CheckFound("sound", Stream, Samples, ARRAYSIZE(Samples));
}

static VOID
CheckFrames(PCSTR Name, PAVISTREAM Stream, PCSTR Frames)
{
    const LONG Count = strlen(Frames);
    BYTE Frame[FRAME_BYTES];
    LONG i, Bytes, Samples;
    HRESULT Result;

    CHECK(AVIStreamLength(Stream) == Count, "%s: %d frames\n", Name, (int)AVIStreamLength(Stream));
    for (i = 0; i < Count; i++)
    {
        memset(Frame, 0, sizeof(Frame));
        Bytes = Samples = 0;
        Result = AVIStreamRead(Stream, i, 1, Frame, sizeof(Frame), &Bytes, &Samples);
        CHECK(Result == AVIERR_OK && Bytes == FRAME_BYTES && Samples == 1, "%s: frame %d returned 0x%x, %d bytes, %d samples\n", Name,
              (int)i, (unsigned)Result, (int)Bytes, (int)Samples);
        CHECK(Frame[0] == Frames[i] && Frame[FRAME_BYTES - 1] == Frames[i], "%s: frame %d is %#x\n", Name, (int)i, Frame[0]);
        CheckFormat(Name, Stream, i, Frames[i] == 'a' ? 0x10 : Frames[i] == 'd' ? 0xA0 : 0x70, AVIERR_OK);
        CheckChange(Name, Stream, i, -1, 0);
    }
    CheckFormat(Name, Stream, Count, 0, AVIERR_BADPARAM);
    CheckChange(Name, Stream, Count, -1, -1);
}

static VOID
CheckCounts(PCSTR Name, PAVISTREAM Stream, LONG Edits, LONG Formats, DWORD Flags)
{
    AVISTREAMINFOW Info = { 0 };
    HRESULT Result;

    Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
    CHECK(Result == AVIERR_OK, "%s: information returned 0x%x\n", Name, (unsigned)Result);
    CHECK((LONG)Info.dwEditCount == Edits, "%s: %u edits, not %d\n", Name, (unsigned)Info.dwEditCount, (int)Edits);
    CHECK((LONG)Info.dwFormatChangeCount == Formats, "%s: %u format changes, not %d\n", Name, (unsigned)Info.dwFormatChangeCount,
          (int)Formats);
    CHECK(Info.dwFlags == Flags, "%s: flags %#x\n", Name, (unsigned)Info.dwFlags);
}

/* Cut (c), copy (k), paste the last part (p) or the source (s) */
static VOID
CheckEdits(PCSTR Case, PAVISTREAM Source, const EDIT_STEP *Step)
{
    PAVISTREAM Stream = NULL, Part = NULL, Copy = NULL;
    DWORD Flags = Plain ? 0 : AVISTREAMINFO_FORMATCHANGES;
    CHAR Name[80];
    HRESULT Result;
    LONG Start, Length;
    ULONG i;

    Result = CreateEditableStream(&Stream, Source);
    CHECK(Result == AVIERR_OK, "%s: no edited stream: 0x%x\n", Case, (unsigned)Result);
    if (FAILED(Result))
        return;
    CheckCounts(Case, Stream, 0, 0, Flags);
    for (i = 1; Step->Action; i++, Step++)
    {
        sprintf(Name, "%s, step %u", Case, (unsigned)i);
        Start = Step->Start;
        Length = Step->Length;
        if (Step->Action == 'c' || Step->Action == 'k')
        {
            if (Part)
                AVIStreamRelease(Part);
            Part = NULL;
            Result = Step->Action == 'c' ? EditStreamCut(Stream, &Start, &Length, &Part) : EditStreamCopy(Stream, &Start, &Length, &Part);
        }
        else
        {
            Result = EditStreamPaste(Stream, &Start, &Length, Step->Action == 'p' ? Part : Source, Step->From, Step->Length);
            Flags = AVISTREAMINFO_FORMATCHANGES;
        }
        CHECK(Result == AVIERR_OK, "%s returned 0x%x\n", Name, (unsigned)Result);
        if (FAILED(Result))
            break;
        CHECK(Start == Step->Start, "%s: start %d\n", Name, (int)Start);
        if (Step->Length > 0)
            CHECK(Length == Step->Length, "%s: length %d\n", Name, (int)Length);
        CheckCounts(Name, Stream, Step->Edits, Plain ? 0 : Step->Formats, Flags);
        CheckFrames(Name, Stream, Step->Frames);
        if (Step->Part)
        {
            strcat(Name, " part");
            CheckFrames(Name, Part, Step->Part);
        }
    }

    Result = EditStreamClone(Stream, &Copy);
    CHECK(Result == AVIERR_OK, "%s: clone returned 0x%x\n", Case, (unsigned)Result);
    if (SUCCEEDED(Result))
    {
        Start = 0;
        Length = 1;
        CheckCounts("clone", Copy, Step[-1].Edits, Plain ? 0 : Step[-1].Formats, Flags);
        Result = EditStreamCut(Copy, &Start, &Length, NULL);
        CHECK(Result == AVIERR_OK, "%s: cut of the clone returned 0x%x\n", Case, (unsigned)Result);
        CheckFrames("clone", Copy, Step[-1].Frames + 1);
        CheckFrames("cloned stream", Stream, Step[-1].Frames);
        AVIStreamRelease(Copy);
    }
    if (Part)
        AVIStreamRelease(Part);
    AVIStreamRelease(Stream);
}

static VOID
CheckEditedStreams(PAVISTREAM Source)
{
    static const EDIT_STEP Moves[] =
    {
        { 'c', 0, 1, 0, "bcd", "a", 1, 0 },
        { 'p', 3, -1, 0, "bcda", NULL, 2, 1 },
        { 'c', 1, 1, 0, "bda", "c", 3, 1 },
        { 'p', 0, -1, 0, "cbda", NULL, 4, 1 },
        { 'c', 0, 2, 0, "da", "cb", 5, 1 },
        { 'p', 1, -1, 0, "dcba", NULL, 6, 1 },
        { 'c', 2, 1, 0, "dca", "b", 7, 1 },
        { 0 }
    };
    static const EDIT_STEP LastFrame[] =
    {
        { 'c', 3, 1, 0, "abc", "d", 1, 0 },
        { 'c', 0, 1, 0, "bc", "a", 2, 0 },
        { 0 }
    };
    static const EDIT_STEP Splits[] =
    {
        { 's', 1, 2, 1, "abcbcd", NULL, 1, 1 },
        { 'k', 1, 3, 0, "abcbcd", "bcb", 1, 1 },
        { 'c', 2, 3, 0, "abd", "cbc", 2, 1 },
        { 'p', 1, -1, 0, "acbcbd", NULL, 3, 1 },
        { 's', 6, 4, 0, "acbcbdabcd", NULL, 4, 1 },
        { 'c', 1, 6, 0, "abcd", "cbcbda", 5, 1 },
        { 'p', 2, -1, 0, "abcbcbdacd", NULL, 6, 1 },
        { 0 }
    };

    CheckEdits("moves", Source, Moves);
    CheckEdits("last frame", Source, LastFrame);
    CheckEdits("splits", Source, Splits);
}

static VOID
CheckDeltaFrame(PAVISTREAM Source)
{
    static const struct { LONG Start, Length, CutStart, CutLength; HRESULT Result; LONG Frames, Formats; } Cuts[] =
    {
        { 1, 1, 1, 1, AVIERR_OK, 3, 1 },
        { 0, 3, 0, 3, AVIERR_OK, 1, 0 },
        { 2, 1, 2, 1, AVIERR_OK, 3, 0 },
        { 2, 9, 2, 2, AVIERR_OK, 2, 0 },
        { 1, -1, 1, 3, AVIERR_OK, 1, 0 },
        { 4, 1, 4, 1, AVIERR_BADPARAM, 4, 0 },
        { -1, 1, -1, 1, AVIERR_BADPARAM, 4, 0 },
    };
    PAVISTREAM Stream;
    LONG Start, Length;
    HRESULT Result;
    CHAR Name[20];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cuts); i++)
    {
        Stream = NULL;
        Result = CreateEditableStream(&Stream, Source);
        CHECK(Result == AVIERR_OK, "no edited stream: 0x%x\n", (unsigned)Result);
        if (FAILED(Result))
            return;
        sprintf(Name, "cut %u", (unsigned)i);
        Start = Cuts[i].Start;
        Length = Cuts[i].Length;
        Result = EditStreamCut(Stream, &Start, &Length, NULL);
        CHECK(Result == Cuts[i].Result, "%s returned 0x%x\n", Name, (unsigned)Result);
        CHECK(Start == Cuts[i].CutStart && Length == Cuts[i].CutLength, "%s: cut %d at %d\n", Name, (int)Length, (int)Start);
        CHECK(AVIStreamLength(Stream) == Cuts[i].Frames, "%s: %d frames\n", Name, (int)AVIStreamLength(Stream));
        CheckCounts(Name, Stream, SUCCEEDED(Cuts[i].Result) ? 1 : 0, Cuts[i].Formats, AVISTREAMINFO_FORMATCHANGES);
        AVIStreamRelease(Stream);
    }
}
