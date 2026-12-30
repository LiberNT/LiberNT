/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that sound files with a short format or no block alignment are refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <ole2.h>
#include <vfw.h>

#define DATA_SIZE 32

static const CLSID WaveHandler = { 0x00020003, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static BYTE Image[256];
static DWORD ImageSize;
static WCHAR FileName[MAX_PATH];

static VOID
Append(
    _In_reads_bytes_(Size) const void *Data,
    _In_ DWORD Size)
{
    memcpy(Image + ImageSize, Data, Size);
    ImageSize += Size;
}

static VOID
AppendDword(
    _In_ DWORD Value)
{
    Append(&Value, sizeof(Value));
}

static VOID
AppendSwapped(
    _In_ DWORD Value)
{
    AppendDword(Value >> 24 | (Value >> 8 & 0xFF00) | (Value << 8 & 0xFF0000) | Value << 24);
}

static VOID
CheckOpen(
    _In_ PCSTR Name,
    _In_ HRESULT Expected,
    _In_ DWORD SampleSize)
{
    AVISTREAMINFOW Info;
    PAVISTREAM Stream;
    PAVIFILE File = NULL;
    HANDLE Handle;
    DWORD Written = 0;
    HRESULT Result;

    Handle = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s: cannot create the file: %lu\n", Name, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    WriteFile(Handle, Image, ImageSize, &Written, NULL);
    CloseHandle(Handle);
    ok(Written == ImageSize, "%s: wrote %lu bytes\n", Name, Written);

    Result = AVIFileOpenW(&File, FileName, OF_READ | OF_SHARE_DENY_WRITE, (CLSID *)&WaveHandler);
    ok(Result == Expected, "%s: AVIFileOpenW returned 0x%lx\n", Name, Result);
    if (FAILED(Result))
    {
        ok(File == NULL, "%s: file %p\n", Name, File);
        return;
    }

    Result = AVIFileGetStream(File, &Stream, streamtypeAUDIO, 0);
    ok(Result == AVIERR_OK, "%s: AVIFileGetStream returned 0x%lx\n", Name, Result);
    if (SUCCEEDED(Result))
    {
        memset(&Info, 0, sizeof(Info));
        Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
        ok(Result == AVIERR_OK, "%s: AVIStreamInfoW returned 0x%lx\n", Name, Result);
        ok(Info.dwSampleSize == SampleSize, "%s: sample size %lu\n", Name, Info.dwSampleSize);
        ok(SampleSize == 0 || Info.dwLength == DATA_SIZE / SampleSize, "%s: %lu samples\n", Name, Info.dwLength);
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
}

static VOID
CheckWave(
    _In_ PCSTR Name,
    _In_ WORD Tag,
    _In_ WORD BlockAlign,
    _In_ WORD ExtraSize,
    _In_ DWORD FormatSize,
    _In_ HRESULT Expected)
{
    WAVEFORMATEX Format = { Tag, 2, 8000, 32000, BlockAlign, 16, ExtraSize };
    BYTE Data[40] = { 0 };

    memcpy(Data, &Format, sizeof(Format));
    ImageSize = 0;
    Append("RIFF", 4);
    AppendDword(4 + 8 + FormatSize + 8 + DATA_SIZE);
    Append("WAVEfmt ", 8);
    AppendDword(FormatSize);
    Append(Data, FormatSize);
    Append("data", 4);
    AppendDword(DATA_SIZE);
    memset(Data, 0, sizeof(Data));
    Append(Data, DATA_SIZE);
    CheckOpen(Name, Expected, BlockAlign);
}

static VOID
CheckLongName(VOID)
{
    WCHAR Folder[MAX_PATH];
    AVISTREAMINFOW Info;
    PAVISTREAM Stream;
    PAVIFILE File = NULL;
    WCHAR *Name, *Start;
    ULONG i;
    HRESULT Result;

    if (!GetTempPathW(ARRAYSIZE(Folder), Folder))
        return;
    Name = Folder + wcslen(Folder);
    for (i = 0; i < 120; i++)
        Name[i] = L'a' + i % 26;
    wcscpy(Name + i, L".wav");
    ok(CopyFileW(FileName, Folder, FALSE), "CopyFileW failed: %lu\n", GetLastError());

    Result = AVIFileOpenW(&File, Folder, OF_READ | OF_SHARE_DENY_WRITE, (CLSID *)&WaveHandler);
    ok(Result == AVIERR_OK, "long name: AVIFileOpenW returned 0x%lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Result = AVIFileGetStream(File, &Stream, streamtypeAUDIO, 0);
        ok(Result == AVIERR_OK, "long name: AVIFileGetStream returned 0x%lx\n", Result);
        if (SUCCEEDED(Result))
        {
            memset(&Info, 0, sizeof(Info));
            Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
            ok(Result == AVIERR_OK, "long name: AVIStreamInfoW returned 0x%lx\n", Result);
            ok(wcslen(Info.szName) == ARRAYSIZE(Info.szName) - 1, "long name: %u characters\n", (UINT)wcslen(Info.szName));
            Start = wcsstr(Info.szName, L": abc");
            ok(Start != NULL, "long name: '%ls'\n", Info.szName);
            if (Start)
                ok(!wcsncmp(Start + 2, Name, wcslen(Start + 2)), "long name: '%ls'\n", Info.szName);
            AVIStreamRelease(Stream);
        }
        AVIFileRelease(File);
    }
    DeleteFileW(Folder);
}

static VOID
CheckSun(
    _In_ PCSTR Name,
    _In_ DWORD Encoding,
    _In_ DWORD Channels,
    _In_ DWORD SampleSize)
{
    BYTE Data[DATA_SIZE] = { 0 };

    ImageSize = 0;
    Append(".snd", 4);
    AppendSwapped(28);
    AppendSwapped(DATA_SIZE);
    AppendSwapped(Encoding);
    AppendSwapped(8000);
    AppendSwapped(Channels);
    AppendDword(0);
    Append(Data, DATA_SIZE);
    CheckOpen(Name, AVIERR_OK, SampleSize);
}

START_TEST(WaveFormat)
{
    WCHAR Folder[MAX_PATH];

    if (!GetTempPathW(ARRAYSIZE(Folder), Folder) || !GetTempFileNameW(Folder, L"wav", 0, FileName))
    {
        skip("No temporary file: %lu\n", GetLastError());
        return;
    }
    AVIFileInit();

    CheckWave("PCM", WAVE_FORMAT_PCM, 4, 0, sizeof(PCMWAVEFORMAT), AVIERR_OK);
    CheckLongName();
    CheckWave("u-law", WAVE_FORMAT_MULAW, 2, 0, sizeof(WAVEFORMATEX), AVIERR_OK);
    CheckWave("ADPCM", WAVE_FORMAT_ADPCM, 2, 14, sizeof(WAVEFORMATEX) + 14, AVIERR_OK);
    CheckWave("PCM without a block alignment", WAVE_FORMAT_PCM, 0, 0, sizeof(PCMWAVEFORMAT), AVIERR_FILEREAD);
    CheckWave("PCM with half a format", WAVE_FORMAT_PCM, 4, 0, 8, AVIERR_FILEREAD);
    CheckWave("u-law without the size of its extra data", WAVE_FORMAT_MULAW, 2, 0, sizeof(PCMWAVEFORMAT),
              AVIERR_FILEREAD);
    CheckWave("ADPCM with extra data past the format", WAVE_FORMAT_ADPCM, 2, 32, sizeof(WAVEFORMATEX) + 14,
              AVIERR_FILEREAD);
    CheckSun("u-law au file", 1, 1, 1);
    CheckSun("PCM au file with 65536 channels", 2, 0x10000, 1);

    AVIFileExit();
    DeleteFileW(FileName);
}
