/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectMusic loads a wave only with a complete format and data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>
#include <objbase.h>
#include <dmusici.h>

#define DATA_SIZE 800

typedef HRESULT (WINAPI *PFN_GET_CLASS_OBJECT)(REFCLSID, REFIID, void **);
typedef MMRESULT (ACMAPI *PFN_FORMAT_SUGGEST)(HACMDRIVER, LPWAVEFORMATEX, LPWAVEFORMATEX, DWORD, DWORD);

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
} WAVE_FILE;

static const WAVE_FILE Files[] =
{
    { "8 bits, mono", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, S_OK },
    { "16 bits, stereo", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_PCM, 2, 100, 400, 4, 16 }, S_OK },
    { "extra size of a plain format", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8, 500 }, S_OK },
    { "data before the format", DATA_FIRST | HAS_FORMAT, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, S_OK },
    { "no bytes per second", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 800, 0, 1, 8 }, S_OK },
    { "no samples per second", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 0, 0, 1, 8 }, S_OK },
    { "no chunks", 0, 0, { 0 }, E_INVALIDARG },
    { "no format", HAS_DATA, 0, { 0 }, E_INVALIDARG },
    { "no data", HAS_FORMAT, 16, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, E_INVALIDARG },
    { "empty format", HAS_FORMAT | HAS_DATA, 0, { 0 }, E_INVALIDARG },
    { "cut format", HAS_FORMAT | HAS_DATA, 14, { WAVE_FORMAT_PCM, 1, 800, 800, 1, 8 }, E_INVALIDARG },
    { "24 bits", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_PCM, 1, 100, 300, 3, 24 }, E_INVALIDARG },
    { "coded format without its extra size", HAS_FORMAT | HAS_DATA, 16, { WAVE_FORMAT_ADPCM, 1, 8000, 4096, 256, 4 }, E_INVALIDARG },
    { "coded format with a cut extra part", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ADPCM, 1, 8000, 4096, 256, 4, 32 }, E_INVALIDARG },
    { "coded format without a codec", HAS_SAMPLES | HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_DEVELOPMENT, 1, 8000, 8000, 1, 8 }, E_INVALIDARG },
};

static const WAVE_FILE CodedFiles[] =
{
    { "coded format with a sample count", HAS_SAMPLES | HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8 }, S_OK },
    { "coded format without a sample count", HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8 }, DSERR_BADFORMAT },
    { "coded format with no samples", NO_SAMPLES | HAS_FORMAT | HAS_DATA, 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8 }, DSERR_BADFORMAT },
};

typedef struct _OTHER_FILE
{
    const char *Name;
    const char *Start;
    DWORD StartSize;
    BOOL HasWave;
    HRESULT Result;
} OTHER_FILE;

static const OTHER_FILE OtherFiles[] =
{
    { "empty file", "", 0, FALSE, E_INVALIDARG },
    { "cut file", "RIFF", 4, FALSE, E_INVALIDARG },
    { "file without a type", "RIFF\4\0\0\0", 8, FALSE, E_INVALIDARG },
    { "picture file", "RIFF\4\0\0\0AVI ", 12, FALSE, E_INVALIDARG },
    { "list with the type of a wave", "LIST\4\0\0\0WAVE", 12, FALSE, E_INVALIDARG },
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

static HRESULT
LoadFile(IClassFactory *Factory, const BYTE *File, DWORD Size)
{
    static const LARGE_INTEGER Start;
    IPersistStream *Wave = NULL;
    IStream *Stream = NULL;
    HRESULT Result;

    Result = IClassFactory_CreateInstance(Factory, NULL, &IID_IPersistStream, (void **)&Wave);
    ok(Result == S_OK, "The wave object could not be created, %08lx\n", Result);
    Result = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(Result == S_OK, "The stream could not be created, %08lx\n", Result);
    if (Wave && Stream)
    {
        IStream_Write(Stream, File, Size, NULL);
        IStream_Seek(Stream, Start, STREAM_SEEK_SET, NULL);
        Result = IPersistStream_Load(Wave, Stream);
    }
    if (Wave)
        IPersistStream_Release(Wave);
    if (Stream)
        IStream_Release(Stream);
    return Result;
}

static void
CheckDescription(IClassFactory *Factory)
{
    static const LARGE_INTEGER Start;
    DMUS_OBJECTDESC Description = { sizeof(Description) };
    IDirectMusicObject *Wave = NULL;
    IStream *Stream = NULL;
    HRESULT Result;

    Result = IClassFactory_CreateInstance(Factory, NULL, &IID_IDirectMusicObject, (void **)&Wave);
    ok(Result == S_OK, "The wave object could not be created, %08lx\n", Result);
    Result = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(Result == S_OK, "The stream could not be created, %08lx\n", Result);
    if (Wave && Stream)
    {
        IStream_Write(Stream, "RIFF\4\0\0\0AVI ", 12, NULL);
        IStream_Seek(Stream, Start, STREAM_SEEK_SET, NULL);
        Result = IDirectMusicObject_ParseDescriptor(Wave, Stream, &Description);
        ok(Result == DMUS_E_CHUNKNOTFOUND, "A picture file was described with %08lx\n", Result);
    }
    if (Wave)
        IDirectMusicObject_Release(Wave);
    if (Stream)
        IStream_Release(Stream);
}

static BOOL
HasCodec(const WAVEFORMATEX *Format)
{
    PFN_FORMAT_SUGGEST pacmFormatSuggest;
    WAVEFORMATEX Source = *Format, Target = { WAVE_FORMAT_PCM };
    HMODULE Module = LoadLibraryW(L"msacm32.dll");

    pacmFormatSuggest = Module ? (PFN_FORMAT_SUGGEST)GetProcAddress(Module, "acmFormatSuggest") : NULL;
    return pacmFormatSuggest && pacmFormatSuggest(NULL, &Source, &Target, sizeof(Target),
                                                  ACM_FORMATSUGGESTF_WFORMATTAG) == MMSYSERR_NOERROR;
}

START_TEST(WaveFile)
{
    PFN_GET_CLASS_OBJECT pDllGetClassObject;
    IClassFactory *Factory = NULL;
    IPersistStream *Wave = NULL;
    BYTE File[2048] = { 0 };
    HMODULE Module;
    HRESULT Result;
    ULONG Index;

    CoInitialize(NULL);
    Module = LoadLibraryW(L"dswave.dll");
    pDllGetClassObject = Module ? (PFN_GET_CLASS_OBJECT)GetProcAddress(Module, "DllGetClassObject") : NULL;
    if (!pDllGetClassObject || pDllGetClassObject(&CLSID_DirectSoundWave, &IID_IClassFactory, (void **)&Factory) != S_OK)
    {
        skip("DirectMusic waves are not available\n");
        CoUninitialize();
        return;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Files); Index++)
    {
        Result = LoadFile(Factory, File, BuildFile(&Files[Index], File));
        ok(Result == Files[Index].Result, "%s: the wave was loaded with %08lx, expected %08lx\n", Files[Index].Name,
           Result, Files[Index].Result);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(OtherFiles); Index++)
    {
        ULONG Size = OtherFiles[Index].StartSize;

        CopyMemory(File, OtherFiles[Index].Start, Size);
        if (OtherFiles[Index].HasWave)
            Size += BuildFile(&Files[0], File + Size);
        Result = LoadFile(Factory, File, Size);
        ok(Result == OtherFiles[Index].Result, "%s: loaded with %08lx, expected %08lx\n", OtherFiles[Index].Name, Result,
           OtherFiles[Index].Result);
    }
    CheckDescription(Factory);

    if (!HasCodec(&CodedFiles[0].Format))
        skip("No codec for the coded formats\n");
    else
    {
        for (Index = 0; Index < RTL_NUMBER_OF(CodedFiles); Index++)
        {
            Result = LoadFile(Factory, File, BuildFile(&CodedFiles[Index], File));
            ok(Result == CodedFiles[Index].Result, "%s: the wave was loaded with %08lx, expected %08lx\n",
               CodedFiles[Index].Name, Result, CodedFiles[Index].Result);
        }
    }

    Result = IClassFactory_CreateInstance(Factory, NULL, &IID_IPersistStream, (void **)&Wave);
    ok(Result == S_OK, "The wave object could not be created, %08lx\n", Result);
    if (Wave)
    {
        Result = IPersistStream_Load(Wave, NULL);
        ok(Result == E_INVALIDARG, "No stream: %08lx\n", Result);
        IPersistStream_Release(Wave);
    }

    IClassFactory_Release(Factory);
    CoUninitialize();
}
