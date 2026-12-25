/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decode JPEG XR images whose headers disagree about the pixel layout, the size or the metadata length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <JXRGlue.h>
#include <stdint.h>

#define FILL 0x55
#define ROOM 0x40000

typedef struct
{
    struct WMPStream Stream;
    U8 *Data;
    size_t Size, Room, Position;
} MEMORY_STREAM;

static unsigned int Checks, Failures;

#define CHECK(Condition, ...) \
    do \
    { \
        Checks++; \
        if (!(Condition)) \
        { \
            Failures++; \
            printf("%s:%d: ", __func__, __LINE__); \
            printf(__VA_ARGS__); \
        } \
    } while (0)

static ERR StreamClose(struct WMPStream **Stream)
{
    *Stream = NULL;
    return WMP_errSuccess;
}

static Bool StreamEos(struct WMPStream *Stream)
{
    MEMORY_STREAM *Memory = (MEMORY_STREAM *)Stream;
    return Memory->Position >= Memory->Size;
}

static ERR StreamRead(struct WMPStream *Stream, void *Buffer, size_t Size)
{
    MEMORY_STREAM *Memory = (MEMORY_STREAM *)Stream;
    size_t Left = Memory->Position < Memory->Size ? Memory->Size - Memory->Position : 0;
    size_t Count = Size < Left ? Size : Left;

    memcpy(Buffer, Memory->Data + (Count ? Memory->Position : 0), Count);
    Memory->Position += Count;
    return Count == Size ? WMP_errSuccess : WMP_errFileIO;
}

static ERR StreamWrite(struct WMPStream *Stream, const void *Buffer, size_t Size)
{
    MEMORY_STREAM *Memory = (MEMORY_STREAM *)Stream;

    if (Memory->Position > Memory->Room || Size > Memory->Room - Memory->Position)
        return WMP_errFileIO;
    memcpy(Memory->Data + Memory->Position, Buffer, Size);
    Memory->Position += Size;
    if (Memory->Position > Memory->Size)
        Memory->Size = Memory->Position;
    return WMP_errSuccess;
}

static ERR StreamSetPos(struct WMPStream *Stream, size_t Position)
{
    ((MEMORY_STREAM *)Stream)->Position = Position;
    return WMP_errSuccess;
}

static ERR StreamGetPos(struct WMPStream *Stream, size_t *Position)
{
    *Position = ((MEMORY_STREAM *)Stream)->Position;
    return WMP_errSuccess;
}

static ERR StreamGetSize(struct WMPStream *Stream, size_t *Size)
{
    *Size = ((MEMORY_STREAM *)Stream)->Size;
    return WMP_errSuccess;
}

static void OpenStream(MEMORY_STREAM *Memory, size_t Room)
{
    memset(Memory, 0, sizeof(*Memory));
    Memory->Data = calloc(1, Room);
    Memory->Room = Room;
    Memory->Stream.Close = StreamClose;
    Memory->Stream.EOS = StreamEos;
    Memory->Stream.Read = StreamRead;
    Memory->Stream.Write = StreamWrite;
    Memory->Stream.SetPos = StreamSetPos;
    Memory->Stream.GetPos = StreamGetPos;
    Memory->Stream.GetSize = StreamGetSize;
}

static U32 Get(const U8 *Data, unsigned int Size)
{
    U32 Value = 0;

    while (Size--)
        Value = Value << 8 | Data[Size];
    return Value;
}

static void Put(U8 *Data, U32 Value, unsigned int Size)
{
    for (; Size--; Value >>= 8)
        *Data++ = (U8)Value;
}

static size_t RowBytes(const PKPixelInfo *Info, U32 Width)
{
    if (Info->cfColorFormat == YUV_420 || Info->cfColorFormat == YUV_422)
        return (size_t)((Width + 1) / 2) * (Info->cfColorFormat == YUV_420 ? 6 : 4);
    return ((size_t)Width * Info->cbitUnit + 7) / 8;
}

static BITSTREAMFORMAT BitstreamFormat = SPATIAL;
static void Encode(MEMORY_STREAM *Memory, const PKPixelFormatGUID *Format, COLORFORMAT Internal, U32 Width, U32 Height)
{
    CWMIStrCodecParam Parameters = { 0 };
    PKPixelInfo Info = { 0 };
    PKImageEncode *Encoder = NULL;
    size_t Stride;
    U8 *Pixels;
    ERR err;

    Info.pGUIDPixFmt = Format;
    err = PixelFormatLookup(&Info, LOOKUP_FORWARD);
    CHECK(!err, "unknown format\n");
    Stride = (size_t)(Width + 32) * ((Info.cbitUnit + 7) / 8);
    Pixels = malloc(Stride * (Height + 32));
    memset(Pixels, FILL, Stride * (Height + 32));
    OpenStream(Memory, ROOM);
    Parameters.cfColorFormat = Internal;
    Parameters.bdBitDepth = BD_LONG;
    Parameters.bfBitstreamFormat = BitstreamFormat;
    Parameters.olOverlap = BitstreamFormat == FREQUENCY ? OL_ONE : OL_NONE;
    Parameters.sbSubband = SB_ALL;
    Parameters.uiDefaultQPIndex = 1;
    Parameters.uiDefaultQPIndexAlpha = 1;
    Parameters.uAlphaMode = Info.grBit & PK_pixfmtHasAlpha ? 2 : 0;
    err = PKImageEncode_Create_WMP(&Encoder);
    if (!err)
        err = Encoder->Initialize(Encoder, &Memory->Stream, &Parameters, sizeof(Parameters));
    if (!err)
        err = Encoder->SetPixelFormat(Encoder, *Format);
    if (!err)
        err = Encoder->SetSize(Encoder, Width, Height);
    if (!err)
        err = Encoder->SetResolution(Encoder, 96, 96);
    if (!err)
        err = Encoder->WritePixels(Encoder, Height, Pixels, (U32)Stride);
    CHECK(!err, "encoding %ux%u returned %ld\n", Width, Height, err);
    if (Encoder)
        Encoder->Release(&Encoder);
    free(Pixels);
}

static U8 *FindEntry(MEMORY_STREAM *Memory, unsigned int Tag)
{
    U8 *Entry = Memory->Data + Get(Memory->Data + 4, 4);
    unsigned int Count = Get(Entry, 2);

    for (Entry += 2; Count--; Entry += 12)
        if (Get(Entry, 2) == Tag)
            return Entry;
    CHECK(0, "no tag %#x\n", Tag);
    abort();
}

static U8 *FindHeader(MEMORY_STREAM *Memory, unsigned int Tag)
{
    U8 *Header = Memory->Data + Get(FindEntry(Memory, Tag) + 8, 4);

    CHECK(!memcmp(Header, "WMPHOTO", 8), "no image header\n");
    CHECK(Header[10] & 0x80, "long sizes\n");
    return Header;
}

static void SetFormat(MEMORY_STREAM *Memory, const PKPixelFormatGUID *Format)
{
    memcpy(Memory->Data + Get(FindEntry(Memory, WMP_tagPixelFormat) + 8, 4), Format, sizeof(*Format));
}

static ERR Decode(MEMORY_STREAM *Memory, U8 **Pixels, size_t *Stride, U32 *Width, U32 *Height)
{
    PKImageDecode *Decoder = NULL;
    PKPixelFormatGUID Format;
    PKPixelInfo Info = { 0 };
    PKRect Rect = { 0 };
    ERR err;

    *Pixels = NULL;
    Memory->Position = 0;
    err = PKImageDecode_Create_WMP(&Decoder);
    if (!err)
        err = Decoder->Initialize(Decoder, &Memory->Stream);
    if (!err)
        err = Decoder->GetPixelFormat(Decoder, &Format);
    Info.pGUIDPixFmt = &Format;
    if (!err)
        err = PixelFormatLookup(&Info, LOOKUP_FORWARD);
    if (!err)
        err = Decoder->GetSize(Decoder, &Rect.Width, &Rect.Height);
    if (!err)
    {
        Decoder->WMP.wmiSCP.uAlphaMode = Info.grBit & PK_pixfmtHasAlpha ? 2 : 0;
        *Width = Rect.Width;
        *Height = Rect.Height;
        *Stride = ((size_t)Rect.Width * Info.cbitUnit + 7) / 8;
        *Pixels = calloc(Rect.Height, *Stride);
        err = Decoder->Copy(Decoder, &Rect, *Pixels, (U32)*Stride);
    }
    if (Decoder)
        Decoder->Release(&Decoder);
    return err;
}

static Bool ByteIsRight(const PKPixelInfo *Info, size_t Index, U8 Value)
{
    if (Info->cbitUnit == 32 && Info->cfColorFormat == CF_RGB && !(Info->grBit & PK_pixfmtHasAlpha) && Index % 4 == 3)
        return Value == (Info->bdBitDepth == BD_10 ? FILL & 0x3f : 0);
    return Value >= FILL - 1 && Value <= FILL + 1;
}

static void CheckDecode(MEMORY_STREAM *Memory, const PKPixelFormatGUID *Format, U32 Width, U32 Height, int Line)
{
    PKPixelInfo Info = { 0 };
    U32 w = 0, h = 0, x, y, Rows;
    size_t Stride = 0, Bytes;
    U8 *Pixels;
    ERR err;

    Info.pGUIDPixFmt = Format;
    PixelFormatLookup(&Info, LOOKUP_FORWARD);
    err = Decode(Memory, &Pixels, &Stride, &w, &h);
    CHECK(!err && w == Width && h == Height, "line %d: %ux%u returned %ld, %ux%u\n", Line, Width, Height, err, w, h);
    if (!err && w == Width && h == Height)
    {
        Bytes = Info.bdBitDepth == BD_1 ? Width / 8 : RowBytes(&Info, Width);
        Rows = Info.cfColorFormat == YUV_420 ? (Height + 1) / 2 : Height;
        for (y = 0; y < Rows; y++)
        {
            for (x = 0; x < Bytes && ByteIsRight(&Info, x, Pixels[y * Stride + x]); x++);
            if (x != Bytes)
                break;
        }
        CHECK(y == Rows, "line %d: %ux%u row %u byte %u is wrong\n", Line, Width, Height, y, y == Rows ? 0 : x);
    }
    free(Pixels);
}

static void CheckMetadata(U16 Tag, U16 Type, U32 Count)
{
    MEMORY_STREAM Memory;
    U8 *Entry;

    Encode(&Memory, &GUID_PKPixelFormat8bppGray, Y_ONLY, 32, 32);
    Entry = FindEntry(&Memory, WMP_tagWidthResolution);
    Put(Entry, Tag, 2);
    Put(Entry + 2, Type, 2);
    Put(Entry + 4, Count, 4);
    Put(Entry + 8, (U32)Memory.Size, 4);
    memset(Memory.Data + Memory.Size, FILL, 64);
    Memory.Size += 64;
    CheckDecode(&Memory, &GUID_PKPixelFormat8bppGray, 32, 32, 5000 + Type);
    free(Memory.Data);
}

static void TestMetadata(void)
{
    static const U32 Counts[] = { 0xffffffff, 0xfffffffe, 0x10000, 65, 64, 5, 1 };
    unsigned int i;

    for (i = 0; i < sizeof(Counts) / sizeof(Counts[0]); i++)
        CheckMetadata(WMP_tagImageDescription, WMP_typASCII, Counts[i]);
}

static void TestMetadataTypes(void)
{
    static const U16 Tags[] = { WMP_tagImageDescription, WMP_tagCaption, WMP_tagRatingValue, WMP_tagPageNumber };
    static const U32 Counts[] = { 0, 1, 2, 3, 5, 64, 65, 0xffffffff };
    unsigned int i, j, Type;

    for (i = 0; i < sizeof(Tags) / sizeof(Tags[0]); i++)
        for (j = 0; j < sizeof(Counts) / sizeof(Counts[0]); j++)
            for (Type = 0; Type <= 13; Type++)
                CheckMetadata(Tags[i], (U16)Type, Counts[j]);
}

static void TestQuantizer(void)
{
    MEMORY_STREAM Memory;
    size_t Stride;
    U32 Width, Height;
    U8 *Pixels;

    Encode(&Memory, &GUID_PKPixelFormat8bppGray, Y_ONLY, 33, 17);
    SetFormat(&Memory, &GUID_PKPixelFormat32bppGrayFloat);
    FindHeader(&Memory, WMP_tagImageOffset)[11] = Y_ONLY << 4 | BD_32F;
    Decode(&Memory, &Pixels, &Stride, &Width, &Height);
    free(Pixels);
    free(Memory.Data);
}

int main(int Count, char **Arguments)
{
    static const struct
    {
        const char *Name;
        void (*Function)(void);
    } Tests[] =
    {
        { "metadata", TestMetadata },
        { "types", TestMetadataTypes },
        { "quantizer", TestQuantizer },
    };
    unsigned int i;

    for (i = 0; i < sizeof(Tests) / sizeof(Tests[0]); i++)
        if (Count < 2 || !strcmp(Arguments[1], Tests[i].Name))
        {
            BitstreamFormat = SPATIAL;
            Tests[i].Function();
            BitstreamFormat = FREQUENCY;
            Tests[i].Function();
        }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures || !Checks;
}
