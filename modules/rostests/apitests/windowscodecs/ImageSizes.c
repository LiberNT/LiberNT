/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test images whose declared sizes do not fit the data or 32 bits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <initguid.h>
#include <wincodecsdk.h>

#define FILL 0x55

typedef struct _BUFFER
{
    BYTE *Data;
    ULONG Size;
    ULONG Room;
} BUFFER;

static IWICImagingFactory *Factory;

static void Append(BUFFER *Buffer, const void *Data, ULONG Size)
{
    if (Buffer->Size + Size > Buffer->Room)
    {
        Buffer->Room = (Buffer->Size + Size) * 2;
        Buffer->Data = realloc(Buffer->Data, Buffer->Room);
    }
    if (Data)
        memcpy(Buffer->Data + Buffer->Size, Data, Size);
    else
        memset(Buffer->Data + Buffer->Size, FILL, Size);
    Buffer->Size += Size;
}

static void AppendByte(BUFFER *Buffer, BYTE Value)
{
    Append(Buffer, &Value, sizeof(Value));
}

static void AppendShort(BUFFER *Buffer, USHORT Value)
{
    Append(Buffer, &Value, sizeof(Value));
}

static void AppendLong(BUFFER *Buffer, ULONG Value)
{
    Append(Buffer, &Value, sizeof(Value));
}

static void AppendBigLong(BUFFER *Buffer, ULONG Value)
{
    AppendLong(Buffer, _byteswap_ulong(Value));
}

static void FreeBuffer(BUFFER *Buffer)
{
    free(Buffer->Data);
    memset(Buffer, 0, sizeof(*Buffer));
}

static IStream *CreateStream(const void *Data, ULONG Size)
{
    HGLOBAL Memory = GlobalAlloc(GMEM_MOVEABLE, Size);
    IStream *Stream = NULL;
    HRESULT hr;

    memcpy(GlobalLock(Memory), Data, Size);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %#lx\n", hr);
    return Stream;
}

static void CheckHeaps(void)
{
    HANDLE Heaps[64];
    DWORD Count, i;

    Count = GetProcessHeaps(ARRAY_SIZE(Heaps), Heaps);
    ok(Count && Count <= ARRAY_SIZE(Heaps), "%lu heaps\n", Count);
    for (i = 0; i < min(Count, ARRAY_SIZE(Heaps)); i++)
        ok(HeapValidate(Heaps[i], 0, NULL), "Heap %lu is damaged\n", i);
}

static HRESULT OpenFrame(const BUFFER *Image, IWICBitmapFrameDecode **Frame)
{
    IWICBitmapDecoder *Decoder = NULL;
    IStream *Stream = CreateStream(Image->Data, Image->Size);
    HRESULT hr;

    *Frame = NULL;
    hr = IWICImagingFactory_CreateDecoderFromStream(Factory, Stream, NULL, WICDecodeMetadataCacheOnDemand, &Decoder);
    if (SUCCEEDED(hr))
    {
        hr = IWICBitmapDecoder_GetFrame(Decoder, 0, Frame);
        IWICBitmapDecoder_Release(Decoder);
    }
    IStream_Release(Stream);
    return hr;
}

static HRESULT CopyFirstRow(IWICBitmapFrameDecode *Frame, UINT Stride)
{
    WICRect Rect = { 0, 0, 1, 1 };
    BYTE *Row = malloc(Stride);
    HRESULT hr;

    hr = IWICBitmapFrameDecode_CopyPixels(Frame, &Rect, Stride, Stride, Row);
    free(Row);
    return hr;
}

static ULONG Crc(const BYTE *Data, ULONG Size)
{
    ULONG Value = ~0u, i;

    while (Size--)
    {
        Value ^= *Data++;
        for (i = 0; i < 8; i++)
            Value = (Value >> 1) ^ (Value & 1 ? 0xedb88320 : 0);
    }
    return ~Value;
}

static void AppendChunk(BUFFER *Image, const char *Type, const BUFFER *Body)
{
    ULONG Start;

    AppendBigLong(Image, Body->Size);
    Start = Image->Size;
    Append(Image, Type, 4);
    if (Body->Size)
        Append(Image, Body->Data, Body->Size);
    AppendBigLong(Image, Crc(Image->Data + Start, Image->Size - Start));
}

static void AppendPngHeader(BUFFER *Image, ULONG Width, ULONG Height, BYTE Depth, BYTE Color, BYTE Interlace)
{
    static const BYTE Signature[] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    BUFFER Body = { 0 };

    Append(Image, Signature, sizeof(Signature));
    AppendBigLong(&Body, Width);
    AppendBigLong(&Body, Height);
    AppendByte(&Body, Depth);
    AppendByte(&Body, Color);
    AppendByte(&Body, 0);
    AppendByte(&Body, 0);
    AppendByte(&Body, Interlace);
    AppendChunk(Image, "IHDR", &Body);
    FreeBuffer(&Body);
}

static ULONG Adler(const BUFFER *Rows)
{
    ULONG a = 1, b = 0, i;

    for (i = 0; i < Rows->Size; i++)
    {
        a = (a + Rows->Data[i]) % 65521;
        b = (b + a) % 65521;
    }
    return b << 16 | a;
}

static void BuildPng(BUFFER *Image, ULONG Width, ULONG Height, BYTE Depth, BYTE Color, BYTE Interlace,
                     ULONG RowSize, ULONG RowCount)
{
    BUFFER Rows = { 0 }, Body = { 0 }, Empty = { 0 };
    ULONG Offset, Chunk;

    AppendPngHeader(Image, Width, Height, Depth, Color, Interlace);
    while (RowCount--)
    {
        AppendByte(&Rows, 0);
        Append(&Rows, NULL, RowSize);
    }
    AppendShort(&Body, 0x0178);
    for (Offset = 0; Offset < Rows.Size; Offset += Chunk)
    {
        Chunk = min(Rows.Size - Offset, 0xffff);
        AppendByte(&Body, Offset + Chunk == Rows.Size);
        AppendShort(&Body, (USHORT)Chunk);
        AppendShort(&Body, (USHORT)~Chunk);
        Append(&Body, Rows.Data + Offset, Chunk);
    }
    AppendBigLong(&Body, Adler(&Rows));
    AppendChunk(Image, "IDAT", &Body);
    AppendChunk(Image, "IEND", &Empty);
    FreeBuffer(&Rows);
    FreeBuffer(&Body);
}

static void Test_Png(void)
{
    static const struct
    {
        ULONG Width, Height;
        BYTE Depth, Color, Interlace;
        ULONG RowSize, RowCount;
        HRESULT Result;
    } Cases[] =
    {
        { 4296, 20, 8, 0, 0, 4296, 20, S_OK },
        { 1074, 20, 8, 6, 0, 4296, 20, S_OK },
        { 34368, 20, 1, 0, 0, 4296, 20, S_OK },
        { 4296, 999760, 8, 0, 0, 4296, 2, WINCODEC_ERR_BADIMAGE },
        { 1074, 999760, 8, 6, 0, 4296, 2, WINCODEC_ERR_BADIMAGE },
        { 34368, 999760, 1, 0, 0, 4296, 2, WINCODEC_ERR_BADIMAGE },
        { 4296, 999760, 8, 0, 1, 537, 2, WINCODEC_ERR_BADIMAGE },
    };
    IWICBitmapFrameDecode *Frame;
    BUFFER Image = { 0 };
    BYTE *Pixels;
    ULONG i, j, Size;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        BuildPng(&Image, Cases[i].Width, Cases[i].Height, Cases[i].Depth, Cases[i].Color, Cases[i].Interlace,
                 Cases[i].RowSize, Cases[i].RowCount);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == Cases[i].Result, "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            Size = Cases[i].RowSize * Cases[i].RowCount;
            Pixels = calloc(1, Size);
            hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, Cases[i].RowSize, Size, Pixels);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
            for (j = 0; j < Size && Pixels[j] == FILL; j++);
            ok(j == Size, "%lu: wrong byte at %lu\n", i, j);
            free(Pixels);
            IWICBitmapFrameDecode_Release(Frame);
        }
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void Test_Ifd(void)
{
    static const struct
    {
        USHORT Type;
        ULONG Count;
        HRESULT LittleResult, BigResult;
        UINT Items;
    } Cases[] =
    {
        { 2, 100, S_OK, S_OK, 1 },
        { 4, 25, S_OK, S_OK, 1 },
        { 2, 0xffffffff, S_OK, S_OK, 0 },
        { 2, 0x10000, S_OK, S_OK, 0 },
        { 3, 0x80000000, S_OK, WINCODEC_ERR_VALUEOVERFLOW, 0 },
        { 3, 0x80000001, S_OK, WINCODEC_ERR_VALUEOVERFLOW, 0 },
        { 4, 0x40000001, S_OK, WINCODEC_ERR_VALUEOVERFLOW, 0 },
        { 5, 0x20000001, S_OK, WINCODEC_ERR_VALUEOVERFLOW, 0 },
        { 12, 0x20000001, S_OK, WINCODEC_ERR_VALUEOVERFLOW, 0 },
        { 1, 0x10000, S_OK, S_OK, 0 },
        { 7, 0x10000, S_OK, S_OK, 0 },
    };
    IWICMetadataReader *Reader;
    IWICPersistStream *Persist;
    BUFFER Data = { 0 };
    IStream *Stream;
    HRESULT hr;
    ULONG i, Big;
    UINT Count;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
        for (Big = 0; Big < 2; Big++)
        {
            AppendShort(&Data, Big ? 0x0100 : 1);
            AppendShort(&Data, Big ? 0x0f01 : 0x010f);
            AppendShort(&Data, Big ? Cases[i].Type << 8 : Cases[i].Type);
            AppendLong(&Data, Big ? _byteswap_ulong(Cases[i].Count) : Cases[i].Count);
            AppendLong(&Data, Big ? _byteswap_ulong(512) : 512);
            AppendLong(&Data, 0);
            Append(&Data, NULL, 8192 - Data.Size);
            Stream = CreateStream(Data.Data, Data.Size);

            hr = CoCreateInstance(&CLSID_WICIfdMetadataReader, NULL, CLSCTX_INPROC_SERVER, &IID_IWICMetadataReader,
                                  (void **)&Reader);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
            hr = IWICMetadataReader_QueryInterface(Reader, &IID_IWICPersistStream, (void **)&Persist);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
            hr = IWICPersistStream_LoadEx(Persist, Stream, NULL,
                                          Big ? WICPersistOptionBigEndian : WICPersistOptionLittleEndian);
            ok(hr == (Big ? Cases[i].BigResult : Cases[i].LittleResult), "%lu, %lu: returned %#lx\n", i, Big, hr);
            Count = 99;
            hr = IWICMetadataReader_GetCount(Reader, &Count);
            ok(hr == S_OK && Count == Cases[i].Items, "%lu, %lu: returned %#lx, %u items\n", i, Big, hr, Count);
            IStream_Release(Stream);
            IWICPersistStream_Release(Persist);
            IWICMetadataReader_Release(Reader);
            FreeBuffer(&Data);
            CheckHeaps();
        }
}

static void EncodeWmp(BUFFER *Image, REFWICPixelFormatGUID PixelFormat, UINT Bits, UINT Width, UINT Height)
{
    WICPixelFormatGUID Format = *PixelFormat;
    IWICBitmapFrameEncode *Frame = NULL;
    IWICBitmapEncoder *Encoder = NULL;
    IPropertyBag2 *Options = NULL;
    UINT Stride = (Width * Bits + 7) / 8;
    BYTE *Pixels = malloc(Stride * Height);
    IStream *Stream = NULL;
    HGLOBAL Memory;
    STATSTG Stat;
    HRESULT hr;

    memset(Pixels, FILL, Stride * Height);
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICImagingFactory_CreateEncoder(Factory, &GUID_ContainerFormatWmp, NULL, &Encoder);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapEncoder_Initialize(Encoder, Stream, WICBitmapEncoderNoCache);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapEncoder_CreateNewFrame(Encoder, &Frame, &Options);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapFrameEncode_Initialize(Frame, Options);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapFrameEncode_SetSize(Frame, Width, Height);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapFrameEncode_SetPixelFormat(Frame, &Format);
    ok(hr == S_OK && IsEqualGUID(&Format, PixelFormat), "returned %#lx\n", hr);
    hr = IWICBitmapFrameEncode_WritePixels(Frame, Height, Stride, Stride * Height, Pixels);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapFrameEncode_Commit(Frame);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapEncoder_Commit(Encoder);
    ok(hr == S_OK, "returned %#lx\n", hr);
    if (Options)
        IPropertyBag2_Release(Options);
    IWICBitmapFrameEncode_Release(Frame);
    IWICBitmapEncoder_Release(Encoder);
    hr = IStream_Stat(Stream, &Stat, STATFLAG_NONAME);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = GetHGlobalFromStream(Stream, &Memory);
    ok(hr == S_OK, "returned %#lx\n", hr);
    Append(Image, GlobalLock(Memory), Stat.cbSize.LowPart);
    GlobalUnlock(Memory);
    IStream_Release(Stream);
    free(Pixels);
}

static BYTE *FindEntry(BUFFER *Image, USHORT Tag)
{
    BYTE *Entry = Image->Data + *(ULONG *)(Image->Data + 4);
    USHORT Count = *(USHORT *)Entry;

    for (Entry += sizeof(USHORT); Count--; Entry += 12)
        if (*(USHORT *)Entry == Tag)
            return Entry;
    return NULL;
}

static HRESULT DecodeWmp(const BUFFER *Image, UINT Width, UINT Height, UINT Bits, BOOL Compare)
{
    UINT Stride = (Width * Bits + 7) / 8;
    IWICBitmapFrameDecode *Frame;
    BYTE *Pixels;
    HRESULT hr;
    ULONG i;

    hr = OpenFrame(Image, &Frame);
    if (hr == S_OK)
    {
        Pixels = calloc(Height, Stride);
        hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, Stride, Stride * Height, Pixels);
        if (hr == S_OK && Compare)
        {
            for (i = 0; i < Stride * Height && abs(Pixels[i] - FILL) <= 2; i++);
            ok(i == Stride * Height, "Wrong byte at %lu\n", i);
        }
        free(Pixels);
        IWICBitmapFrameDecode_Release(Frame);
    }
    CheckHeaps();
    return hr;
}

static void Test_WmpMetadata(void)
{
    static const struct
    {
        USHORT Tag, Type;
        ULONG Count;
    } Cases[] =
    {
        { 0x010e, 2, 16 },
        { 0x010e, 2, 0x10000 },
        { 0x010e, 2, 0xffffffff },
        { 0x010e, 2, 0xfffffffe },
        { 0x9c9b, 1, 16 },
        { 0x9c9b, 1, 0 },
        { 0x9c9b, 1, 0x10000 },
        { 0x9c9b, 3, 2 },
        { 0x9c9b, 2, 16 },
        { 0x010e, 1, 16 },
    };
    BUFFER Image = { 0 };
    BYTE *Entry;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        EncodeWmp(&Image, &GUID_WICPixelFormat8bppGray, 8, 64, 64);
        Append(&Image, NULL, 4096);
        memset(Image.Data + Image.Size - 4096, 0, 4096);
        Entry = FindEntry(&Image, 0xbc82);
        ok(Entry != NULL, "No resolution\n");
        if (Entry)
        {
            *(USHORT *)Entry = Cases[i].Tag;
            *(USHORT *)(Entry + 2) = Cases[i].Type;
            *(ULONG *)(Entry + 4) = Cases[i].Count;
            *(ULONG *)(Entry + 8) = Image.Size - 4096;
            hr = DecodeWmp(&Image, 64, 64, 8, TRUE);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
        }
        FreeBuffer(&Image);
    }
}

typedef struct _TRACKED_STREAM
{
    IStream Interface;
    IStream *Target;
    LONG References;
    ULONG LateCalls;
} TRACKED_STREAM;

static IStream *GetTarget(IStream *Interface)
{
    TRACKED_STREAM *Stream = CONTAINING_RECORD(Interface, TRACKED_STREAM, Interface);

    if (!Stream->References)
        Stream->LateCalls++;
    return Stream->Target;
}

static HRESULT WINAPI Stream_QueryInterface(IStream *Interface, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_ISequentialStream) && !IsEqualIID(Iid, &IID_IStream))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    IStream_AddRef(Interface);
    *Object = Interface;
    return S_OK;
}

static ULONG WINAPI Stream_AddRef(IStream *Interface)
{
    GetTarget(Interface);
    return InterlockedIncrement(&CONTAINING_RECORD(Interface, TRACKED_STREAM, Interface)->References);
}

static ULONG WINAPI Stream_Release(IStream *Interface)
{
    GetTarget(Interface);
    return InterlockedDecrement(&CONTAINING_RECORD(Interface, TRACKED_STREAM, Interface)->References);
}

static HRESULT WINAPI Stream_Read(IStream *Interface, void *Data, ULONG Size, ULONG *Count)
{
    return IStream_Read(GetTarget(Interface), Data, Size, Count);
}

static HRESULT WINAPI Stream_Write(IStream *Interface, const void *Data, ULONG Size, ULONG *Count)
{
    return IStream_Write(GetTarget(Interface), Data, Size, Count);
}

static HRESULT WINAPI Stream_Seek(IStream *Interface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *Position)
{
    return IStream_Seek(GetTarget(Interface), Move, Origin, Position);
}

static HRESULT WINAPI Stream_SetSize(IStream *Interface, ULARGE_INTEGER Size)
{
    return IStream_SetSize(GetTarget(Interface), Size);
}

static HRESULT WINAPI Stream_CopyTo(IStream *Interface, IStream *Stream, ULARGE_INTEGER Size, ULARGE_INTEGER *Read,
                                    ULARGE_INTEGER *Written)
{
    return IStream_CopyTo(GetTarget(Interface), Stream, Size, Read, Written);
}

static HRESULT WINAPI Stream_Commit(IStream *Interface, DWORD Flags)
{
    return IStream_Commit(GetTarget(Interface), Flags);
}

static HRESULT WINAPI Stream_Revert(IStream *Interface)
{
    return IStream_Revert(GetTarget(Interface));
}

static HRESULT WINAPI Stream_LockRegion(IStream *Interface, ULARGE_INTEGER Offset, ULARGE_INTEGER Size, DWORD Type)
{
    return IStream_LockRegion(GetTarget(Interface), Offset, Size, Type);
}

static HRESULT WINAPI Stream_UnlockRegion(IStream *Interface, ULARGE_INTEGER Offset, ULARGE_INTEGER Size, DWORD Type)
{
    return IStream_UnlockRegion(GetTarget(Interface), Offset, Size, Type);
}

static HRESULT WINAPI Stream_Stat(IStream *Interface, STATSTG *Stat, DWORD Flags)
{
    return IStream_Stat(GetTarget(Interface), Stat, Flags);
}

static HRESULT WINAPI Stream_Clone(IStream *Interface, IStream **Stream)
{
    return IStream_Clone(GetTarget(Interface), Stream);
}

static IStreamVtbl StreamVtbl =
{
    Stream_QueryInterface, Stream_AddRef, Stream_Release, Stream_Read, Stream_Write, Stream_Seek, Stream_SetSize,
    Stream_CopyTo, Stream_Commit, Stream_Revert, Stream_LockRegion, Stream_UnlockRegion, Stream_Stat, Stream_Clone
};

static void Test_WmpRelease(void)
{
    static const ULONG Missing[] = { 0, 1, 8, 32 };
    TRACKED_STREAM Stream = { { &StreamVtbl } };
    IWICBitmapFrameDecode *Frame;
    IWICBitmapDecoder *Decoder;
    static BYTE Pixels[64 * 64];
    BUFFER Image = { 0 };
    HRESULT hr;
    ULONG i;

    EncodeWmp(&Image, &GUID_WICPixelFormat8bppGray, 8, 64, 64);
    for (i = 0; i < ARRAY_SIZE(Missing); i++)
    {
        Stream.Target = CreateStream(Image.Data, Image.Size - Missing[i]);
        Stream.References = 1;
        hr = IWICImagingFactory_CreateDecoderFromStream(Factory, &Stream.Interface, NULL, WICDecodeMetadataCacheOnDemand,
                                                        &Decoder);
        Stream_Release(&Stream.Interface);
        if (hr == S_OK)
        {
            hr = IWICBitmapDecoder_GetFrame(Decoder, 0, &Frame);
            if (hr == S_OK)
            {
                hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, 64, sizeof(Pixels), Pixels);
                IWICBitmapFrameDecode_Release(Frame);
            }
            IWICBitmapDecoder_Release(Decoder);
        }
        ok(Missing[i] || hr == S_OK, "%lu: returned %#lx\n", i, hr);
        ok(Stream.References == 0, "%lu: %ld references left\n", i, Stream.References);
        ok(Stream.LateCalls == 0, "%lu: the stream was used after it was released\n", i);
        IStream_Release(Stream.Target);
        Stream.LateCalls = 0;
    }
    FreeBuffer(&Image);
    CheckHeaps();
}

static BYTE *FindWmpHeader(BUFFER *Image, USHORT Tag)
{
    BYTE *Entry = FindEntry(Image, Tag);
    BYTE *Header;

    ok(Entry != NULL, "No tag %#x\n", Tag);
    if (!Entry)
        return NULL;
    Header = Image->Data + *(ULONG *)(Entry + 8);
    ok(!memcmp(Header, "WMPHOTO", 8), "No image header\n");
    return Header;
}

static void SetWmpSize(BYTE *Header, UINT Width, UINT Height)
{
    if (Header[10] & 0x80)
    {
        Header[12] = (Width - 1) >> 8;
        Header[13] = Width - 1;
        Header[14] = (Height - 1) >> 8;
        Header[15] = Height - 1;
    }
    else
    {
        *(ULONG *)(Header + 12) = _byteswap_ulong(Width - 1);
        *(ULONG *)(Header + 16) = _byteswap_ulong(Height - 1);
    }
}

static void Test_WmpFormat(void)
{
    static const struct
    {
        BYTE Format;
        UINT Width, Height;
    } Cases[] =
    {
        { 0x71, 64, 64 }, { 0x21, 64, 64 }, { 0x31, 64, 64 }, { 0x11, 64, 64 }, { 0x22, 64, 64 }, { 0x72, 64, 64 },
        { 0x11, 64, 2 }, { 0x71, 65, 33 }, { 0x21, 65, 33 },
    };
    BUFFER Image = { 0 };
    BYTE *Entry, *Header;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        EncodeWmp(&Image, &GUID_WICPixelFormat24bppBGR, 24, Cases[i].Width, Cases[i].Height);
        hr = DecodeWmp(&Image, Cases[i].Width, Cases[i].Height, 24, TRUE);
        ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
        Entry = FindEntry(&Image, 0xbc01);
        Header = FindWmpHeader(&Image, 0xbcc0);
        if (Entry && Header)
        {
            Image.Data[*(ULONG *)(Entry + 8) + 15] = 0x08;
            ok(Header[11] == 0x71, "Format %#x\n", Header[11]);
            Header[11] = Cases[i].Format;
            hr = DecodeWmp(&Image, Cases[i].Width, Cases[i].Height, 8, FALSE);
            ok(FAILED(hr), "%lu: returned %#lx\n", i, hr);
        }
        FreeBuffer(&Image);
    }
}

static void Test_WmpAlpha(void)
{
    static const struct
    {
        UINT Width, Height;
        BOOL Valid;
    } Cases[] =
    {
        { 64, 64, TRUE }, { 64, 16 }, { 64, 48 }, { 48, 64 }, { 64, 80 }, { 80, 64 },
    };
    BUFFER Image = { 0 };
    BYTE *Header;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        EncodeWmp(&Image, &GUID_WICPixelFormat32bppBGRA, 32, 64, 64);
        Header = FindEntry(&Image, 0xbcc2) ? FindWmpHeader(&Image, 0xbcc2) : NULL;
        ok(Header != NULL, "No separate alpha\n");
        if (Header)
        {
            SetWmpSize(Header, Cases[i].Width, Cases[i].Height);
            hr = DecodeWmp(&Image, 64, 64, 32, TRUE);
            ok(Cases[i].Valid ? hr == S_OK : FAILED(hr), "%lu: returned %#lx\n", i, hr);
        }
        FreeBuffer(&Image);
    }
}

typedef struct _BITS
{
    ULONG Value, Count;
} BITS;

static void PutBits(BUFFER *Buffer, BITS *Bits, ULONG Value, ULONG Count)
{
    Bits->Value |= Value << Bits->Count;
    Bits->Count += Count;
    while (Bits->Count >= 8)
    {
        AppendByte(Buffer, (BYTE)Bits->Value);
        Bits->Value >>= 8;
        Bits->Count -= 8;
    }
}

static void BuildZeroPng(BUFFER *Image, ULONG Width, ULONG Height)
{
    ULONGLONG Size = (ULONGLONG)((Width + 7) / 8 + 1) * Height, Left = Size - 1;
    BUFFER Body = { 0 }, Empty = { 0 };
    BITS Bits = { 0 };

    AppendPngHeader(Image, Width, Height, 1, 0, 0);
    AppendShort(&Body, 0x0178);
    PutBits(&Body, &Bits, 3, 3);
    PutBits(&Body, &Bits, 0x0c, 8);
    for (; Left >= 258; Left -= 258)
    {
        PutBits(&Body, &Bits, 0xa3, 8);
        PutBits(&Body, &Bits, 0, 5);
    }
    while (Left--)
        PutBits(&Body, &Bits, 0x0c, 8);
    PutBits(&Body, &Bits, 0, 7);
    PutBits(&Body, &Bits, 0, 7);
    AppendBigLong(&Body, (ULONG)(Size % 65521) << 16 | 1);
    AppendChunk(Image, "IDAT", &Body);
    AppendChunk(Image, "IEND", &Empty);
    FreeBuffer(&Body);
}

static void Test_IcoPng(void)
{
    BUFFER Png = { 0 }, Image = { 0 };
    IWICBitmapFrameDecode *Frame;
    BYTE Pixels[4 * 16 * 16];
    HRESULT hr;
    ULONG i, j;

    for (i = 0; i < 2; i++)
    {
        if (i == 0)
            BuildPng(&Png, 16, 16, 8, 6, 0, 64, 16);
        else
            BuildZeroPng(&Png, 32768, 32769);
        AppendShort(&Image, 0);
        AppendShort(&Image, 1);
        AppendShort(&Image, 1);
        AppendByte(&Image, i == 0 ? 16 : 0);
        AppendByte(&Image, i == 0 ? 16 : 0);
        AppendShort(&Image, 0);
        AppendShort(&Image, 1);
        AppendShort(&Image, 32);
        AppendLong(&Image, Png.Size);
        AppendLong(&Image, 22);
        Append(&Image, Png.Data, Png.Size);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == (i == 0 ? S_OK : WINCODEC_ERR_BADIMAGE), "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK && i == 0)
        {
            memset(Pixels, 0, sizeof(Pixels));
            hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, 64, sizeof(Pixels), Pixels);
            for (j = 0; j < sizeof(Pixels) && Pixels[j] == FILL; j++);
            ok(hr == S_OK && j == sizeof(Pixels), "returned %#lx, wrong byte at %lu\n", hr, j);
        }
        if (Frame)
            IWICBitmapFrameDecode_Release(Frame);
        FreeBuffer(&Png);
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void BuildDds(BUFFER *Image, ULONG Flags, ULONG BitCount, ULONG Width, ULONG Height, ULONG Format, ULONG DataSize)
{
    ULONG j;

    AppendLong(Image, 0x20534444);
    AppendLong(Image, 124);
    AppendLong(Image, 0x1007);
    AppendLong(Image, Height);
    AppendLong(Image, Width);
    for (j = 0; j < 14; j++)
        AppendLong(Image, 0);
    AppendLong(Image, 32);
    AppendLong(Image, Flags);
    AppendLong(Image, Format ? 0x30315844 : 0x31545844);
    AppendLong(Image, BitCount);
    for (j = 0; j < 4; j++)
        AppendLong(Image, 0);
    AppendLong(Image, 0x1000);
    for (j = 0; j < 4; j++)
        AppendLong(Image, 0);
    if (Format)
    {
        AppendLong(Image, Format);
        AppendLong(Image, 3);
        AppendLong(Image, 0);
        AppendLong(Image, 1);
        AppendLong(Image, 0);
    }
    Append(Image, NULL, DataSize);
}

static void Test_DdsSize(void)
{
    static const struct
    {
        ULONG Width, Height;
        HRESULT Result;
    } Cases[] =
    {
        { 64, 64, S_OK },
        { 131072, 131072, WINCODEC_ERR_BADHEADER },
        { 262144, 65536, WINCODEC_ERR_BADHEADER },
    };
    IWICBitmapFrameDecode *Frame;
    BUFFER Image = { 0 };
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        BuildDds(&Image, 0x4, 0, Cases[i].Width, Cases[i].Height, 0, 2048);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == Cases[i].Result, "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
            IWICBitmapFrameDecode_Release(Frame);
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void Test_DdsBlocks(void)
{
    static const struct
    {
        ULONG Flags, DataSize, Format, BitCount, Pixel;
        BOOL Optional;
    } Cases[] =
    {
        { 0x4, 2048, 0, 0, 0xff52aaad },
        { 0x44, 2048, 0, 0, 0xff52aaad },
        { 0x6, 2048, 0, 0, 0xff52aaad },
        { 0x4, 2048, 71, 0, 0xff52aaad },
        { 0x4, 2048, 70, 0, 0xff52aaad, TRUE },
        { 0x4, 2048, 72, 0, 0xff52aaad, TRUE },
        { 0x4, 16384, 28, 0, 0x55555555, TRUE },
        { 0x44, 16384, 28, 8, 0x55555555, TRUE },
        { 0x44, 16384, 28, 0, 0x55555555, TRUE },
    };
    static ULONG Pixels[64 * 64];
    IWICBitmapFrameDecode *Frame;
    BUFFER Image = { 0 };
    HRESULT hr;
    ULONG i, j;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        BuildDds(&Image, Cases[i].Flags, Cases[i].BitCount, 64, 64, Cases[i].Format,
                 Cases[i].DataSize);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == S_OK || (Cases[i].Optional && hr == WINCODEC_ERR_BADHEADER), "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            memset(Pixels, 0, sizeof(Pixels));
            hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, 256, sizeof(Pixels), (BYTE *)Pixels);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
            for (j = 0; j < ARRAY_SIZE(Pixels) && Pixels[j] == Cases[i].Pixel; j++);
            ok(j == ARRAY_SIZE(Pixels), "%lu: wrong pixel at %lu\n", i, j);
            IWICBitmapFrameDecode_Release(Frame);
        }
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void AppendEntry(BUFFER *Image, USHORT Tag, USHORT Type, ULONG Count, ULONG Value)
{
    AppendShort(Image, Tag);
    AppendShort(Image, Type);
    AppendLong(Image, Count);
    AppendLong(Image, Value);
}

static void Test_TiffTile(void)
{
    static const struct
    {
        ULONG Samples, TileWidth, TileHeight, DataSize;
        HRESULT Result;
    } Cases[] =
    {
        { 1, 64, 16, 1024, S_OK },
        { 3, 64, 16, 3072, S_OK },
        { 1, 0x10000010, 16, 256, WINCODEC_ERR_BADIMAGE },
        { 3, 89478496, 16, 512, WINCODEC_ERR_BADIMAGE },
    };
    IWICBitmapFrameDecode *Frame;
    HRESULT hr;
    BUFFER Image = { 0 };
    BYTE Pixels[64 * 16 * 3];
    ULONG i, j, Height;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        Height = min(16, Cases[i].TileHeight);
        AppendLong(&Image, 0x002a4949);
        AppendLong(&Image, 8);
        AppendShort(&Image, 10);
        AppendEntry(&Image, 256, 4, 1, 64);
        AppendEntry(&Image, 257, 4, 1, Height);
        if (Cases[i].Samples == 3)
            AppendEntry(&Image, 258, 3, 3, 134);
        else
            AppendEntry(&Image, 258, 3, 1, 8);
        AppendEntry(&Image, 259, 3, 1, 1);
        AppendEntry(&Image, 262, 3, 1, Cases[i].Samples == 3 ? 2 : 1);
        AppendEntry(&Image, 277, 3, 1, Cases[i].Samples);
        AppendEntry(&Image, 322, 4, 1, Cases[i].TileWidth);
        AppendEntry(&Image, 323, 4, 1, Cases[i].TileHeight);
        AppendEntry(&Image, 324, 4, 1, 140);
        AppendEntry(&Image, 325, 4, 1, Cases[i].DataSize);
        AppendLong(&Image, 0);
        AppendShort(&Image, 8);
        AppendShort(&Image, 8);
        AppendShort(&Image, 8);
        Append(&Image, NULL, 140 - Image.Size + Cases[i].DataSize);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == Cases[i].Result, "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            memset(Pixels, 0, sizeof(Pixels));
            hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, 64 * Cases[i].Samples,
                                                  64 * Cases[i].Samples * Height, Pixels);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
            for (j = 0; j < 64 * Cases[i].Samples * Height && Pixels[j] == FILL; j++);
            ok(j == 64 * Cases[i].Samples * Height, "%lu: wrong byte at %lu\n", i, j);
            IWICBitmapFrameDecode_Release(Frame);
        }
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void AppendTiledTiff(BUFFER *Image, ULONG Width, ULONG Height, USHORT Bits, USHORT Samples, USHORT Compression,
                            ULONG TileWidth, ULONG TileHeight, ULONG Tiles, ULONG TileSize)
{
    ULONG Data = Tiles > 1 ? 140 + 8 * Tiles : 140, i;

    AppendLong(Image, 0x002a4949);
    AppendLong(Image, 8);
    AppendShort(Image, 10);
    AppendEntry(Image, 256, 4, 1, Width);
    AppendEntry(Image, 257, 4, 1, Height);
    AppendEntry(Image, 258, 3, Samples, Samples == 3 ? 134 : Bits);
    AppendEntry(Image, 259, 3, 1, Compression);
    AppendEntry(Image, 262, 3, 1, Samples == 3 ? 2 : 1);
    AppendEntry(Image, 277, 3, 1, Samples);
    AppendEntry(Image, 322, 4, 1, TileWidth);
    AppendEntry(Image, 323, 4, 1, TileHeight);
    AppendEntry(Image, 324, 4, Tiles, Tiles > 1 ? 140 : Data);
    AppendEntry(Image, 325, 4, Tiles, Tiles > 1 ? 140 + 4 * Tiles : TileSize);
    AppendLong(Image, 0);
    for (i = 0; i < 3; i++)
        AppendShort(Image, Bits);
    if (Tiles > 1)
    {
        for (i = 0; i < Tiles; i++)
            AppendLong(Image, Data + i * TileSize);
        for (i = 0; i < Tiles; i++)
            AppendLong(Image, TileSize);
    }
}

static void Test_TiffSubByteTile(void)
{
    static const struct
    {
        USHORT Bits;
        ULONG Width, Height, TileWidth, TileHeight, Tiles;
        HRESULT Result;
        BYTE Row[8];
    } Cases[] =
    {
        { 1, 32, 16, 16, 16, 2, S_OK, { 0xff, 0xff, 0x00, 0x00 } },
        { 4, 32, 16, 16, 16, 2, S_OK, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff } },
        { 1, 12, 16, 12, 16, 1, S_OK, { 0xff, 0xff } },
        { 1, 48, 16, 12, 16, 4, WINCODEC_ERR_BADIMAGE },
        { 1, 48, 2, 12, 2, 4, WINCODEC_ERR_BADIMAGE },
        { 1, 40, 16, 20, 16, 2, WINCODEC_ERR_BADIMAGE },
        { 4, 34, 16, 17, 16, 2, WINCODEC_ERR_BADIMAGE },
    };
    IWICBitmapFrameDecode *Frame;
    HRESULT hr;
    BUFFER Image = { 0 };
    BYTE Pixels[1024];
    ULONG i, j, Tile, TileStride, Stride, Size;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        TileStride = (Cases[i].Bits * Cases[i].TileWidth + 7) / 8;
        Stride = (Cases[i].Bits * Cases[i].Width + 7) / 8;
        Size = Stride * Cases[i].Height;
        AppendTiledTiff(&Image, Cases[i].Width, Cases[i].Height, Cases[i].Bits, 1, 1, Cases[i].TileWidth,
                        Cases[i].TileHeight, Cases[i].Tiles, TileStride * Cases[i].TileHeight);
        for (Tile = 0; Tile < Cases[i].Tiles; Tile++)
            for (j = 0; j < TileStride * Cases[i].TileHeight; j++)
                AppendByte(&Image, Tile & 1 ? 0x00 : 0xff);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == Cases[i].Result, "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            if (Cases[i].Result == S_OK)
            {
                memset(Pixels, FILL, sizeof(Pixels));
                hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, Stride, Size, Pixels);
                ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
                ok(!memcmp(Pixels, Cases[i].Row, min(Stride, sizeof(Cases[i].Row))), "%lu: wrong first row\n", i);
                ok(Pixels[Size] == FILL, "%lu: wrote past the buffer\n", i);
            }
            IWICBitmapFrameDecode_Release(Frame);
        }
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void Test_TiffRgb4Tile(void)
{
    /* RGB with 4 bits per sample; every byte of the tile is 0x21 */
    static const BYTE Expected[6] = { 0x22, 0x11, 0x22, 0x11, 0x22, 0x11 };
    static const struct
    {
        ULONG TileWidth;
        HRESULT Result;
    } Cases[] =
    {
        { 64, S_OK },
        { 357913952, WINCODEC_ERR_BADIMAGE },
    };
    IWICBitmapFrameDecode *Frame;
    WICPixelFormatGUID Format;
    HRESULT hr;
    BUFFER Image = { 0 };
    BYTE Pixels[64 * 3];
    ULONG i, j, Left, Run;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        /* PackBits: each pair is one run of up to 128 bytes */
        Left = Cases[i].TileWidth / 2 * 3;
        AppendTiledTiff(&Image, 64, 1, 4, 3, 32773, Cases[i].TileWidth, 1, 1, (Left + 127) / 128 * 2);
        while (Left)
        {
            Run = min(Left, 128);
            AppendByte(&Image, (BYTE)(257 - Run));
            AppendByte(&Image, 0x21);
            Left -= Run;
        }
        hr = OpenFrame(&Image, &Frame);
        ok(hr == Cases[i].Result, "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            if (Cases[i].Result == S_OK)
            {
                memset(&Format, 0, sizeof(Format));
                IWICBitmapFrameDecode_GetPixelFormat(Frame, &Format);
                memset(Pixels, 0, sizeof(Pixels));
                hr = IWICBitmapFrameDecode_CopyPixels(Frame, NULL, sizeof(Pixels), sizeof(Pixels), Pixels);
                ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
                ok(IsEqualGUID(&Format, &GUID_WICPixelFormat24bppBGR), "%lu: wrong format\n", i);
                for (j = 0; j < 64 * 3 && Pixels[j] == Expected[j % sizeof(Expected)]; j++);
                ok(j == 64 * 3, "%lu: wrong byte at %lu\n", i, j);
            }
            IWICBitmapFrameDecode_Release(Frame);
        }
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

static void Test_GifFailure(void)
{
    static const BYTE Gif[] = { 'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 0, 0, 0, 0x99, 0x99 };
    static BYTE *First[256], *Second[256];
    IWICBitmapDecoder *Decoder;
    IStream *Stream;
    HRESULT hr;
    ULONG i, j;

    hr = CoCreateInstance(&CLSID_WICGifDecoder, NULL, CLSCTX_INPROC_SERVER, &IID_IWICBitmapDecoder, (void **)&Decoder);
    ok(hr == S_OK, "returned %#lx\n", hr);
    Stream = CreateStream(Gif, sizeof(Gif));
    hr = IWICBitmapDecoder_Initialize(Decoder, Stream, WICDecodeMetadataCacheOnDemand);
    ok(FAILED(hr), "returned %#lx\n", hr);
    for (i = 0; i < ARRAY_SIZE(First); i++)
        First[i] = malloc((i + 1) * 128);
    IWICBitmapDecoder_Release(Decoder);
    for (i = 0; i < ARRAY_SIZE(Second); i++)
        Second[i] = malloc((i + 1) * 128);
    for (i = 0; i < ARRAY_SIZE(First); i++)
    {
        for (j = 0; j < ARRAY_SIZE(Second) && First[i] != Second[j]; j++);
        ok(j == ARRAY_SIZE(Second), "Block %lu was handed out again\n", i);
    }
    IStream_Release(Stream);
    CheckHeaps();
}

static void Test_BmpRow(void)
{
    static const struct
    {
        ULONG Width, Size;
        ULONG Red, Green, Blue;
        HRESULT Result;
    } Cases[] =
    {
        { 4, 16, 0xff, 0xff00, 0xff0000, S_OK },
        { 0x8000000, 16, 0xff, 0xff00, 0xff0000, WINCODEC_ERR_UNKNOWNIMAGEFORMAT },
        { 0x8000001, 16, 0xff000000, 0xff0000, 0xff00, WINCODEC_ERR_UNKNOWNIMAGEFORMAT },
        { 0x8000000, 16, 0xff0000, 0xff00, 0xff, WINCODEC_ERR_UNKNOWNIMAGEFORMAT },
    };
    IWICBitmapFrameDecode *Frame;
    HRESULT hr;
    BUFFER Image = { 0 };
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        AppendShort(&Image, 0x4d42);
        AppendLong(&Image, 66 + Cases[i].Size);
        AppendLong(&Image, 0);
        AppendLong(&Image, 66);
        AppendLong(&Image, 40);
        AppendLong(&Image, Cases[i].Width);
        AppendLong(&Image, 1);
        AppendShort(&Image, 1);
        AppendShort(&Image, 32);
        AppendLong(&Image, BI_BITFIELDS);
        AppendLong(&Image, 0);
        AppendLong(&Image, 0);
        AppendLong(&Image, 0);
        AppendLong(&Image, 0);
        AppendLong(&Image, 0);
        AppendLong(&Image, Cases[i].Red);
        AppendLong(&Image, Cases[i].Green);
        AppendLong(&Image, Cases[i].Blue);
        Append(&Image, NULL, Cases[i].Size);
        hr = OpenFrame(&Image, &Frame);
        ok(hr == Cases[i].Result, "%lu: returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            hr = CopyFirstRow(Frame, 16);
            ok(hr == S_OK, "%lu: returned %#lx\n", i, hr);
            IWICBitmapFrameDecode_Release(Frame);
        }
        FreeBuffer(&Image);
        CheckHeaps();
    }
}

typedef struct _SOURCE
{
    IWICBitmapSource Interface;
    UINT Width, Height, Bits;
    const GUID *Format;
    ULONG Requests;
    BOOL Overrun;
    BOOL Wide;
} SOURCE;

static HRESULT WINAPI Source_QueryInterface(IWICBitmapSource *Interface, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IWICBitmapSource))
    {
        *Object = Interface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Source_AddRef(IWICBitmapSource *Interface)
{
    return 2;
}

static ULONG WINAPI Source_Release(IWICBitmapSource *Interface)
{
    return 1;
}

static HRESULT WINAPI Source_GetSize(IWICBitmapSource *Interface, UINT *Width, UINT *Height)
{
    SOURCE *Source = CONTAINING_RECORD(Interface, SOURCE, Interface);

    *Width = Source->Width;
    *Height = Source->Height;
    return S_OK;
}

static HRESULT WINAPI Source_GetPixelFormat(IWICBitmapSource *Interface, WICPixelFormatGUID *Format)
{
    *Format = *CONTAINING_RECORD(Interface, SOURCE, Interface)->Format;
    return S_OK;
}

static HRESULT WINAPI Source_GetResolution(IWICBitmapSource *Interface, double *x, double *y)
{
    *x = *y = 96;
    return S_OK;
}

static HRESULT WINAPI Source_CopyPalette(IWICBitmapSource *Interface, IWICPalette *Palette)
{
    return WINCODEC_ERR_PALETTEUNAVAILABLE;
}

static HRESULT WINAPI Source_CopyPixels(IWICBitmapSource *Interface, const WICRect *Rect, UINT Stride, UINT Size, BYTE *Data)
{
    SOURCE *Source = CONTAINING_RECORD(Interface, SOURCE, Interface);
    UINT Width = Rect ? Rect->Width : Source->Width, Height = Rect ? Rect->Height : Source->Height, y;
    ULONGLONG Row = ((ULONGLONG)Width * Source->Bits + 7) / 8;

    Source->Requests++;
    if (Row > Stride || (ULONGLONG)Stride * (Height - 1) + Row > Size)
    {
        Source->Overrun = TRUE;
        return E_INVALIDARG;
    }
    if (!Source->Wide && (Source->Width > 1024 || Source->Height > 1024))
        return E_ABORT;
    for (y = 0; y < Height; y++)
        memset(Data + y * Stride, FILL, (SIZE_T)Row);
    return S_OK;
}

static IWICBitmapSourceVtbl SourceVtbl =
{
    Source_QueryInterface, Source_AddRef, Source_Release, Source_GetSize, Source_GetPixelFormat,
    Source_GetResolution, Source_CopyPalette, Source_CopyPixels
};

static void InitSource(SOURCE *Source, const GUID *Format, UINT Bits, UINT Width, UINT Height)
{
    memset(Source, 0, sizeof(*Source));
    Source->Interface.lpVtbl = &SourceVtbl;
    Source->Format = Format;
    Source->Bits = Bits;
    Source->Width = Width;
    Source->Height = Height;
}

static void Test_ConverterBuffer(void)
{
    static const struct
    {
        const GUID *Source;
        UINT SourceBits;
        const GUID *Target;
        UINT TargetBits;
    } Cases[] =
    {
        { &GUID_WICPixelFormat24bppBGR, 24, &GUID_WICPixelFormat32bppBGRA, 32 },
        { &GUID_WICPixelFormat8bppGray, 8, &GUID_WICPixelFormat32bppBGRA, 32 },
        { &GUID_WICPixelFormatBlackWhite, 1, &GUID_WICPixelFormat32bppBGRA, 32 },
        { &GUID_WICPixelFormat8bppGray, 8, &GUID_WICPixelFormat24bppBGR, 24 },
        { &GUID_WICPixelFormat32bppBGRA, 32, &GUID_WICPixelFormat8bppGray, 8 },
        { &GUID_WICPixelFormat32bppBGRA, 32, &GUID_WICPixelFormat64bppRGBA, 64 },
    };
    IWICFormatConverter *Converter;
    UINT Stride, Size, i, j;
    BYTE Pixels[2048];
    WICRect Empty = { 0, 0, 0, 16 }, Flat = { 0, 0, 16, 0 }, Negative = { 0, 0, -1, 16 };
    SOURCE Source;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        InitSource(&Source, Cases[i].Source, Cases[i].SourceBits, 16, 16);
        hr = IWICImagingFactory_CreateFormatConverter(Factory, &Converter);
        ok(hr == S_OK, "returned %#lx\n", hr);
        hr = IWICFormatConverter_Initialize(Converter, &Source.Interface, Cases[i].Target, WICBitmapDitherTypeNone,
                                            NULL, 0, WICBitmapPaletteTypeCustom);
        ok(hr == S_OK, "%u: returned %#lx\n", i, hr);
        Stride = 16 * Cases[i].TargetBits / 8;
        Size = 16 * Stride;
        memset(Pixels, 0xcc, sizeof(Pixels));
        hr = IWICFormatConverter_CopyPixels(Converter, NULL, Stride, Size - Stride, Pixels);
        ok(hr == WINCODEC_ERR_INSUFFICIENTBUFFER, "%u: returned %#lx\n", i, hr);
        for (j = Size - Stride; j < sizeof(Pixels) && Pixels[j] == 0xcc; j++);
        ok(j == sizeof(Pixels), "%u: byte %u of a %u byte buffer was written\n", i, j, Size - Stride);
        memset(Pixels, 0xcc, sizeof(Pixels));
        hr = IWICFormatConverter_CopyPixels(Converter, NULL, Stride - 1, Size, Pixels);
        ok(hr == E_INVALIDARG, "%u: returned %#lx\n", i, hr);
        hr = IWICFormatConverter_CopyPixels(Converter, &Empty, Stride, Size, Pixels);
        ok(hr == S_OK, "%u: returned %#lx\n", i, hr);
        hr = IWICFormatConverter_CopyPixels(Converter, &Flat, Stride, Size, Pixels);
        ok(hr == S_OK, "%u: returned %#lx\n", i, hr);
        hr = IWICFormatConverter_CopyPixels(Converter, &Negative, Stride, Size, Pixels);
        ok(hr == E_INVALIDARG, "%u: returned %#lx\n", i, hr);
        hr = IWICFormatConverter_CopyPixels(Converter, NULL, Stride, Size, Pixels);
        ok(hr == S_OK, "%u: returned %#lx\n", i, hr);
        IWICFormatConverter_Release(Converter);
    }
    CheckHeaps();
}

static const struct
{
    const GUID *Format;
    UINT Bits, Width, Height;
    HRESULT CreateResult;
} LargeCases[] =
{
    { &GUID_WICPixelFormat128bppRGBAFloat, 128, 16384, 16384, WINCODEC_ERR_VALUEOVERFLOW },
    { &GUID_WICPixelFormat128bppRGBAFloat, 128, 16384, 16385, WINCODEC_ERR_VALUEOVERFLOW },
    { &GUID_WICPixelFormat64bppRGBA, 64, 32768, 16384, WINCODEC_ERR_VALUEOVERFLOW },
    { &GUID_WICPixelFormat32bppBGRA, 32, 65536, 16385, WINCODEC_ERR_VALUEOVERFLOW },
    { &GUID_WICPixelFormatBlackWhite, 1, 65536, 16385, E_ABORT },
    { &GUID_WICPixelFormat32bppBGRA, 32, 0x40000001, 1, WINCODEC_ERR_VALUEOVERFLOW },
};

static void Test_LargeConversion(void)
{
    BYTE *Pixels = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    IWICBitmapSource *Converted;
    SOURCE Source;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(LargeCases); i++)
    {
        InitSource(&Source, LargeCases[i].Format, LargeCases[i].Bits, LargeCases[i].Width, LargeCases[i].Height);
        hr = WICConvertBitmapSource(&GUID_WICPixelFormat24bppBGR, &Source.Interface, &Converted);
        if (hr == S_OK)
        {
            hr = IWICBitmapSource_CopyPixels(Converted, NULL, LargeCases[i].Width * 3,
                                             LargeCases[i].Width * LargeCases[i].Height * 3, Pixels);
            IWICBitmapSource_Release(Converted);
        }
        ok(FAILED(hr), "%u: returned %#lx\n", i, hr);
        ok(!Source.Overrun, "%u: asked for more than the buffer holds\n", i);
    }
    VirtualFree(Pixels, 0, MEM_RELEASE);
    CheckHeaps();
}

static void Test_WideRow(void)
{
    const UINT Width = 0x10000000;
    IWICBitmapSource *Converted;
    SOURCE Source;
    BYTE *Pixels;
    HRESULT hr;

    Pixels = VirtualAlloc(NULL, Width / 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!Pixels)
    {
        skip("%u bytes are not available\n", Width / 2);
        return;
    }
    InitSource(&Source, &GUID_WICPixelFormatBlackWhite, 1, Width, 1);
    Source.Wide = TRUE;
    hr = WICConvertBitmapSource(&GUID_WICPixelFormat4bppGray, &Source.Interface, &Converted);
    if (hr == S_OK)
    {
        hr = IWICBitmapSource_CopyPixels(Converted, NULL, Width / 2, Width / 2, Pixels);
        IWICBitmapSource_Release(Converted);
    }
    /* A row of four floats for each pixel does not fit in a 32-bit address space */
    if (sizeof(void *) == 4)
        ok(hr == WINCODEC_ERR_VALUEOVERFLOW, "returned %#lx\n", hr);
    else
        ok(hr == S_OK || hr == E_OUTOFMEMORY, "returned %#lx\n", hr);
    ok(!Source.Overrun, "asked for more than the buffer holds\n");
    VirtualFree(Pixels, 0, MEM_RELEASE);
    CheckHeaps();
}

static void Test_LargeBitmap(void)
{
    IWICBitmap *Bitmap;
    SOURCE Source;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(LargeCases); i++)
    {
        InitSource(&Source, LargeCases[i].Format, LargeCases[i].Bits, LargeCases[i].Width, LargeCases[i].Height);
        hr = IWICImagingFactory_CreateBitmapFromSource(Factory, &Source.Interface, WICBitmapCacheOnLoad, &Bitmap);
        ok(hr == LargeCases[i].CreateResult, "%u: returned %#lx\n", i, hr);
        ok(!Source.Overrun, "%u: asked for more than the buffer holds\n", i);
        hr = IWICImagingFactory_CreateBitmap(Factory, LargeCases[i].Width, LargeCases[i].Height, LargeCases[i].Format,
                                             WICBitmapCacheOnLoad, &Bitmap);
        ok(hr == (LargeCases[i].CreateResult == E_ABORT ? S_OK : LargeCases[i].CreateResult), "%u: returned %#lx\n", i, hr);
        if (hr == S_OK)
            IWICBitmap_Release(Bitmap);
    }
    CheckHeaps();
}

static void Test_LargeWrite(void)
{
    IWICBitmapFrameEncode *Frame;
    IWICBitmapEncoder *Encoder;
    WICPixelFormatGUID Format;
    IStream *Stream;
    SOURCE Source;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(LargeCases); i++)
    {
        InitSource(&Source, LargeCases[i].Format, LargeCases[i].Bits, LargeCases[i].Width, LargeCases[i].Height);
        hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
        ok(hr == S_OK, "returned %#lx\n", hr);
        hr = IWICImagingFactory_CreateEncoder(Factory, &GUID_ContainerFormatTiff, NULL, &Encoder);
        ok(hr == S_OK, "returned %#lx\n", hr);
        hr = IWICBitmapEncoder_Initialize(Encoder, Stream, WICBitmapEncoderNoCache);
        ok(hr == S_OK, "returned %#lx\n", hr);
        hr = IWICBitmapEncoder_CreateNewFrame(Encoder, &Frame, NULL);
        ok(hr == S_OK, "returned %#lx\n", hr);
        hr = IWICBitmapFrameEncode_Initialize(Frame, NULL);
        ok(hr == S_OK, "returned %#lx\n", hr);
        hr = IWICBitmapFrameEncode_SetSize(Frame, LargeCases[i].Width, LargeCases[i].Height);
        ok(hr == S_OK, "%u: returned %#lx\n", i, hr);
        Format = *LargeCases[i].Format;
        hr = IWICBitmapFrameEncode_SetPixelFormat(Frame, &Format);
        ok(hr == S_OK, "%u: returned %#lx\n", i, hr);
        hr = IWICBitmapFrameEncode_WriteSource(Frame, &Source.Interface, NULL);
        ok(FAILED(hr), "%u: returned %#lx\n", i, hr);
        ok(!Source.Overrun, "%u: asked for more than the buffer holds\n", i);
        IWICBitmapFrameEncode_Release(Frame);
        IWICBitmapEncoder_Release(Encoder);
        IStream_Release(Stream);
    }
    CheckHeaps();
}

static HRESULT EncodeRow(const GUID *Container, const GUID *PixelFormat, UINT Width, UINT Height, BOOL Interlace)
{
    IWICBitmapFrameEncode *Frame;
    IWICBitmapEncoder *Encoder;
    IPropertyBag2 *Options = NULL;
    PROPBAG2 Name = { 0 };
    VARIANT Value;
    WICPixelFormatGUID Format = *PixelFormat;
    IStream *Stream;
    BYTE *Row;
    HRESULT hr;

    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    hr = IWICImagingFactory_CreateEncoder(Factory, Container, NULL, &Encoder);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapEncoder_Initialize(Encoder, Stream, WICBitmapEncoderNoCache);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = IWICBitmapEncoder_CreateNewFrame(Encoder, &Frame, &Options);
    ok(hr == S_OK, "returned %#lx\n", hr);
    if (Interlace)
    {
        Name.pstrName = (LPOLESTR)L"InterlaceOption";
        V_VT(&Value) = VT_BOOL;
        V_BOOL(&Value) = VARIANT_TRUE;
        hr = IPropertyBag2_Write(Options, 1, &Name, &Value);
        ok(hr == S_OK, "returned %#lx\n", hr);
    }
    hr = IWICBitmapFrameEncode_Initialize(Frame, Options);
    ok(hr == S_OK, "returned %#lx\n", hr);
    IWICBitmapFrameEncode_SetSize(Frame, Width, Height);
    IWICBitmapFrameEncode_SetPixelFormat(Frame, &Format);
    Row = malloc(Width);
    memset(Row, FILL, Width);
    hr = IWICBitmapFrameEncode_WritePixels(Frame, 1, Width, Width, Row);
    CheckHeaps();
    free(Row);
    if (Options)
        IPropertyBag2_Release(Options);
    IWICBitmapFrameEncode_Release(Frame);
    IWICBitmapEncoder_Release(Encoder);
    IStream_Release(Stream);
    CheckHeaps();
    return hr;
}

static void Test_InterlacedPng(void)
{
    HRESULT hr;

    hr = EncodeRow(&GUID_ContainerFormatPng, &GUID_WICPixelFormat8bppGray, 4296, 16, TRUE);
    ok(hr == S_OK, "returned %#lx\n", hr);
    hr = EncodeRow(&GUID_ContainerFormatPng, &GUID_WICPixelFormat8bppGray, 4296, 999760, TRUE);
    ok(FAILED(hr), "returned %#lx\n", hr);
}

static void Test_GifEncoder(void)
{
    HRESULT hr;

    hr = EncodeRow(&GUID_ContainerFormatGif, &GUID_WICPixelFormat8bppIndexed, 4296, 999760, FALSE);
    ok(FAILED(hr), "returned %#lx\n", hr);
}

static const struct
{
    const char *Name;
    void (*Function)(void);
} Tests[] =
{
    { "Png", Test_Png },
    { "Ifd", Test_Ifd },
    { "WmpMetadata", Test_WmpMetadata },
    { "WmpRelease", Test_WmpRelease },
    { "WmpFormat", Test_WmpFormat },
    { "WmpAlpha", Test_WmpAlpha },
    { "IcoPng", Test_IcoPng },
    { "DdsSize", Test_DdsSize },
    { "DdsBlocks", Test_DdsBlocks },
    { "TiffTile", Test_TiffTile },
    { "TiffSubByteTile", Test_TiffSubByteTile },
    { "TiffRgb4Tile", Test_TiffRgb4Tile },
    { "GifFailure", Test_GifFailure },
    { "BmpRow", Test_BmpRow },
    { "ConverterBuffer", Test_ConverterBuffer },
    { "LargeConversion", Test_LargeConversion },
    { "WideRow", Test_WideRow },
    { "LargeBitmap", Test_LargeBitmap },
    { "LargeWrite", Test_LargeWrite },
    { "InterlacedPng", Test_InterlacedPng },
    { "GifEncoder", Test_GifEncoder },
};

static void RunChild(const char *Name)
{
    ULONG i;
    HRESULT hr;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&Factory);
    ok(hr == S_OK, "CoCreateInstance returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < ARRAY_SIZE(Tests); i++)
        if (!strcmp(Name, Tests[i].Name))
            Tests[i].Function();
    IWICImagingFactory_Release(Factory);
    CoUninitialize();
}

START_TEST(ImageSizes)
{
    char Path[MAX_PATH], Command[MAX_PATH + 64];
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limit = { 0 };
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup;
    HANDLE Job;
    DWORD ExitCode;
    char **Arguments;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunChild(Arguments[2]);
        return;
    }
    GetModuleFileNameA(NULL, Path, ARRAY_SIZE(Path));
    Job = CreateJobObjectA(NULL, NULL);
    ok(Job != NULL, "CreateJobObject failed with %lu\n", GetLastError());
    Limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    Limit.ProcessMemoryLimit = 0x20000000;
    ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limit, sizeof(Limit)),
       "SetInformationJobObject failed with %lu\n", GetLastError());
    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        memset(&Startup, 0, sizeof(Startup));
        Startup.cb = sizeof(Startup);
        sprintf(Command, "\"%s\" ImageSizes %s", Path, Tests[i].Name);
        fflush(stdout);
        ok(CreateProcessA(NULL, Command, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process),
           "CreateProcess failed with %lu\n", GetLastError());
        ok(AssignProcessToJobObject(Job, Process.hProcess), "AssignProcessToJobObject failed with %lu\n", GetLastError());
        ResumeThread(Process.hThread);
        WaitForSingleObject(Process.hProcess, INFINITE);
        ExitCode = ~0u;
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 0, "%s: the child process ended with %#lx\n", Tests[i].Name, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Job);
}
