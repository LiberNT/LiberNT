/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectMusic loads a wave only with a complete format and data, and downloads only sizes that fit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define INITGUID
#include <setjmp.h>
#include <signal.h>
#include <windows.h>
#include <mmreg.h>
#include <msacm.h>
#include "dll/directx/wine/dmusic/wave.c"
#include <hostcheck.h>

#define DATA_SIZE 800
#define FILE_SIZE 4096
#define CRASHED ((HRESULT)0x8BADF00D)

#define HAS_FORMAT 1
#define HAS_DATA 2
#define DATA_FIRST 4
#define HAS_SAMPLES 8
#define NO_SAMPLES 16

typedef struct _WAVE_FILE
{
    const char *Name;
    DWORD Chunks;
    DWORD FormatSize;
    WAVEFORMATEX Format;
    HRESULT Result;
    REFERENCE_TIME Duration;
} WAVE_FILE;

static const WAVE_FILE Files[] =
{
    { "8 bits, mono", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, S_OK, 10000000 },
    { "16 bits, stereo", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_PCM, 2, 100, 400, 4, 16 }, S_OK, 20000000 },
    { "extra size of a plain format", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8, 500 }, S_OK, 10000000 },
    { "data before the format", DATA_FIRST | HAS_FORMAT, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, S_OK, 10000000 },
    { "no bytes per second", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 800, 0, 1, 8 }, S_OK, 10000000 },
    { "no samples per second", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 0, 0, 1, 8 }, S_OK, 0 },
    { "no chunks", 0, 0, { 0 }, E_INVALIDARG, 0 },
    { "no format", HAS_DATA, 0, { 0 }, E_INVALIDARG, 0 },
    { "no data", HAS_FORMAT, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, E_INVALIDARG, 0 },
    { "empty format", HAS_FORMAT | HAS_DATA, 0, { 0 }, E_INVALIDARG, 0 },
    { "cut format", HAS_FORMAT | HAS_DATA, 14, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, E_INVALIDARG, 0 },
    { "24 bits", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 100, 300, 3, 24 }, E_INVALIDARG, 0 },
    { "coded format without its extra size", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_ADPCM, 1, 8000, 4096, 256, 4 }, E_INVALIDARG, 0 },
    { "coded format with a cut extra part", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ADPCM, 1, 8000, 4096, 256, 4, 32 }, E_INVALIDARG, 0 },
    { "coded format with a sample count", HAS_SAMPLES | HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ALAW, 1, 800, 800, 1, 8 }, S_OK, 10000000 },
    { "coded format without a sample count", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ALAW, 1, 800, 800, 1, 8 }, DSERR_BADFORMAT, 10000000 },
    { "coded format with no samples", NO_SAMPLES | HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ALAW, 1, 800, 800, 1, 8 }, DSERR_BADFORMAT, 10000000 },
    { "no block alignment", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 0, 8 }, E_INVALIDARG, 0 },
};

static const WAVE_FILE NoCodecFile =
    { "coded format without a codec", HAS_SAMPLES | HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_DEVELOPMENT, 1, 800, 800, 1, 8 }, E_INVALIDARG };

typedef struct _OTHER_FILE
{
    const char *Name;
    const char *Start;
    DWORD StartSize;
    BOOL HasWave;
    HRESULT Result;
    BOOL Described;
} OTHER_FILE;

static const OTHER_FILE OtherFiles[] =
{
    { "empty file", "", 0, FALSE, E_INVALIDARG },
    { "cut file", "RIFF", 4, FALSE, E_INVALIDARG },
    { "file without a type", "RIFF\4\0\0\0", 8, FALSE, E_INVALIDARG },
    { "picture file", "RIFF\4\0\0\0AVI ", 12, FALSE, E_INVALIDARG },
    { "list with the type of a wave", "LIST\4\0\0\0WAVE", 12, FALSE, E_INVALIDARG, TRUE },
    { "text", "This is not a wave file.", 24, FALSE, E_INVALIDARG },
    { "wave behind another file", "RIFF\4\0\0\0AVI ", 12, TRUE, S_OK },
    { "wave behind a chunk", "JUNK\3\0\0\0abc", 12, TRUE, S_OK },
};

static BYTE *
Append(BYTE *Position, const void *Data, DWORD Size)
{
    CopyMemory(Position, Data, Size);
    return Position + Size;
}

static BYTE *
AppendHeader(BYTE *Position, DWORD Id, DWORD Size)
{
    return Append(Append(Position, &Id, sizeof(Id)), &Size, sizeof(Size));
}

static DWORD
BuildFile(const WAVE_FILE *File, BYTE *Buffer)
{
    BYTE *Position = AppendHeader(Buffer, mmioFOURCC('R', 'I', 'F', 'F'), 0);
    DWORD Type = mmioFOURCC('W', 'A', 'V', 'E'), Size;

    Position = Append(Position, &Type, sizeof(Type));
    if (File->Chunks & (HAS_SAMPLES | NO_SAMPLES))
    {
        DWORD Samples = File->Chunks & HAS_SAMPLES ? DATA_SIZE : 0;

        Position = AppendHeader(Position, mmioFOURCC('f', 'a', 'c', 't'), sizeof(Samples));
        Position = Append(Position, &Samples, sizeof(Samples));
    }
    if (File->Chunks & DATA_FIRST)
        Position = AppendHeader(Position, mmioFOURCC('d', 'a', 't', 'a'), DATA_SIZE) + DATA_SIZE;
    if (File->Chunks & HAS_FORMAT)
    {
        Position = AppendHeader(Position, mmioFOURCC('f', 'm', 't', ' '), File->FormatSize);
        Position = Append(Position, &File->Format, File->FormatSize);
    }
    if (File->Chunks & HAS_DATA)
        Position = AppendHeader(Position, mmioFOURCC('d', 'a', 't', 'a'), DATA_SIZE) + DATA_SIZE;
    Size = (DWORD)(Position - Buffer) - 8;
    CopyMemory(Buffer + 4, &Size, sizeof(Size));
    return Size + 8;
}

typedef struct _MEMORY_STREAM
{
    IStream Stream;
    const BYTE *Data;
    ULONG Size;
    ULONG Position;
} MEMORY_STREAM;

static const IStreamVtbl StreamTable;
static MEMORY_STREAM Streams[8];
static ULONG StreamCount;
static sigjmp_buf Crash;
static ULONG AllocatedSize;
static BYTE DownloadMemory[FILE_SIZE];

static IStream *
OpenStream(const BYTE *Data, ULONG Size, ULONG Position)
{
    MEMORY_STREAM *Stream = &Streams[StreamCount++ % ARRAYSIZE(Streams)];

    *Stream = (MEMORY_STREAM){ { &StreamTable }, Data, Size, Position };
    return &Stream->Stream;
}

static ULONG WINAPI
StreamReference(IStream *Iface)
{
    return 1;
}

static HRESULT WINAPI
StreamRead(IStream *Iface, void *Buffer, ULONG Size, ULONG *Read)
{
    MEMORY_STREAM *Stream = CONTAINING_RECORD(Iface, MEMORY_STREAM, Stream);
    ULONG Count = min(Size, Stream->Size - min(Stream->Position, Stream->Size));

    CopyMemory(Buffer, Stream->Data + Stream->Position, Count);
    Stream->Position += Count;
    if (Read)
        *Read = Count;
    return Count == Size ? S_OK : S_FALSE;
}

static HRESULT WINAPI
StreamSeek(IStream *Iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *Position)
{
    MEMORY_STREAM *Stream = CONTAINING_RECORD(Iface, MEMORY_STREAM, Stream);

    Stream->Position = (Origin == STREAM_SEEK_CUR ? Stream->Position : 0) + (ULONG)Move.QuadPart;
    if (Position)
        Position->QuadPart = Stream->Position;
    return S_OK;
}

static HRESULT WINAPI
StreamClone(IStream *Iface, IStream **Copy)
{
    MEMORY_STREAM *Stream = CONTAINING_RECORD(Iface, MEMORY_STREAM, Stream);

    *Copy = OpenStream(Stream->Data, Stream->Size, Stream->Position);
    return S_OK;
}

static const IStreamVtbl StreamTable =
{
    .AddRef = StreamReference,
    .Release = StreamReference,
    .Read = StreamRead,
    .Seek = StreamSeek,
    .Clone = StreamClone,
};

MMRESULT ACMAPI
acmFormatSuggest(HACMDRIVER Driver, LPWAVEFORMATEX Source, LPWAVEFORMATEX Target, DWORD TargetSize, DWORD Flags)
{
    HOST_CHECK(Driver == NULL && TargetSize >= sizeof(*Target) && Flags == ACM_FORMATSUGGESTF_WFORMATTAG);
    HOST_CHECK(Source->wFormatTag != WAVE_FORMAT_PCM && Target->wFormatTag == WAVE_FORMAT_PCM);
    return Source->wFormatTag == WAVE_FORMAT_ALAW ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
}

static ULONG WINAPI
DownloadRelease(IDirectMusicDownload *Iface)
{
    return 0;
}

static HRESULT WINAPI
DownloadGetBuffer(IDirectMusicDownload *Iface, void **Buffer, DWORD *Size)
{
    *Buffer = DownloadMemory;
    *Size = AllocatedSize;
    return S_OK;
}

static const IDirectMusicDownloadVtbl DownloadTable = { .Release = DownloadRelease, .GetBuffer = DownloadGetBuffer };
static IDirectMusicDownload Download = { &DownloadTable };

static HRESULT WINAPI
PortAllocateBuffer(IDirectMusicPortDownload *Iface, DWORD Size, IDirectMusicDownload **Result)
{
    AllocatedSize = Size;
    *Result = &Download;
    return S_OK;
}

static HRESULT WINAPI
PortGetId(IDirectMusicPortDownload *Iface, DWORD *Id, DWORD Count)
{
    *Id = 7;
    return S_OK;
}

static HRESULT WINAPI
PortDownload(IDirectMusicPortDownload *Iface, IDirectMusicDownload *Object)
{
    return S_OK;
}

static const IDirectMusicPortDownloadVtbl PortTable =
{
    .AllocateBuffer = PortAllocateBuffer,
    .GetDLId = PortGetId,
    .Download = PortDownload,
};
static IDirectMusicPortDownload Port = { &PortTable };

static void
OnCrash(int Signal)
{
    siglongjmp(Crash, Signal);
}

static HRESULT
CreateFromFile(const BYTE *File, ULONG Size, IDirectMusicObject **Object)
{
    struct chunk_entry Chunk = { 0 };
    IStream *Stream = OpenStream(File, Size, 0);

    if (stream_next_chunk(Stream, &Chunk) != S_OK)
        return E_UNEXPECTED;
    return wave_create_from_chunk(Stream, &Chunk, Object);
}

static HRESULT
DescribeFile(const BYTE *File, ULONG Size)
{
    DMUS_OBJECTDESC Description = { sizeof(Description) };
    IDirectMusicObject *Object;
    HRESULT Result;

    wave_create(&Object);
    Result = IDirectMusicObject_ParseDescriptor(Object, OpenStream(File, Size, 0), &Description);
    IDirectMusicObject_Release(Object);
    return Result;
}

static HRESULT
LoadFile(const BYTE *File, ULONG Size)
{
    IDirectMusicObject *Object;
    IPersistStream *Persist;
    HRESULT Result;

    if (sigsetjmp(Crash, 1))
        return CRASHED;
    wave_create(&Object);
    IDirectMusicObject_QueryInterface(Object, &IID_IPersistStream, (void **)&Persist);
    Result = IPersistStream_Load(Persist, File ? OpenStream(File, Size, 0) : NULL);
    IPersistStream_Release(Persist);
    IDirectMusicObject_Release(Object);
    return Result;
}

static void
CheckChunk(const WAVE_FILE *Case, const BYTE *File, ULONG Size)
{
    HRESULT Expected = Case->Result == E_INVALIDARG ? DMUS_E_UNSUPPORTED_STREAM : S_OK, Result;
    IDirectMusicObject *Object = NULL;
    REFERENCE_TIME Duration = 0;

    Result = CreateFromFile(File, Size, &Object);
    HOST_CHECK_MSG(Result == Expected, "%s: the wave was created with %08x, expected %08x", Case->Name,
                   (unsigned int)Result, (unsigned int)Expected);
    if (Result != S_OK)
        return;
    if (sigsetjmp(Crash, 1))
        Result = CRASHED;
    else
        Result = wave_get_duration(Object, &Duration);
    HOST_CHECK_MSG(Result == (Case->Duration ? S_OK : DMUS_E_BADWAVE), "%s: the duration returned %08x", Case->Name,
                   (unsigned int)Result);
    HOST_CHECK_MSG(Duration == Case->Duration, "%s: the duration is %lld, expected %lld", Case->Name,
                   (long long)Duration, (long long)Case->Duration);
    IDirectMusicObject_Release(Object);
}

static void
CheckDownload(ULONG DataSize, HRESULT Expected)
{
    IDirectMusicObject *Object = NULL;
    BYTE File[FILE_SIZE] = { 0 };
    ULONG RiffSize = max(DataSize, 0xFFFFFFFE), Size;
    DWORD Id = 0;
    HRESULT Result;

    Size = BuildFile(&Files[0], File);
    CopyMemory(File + 4, &RiffSize, sizeof(RiffSize));
    CopyMemory(File + 40, &DataSize, sizeof(DataSize));
    Result = CreateFromFile(File, Size, &Object);
    HOST_CHECK_MSG(Result == S_OK, "%x bytes: the wave was created with %08x", (unsigned int)DataSize,
                   (unsigned int)Result);
    if (Result != S_OK)
        return;

    AllocatedSize = 0;
    Result = wave_download_to_port(Object, &Port, &Id);
    HOST_CHECK_MSG(Result == Expected, "%x bytes: the download returned %08x, expected %08x", (unsigned int)DataSize,
                   (unsigned int)Result, (unsigned int)Expected);
    HOST_CHECK_MSG(AllocatedSize == 0 || AllocatedSize > DataSize, "%x bytes: %u bytes were allocated",
                   (unsigned int)DataSize, (unsigned int)AllocatedSize);
    IDirectMusicObject_Release(Object);
}

int main(void)
{
    BYTE File[FILE_SIZE] = { 0 };
    HRESULT Result;
    ULONG Index, Size;

    signal(SIGFPE, OnCrash);
    signal(SIGSEGV, OnCrash);
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        Size = BuildFile(&Files[Index], File);
        Result = LoadFile(File, Size);
        HOST_CHECK_MSG(Result == Files[Index].Result, "%s: the wave was loaded with %08x, expected %08x",
                       Files[Index].Name, (unsigned int)Result, (unsigned int)Files[Index].Result);
        CheckChunk(&Files[Index], File, Size);
    }

    for (Index = 0; Index < ARRAYSIZE(OtherFiles); Index++)
    {
        CopyMemory(File, OtherFiles[Index].Start, OtherFiles[Index].StartSize);
        Size = OtherFiles[Index].StartSize;
        if (OtherFiles[Index].HasWave)
            Size += BuildFile(&Files[0], File + Size);
        Result = LoadFile(File, Size);
        HOST_CHECK_MSG(Result == OtherFiles[Index].Result, "%s: loaded with %08x, expected %08x", OtherFiles[Index].Name,
                       (unsigned int)Result, (unsigned int)OtherFiles[Index].Result);
        Result = DescribeFile(File, Size);
        HOST_CHECK_MSG(OtherFiles[Index].Described || Result == DMUS_E_CHUNKNOTFOUND, "%s: described with %08x", OtherFiles[Index].Name, (unsigned int)Result);
    }
    Result = LoadFile(File, BuildFile(&NoCodecFile, File));
    HOST_CHECK_MSG(Result == NoCodecFile.Result, "%s: the wave was loaded with %08x", NoCodecFile.Name, (unsigned int)Result);
    HOST_CHECK(DescribeFile(File, BuildFile(&Files[0], File)) == S_OK);
    HOST_CHECK(LoadFile(NULL, 0) == E_INVALIDARG);

    CheckDownload(DATA_SIZE, S_OK);
    CheckDownload(0xFFFFFFD0, DMUS_E_BADWAVE);
    return HOST_CHECK_DONE();
}
