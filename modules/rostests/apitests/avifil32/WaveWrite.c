/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a new sound file holds its format and its samples, whatever codecs and block size there are
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <ole2.h>
#include <vfw.h>

#define DATA_SIZE 32

static const CLSID WaveHandler = { 0x00020003, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static BYTE Expected[256];
static DWORD ExpectedSize;

static VOID
Expect(
    _In_reads_bytes_(Size) const void *Data,
    _In_ DWORD Size)
{
    memcpy(Expected + ExpectedSize, Data, Size);
    ExpectedSize += Size;
}

static VOID
ExpectDword(
    _In_ DWORD Value)
{
    Expect(&Value, sizeof(Value));
}

static VOID
CheckBytes(
    _In_ PCSTR Name,
    _In_ PCWSTR FileName)
{
    BYTE Data[sizeof(Expected)] = { 0 };
    DWORD Read = 0, i;
    HANDLE Handle;

    Handle = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s: cannot open the file: %lu\n", Name, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(Handle, Data, sizeof(Data), &Read, NULL), "%s: ReadFile failed: %lu\n", Name, GetLastError());
    CloseHandle(Handle);
    /* Zeros may fill the last sector */
    ok(Read >= ExpectedSize, "%s: file of %lu bytes, expected %lu\n", Name, Read, ExpectedSize);
    for (i = 0; i < ExpectedSize && Data[i] == Expected[i]; i++)
        continue;
    ok(i == ExpectedSize, "%s: file differs at %lu\n", Name, i);
}

static VOID
CheckWrite(
    _In_ PCSTR Name,
    _In_ PCWSTR FileName,
    _In_ const WAVEFORMATEX *Format,
    _In_ LONG FormatSize)
{
    const LONG Samples = DATA_SIZE / Format->nBlockAlign;
    AVISTREAMINFOW Info = { streamtypeAUDIO };
    LONG Bytes = -1, Written = -1;
    PAVISTREAM Stream = NULL;
    PAVIFILE File = NULL;
    BYTE Data[DATA_SIZE];
    HRESULT Result;
    ULONG i;

    for (i = 0; i < DATA_SIZE; i++)
        Data[i] = (BYTE)(i + 1);
    ExpectedSize = 0;
    Expect("RIFF", 4);
    ExpectDword(4 + 8 + FormatSize + 8 + DATA_SIZE);
    Expect("WAVEfmt ", 8);
    ExpectDword(FormatSize);
    Expect(Format, FormatSize);
    Expect("data", 4);
    ExpectDword(DATA_SIZE);
    Expect(Data, DATA_SIZE);

    Info.dwScale = Format->nBlockAlign;
    Info.dwRate = Format->nAvgBytesPerSec;
    Info.dwSampleSize = Format->nBlockAlign;
    DeleteFileW(FileName);
    Result = AVIFileOpenW(&File, FileName, OF_CREATE | OF_READWRITE, (CLSID *)&WaveHandler);
    ok(Result == AVIERR_OK, "%s: AVIFileOpenW returned 0x%lx\n", Name, Result);
    if (FAILED(Result))
        return;
    Result = AVIFileCreateStreamW(File, &Stream, &Info);
    ok(Result == AVIERR_OK, "%s: AVIFileCreateStreamW returned 0x%lx\n", Name, Result);
    if (SUCCEEDED(Result))
    {
        Result = AVIStreamSetFormat(Stream, 0, (LPVOID)Format, FormatSize);
        ok(Result == AVIERR_OK, "%s: AVIStreamSetFormat returned 0x%lx\n", Name, Result);
        Result = AVIStreamWrite(Stream, 0, Samples, Data, DATA_SIZE, 0, &Written, &Bytes);
        ok(Result == AVIERR_OK, "%s: AVIStreamWrite returned 0x%lx\n", Name, Result);
        ok(Written == Samples, "%s: wrote %ld samples\n", Name, Written);
        ok(Bytes == DATA_SIZE, "%s: wrote %ld bytes\n", Name, Bytes);
        ok(AVIStreamLength(Stream) == Samples, "%s: length %ld\n", Name, AVIStreamLength(Stream));
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
    CheckBytes(Name, FileName);
    DeleteFileW(FileName);
}

static VOID
CheckNoBlockSize(
    _In_ PCWSTR FileName)
{
    static const WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 8000, 16000, 0, 16 };
    AVISTREAMINFOW Info = { streamtypeAUDIO };
    AVIFILEINFOW FileInfo;
    PAVISTREAM Stream = NULL;
    PAVIFILE File = NULL;
    HRESULT Result;

    Info.dwScale = Info.dwSampleSize = 2;
    Info.dwRate = 16000;
    Result = AVIFileOpenW(&File, FileName, OF_CREATE | OF_READWRITE, (CLSID *)&WaveHandler);
    ok(Result == AVIERR_OK, "No block size: AVIFileOpenW returned 0x%lx\n", Result);
    if (FAILED(Result))
        return;
    Result = AVIFileCreateStreamW(File, &Stream, &Info);
    ok(Result == AVIERR_OK, "No block size: AVIFileCreateStreamW returned 0x%lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Result = AVIStreamSetFormat(Stream, 0, (LPVOID)&Format, sizeof(Format));
        ok(Result == AVIERR_OK, "No block size: AVIStreamSetFormat returned 0x%lx\n", Result);
        memset(&FileInfo, 0xCC, sizeof(FileInfo));
        Result = AVIFileInfoW(File, &FileInfo, sizeof(FileInfo));
        ok(Result == AVIERR_OK, "No block size: AVIFileInfoW returned 0x%lx\n", Result);
        ok(FileInfo.dwMaxBytesPerSec == 0, "No block size: %lu bytes per second\n", FileInfo.dwMaxBytesPerSec);
        ok(FileInfo.dwStreams == 1, "No block size: %lu streams\n", FileInfo.dwStreams);
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
    DeleteFileW(FileName);
}

START_TEST(WaveWrite)
{
    static const WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, 2, 8000, 32000, 4, 16 };
    static const WAVEFORMATEX Law = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 };
    static const WAVEFORMATEX Unknown = { 0x7777, 1, 8000, 1000, 8, 1 };
    WCHAR FileName[MAX_PATH];

    if (!GetTempPathW(ARRAYSIZE(FileName) - 20, FileName))
    {
        skip("No temporary folder: %lu\n", GetLastError());
        return;
    }
    wcscat(FileName, L"WaveWrite.wav");
    AVIFileInit();
    CheckWrite("PCM", FileName, &Pcm, sizeof(Pcm));
    CheckWrite("PCM with a short format", FileName, &Pcm, sizeof(PCMWAVEFORMAT));
    CheckWrite("sound with a codec", FileName, &Law, sizeof(Law));
    CheckWrite("sound without a codec", FileName, &Unknown, sizeof(Unknown));
    CheckNoBlockSize(FileName);
    AVIFileExit();
}
