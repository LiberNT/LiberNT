/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a converted sound stream is read only, refuses broken formats and hands out its source without a codec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ndk/umtypes.h>
#include <ntstatus.h>
#include <windows.h>
#include <ole2.h>
#include <vfw.h>

#define SOURCE_LENGTH 100
#define UNTOUCHED (-7)

typedef HRESULT (WINAPI *GET_CLASS_OBJECT)(REFCLSID, REFIID, LPVOID *);

typedef struct _TEST_SOURCE
{
    IAVIStream IAVIStream_iface;
    LONG References;
    const WAVEFORMATEX *Format;
    LONG FormatSize;
} TEST_SOURCE;

static const CLSID SoundConverter = { 0x0002000F, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const IID FactoryInterface = { 1, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const IID StreamInterface = { 0x00020021, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static ULONG SourceWrites;
static struct { LONG Start, Samples, Size; LPVOID Buffer; } LastRead;

static TEST_SOURCE *
GetSource(
    _In_ IAVIStream *Stream)
{
    return CONTAINING_RECORD(Stream, TEST_SOURCE, IAVIStream_iface);
}

static HRESULT WINAPI
SourceQueryInterface(IAVIStream *Stream, REFIID Id, void **Object)
{
    *Object = Stream;
    GetSource(Stream)->References++;
    return S_OK;
}

static ULONG WINAPI
SourceAddRef(IAVIStream *Stream)
{
    return ++GetSource(Stream)->References;
}

static ULONG WINAPI
SourceRelease(IAVIStream *Stream)
{
    return --GetSource(Stream)->References;
}

static HRESULT WINAPI
SourceCreate(IAVIStream *Stream, LPARAM First, LPARAM Second)
{
    return AVIERR_UNSUPPORTED;
}

static HRESULT WINAPI
SourceInfo(IAVIStream *Stream, AVISTREAMINFOW *Info, LONG Size)
{
    AVISTREAMINFOW Source = { streamtypeAUDIO };

    Source.dwScale = GetSource(Stream)->Format->nBlockAlign;
    Source.dwRate = GetSource(Stream)->Format->nAvgBytesPerSec;
    Source.dwSampleSize = Source.dwScale;
    Source.dwLength = SOURCE_LENGTH;
    memcpy(Info, &Source, min(Size, (LONG)sizeof(Source)));
    return AVIERR_OK;
}

static LONG WINAPI
SourceFindSample(IAVIStream *Stream, LONG Position, LONG Flags)
{
    return Position;
}

static HRESULT WINAPI
SourceReadFormat(IAVIStream *Stream, LONG Position, LPVOID Format, LONG *Size)
{
    if (Format)
        memcpy(Format, GetSource(Stream)->Format, min(*Size, GetSource(Stream)->FormatSize));
    *Size = GetSource(Stream)->FormatSize;
    return AVIERR_OK;
}

static HRESULT WINAPI
SourceSetFormat(IAVIStream *Stream, LONG Position, LPVOID Format, LONG Size)
{
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI
SourceRead(IAVIStream *Stream, LONG Start, LONG Samples, LPVOID Buffer, LONG Size, LONG *Bytes, LONG *Read)
{
    LastRead.Start = Start;
    LastRead.Samples = Samples;
    LastRead.Size = Size;
    LastRead.Buffer = Buffer;
    if (Bytes)
        *Bytes = 6;
    if (Read)
        *Read = 3;
    return AVIERR_OK;
}

static HRESULT WINAPI
SourceWrite(IAVIStream *Stream, LONG Start, LONG Samples, LPVOID Buffer, LONG Size, DWORD Flags, LONG *Written, LONG *Bytes)
{
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI
SourceDelete(IAVIStream *Stream, LONG Start, LONG Samples)
{
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI
SourceReadData(IAVIStream *Stream, DWORD Id, LPVOID Data, LONG *Size)
{
    return AVIERR_NODATA;
}

static HRESULT WINAPI
SourceWriteData(IAVIStream *Stream, DWORD Id, LPVOID Data, LONG Size)
{
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI
SourceSetInfo(IAVIStream *Stream, AVISTREAMINFOW *Info, LONG Size)
{
    SourceWrites++;
    return AVIERR_OK;
}

static IAVIStreamVtbl SourceTable =
{
    SourceQueryInterface,
    SourceAddRef,
    SourceRelease,
    SourceCreate,
    SourceInfo,
    SourceFindSample,
    SourceReadFormat,
    SourceSetFormat,
    SourceRead,
    SourceWrite,
    SourceDelete,
    SourceReadData,
    SourceWriteData,
    SourceSetInfo
};

static VOID
CheckSearch(
    _In_ PCSTR Name,
    _In_ IAVIStream *Stream)
{
    static const struct { LONG Position, Flags, Found; } Searches[] =
    {
        { 5, FIND_NEXT | FIND_KEY, 5 },
        { 5, FIND_PREV | FIND_KEY, 5 },
        { 5, FIND_PREV | FIND_ANY, 5 },
        { 0, FIND_NEXT | FIND_FORMAT, 0 },
        { 5, FIND_NEXT | FIND_FORMAT, -1 },
        { 5, FIND_PREV | FIND_FORMAT, 0 },
    };
    LONG Found;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Searches); i++)
    {
        Found = 0x7777;
        StartSeh()
            Found = AVIStreamFindSample(Stream, Searches[i].Position, Searches[i].Flags);
        EndSeh(STATUS_SUCCESS);
        ok(Found == Searches[i].Found, "%s: flags 0x%lx at %ld: found %ld\n", Name, Searches[i].Flags,
           Searches[i].Position, Found);
    }
}

static VOID
CheckReadOnly(
    _In_ PCSTR Name,
    _In_ IAVIStream *Stream,
    _In_ const WAVEFORMATEX *Format)
{
    LONG Written = UNTOUCHED, Bytes = UNTOUCHED;
    BYTE Data[16] = { 0 };
    AVISTREAMINFOW Info = { streamtypeAUDIO };
    const struct { PCSTR Call; HRESULT Result; } Calls[] =
    {
        { "write", AVIStreamWrite(Stream, 0, 8, Data, sizeof(Data), 0, &Written, &Bytes) },
        { "write without a buffer", AVIStreamWrite(Stream, 0, 0, NULL, 16, 0, &Written, &Bytes) },
        { "write of nothing", AVIStreamWrite(Stream, -1, 0, NULL, 0, 0, NULL, NULL) },
        { "delete", Stream->lpVtbl->Delete(Stream, 0, 10) },
        { "delete before the start", Stream->lpVtbl->Delete(Stream, -1, 10) },
        { "delete behind the end", Stream->lpVtbl->Delete(Stream, 500, 10) },
        { "set format", AVIStreamSetFormat(Stream, 0, (LPVOID)Format, sizeof(*Format)) },
        { "set no format", AVIStreamSetFormat(Stream, 0, NULL, 0) },
        { "write data", AVIStreamWriteData(Stream, 0x41414141, Data, 4) },
        { "set information", Stream->lpVtbl->SetInfo(Stream, &Info, sizeof(Info)) },
        { "set no information", Stream->lpVtbl->SetInfo(Stream, NULL, 0) },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Calls); i++)
        ok(Calls[i].Result == AVIERR_UNSUPPORTED, "%s: %s returned 0x%lx\n", Name, Calls[i].Call, Calls[i].Result);
    ok(Written == UNTOUCHED && Bytes == UNTOUCHED, "%s: wrote %ld samples, %ld bytes\n", Name, Written, Bytes);
    ok(SourceWrites == 0, "%s: %lu calls that change the source\n", Name, SourceWrites);
    SourceWrites = 0;
}

static VOID
CheckPassed(
    _In_ PCSTR Name,
    _In_ IAVIStream *Stream,
    _In_ const WAVEFORMATEX *Format)
{
    LONG Size = 36, Bytes = 0, Samples = 0;
    AVISTREAMINFOW Info = { 0 };
    BYTE Data[64], Found[36];
    HRESULT Result;

    AVIStreamInfoW(Stream, &Info, sizeof(Info));
    ok(Info.dwScale == Format->nBlockAlign && Info.dwSampleSize == Format->nBlockAlign, "%s: scale %lu, sample size %lu\n", Name,
       Info.dwScale, Info.dwSampleSize);
    ok(Info.dwRate == Format->nAvgBytesPerSec, "%s: rate %lu\n", Name, Info.dwRate);
    Result = AVIStreamReadFormat(Stream, 0, Found, &Size);
    ok(Result == AVIERR_OK && Size == sizeof(*Format), "%s: format returned 0x%lx, %ld bytes\n", Name, Result, Size);
    ok(!memcmp(Found, Format, sizeof(*Format)), "%s: other format\n", Name);
    memset(&LastRead, 0, sizeof(LastRead));
    Result = AVIStreamRead(Stream, 3, 10, Data, sizeof(Data), &Bytes, &Samples);
    ok(Result == AVIERR_OK && Bytes == 6 && Samples == 3, "%s: read returned 0x%lx, %ld bytes, %ld samples\n", Name, Result, Bytes,
       Samples);
    ok(LastRead.Start == 3 && LastRead.Samples == 10 && LastRead.Size == sizeof(Data) && LastRead.Buffer == Data,
       "%s: source read at %ld, %ld samples, %ld bytes\n", Name, LastRead.Start, LastRead.Samples, LastRead.Size);
}

static VOID
CheckStream(
    _In_ PCSTR Name,
    _In_ const WAVEFORMATEX *Format,
    _In_ LONG FormatSize,
    _In_opt_ const WAVEFORMATEX *Target,
    _In_ HRESULT Expected)
{
    GET_CLASS_OBJECT GetClassObject = (GET_CLASS_OBJECT)GetProcAddress(GetModuleHandleW(L"avifil32.dll"), "DllGetClassObject");
    TEST_SOURCE Source = { { &SourceTable }, 1, Format, FormatSize };
    AVICOMPRESSOPTIONS Options = { streamtypeAUDIO };
    IClassFactory *Factory = NULL;
    IAVIStream *Stream = NULL;
    AVISTREAMINFOW Info;
    HRESULT Result;
    ULONG Try;

    Options.lpFormat = (LPVOID)Target;
    Options.cbFormat = Target ? sizeof(*Target) + Target->cbSize : 0;
    Result = GetClassObject(&SoundConverter, &FactoryInterface, (LPVOID *)&Factory);
    ok(Result == S_OK, "%s: no factory: 0x%lx\n", Name, Result);
    if (FAILED(Result))
        return;
    Result = IClassFactory_CreateInstance(Factory, NULL, &StreamInterface, (LPVOID *)&Stream);
    ok(Result == S_OK, "%s: no stream: 0x%lx\n", Name, Result);
    IClassFactory_Release(Factory);
    if (FAILED(Result))
        return;

    Result = E_UNEXPECTED;
    StartSeh()
        Result = Stream->lpVtbl->Create(Stream, (LPARAM)&Source.IAVIStream_iface, (LPARAM)&Options);
    EndSeh(STATUS_SUCCESS);
    ok(Result == AVIERR_OK, "%s: Create returned 0x%lx\n", Name, Result);
    if (SUCCEEDED(Result))
    {
        CheckSearch(Name, Stream);
        CheckReadOnly(Name, Stream, Format);
        for (Try = 0; Try < 2; Try++)
        {
            Result = E_UNEXPECTED;
            memset(&Info, 0, sizeof(Info));
            StartSeh()
                Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
            EndSeh(STATUS_SUCCESS);
            ok(Result == Expected, "%s: try %lu: AVIStreamInfoW returned 0x%lx\n", Name, Try, Result);
            if (SUCCEEDED(Expected))
                ok(Info.dwLength == SOURCE_LENGTH, "%s: length %lu\n", Name, Info.dwLength);
        }
        CheckSearch(Name, Stream);
        if (!Target && SUCCEEDED(Result))
            CheckPassed(Name, Stream, Format);
        CheckReadOnly(Name, Stream, Format);
    }
    AVIStreamRelease(Stream);
}

START_TEST(AcmStream)
{
    static const WAVEFORMATEX Law = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 };
    static const WAVEFORMATEX LawWithExtra = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8, 0x4000 };
    static const WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, 1, 8000, 16000, 2, 16 };
    static const WAVEFORMATEX PcmWithoutBlock = { WAVE_FORMAT_PCM, 1, 8000, 16000, 0, 16 };
    static const WAVEFORMATEX Unknown = { 0x5555, 1, 8000, 8000, 1, 8 };
    static const WAVEFORMATEX UnknownWithoutBlock = { 0x5555, 1, 8000, 8000, 0, 8 };
    static const WAVEFORMATEX OtherPcmWithoutBlock = { WAVE_FORMAT_PCM, 1, 8000, 8000, 0, 8 };

    AVIFileInit();
    CheckStream("PCM to the default format", &Pcm, sizeof(Pcm), NULL, AVIERR_OK);
    CheckStream("PCM without a block size to the default format", &PcmWithoutBlock, sizeof(Pcm), NULL, AVIERR_OK);
    CheckStream("sound without a codec", &Unknown, sizeof(Unknown), NULL, AVIERR_OK);
    CheckStream("sound without a codec and a block size", &UnknownWithoutBlock, sizeof(Unknown), NULL, AVIERR_OK);
    CheckStream("sound without a codec to PCM", &Unknown, sizeof(Unknown), &Pcm, AVIERR_ERROR);
    CheckStream("PCM to the same format", &Pcm, sizeof(Pcm), &Pcm, AVIERR_OK);
    CheckStream("u-law to PCM without a block size", &Law, sizeof(Law), &PcmWithoutBlock, AVIERR_ERROR);
    CheckStream("PCM to PCM without a block size", &Pcm, sizeof(Pcm), &OtherPcmWithoutBlock, AVIERR_ERROR);
    CheckStream("source format of 13 bytes", &Pcm, 13, &Law, AVIERR_BADFORMAT);
    CheckStream("u-law format of 14 bytes", &Law, sizeof(WAVEFORMAT), NULL, AVIERR_BADFORMAT);
    CheckStream("u-law format with missing extra data", &LawWithExtra, sizeof(LawWithExtra), NULL, AVIERR_BADFORMAT);
    AVIFileExit();
}
