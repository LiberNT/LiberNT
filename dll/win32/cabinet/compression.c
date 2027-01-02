/*
 * PROJECT:     LiberNT Cabinet API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compression API
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "compression.h"

#include <compressapi.h>
#include <zlib.h>
#include <wimlib/compressor_ops.h>
#include <wimlib/decompressor_ops.h>
#include <wimlib/util.h>
#include <pseh/pseh2.h>

#define COMPRESSOR_MAGIC        0x706D6F43
#define DECOMPRESSOR_MAGIC      0x6D636544

#define BUFFER_MAGIC            0xC0E5510A
#define MSZIP_SIGNATURE         0x4B43

#define MSZIP_BLOCK_SIZE        0x8000
#define MSZIP_BLOCK_OVERHEAD    12
#define LZMS_MIN_BLOCK_SIZE     0x10000
#define MIN_BLOCK_SIZE          0x8000
#define MAX_BLOCK_SIZE          0x4000000
#define MAX_RAW_SIZE            0x40000000
#define LZMS_LEVEL              50

typedef struct _BUFFER_HEADER
{
    DWORD Magic;
    WORD HeaderSize;
    BYTE Check;
    BYTE Algorithm;
    ULONGLONG Size;
    ULONGLONG BlockSize;
} BUFFER_HEADER;

C_ASSERT(sizeof(BUFFER_HEADER) == 24);

typedef struct _MSZIP_STATE
{
    z_stream Stream;
    ULONG WindowSize;
    BYTE Window[MSZIP_BLOCK_SIZE];
} MSZIP_STATE;

typedef struct _COMPRESSION_HANDLE
{
    DWORD Magic;
    DWORD Algorithm;
    BOOL Raw;
    BOOL Failed;
    DWORD BlockSize;
    DWORD Level;
    COMPRESS_ALLOCATION_ROUTINES Routines;
    PVOID State;
} COMPRESSION_HANDLE;

typedef union _LZMS_ALLOCATION
{
    const COMPRESS_ALLOCATION_ROUTINES *Routines;
    BYTE Alignment[16];
} LZMS_ALLOCATION;

typedef struct _LZMS_CREATION
{
    struct _LZMS_CREATION *Next;
    DWORD ThreadId;
    const COMPRESS_ALLOCATION_ROUTINES *Routines;
} LZMS_CREATION;

/* wimlib allocates without a context: each thread that sets up a codec leaves the routines of its handle here */
static LZMS_CREATION *LzmsCreations;
static CRITICAL_SECTION LzmsLock = { (PRTL_CRITICAL_SECTION_DEBUG)-1, -1, 0, 0, 0, 0 };

static PVOID CDECL
DefaultAllocate(PVOID Context, SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

static VOID CDECL
DefaultFree(PVOID Context, PVOID Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

static const COMPRESS_ALLOCATION_ROUTINES *
FindLzmsRoutines(VOID)
{
    const LZMS_CREATION *Creation;
    DWORD ThreadId = GetCurrentThreadId();

    EnterCriticalSection(&LzmsLock);
    for (Creation = LzmsCreations; Creation->ThreadId != ThreadId; Creation = Creation->Next);
    LeaveCriticalSection(&LzmsLock);
    return Creation->Routines;
}

void *
wimlib_malloc(size_t Size)
{
    const COMPRESS_ALLOCATION_ROUTINES *Routines = FindLzmsRoutines();
    LZMS_ALLOCATION *Allocation;

    if (Size > MAXSIZE_T - sizeof(*Allocation))
        return NULL;
    Allocation = Routines->Allocate(Routines->UserContext, sizeof(*Allocation) + Size);
    if (!Allocation)
        return NULL;
    Allocation->Routines = Routines;
    return Allocation + 1;
}

void
wimlib_free_memory(void *Memory)
{
    LZMS_ALLOCATION *Allocation = Memory;

    if (!Allocation)
        return;
    Allocation--;
    Allocation->Routines->Free(Allocation->Routines->UserContext, Allocation);
}

void *
wimlib_aligned_malloc(size_t Size, size_t Alignment)
{
    BYTE *Memory, *Aligned;

    if (Size > MAXSIZE_T - Alignment - sizeof(PVOID))
        return NULL;
    Memory = wimlib_malloc(Size + Alignment + sizeof(PVOID));
    if (!Memory)
        return NULL;
    Aligned = (BYTE *)(((ULONG_PTR)Memory + sizeof(PVOID) + Alignment - 1) & ~(ULONG_PTR)(Alignment - 1));
    ((PVOID *)Aligned)[-1] = Memory;
    return Aligned;
}

void
wimlib_aligned_free(void *Memory)
{
    if (Memory)
        wimlib_free_memory(((PVOID *)Memory)[-1]);
}

static voidpf
ZlibAllocate(voidpf Context, uInt Items, uInt Size)
{
    const COMPRESS_ALLOCATION_ROUTINES *Routines = Context;

    return Routines->Allocate(Routines->UserContext, (SIZE_T)Items * Size);
}

static void
ZlibFree(voidpf Context, voidpf Memory)
{
    const COMPRESS_ALLOCATION_ROUTINES *Routines = Context;

    Routines->Free(Routines->UserContext, Memory);
}

static PVOID
LzmsCreate(const COMPRESS_ALLOCATION_ROUTINES *Routines, BOOL Compressor, DWORD BlockSize)
{
    LZMS_CREATION Creation = { NULL, GetCurrentThreadId(), Routines };
    LZMS_CREATION **Link;
    PVOID State = NULL;
    int Result = 0;

    EnterCriticalSection(&LzmsLock);
    Creation.Next = LzmsCreations;
    LzmsCreations = &Creation;
    LeaveCriticalSection(&LzmsLock);

    _SEH2_TRY
    {
        if (Compressor)
            Result = lzms_compressor_ops.create_compressor(BlockSize, LZMS_LEVEL, false, &State);
        else
            Result = lzms_decompressor_ops.create_decompressor(BlockSize, &State);
    }
    _SEH2_FINALLY
    {
        EnterCriticalSection(&LzmsLock);
        for (Link = &LzmsCreations; *Link != &Creation; Link = &(*Link)->Next);
        *Link = Creation.Next;
        LeaveCriticalSection(&LzmsLock);
    }
    _SEH2_END;

    return Result ? NULL : State;
}

static VOID
FreeState(COMPRESSION_HANDLE *Handle)
{
    BOOL Compressor = Handle->Magic == COMPRESSOR_MAGIC;

    if (!Handle->State)
        return;

    switch (Handle->Algorithm)
    {
        case COMPRESS_ALGORITHM_LZMS:
            if (Compressor)
                lzms_compressor_ops.free_compressor(Handle->State);
            else
                lzms_decompressor_ops.free_decompressor(Handle->State);
            return;

        case COMPRESS_ALGORITHM_MSZIP:
            if (Compressor)
                deflateEnd(&((MSZIP_STATE *)Handle->State)->Stream);
            else
                inflateEnd(&((MSZIP_STATE *)Handle->State)->Stream);
            break;
    }
    Handle->Routines.Free(Handle->Routines.UserContext, Handle->State);
}

static BOOL
CreateState(COMPRESSION_HANDLE *Handle)
{
    BOOL Compressor = Handle->Magic == COMPRESSOR_MAGIC;
    SIZE_T Size;

    switch (Handle->Algorithm)
    {
        case COMPRESS_ALGORITHM_MSZIP:
            Size = sizeof(MSZIP_STATE);
            break;

        case COMPRESS_ALGORITHM_XPRESS:
            if (!Compressor)
                return TRUE;
            Size = XpressCompressorSize(FALSE);
            break;

        case COMPRESS_ALGORITHM_XPRESS_HUFF:
            Size = Compressor ? XpressCompressorSize(TRUE) : XpressHuffDecoderSize();
            break;

        case COMPRESS_ALGORITHM_LZMS:
            Handle->State = LzmsCreate(&Handle->Routines, Compressor, Compressor ? Handle->BlockSize : MAX_RAW_SIZE);
            return Handle->State != NULL;

        default:
            return TRUE;
    }

    Handle->State = Handle->Routines.Allocate(Handle->Routines.UserContext, Size);
    if (!Handle->State)
        return FALSE;

    if (Handle->Algorithm == COMPRESS_ALGORITHM_MSZIP)
    {
        MSZIP_STATE *Mszip = Handle->State;
        int Result;

        memset(&Mszip->Stream, 0, sizeof(Mszip->Stream));
        Mszip->Stream.zalloc = ZlibAllocate;
        Mszip->Stream.zfree = ZlibFree;
        Mszip->Stream.opaque = &Handle->Routines;
        Mszip->WindowSize = 0;
        if (Compressor)
            Result = deflateInit2(&Mszip->Stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, MAX_MEM_LEVEL - 1, Z_DEFAULT_STRATEGY);
        else
        {
            /* A first dictionary makes zlib allocate its window now instead of in the middle of a block */
            Result = inflateInit2(&Mszip->Stream, -MAX_WBITS);
            if (Result == Z_OK)
            {
                memset(Mszip->Window, 0, sizeof(Mszip->Window));
                Result = inflateSetDictionary(&Mszip->Stream, Mszip->Window, sizeof(Mszip->Window));
                if (Result != Z_OK)
                    inflateEnd(&Mszip->Stream);
            }
        }
        if (Result != Z_OK)
        {
            Handle->Routines.Free(Handle->Routines.UserContext, Handle->State);
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL
CreateHandle(DWORD Magic, DWORD Algorithm, const COMPRESS_ALLOCATION_ROUTINES *Routines, PVOID *Result)
{
    static const COMPRESS_ALLOCATION_ROUTINES DefaultRoutines = { DefaultAllocate, DefaultFree, NULL };
    COMPRESSION_HANDLE *Handle;
    DWORD Base = Algorithm & ~COMPRESS_RAW;

    if (!Routines)
        Routines = &DefaultRoutines;
    if (!Result || !Routines->Allocate || !Routines->Free ||
        Base <= COMPRESS_ALGORITHM_INVALID || Base >= COMPRESS_ALGORITHM_MAX)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Handle = Routines->Allocate(Routines->UserContext, sizeof(*Handle));
    if (!Handle)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    memset(Handle, 0, sizeof(*Handle));
    Handle->Magic = Magic;
    Handle->Algorithm = Base;
    Handle->Raw = (Algorithm & COMPRESS_RAW) != 0;
    Handle->Routines = *Routines;
    switch (Base)
    {
        case COMPRESS_ALGORITHM_MSZIP:
            Handle->BlockSize = MSZIP_BLOCK_SIZE;
            break;
        case COMPRESS_ALGORITHM_LZMS:
            Handle->BlockSize = LZMS_MIN_BLOCK_SIZE;
            break;
        default:
            Handle->BlockSize = Handle->Raw ? MAX_RAW_SIZE : MAX_BLOCK_SIZE;
            break;
    }

    if (!CreateState(Handle))
    {
        Routines->Free(Routines->UserContext, Handle);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    *Result = Handle;
    return TRUE;
}

static COMPRESSION_HANDLE *
GetHandle(PVOID Value, DWORD Magic)
{
    COMPRESSION_HANDLE *Handle = Value;

    if (!Handle || Handle->Magic != Magic)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    return Handle;
}

static BOOL
CloseHandleState(PVOID Value, DWORD Magic)
{
    COMPRESSION_HANDLE *Handle = GetHandle(Value, Magic);
    COMPRESS_ALLOCATION_ROUTINES Routines;

    if (!Handle)
        return FALSE;
    FreeState(Handle);
    Routines = Handle->Routines;
    Handle->Magic = 0;
    Routines.Free(Routines.UserContext, Handle);
    return TRUE;
}

static BOOL
ResetHandle(PVOID Value, DWORD Magic)
{
    COMPRESSION_HANDLE *Handle = GetHandle(Value, Magic);

    if (!Handle)
        return FALSE;
    Handle->Failed = FALSE;
    if (Handle->Algorithm == COMPRESS_ALGORITHM_MSZIP)
        ((MSZIP_STATE *)Handle->State)->WindowSize = 0;
    return TRUE;
}

/* Returns the compressor setting behind an information class, NULL when the algorithm does not have it */
static DWORD *
GetSetting(COMPRESSION_HANDLE *Handle, COMPRESS_INFORMATION_CLASS Class, const VOID *Information, SIZE_T Size)
{
    DWORD *Setting = NULL;

    if (!Information || !Size)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (Handle->Magic == COMPRESSOR_MAGIC)
    {
        if (Class == COMPRESS_INFORMATION_CLASS_BLOCK_SIZE && Handle->Algorithm == COMPRESS_ALGORITHM_LZMS)
            Setting = &Handle->BlockSize;
        else if (Class == COMPRESS_INFORMATION_CLASS_LEVEL &&
                 (Handle->Algorithm == COMPRESS_ALGORITHM_XPRESS || Handle->Algorithm == COMPRESS_ALGORITHM_XPRESS_HUFF))
            Setting = &Handle->Level;
    }
    if (!Setting)
    {
        SetLastError(ERROR_UNSUPPORTED_TYPE);
        return NULL;
    }
    if (Size != sizeof(DWORD))
    {
        SetLastError(ERROR_BAD_LENGTH);
        return NULL;
    }
    return Setting;
}

static BOOL
QueryInformation(PVOID Value, DWORD Magic, COMPRESS_INFORMATION_CLASS Class, PVOID Information, SIZE_T Size)
{
    COMPRESSION_HANDLE *Handle = GetHandle(Value, Magic);
    DWORD *Setting;

    if (!Handle)
        return FALSE;
    Setting = GetSetting(Handle, Class, Information, Size);
    if (!Setting)
        return FALSE;
    memcpy(Information, Setting, sizeof(*Setting));
    return TRUE;
}

static BOOL
SetInformation(PVOID Value, DWORD Magic, COMPRESS_INFORMATION_CLASS Class, const VOID *Information, SIZE_T Size)
{
    COMPRESSION_HANDLE *Handle = GetHandle(Value, Magic);
    DWORD *Setting, New;

    if (!Handle)
        return FALSE;
    Setting = GetSetting(Handle, Class, Information, Size);
    if (!Setting)
        return FALSE;
    memcpy(&New, Information, sizeof(New));

    if (Class == COMPRESS_INFORMATION_CLASS_LEVEL)
    {
        if (New > 1)
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
    }
    else
    {
        if (New < LZMS_MIN_BLOCK_SIZE || New > MAX_BLOCK_SIZE)
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        if (New != Handle->BlockSize)
        {
            PVOID State = LzmsCreate(&Handle->Routines, TRUE, New);

            if (!State)
            {
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                return FALSE;
            }
            FreeState(Handle);
            Handle->State = State;
        }
    }
    *Setting = New;
    return TRUE;
}

static BYTE
HeaderCheck(const BUFFER_HEADER *Header)
{
    BUFFER_HEADER Copy = *Header;

    /* CRC-32 without its usual inversions */
    Copy.Check = 0;
    return (BYTE)~crc32(0xFFFFFFFF, (const Bytef *)&Copy, sizeof(Copy));
}

static SIZE_T
AddSize(SIZE_T Left, SIZE_T Right)
{
    return Left > MAXSIZE_T - Right ? MAXSIZE_T : Left + Right;
}

static SIZE_T
MaxCompressedSize(const COMPRESSION_HANDLE *Handle, SIZE_T HeaderSize, SIZE_T DataSize, SIZE_T BlockSize)
{
    SIZE_T Overhead = Handle->Algorithm == COMPRESS_ALGORITHM_MSZIP ? MSZIP_BLOCK_OVERHEAD : 0;
    SIZE_T Blocks;

    if (Handle->Raw)
        return AddSize(DataSize, Overhead);

    Blocks = DataSize / BlockSize + (DataSize % BlockSize != 0);
    Overhead += sizeof(DWORD) * 2;
    if (Blocks > MAXSIZE_T / Overhead)
        return MAXSIZE_T;
    return AddSize(AddSize(Blocks * Overhead, HeaderSize + sizeof(DWORD) * 2), DataSize);
}

static VOID
MszipRemember(MSZIP_STATE *State, const BYTE *Data, SIZE_T Size)
{
    ULONG Keep;

    if (Size >= sizeof(State->Window))
    {
        memcpy(State->Window, Data + Size - sizeof(State->Window), sizeof(State->Window));
        State->WindowSize = sizeof(State->Window);
        return;
    }
    Keep = min(State->WindowSize, sizeof(State->Window) - (ULONG)Size);
    memmove(State->Window, State->Window + State->WindowSize - Keep, Keep);
    memcpy(State->Window + Keep, Data, Size);
    State->WindowSize = Keep + (ULONG)Size;
}

static SIZE_T
MszipCompress(MSZIP_STATE *State, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize)
{
    z_stream *Stream = &State->Stream;
    SIZE_T StoredSize = 2 + 5 + InSize, Size = 0;
    int Result;

    if (OutSize > 2 && deflateReset(Stream) == Z_OK &&
        (!State->WindowSize || deflateSetDictionary(Stream, State->Window, State->WindowSize) == Z_OK))
    {
        Stream->next_in = (Bytef *)In;
        Stream->avail_in = (uInt)InSize;
        Stream->next_out = Out + 2;
        Stream->avail_out = (uInt)min(OutSize, StoredSize) - 2;
        Result = deflate(Stream, Z_FINISH);
        if (Result == Z_STREAM_END)
            Size = Stream->next_out - Out;
    }

    if (!Size)
    {
        if (OutSize < StoredSize)
            return 0;
        Out[2] = 1;
        Out[3] = (BYTE)InSize;
        Out[4] = (BYTE)(InSize >> 8);
        Out[5] = (BYTE)~Out[3];
        Out[6] = (BYTE)~Out[4];
        memcpy(Out + 7, In, InSize);
        Size = StoredSize;
    }
    Out[0] = (BYTE)MSZIP_SIGNATURE;
    Out[1] = MSZIP_SIGNATURE >> 8;

    /* Only a full block is followed by a block that refers to it */
    State->WindowSize = 0;
    if (InSize == MSZIP_BLOCK_SIZE)
        MszipRemember(State, In, InSize);
    return Size;
}

static BOOL
MszipDecompress(MSZIP_STATE *State, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize)
{
    z_stream *Stream = &State->Stream;
    int Result;

    if (InSize < 2 || In[0] != (BYTE)MSZIP_SIGNATURE || In[1] != MSZIP_SIGNATURE >> 8)
        return FALSE;
    if (inflateReset(Stream) != Z_OK ||
        (State->WindowSize && inflateSetDictionary(Stream, State->Window, State->WindowSize) != Z_OK))
    {
        return FALSE;
    }

    Stream->next_in = (Bytef *)In + 2;
    Stream->avail_in = (uInt)min(InSize - 2, MAXDWORD);
    Stream->next_out = Out;
    Stream->avail_out = (uInt)OutSize;
    Result = inflate(Stream, Z_SYNC_FLUSH);
    if (Stream->avail_out || (Result != Z_OK && Result != Z_STREAM_END && Result != Z_BUF_ERROR))
        return FALSE;
    MszipRemember(State, Out, OutSize);
    return TRUE;
}

/* Returns 0 when the block does not fit in OutSize bytes */
static SIZE_T
CompressBlock(COMPRESSION_HANDLE *Handle, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize)
{
    SIZE_T Limit = min(OutSize, InSize - 1), Size = 0;

    switch (Handle->Algorithm)
    {
        case COMPRESS_ALGORITHM_MSZIP:
            return MszipCompress(Handle->State, In, InSize, Out, OutSize);
        case COMPRESS_ALGORITHM_XPRESS:
            Size = XpressCompress(Handle->State, Handle->Level, In, InSize, Out, Limit);
            break;
        case COMPRESS_ALGORITHM_XPRESS_HUFF:
            Size = XpressHuffCompress(Handle->State, Handle->Level, In, InSize, Out, Limit);
            break;
        case COMPRESS_ALGORITHM_LZMS:
            Size = lzms_compressor_ops.compress(In, InSize, Out, Limit, Handle->State);
            break;
    }

    if (!Size && OutSize >= InSize)
    {
        memcpy(Out, In, InSize);
        Size = InSize;
    }
    return Size;
}

static BOOL
DecompressBlock(COMPRESSION_HANDLE *Handle, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize, SIZE_T *Written)
{
    BOOL Success;

    *Written = 0;
    if (Handle->Algorithm == COMPRESS_ALGORITHM_MSZIP)
    {
        Success = MszipDecompress(Handle->State, In, InSize, Out, OutSize);
    }
    else if (InSize == OutSize)
    {
        memcpy(Out, In, InSize);
        Success = TRUE;
    }
    else if (InSize > OutSize)
    {
        return FALSE;
    }
    else
    {
        switch (Handle->Algorithm)
        {
            case COMPRESS_ALGORITHM_XPRESS:
                return XpressDecompress(In, InSize, Out, OutSize, Written);
            case COMPRESS_ALGORITHM_XPRESS_HUFF:
                Success = XpressHuffDecompress(Handle->State, In, InSize, Out, OutSize);
                break;
            case COMPRESS_ALGORITHM_LZMS:
                Success = !lzms_decompressor_ops.decompress(In, InSize, Out, OutSize, Handle->State);
                break;
            default:
                return FALSE;
        }
    }
    if (Success)
        *Written = OutSize;
    return Success;
}

static BOOL
ReadHeader(const COMPRESSION_HANDLE *Handle, const BYTE *Data, SIZE_T DataSize, BUFFER_HEADER *Header)
{
    if (DataSize < sizeof(*Header) + sizeof(DWORD))
        return FALSE;
    memcpy(Header, Data, sizeof(*Header));
    if (Header->Magic != BUFFER_MAGIC || Header->HeaderSize != sizeof(*Header) ||
        Header->Check != HeaderCheck(Header) || Header->Algorithm != Handle->Algorithm)
    {
        return FALSE;
    }
    if (!Header->Size || Header->Size > MAXSIZE_T || Header->BlockSize > MAX_BLOCK_SIZE)
        return FALSE;
    return Header->BlockSize == Header->Size || Header->BlockSize >= MIN_BLOCK_SIZE;
}

BOOL WINAPI
CreateCompressor(DWORD Algorithm, COMPRESS_ALLOCATION_ROUTINES *Routines, COMPRESSOR_HANDLE *Handle)
{
    return CreateHandle(COMPRESSOR_MAGIC, Algorithm, Routines, (PVOID *)Handle);
}

BOOL WINAPI
SetCompressorInformation(COMPRESSOR_HANDLE Handle, COMPRESS_INFORMATION_CLASS Class, LPCVOID Information, SIZE_T Size)
{
    return SetInformation(Handle, COMPRESSOR_MAGIC, Class, Information, Size);
}

BOOL WINAPI
QueryCompressorInformation(COMPRESSOR_HANDLE Handle, COMPRESS_INFORMATION_CLASS Class, PVOID Information, SIZE_T Size)
{
    return QueryInformation(Handle, COMPRESSOR_MAGIC, Class, Information, Size);
}

BOOL WINAPI
Compress(COMPRESSOR_HANDLE CompressorHandle, const VOID *Data, SIZE_T DataSize,
         VOID *Buffer, SIZE_T BufferSize, SIZE_T *CompressedSize)
{
    COMPRESSION_HANDLE *Handle = GetHandle(CompressorHandle, COMPRESSOR_MAGIC);
    const BYTE *In = Data;
    BYTE *Out = Buffer;
    SIZE_T Size = 0, BlockSize, Done;

    if (!Handle)
        return FALSE;
    if (!DataSize || (!Data && Buffer))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Handle->Raw && DataSize > Handle->BlockSize)
    {
        if (CompressedSize)
            *CompressedSize = Handle->BlockSize;
        SetLastError(ERROR_BUFFER_OVERFLOW);
        return FALSE;
    }

    if (Buffer && Handle->Raw)
    {
        Size = CompressBlock(Handle, In, DataSize, Out, BufferSize);
    }
    else if (Buffer && BufferSize >= sizeof(BUFFER_HEADER))
    {
        BUFFER_HEADER Header = { BUFFER_MAGIC, sizeof(Header), 0, (BYTE)Handle->Algorithm, DataSize, min(DataSize, Handle->BlockSize) };

        Header.Check = HeaderCheck(&Header);
        memcpy(Out, &Header, sizeof(Header));
        Size = sizeof(Header);
        ResetHandle(Handle, COMPRESSOR_MAGIC);
        for (Done = 0; Done < DataSize; Done += BlockSize)
        {
            DWORD Compressed = 0;

            BlockSize = min(DataSize - Done, Handle->BlockSize);
            if (BufferSize - Size > sizeof(Compressed))
            {
                Compressed = (DWORD)CompressBlock(Handle, In + Done, BlockSize, Out + Size + sizeof(Compressed),
                                                  BufferSize - Size - sizeof(Compressed));
            }
            if (!Compressed)
            {
                Size = 0;
                break;
            }
            memcpy(Out + Size, &Compressed, sizeof(Compressed));
            Size += sizeof(Compressed) + Compressed;
        }
    }

    if (CompressedSize)
        *CompressedSize = Size ? Size : MaxCompressedSize(Handle, sizeof(BUFFER_HEADER), DataSize, Handle->BlockSize);
    if (!Size)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI
ResetCompressor(COMPRESSOR_HANDLE Handle)
{
    return ResetHandle(Handle, COMPRESSOR_MAGIC);
}

BOOL WINAPI
CloseCompressor(COMPRESSOR_HANDLE Handle)
{
    return CloseHandleState(Handle, COMPRESSOR_MAGIC);
}

BOOL WINAPI
CreateDecompressor(DWORD Algorithm, COMPRESS_ALLOCATION_ROUTINES *Routines, DECOMPRESSOR_HANDLE *Handle)
{
    return CreateHandle(DECOMPRESSOR_MAGIC, Algorithm, Routines, (PVOID *)Handle);
}

BOOL WINAPI
SetDecompressorInformation(DECOMPRESSOR_HANDLE Handle, COMPRESS_INFORMATION_CLASS Class, LPCVOID Information, SIZE_T Size)
{
    return SetInformation(Handle, DECOMPRESSOR_MAGIC, Class, Information, Size);
}

BOOL WINAPI
QueryDecompressorInformation(DECOMPRESSOR_HANDLE Handle, COMPRESS_INFORMATION_CLASS Class, PVOID Information, SIZE_T Size)
{
    return QueryInformation(Handle, DECOMPRESSOR_MAGIC, Class, Information, Size);
}

static BOOL
DecompressRaw(COMPRESSION_HANDLE *Handle, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize, SIZE_T *Written)
{
    SIZE_T Limit = Handle->Algorithm == COMPRESS_ALGORITHM_MSZIP ? MSZIP_BLOCK_SIZE : MAX_RAW_SIZE;
    DWORD Error = ERROR_SUCCESS;

    if (Handle->Failed)
    {
        Error = ERROR_ERRORS_ENCOUNTERED;
        *Written = 0;
    }
    else if (OutSize > Limit && Handle->Algorithm != COMPRESS_ALGORITHM_NULL)
    {
        Error = ERROR_BUFFER_OVERFLOW;
        *Written = Limit;
    }
    else if (!DecompressBlock(Handle, In, InSize, Out, OutSize, Written))
    {
        Error = ERROR_BAD_COMPRESSION_BUFFER;
        Handle->Failed = Handle->Algorithm == COMPRESS_ALGORITHM_MSZIP;
    }

    if (Error)
        SetLastError(Error);
    return !Error;
}

BOOL WINAPI
Decompress(DECOMPRESSOR_HANDLE DecompressorHandle, const VOID *Data, SIZE_T DataSize,
           VOID *Buffer, SIZE_T BufferSize, SIZE_T *DecompressedSize)
{
    COMPRESSION_HANDLE *Handle = GetHandle(DecompressorHandle, DECOMPRESSOR_MAGIC);
    const BYTE *In = Data;
    BYTE *Out = Buffer;
    SIZE_T Unused, Next, Done, BlockSize, Written;
    BUFFER_HEADER Header;

    if (!Handle)
        return FALSE;
    if (!DecompressedSize)
        DecompressedSize = &Unused;

    if (Handle->Raw && (!Buffer || !BufferSize))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!DataSize)
    {
        /* Windows answers with the largest compressed size of BufferSize bytes, for the largest header and 1-byte blocks */
        *DecompressedSize = MaxCompressedSize(Handle, MAXWORD, BufferSize, 1);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (!Data)
    {
        SetLastError(DataSize < sizeof(Header) + sizeof(DWORD) && !Handle->Raw ? ERROR_BAD_COMPRESSION_BUFFER : ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Handle->Raw)
        return DecompressRaw(Handle, In, DataSize, Out, BufferSize, DecompressedSize);

    if (!ReadHeader(Handle, In, DataSize, &Header))
    {
        SetLastError(ERROR_BAD_COMPRESSION_BUFFER);
        return FALSE;
    }
    if (!Buffer || BufferSize < Header.Size)
    {
        *DecompressedSize = (SIZE_T)Header.Size;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    ResetHandle(Handle, DECOMPRESSOR_MAGIC);
    Next = sizeof(Header);
    for (Done = 0; Done < Header.Size; Done += BlockSize)
    {
        DWORD Compressed;

        BlockSize = (SIZE_T)min(Header.Size - Done, Header.BlockSize);
        if (DataSize - Next < sizeof(Compressed))
            break;
        memcpy(&Compressed, In + Next, sizeof(Compressed));
        Next += sizeof(Compressed);
        if (Compressed > DataSize - Next ||
            !DecompressBlock(Handle, In + Next, Compressed, Out + Done, BlockSize, &Written))
        {
            break;
        }
        Next += Compressed;
    }
    if (Done < Header.Size)
    {
        SetLastError(ERROR_BAD_COMPRESSION_BUFFER);
        return FALSE;
    }
    *DecompressedSize = Done;
    return TRUE;
}

BOOL WINAPI
ResetDecompressor(DECOMPRESSOR_HANDLE Handle)
{
    return ResetHandle(Handle, DECOMPRESSOR_MAGIC);
}

BOOL WINAPI
CloseDecompressor(DECOMPRESSOR_HANDLE Handle)
{
    return CloseHandleState(Handle, DECOMPRESSOR_MAGIC);
}
