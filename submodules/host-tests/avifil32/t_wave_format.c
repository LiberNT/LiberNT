/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A sound file whose format is cut short or has no block alignment does not break the wave reader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

static void *TestAlloc(size_t Bytes);
#define malloc TestAlloc
#include "dll/win32/avifil32/wavfile.c"
#undef malloc
#include <hostcheck.h>

#define GUARD_BYTE 0x5A
#define GUARD_SIZE 64
#define TEST_FILE ((HMMIO)(ULONG_PTR)0x6000)
#define DIVIDED_BY_ZERO ((HRESULT)0xC0000094)

static BYTE File[256];
static LONG FileSize, Position;
static sigjmp_buf DivideError;

static void *TestAlloc(size_t Bytes)
{
    BYTE *Block = malloc(Bytes + GUARD_SIZE);

    memset(Block, GUARD_BYTE, Bytes + GUARD_SIZE);
    return Block;
}

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *Source,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)Source; (void)Function; (void)Line; (void)Format;
    return 0;
}

INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator)
{
    return Denominator ? (INT)((LONGLONG)Number * Numerator / Denominator) : -1;
}

LONG WINAPI mmioSeek(HMMIO Handle, LONG Offset, INT Origin)
{
    HOST_CHECK(Handle == TEST_FILE);
    Position = Offset + (Origin == SEEK_CUR ? Position : Origin == SEEK_END ? FileSize : 0);
    return Position;
}

LONG WINAPI mmioRead(HMMIO Handle, HPSTR Buffer, LONG Bytes)
{
    LONG Left = FileSize - Position;

    HOST_CHECK(Handle == TEST_FILE);
    if (Bytes > Left)
        Bytes = Left;
    memcpy(Buffer, File + Position, Bytes);
    Position += Bytes;
    return Bytes;
}

MMRESULT WINAPI mmioDescend(HMMIO Handle, LPMMCKINFO Chunk, const MMCKINFO *Parent, UINT Flags)
{
    if (FileSize - Position < 8)
        return MMIOERR_CHUNKNOTFOUND;
    mmioRead(Handle, (HPSTR)Chunk, 8);
    Chunk->fccType = 0;
    Chunk->dwDataOffset = Position;
    Chunk->dwFlags = 0;
    if (Flags == MMIO_FINDRIFF && Chunk->ckid != FOURCC_RIFF)
        return MMIOERR_CHUNKNOTFOUND;
    if (Chunk->ckid == FOURCC_RIFF)
        mmioRead(Handle, (HPSTR)&Chunk->fccType, 4);
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI mmioAscend(HMMIO Handle, LPMMCKINFO Chunk, UINT Flags)
{
    (void)Flags;
    mmioSeek(Handle, Chunk->dwDataOffset + Chunk->cksize + (Chunk->cksize & 1), SEEK_SET);
    return Position > FileSize ? MMIOERR_CANNOTSEEK : MMSYSERR_NOERROR;
}

HRESULT FindChunkAndKeepExtras(LPEXTRACHUNKS Extra, HMMIO Handle, MMCKINFO *Chunk, MMCKINFO *Parent, UINT Flags)
{
    FOURCC Id = Chunk->ckid;

    while (mmioDescend(Handle, Chunk, Parent, 0) == MMSYSERR_NOERROR)
    {
        if (Flags == MMIO_FINDCHUNK && Chunk->ckid == Id)
            return AVIERR_OK;
        mmioAscend(Handle, Chunk, 0);
    }
    return AVIERR_FILEREAD;
}

static VOID Append(const void *Data, UINT Size)
{
    memcpy(File + FileSize, Data, Size);
    FileSize += Size;
}

static VOID AppendDword(DWORD Value)
{
    Append(&Value, sizeof(Value));
}

static HRESULT Load(IAVIFileImpl *Loaded)
{
    memset(Loaded, 0, sizeof(*Loaded));
    Loaded->hmmio = TEST_FILE;
    Position = 0;
    if (sigsetjmp(DivideError, 1))
        return DIVIDED_BY_ZERO;
    return AVIFILE_LoadFile(Loaded);
}

static HRESULT LoadWave(IAVIFileImpl *Loaded, WORD Tag, WORD BlockAlign, WORD ExtraSize, DWORD FormatSize)
{
    WAVEFORMATEX Format = { Tag, 2, 8000, 32000, BlockAlign, 16, ExtraSize };
    BYTE Data[40] = { 0 };

    memcpy(Data, &Format, sizeof(Format));
    FileSize = 0;
    AppendDword(FOURCC_RIFF);
    AppendDword(4 + 8 + FormatSize + 8 + 32);
    Append("WAVEfmt ", 8);
    AppendDword(FormatSize);
    Append(Data, FormatSize);
    Append("data", 4);
    AppendDword(32);
    Append(Data, 32);
    return Load(Loaded);
}

static HRESULT LoadSun(IAVIFileImpl *Loaded, DWORD Encoding, DWORD Channels)
{
    BYTE Data[32] = { 0 };

    FileSize = 0;
    Append(".snd", 4);
    AppendDword(__builtin_bswap32(28));
    AppendDword(__builtin_bswap32(sizeof(Data)));
    AppendDword(__builtin_bswap32(Encoding));
    AppendDword(__builtin_bswap32(8000));
    AppendDword(__builtin_bswap32(Channels));
    AppendDword(0);
    Append(Data, sizeof(Data));
    return Load(Loaded);
}

static VOID CheckLoaded(const char *Name, HRESULT Result, const IAVIFileImpl *Loaded, DWORD SampleSize)
{
    HOST_CHECK_MSG(Result == AVIERR_OK, "%s: result %#x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Loaded->sInfo.dwSampleSize == SampleSize, "%s: sample size %u", Name, (unsigned)Loaded->sInfo.dwSampleSize);
    HOST_CHECK_MSG(Loaded->sInfo.dwLength == 32 / SampleSize, "%s: %u samples", Name, (unsigned)Loaded->sInfo.dwLength);
}

static VOID CheckRefused(const char *Name, HRESULT Result, const IAVIFileImpl *Loaded)
{
    HOST_CHECK_MSG(Result == AVIERR_FILEREAD, "%s: result %#x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Loaded->sInfo.dwSampleSize == 0, "%s: sample size %#x", Name, (unsigned)Loaded->sInfo.dwSampleSize);
}

HMODULE AVIFILE_hModule;

HMMIO WINAPI mmioOpenW(LPWSTR Name, LPMMIOINFO Info, DWORD Flags)
{
    (void)Name; (void)Info; (void)Flags;
    return TEST_FILE;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Size)
{
    (void)Instance; (void)Id;
    HOST_CHECK(Size > 2);
    Buffer[0] = '%';
    Buffer[1] = 's';
    Buffer[2] = 0;
    return 2;
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Size)
{
    INT i;

    for (i = 0; i + 1 < Size && Source[i]; i++)
        Target[i] = Source[i];
    Target[i] = 0;
    return Target;
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    return lstrcpynW(Target, Source, lstrlenW(Source) + 1);
}

INT WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    lstrcpyW(Buffer, va_arg(Arguments, LPCWSTR));
    va_end(Arguments);
    return lstrlenW(Buffer);
}

LPCWSTR AVIFILE_BasenameW(LPCWSTR FileName)
{
    return FileName;
}

static VOID CheckName(INT Length)
{
    WCHAR Name[256] = { 0 };
    IAVIFileImpl Loaded;
    HRESULT Result;
    INT Limit;
    INT i;

    for (i = 0; i < Length; i++)
        Name[i] = 'a' + i % 26;
    memset(&Loaded, 0, sizeof(Loaded));
    Limit = ARRAYSIZE(Loaded.sInfo.szName) - 1;
    Result = IPersistFile_fnLoad(&Loaded.IPersistFile_iface, Name, OF_CREATE);
    HOST_CHECK_MSG(Result == AVIERR_OK, "name of %d characters: result %#x", Length, (unsigned)Result);
    HOST_CHECK_MSG(Loaded.lpFormat == NULL, "name of %d characters: format %p", Length, (void *)Loaded.lpFormat);
    HOST_CHECK_MSG(Loaded.cbFormat == 0, "name of %d characters: format size %#x", Length, (unsigned)Loaded.cbFormat);
    for (i = 0; i < min(Length, Limit) && Loaded.sInfo.szName[i] == Name[i]; i++)
        continue;
    HOST_CHECK_MSG(i == min(Length, Limit), "name of %d characters differs at %d", Length, i);
    HOST_CHECK_MSG(Loaded.sInfo.szName[i] == 0, "name of %d characters goes on at %d", Length, i);
    free(Loaded.szFileName);
}

/* The file is the one that was put together last, and reading it leaves the name alone */
static VOID CheckOpenedName(const char *Kind, DWORD SampleSize)
{
    static const WCHAR Name[] = { 'a', '.', 'w', 'a', 'v', 0 };
    IAVIFileImpl Opened;
    HRESULT Result;

    memset(&Opened, 0, sizeof(Opened));
    Position = 0;
    Result = IPersistFile_fnLoad(&Opened.IPersistFile_iface, Name, OF_READ);
    CheckLoaded(Kind, Result, &Opened, SampleSize);
    HOST_CHECK_MSG(!memcmp(Opened.sInfo.szName, Name, sizeof(Name)), "%s: the name is lost", Kind);
    HOST_CHECK_MSG(Opened.sInfo.fccType == streamtypeAUDIO, "%s: type %#x", Kind, (unsigned)Opened.sInfo.fccType);
    free(Opened.szFileName);
}

int main(void)
{
    IAVIFileImpl Loaded;
    HRESULT Result;

    signal(SIGFPE, OnDivideError);

    Result = LoadWave(&Loaded, WAVE_FORMAT_PCM, 4, 0, sizeof(PCMWAVEFORMAT));
    CheckLoaded("PCM wave", Result, &Loaded, 4);
    CheckOpenedName("opened PCM wave", 4);
    Result = LoadWave(&Loaded, WAVE_FORMAT_MULAW, 2, 0, sizeof(WAVEFORMATEX));
    CheckLoaded("u-law wave", Result, &Loaded, 2);
    Result = LoadWave(&Loaded, WAVE_FORMAT_ADPCM, 2, 14, sizeof(WAVEFORMATEX) + 14);
    CheckLoaded("ADPCM wave", Result, &Loaded, 2);

    Result = LoadWave(&Loaded, WAVE_FORMAT_PCM, 0, 0, sizeof(PCMWAVEFORMAT));
    CheckRefused("PCM wave without a block alignment", Result, &Loaded);
    Result = LoadWave(&Loaded, WAVE_FORMAT_PCM, 4, 0, 8);
    CheckRefused("PCM wave with half a format", Result, &Loaded);
    Result = LoadWave(&Loaded, WAVE_FORMAT_PCM, 4, 0, 0);
    CheckRefused("PCM wave with an empty format", Result, &Loaded);
    Result = LoadWave(&Loaded, WAVE_FORMAT_MULAW, 2, 0, sizeof(PCMWAVEFORMAT));
    CheckRefused("u-law wave without the size of its extra data", Result, &Loaded);
    Result = LoadWave(&Loaded, WAVE_FORMAT_ADPCM, 2, 32, sizeof(WAVEFORMATEX) + 14);
    CheckRefused("ADPCM wave with extra data past the format", Result, &Loaded);

    Result = LoadSun(&Loaded, AU_ENCODING_PCM_16, 2);
    CheckLoaded("stereo au file", Result, &Loaded, 4);
    CheckOpenedName("opened au file", 4);
    Result = LoadSun(&Loaded, AU_ENCODING_PCM_8, 0x10000);
    CheckLoaded("au file with 65536 channels", Result, &Loaded, 1);

    CheckName(8);
    CheckName(63);
    CheckName(64);
    CheckName(200);
    return HOST_CHECK_DONE();
}
