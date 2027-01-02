/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Builds packages in memory, sound or damaged in one place
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FLAG_DESCRIPTOR 0x0008
#define FLAG_ENCRYPTED 0x0001

typedef struct _PACKAGE_STREAM
{
    IStream IStream_iface;
    LONG References;
    ULONGLONG Position;
    PPACKAGE Package;
} PACKAGE_STREAM, *PPACKAGE_STREAM;

VOID
Append(
    _Inout_ PBUFFER Buffer,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    if (Buffer->Capacity - Buffer->Size < Size)
    {
        Buffer->Capacity = (Buffer->Size + Size) * 2;
        Buffer->Data = realloc(Buffer->Data, Buffer->Capacity);
    }
    memcpy(Buffer->Data + Buffer->Size, Data, Size);
    Buffer->Size += Size;
}

static
VOID
AppendText(
    _Inout_ PBUFFER Buffer,
    _In_ PCSTR Format,
    ...)
{
    CHAR Text[1024];
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);
    Append(Buffer, Text, (ULONG)strlen(Text));
}

static
VOID
AppendFields(
    _Inout_ PBUFFER Buffer,
    _In_ PCSTR Format,
    ...)
{
    va_list Arguments;
    ULONGLONG Value;

    va_start(Arguments, Format);
    for (; *Format; Format++)
    {
        Value = *Format == 'q' ? va_arg(Arguments, ULONGLONG) : va_arg(Arguments, ULONG);
        Append(Buffer, &Value, *Format == 'q' ? 8 : *Format == 'd' ? 4 : 2);
    }
    va_end(Arguments);
}

static
VOID
AppendHash(
    _Inout_ PBUFFER Buffer,
    _In_reads_bytes_(Size) const BYTE *Data,
    _In_ ULONG Size,
    _In_ BOOL Wrong)
{
    static const CHAR Digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    BYTE Hash[33] = { 0 };
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_HASH_HANDLE Object;
    ULONG Index, Bits;

    BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    BCryptCreateHash(Algorithm, &Object, NULL, 0, NULL, 0, 0);
    BCryptHashData(Object, (PUCHAR)Data, Size, 0);
    BCryptFinishHash(Object, Hash, 32, 0);
    BCryptDestroyHash(Object);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    if (Wrong)
        Hash[5] ^= 1;
    for (Index = 0; Index < 33; Index += 3)
    {
        Bits = Hash[Index] << 16 | Hash[Index + 1] << 8 | Hash[Index + 2];
        AppendText(Buffer, "%c%c%c%c", Digits[Bits >> 18], Digits[Bits >> 12 & 63], Digits[Bits >> 6 & 63],
                   Index == 30 ? '=' : Digits[Bits & 63]);
    }
}

VOID
PackageStart(
    _Out_ PPACKAGE Package,
    _In_ DEFECT Defect)
{
    ZeroMemory(Package, sizeof(*Package));
    Package->Defect = Defect;
    AppendText(&Package->Map, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><BlockMap xmlns=\"http://schemas.microsoft.com/appx/2010/blockmap\" "
               "HashMethod=\"http://www.w3.org/2001/04/xmlenc#sha256\">");
}

static
ULONGLONG
GetPosition(
    _In_ const PACKAGE *Package)
{
    return Package->Output.Size + Package->ZeroCount;
}

/* Every block is compressed so that it can be read without the ones before */
static
ULONG
CompressBlock(
    _Inout_ z_stream *Stream,
    _In_ const BYTE *Data,
    _In_ ULONG Size,
    _In_ BOOL Last,
    _Inout_ PBUFFER Packed)
{
    static BYTE Room[2 * BLOCK_SIZE];

    Stream->next_in = (Bytef *)Data;
    Stream->avail_in = Size;
    Stream->next_out = Room;
    Stream->avail_out = sizeof(Room);
    deflate(Stream, Last ? Z_FINISH : Z_FULL_FLUSH);
    Append(Packed, Room, sizeof(Room) - Stream->avail_out);
    return sizeof(Room) - Stream->avail_out;
}

/* Without data, the file is a run of zeroes that the package does not store; gives the offset of the data */
ULONGLONG
PackageAdd(
    _Inout_ PPACKAGE Package,
    _In_ PCSTR Name,
    _In_opt_ PCSTR MapName,
    _In_reads_bytes_opt_(Size) const VOID *Data,
    _In_ ULONGLONG Size,
    _In_ ULONG Flags)
{
    BOOL Target = (Flags & ADD_TARGET) != 0, Stored = (Flags & ADD_STORED) != 0;
    DEFECT Defect = Target ? Package->Defect : DefectNone;
    static BYTE Zeroes[BLOCK_SIZE];
    ULONGLONG HeaderOffset = GetPosition(Package), DataOffset, CentralSize, Block;
    ULONG Length = (ULONG)strlen(Name), BlockSize, PackedSize = 0, Crc, Method = Stored ? 0 : 8, General, Index;
    BUFFER Packed = { 0 }, Extra = { 0 }, Text = { 0 };
    z_stream Stream = { 0 };
    PCSTR LocalName = Name;

    if (!Data)
    {
        uLong Part = crc32(0, Zeroes, BLOCK_SIZE);
        ULONGLONG PartSize = BLOCK_SIZE, Left = Size / BLOCK_SIZE;

        Crc = crc32(0, Zeroes, (uInt)(Size % BLOCK_SIZE));
        for (; Left; Left >>= 1, Part = crc32_combine64(Part, Part, PartSize), PartSize *= 2)
        {
            if (Left & 1)
                Crc = crc32_combine64(Crc, Part, PartSize);
        }
    }
    else
    {
        Crc = crc32(0, Data, (uInt)Size);
    }
    if (Defect == DefectMapCrc)
        Crc ^= 1;
    if (!Stored)
        deflateInit2(&Stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    if (MapName && Defect != DefectNotMapped)
    {
        AppendText(&Package->Map, "<File Name=\"%s\" Size=\"%I64u\" LfhSize=\"%lu\">", MapName,
                   Defect == DefectMapSize ? Size - 1 : Defect == DefectMapSizeHuge ? ~0ULL : Size, 30 + Length);
    }
    for (Block = 0; Block < Size; Block += BLOCK_SIZE)
    {
        const BYTE *Start = Data ? (const BYTE *)Data + Block : Zeroes;

        BlockSize = (ULONG)min(BLOCK_SIZE, Size - Block);
        if (!Stored)
            PackedSize = CompressBlock(&Stream, Start, BlockSize, FALSE, &Packed);
        if (!MapName || Defect == DefectNotMapped || (Defect == DefectFewBlocks && Block))
            continue;
        if (Data || !Block || BlockSize < BLOCK_SIZE)
        {
            Text.Size = 0;
            AppendText(&Text, "<Block Hash=\"");
            AppendHash(&Text, Start, BlockSize, Defect == DefectHash);
            AppendText(&Text, "\"");
            if (!Stored)
                AppendText(&Text, " Size=\"%lu\"", Defect == DefectBlockSize ? 100 : PackedSize);
            AppendText(&Text, "/>");
        }
        Append(&Package->Map, Text.Data, Text.Size);
    }
    free(Text.Data);
    if (MapName && Defect != DefectNotMapped)
        AppendText(&Package->Map, "</File>");
    if (!Stored)
    {
        CompressBlock(&Stream, NULL, 0, TRUE, &Packed);
        deflateEnd(&Stream);
    }
    else if (Data)
    {
        Append(&Packed, Data, (ULONG)Size);
    }
    if (Defect == DefectData)
        Packed.Data[Packed.Size / 2] ^= 0xFF;
    if (Defect == DefectNotStored || (Package->Defect == DefectManifestOnlyMapped && (Flags & ADD_MANIFEST)))
        goto Done;

    CentralSize = Data ? Packed.Size : Size;
    General = (Package->Zip32 ? 0 : FLAG_DESCRIPTOR) | (Defect == DefectEncrypted ? FLAG_ENCRYPTED : 0);
    if (Defect == DefectMethod)
        Method = 12;
    if (Defect == DefectLocalName)
        LocalName = "xyz.exe";
    AppendFields(&Package->Output, "dwwwwwdddww", 0x04034b50, 45, General, Method, 0, 0x5D00, Package->Zip32 ? Crc : 0,
                 Package->Zip32 ? (ULONG)CentralSize : 0, Package->Zip32 ? (ULONG)Size : 0, Length, 0);
    Append(&Package->Output, LocalName, Length);
    DataOffset = GetPosition(Package);
    if (Data)
    {
        Append(&Package->Output, Packed.Data, Packed.Size);
    }
    else
    {
        Package->ZeroOffset = Package->Output.Size;
        Package->ZeroCount = Size;
    }
    if (!Package->Zip32)
        AppendFields(&Package->Output, "ddqq", 0x08074b50, Crc, CentralSize, Size);

    if (Defect == DefectSize)
        Size = 0x7FFFFFFF;
    if (Defect == DefectPackedSize)
        CentralSize = 0x7FFFFFFF;
    if (Defect == DefectHeaderOffset)
        HeaderOffset = 0x7FFFFFFF;
    if (Defect == DefectHeaderOffset64)
        HeaderOffset = ~0ULL - 10;
    if (Size >= ULONG_MAX)
        AppendFields(&Extra, "q", Size);
    if (CentralSize >= ULONG_MAX)
        AppendFields(&Extra, "q", CentralSize);
    if (HeaderOffset >= ULONG_MAX)
        AppendFields(&Extra, "q", HeaderOffset);
    for (Index = 0; Index < (Defect == DefectDuplicate ? 2u : 1u); Index++)
    {
        AppendFields(&Package->Directory, "dwwwwwwdddwwwwwdd", 0x02014b50, 45, 45, General, Method, 0, 0x5D00, Crc,
                     (ULONG)min(CentralSize, ULONG_MAX), (ULONG)min(Size, ULONG_MAX), Length, Extra.Size ? Extra.Size + 4 : 0, 0, 0, 0, 0,
                     (ULONG)min(HeaderOffset, ULONG_MAX));
        Append(&Package->Directory, Name, Length);
        if (Extra.Size)
        {
            AppendFields(&Package->Directory, "ww", 1, Extra.Size);
            Append(&Package->Directory, Extra.Data, Extra.Size);
        }
        Package->Count++;
    }
    free(Packed.Data);
    free(Extra.Data);
    return DataOffset;

Done:
    free(Packed.Data);
    return 0;
}

VOID
PackageFinish(
    _Inout_ PPACKAGE Package,
    _In_ PCSTR ContentTypes)
{
    static const CHAR Header[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">";
    DEFECT Defect = Package->Defect;
    ULONGLONG Offset, Size, Count, End;
    BUFFER Types = { 0 };

    AppendText(&Package->Map, "</BlockMap>");
    if (Defect == DefectBlockMapText)
        Package->Map.Size -= 5;
    if (Defect != DefectNoBlockMap)
        PackageAdd(Package, "AppxBlockMap.xml", NULL, Package->Map.Data, Package->Map.Size, Defect == DefectMapCrc ? ADD_TARGET : 0);
    Append(&Types, Header, sizeof(Header) - 1);
    Append(&Types, ContentTypes, (ULONG)strlen(ContentTypes));
    AppendText(&Types, "<Override PartName=\"/AppxBlockMap.xml\" ContentType=\"application/vnd.ms-appx.blockmap+xml\"/></Types>");
    if (Defect != DefectNoContentTypes)
        PackageAdd(Package, "[Content_Types].xml", NULL, Types.Data, Types.Size, 0);
    free(Types.Data);

    Offset = GetPosition(Package);
    Size = Package->Directory.Size;
    Count = Package->Count;
    Append(&Package->Output, Package->Directory.Data, Package->Directory.Size);
    if (Defect == DefectDirectoryOffset)
        Offset = 1ULL << 63;
    if (Defect == DefectDirectorySize)
        Size = 1ULL << 63;
    if (Defect == DefectDirectoryCount)
        Count++;
    if (!Package->Zip32)
    {
        End = GetPosition(Package);
        AppendFields(&Package->Output, "dqwwddqqqq", 0x06064b50, 44ULL, 45, 45, 0, 0, Count, Count, Size, Offset);
        AppendFields(&Package->Output, "ddqd", 0x07064b50, 0, Defect == DefectEndOffset ? 1ULL << 63 : End, 1);
        Offset = Size = ULONG_MAX;
        Count = USHRT_MAX;
    }
    AppendFields(&Package->Output, "dwwwwddw", 0x06054b50, 0, 0, (ULONG)Count, (ULONG)Count, (ULONG)Size, (ULONG)Offset, 0);
    if (Defect == DefectTruncated)
        Package->Output.Size -= 30;
}

VOID
PackageFree(
    _Inout_ PPACKAGE Package)
{
    free(Package->Output.Data);
    free(Package->Directory.Data);
    free(Package->Map.Data);
    ZeroMemory(Package, sizeof(*Package));
}

static
PPACKAGE_STREAM
FromStream(
    _In_ IStream *iface)
{
    return CONTAINING_RECORD(iface, PACKAGE_STREAM, IStream_iface);
}

static
HRESULT
WINAPI
Stream_QueryInterface(
    IStream *iface,
    REFIID Iid,
    void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_ISequentialStream) && !IsEqualIID(Iid, &IID_IStream))
        return E_NOINTERFACE;
    *Object = iface;
    IStream_AddRef(iface);
    return S_OK;
}

static
ULONG
WINAPI
Stream_AddRef(
    IStream *iface)
{
    return InterlockedIncrement(&FromStream(iface)->References);
}

static
ULONG
WINAPI
Stream_Release(
    IStream *iface)
{
    ULONG References = InterlockedDecrement(&FromStream(iface)->References);

    if (!References)
        free(FromStream(iface));
    return References;
}

static
HRESULT
WINAPI
Stream_Read(
    IStream *iface,
    void *Buffer,
    ULONG Size,
    ULONG *Read)
{
    PPACKAGE_STREAM Stream = FromStream(iface);
    PPACKAGE Package = Stream->Package;
    ULONGLONG Position = Stream->Position, Total = GetPosition(Package);
    PBYTE Target = Buffer;
    ULONG Done, Part;

    Size = Position < Total ? (ULONG)min(Size, Total - Position) : 0;
    for (Done = 0; Done < Size; Done += Part, Position += Part)
    {
        Part = Size - Done;
        if (Position < Package->ZeroOffset)
        {
            Part = (ULONG)min(Part, Package->ZeroOffset - Position);
            memcpy(Target + Done, Package->Output.Data + Position, Part);
        }
        else if (Position - Package->ZeroOffset < Package->ZeroCount)
        {
            Part = (ULONG)min(Part, Package->ZeroOffset + Package->ZeroCount - Position);
            ZeroMemory(Target + Done, Part);
        }
        else
        {
            memcpy(Target + Done, Package->Output.Data + (SIZE_T)(Position - Package->ZeroCount), Part);
        }
    }
    Stream->Position = Position;
    if (Read)
        *Read = Done;
    return S_OK;
}

static
HRESULT
WINAPI
Stream_Write(
    IStream *iface,
    const void *Buffer,
    ULONG Size,
    ULONG *Written)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Stream_Seek(
    IStream *iface,
    LARGE_INTEGER Move,
    DWORD Origin,
    ULARGE_INTEGER *Position)
{
    PPACKAGE_STREAM Stream = FromStream(iface);

    Stream->Position = Move.QuadPart + (Origin == STREAM_SEEK_CUR ? Stream->Position : Origin == STREAM_SEEK_END ? GetPosition(Stream->Package) : 0);
    if (Position)
        Position->QuadPart = Stream->Position;
    return S_OK;
}

static
HRESULT
WINAPI
Stream_SetSize(
    IStream *iface,
    ULARGE_INTEGER Size)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Stream_CopyTo(
    IStream *iface,
    IStream *Target,
    ULARGE_INTEGER Size,
    ULARGE_INTEGER *Read,
    ULARGE_INTEGER *Written)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Stream_Commit(
    IStream *iface,
    DWORD Flags)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Stream_Revert(
    IStream *iface)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Stream_LockRegion(
    IStream *iface,
    ULARGE_INTEGER Offset,
    ULARGE_INTEGER Size,
    DWORD Type)
{
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Stream_Stat(
    IStream *iface,
    STATSTG *Stat,
    DWORD Flags)
{
    ZeroMemory(Stat, sizeof(*Stat));
    Stat->type = STGTY_STREAM;
    Stat->cbSize.QuadPart = GetPosition(FromStream(iface)->Package);
    return S_OK;
}

static
HRESULT
WINAPI
Stream_Clone(
    IStream *iface,
    IStream **Clone)
{
    return E_NOTIMPL;
}

static const IStreamVtbl StreamTable =
{
    Stream_QueryInterface,
    Stream_AddRef,
    Stream_Release,
    Stream_Read,
    Stream_Write,
    Stream_Seek,
    Stream_SetSize,
    Stream_CopyTo,
    Stream_Commit,
    Stream_Revert,
    Stream_LockRegion,
    Stream_LockRegion,
    Stream_Stat,
    Stream_Clone
};

IStream *
PackageOpen(
    _In_ PPACKAGE Package)
{
    PPACKAGE_STREAM Stream = calloc(1, sizeof(*Stream));

    Stream->IStream_iface.lpVtbl = (IStreamVtbl *)&StreamTable;
    Stream->References = 1;
    Stream->Package = Package;
    return &Stream->IStream_iface;
}
