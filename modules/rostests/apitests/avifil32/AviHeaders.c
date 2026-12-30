/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that video files with short headers, missing streams or foreign chunks are read safely
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <ole2.h>
#include <vfw.h>

#include "avicases.h"

static const CLSID AviHandler = { 0x00020000, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static VOID
CheckName(const AVI_CASE *Case, const AVISTREAMINFOW *Info, PCWSTR ShortName, ULONG Number)
{
    const SIZE_T Limit = ARRAYSIZE(Info->szName) - 1;
    const SIZE_T Length = wcslen(ShortName);
    WCHAR Expected[MAX_PATH];

    if (Case->StreamName)
    {
        swprintf(Expected, ARRAYSIZE(Expected), L"%.*hs", (int)min(Limit, Case->StreamNameSize), Case->StreamName);
        ok(!wcsncmp(Info->szName, Expected, wcslen(Expected)), "%s: name '%ls'\n", Case->Name, Info->szName);
        if (!Case->StreamName[Case->StreamNameSize - 1])
            ok(Info->szName[wcslen(Expected)] == 0, "%s: name '%ls'\n", Case->Name, Info->szName);
        return;
    }
    ok(!wcsncmp(Info->szName, ShortName, min(Length, Limit)), "%s: name '%ls'\n", Case->Name, Info->szName);
    if (Length >= Limit)
    {
        ok(wcslen(Info->szName) == Limit, "%s: name '%ls'\n", Case->Name, Info->szName);
        return;
    }
    if (Length > 50)
        return;
    swprintf(Expected, ARRAYSIZE(Expected), L" #%lu", Number);
    ok(wcsstr(Info->szName, Expected) != NULL, "%s: name '%ls', expected number %lu\n", Case->Name, Info->szName, Number);
}

static VOID
CheckFile(const AVI_CASE *Case, PCWSTR FileName, PCWSTR ShortName)
{
    const ULONG Number = Case->Lists ? Case->Lists : 1;
    BYTE Data[FRAME_SIZE];
    LONG Bytes, Samples, Frames, FrameSize, Found;
    AVISTREAMINFOW Info;
    PAVISTREAM Stream = NULL;
    PAVIFILE File = NULL;
    DWORD Written = 0;
    HANDLE Handle;
    HRESULT Result;

    BuildFile(Case);
    Handle = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s: cannot create the file: %lu\n", Case->Name, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    WriteFile(Handle, Image, ImageSize, &Written, NULL);
    CloseHandle(Handle);
    ok(Written == ImageSize, "%s: wrote %lu bytes\n", Case->Name, Written);

    Result = AVIFileOpenW(&File, FileName, OF_READ | OF_SHARE_DENY_WRITE, (CLSID *)&AviHandler);
    ok(Result == Case->Open, "%s: AVIFileOpenW returned 0x%lx\n", Case->Name, Result);
    if (SUCCEEDED(Result))
    {
        Result = AVIFileGetStream(File, &Stream, Case->StreamType, Number - 1);
        ok(Result == AVIERR_OK, "%s: AVIFileGetStream returned 0x%lx\n", Case->Name, Result);
    }
    if (Stream)
    {
        memset(&Info, 0, sizeof(Info));
        Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
        ok(Result == AVIERR_OK, "%s: AVIStreamInfoW returned 0x%lx\n", Case->Name, Result);
        ok(Info.fccType == Case->StreamType, "%s: type 0x%lx\n", Case->Name, Info.fccType);
        ok(Case->Rate == ANY || Info.dwRate == Case->Rate, "%s: rate %lu/%lu\n", Case->Name, Info.dwRate, Info.dwScale);
        ok(Case->Rate == ANY || Info.dwLength == GetLength(Case),
           "%s: length %lu, sample size %lu\n", Case->Name, Info.dwLength, Info.dwSampleSize);
        ok(Info.dwFormatChangeCount == 0, "%s: %lu format changes\n", Case->Name, Info.dwFormatChangeCount);
        if (Case->HeaderSize > FIELD_OFFSET(AVISTREAMINFOW, dwFlags))
            ok(Info.dwFlags == (Case->PaletteChanges ? AVISF_VIDEO_PALCHANGES : 0), "%s: flags 0x%lx\n",
               Case->Name, Info.dwFlags);
        CheckName(Case, &Info, ShortName, Number);
        if (Case->Rate != ANY && !Case->PaletteChanges)
        {
            Frames = Case->Read == AVIERR_OK;
            FrameSize = Case->StreamType == streamtypeAUDIO ? 4 : FRAME_SIZE;
            Bytes = Samples = -1;
            Result = AVIStreamRead(Stream, Case->Position, 1, Data, sizeof(Data), &Bytes, &Samples);
            ok(Result == Case->Read, "%s: AVIStreamRead returned 0x%lx\n", Case->Name, Result);
            ok(Bytes == Frames * FrameSize, "%s: read %ld bytes\n", Case->Name, Bytes);
            ok(Samples == Frames, "%s: read %ld samples\n", Case->Name, Samples);
            Found = AVIStreamFindSample(Stream, Case->Position, FIND_LENGTH);
            ok(Found == (Frames ? FRAME_SIZE : -1), "%s: length %ld\n", Case->Name, Found);
            Found = AVIStreamFindSample(Stream, Case->Position, FIND_OFFSET);
            ok(Frames ? Found > 0 : Found == -1, "%s: offset %ld\n", Case->Name, Found);
            Found = AVIStreamFindSample(Stream, Case->Position, FIND_NEXT | FIND_KEY);
            ok(Found == (Frames ? 0 : -1), "%s: next key %ld\n", Case->Name, Found);
            Found = AVIStreamFindSample(Stream, Case->Position, FIND_PREV | FIND_KEY);
            ok(Found == (Frames ? 0 : -1), "%s: previous key %ld\n", Case->Name, Found);
            Found = AVIStreamFindSample(Stream, Case->Position, FIND_PREV | FIND_FORMAT);
            ok(Found == (Frames ? 0 : -1), "%s: previous format %ld\n", Case->Name, Found);
        }
        AVIStreamRelease(Stream);
    }
    if (File)
        AVIFileRelease(File);
    DeleteFileW(FileName);
}

static VOID
CheckChanges(PCWSTR FileName)
{
    static const struct { LONG Position, Flags, Found; } Searches[] =
    {
        { 0, FIND_NEXT, 2 },
        { 1, FIND_PREV, -1 },
        { 2, FIND_PREV, 2 },
        { 3, FIND_PREV, 2 },
        { 3, FIND_NEXT, -1 },
    };
    AVISTREAMINFOW Info = { 0 };
    PAVISTREAM Stream = NULL;
    PAVIFILE File = NULL;
    HRESULT Result;
    LONG Found;
    ULONG i;

    Result = AVIFileOpenW(&File, FileName, OF_READ | OF_SHARE_DENY_WRITE, (CLSID *)&AviHandler);
    ok(Result == AVIERR_OK, "written file: AVIFileOpenW returned 0x%lx\n", Result);
    if (FAILED(Result))
        return;
    Result = AVIFileGetStream(File, &Stream, streamtypeVIDEO, 0);
    ok(Result == AVIERR_OK, "written file: AVIFileGetStream returned 0x%lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
        ok(Result == AVIERR_OK, "written file: AVIStreamInfoW returned 0x%lx\n", Result);
        ok(Info.dwLength == 4, "written file: length %lu\n", Info.dwLength);
        ok(Info.dwFormatChangeCount == 0, "written file: %lu format changes\n", Info.dwFormatChangeCount);
        ok(Info.dwFlags == AVISF_VIDEO_PALCHANGES, "written file: flags 0x%lx\n", Info.dwFlags);
        for (i = 0; i < ARRAYSIZE(Searches); i++)
        {
            Found = AVIStreamFindSample(Stream, Searches[i].Position, Searches[i].Flags | FIND_FORMAT);
            ok(Found == Searches[i].Found, "written file: flags 0x%lx at %ld: change at %ld\n", Searches[i].Flags,
               Searches[i].Position, Found);
        }
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
}

static VOID
CheckWrittenFile(PCWSTR FileName)
{
    struct { BITMAPINFOHEADER Header; RGBQUAD Colors[256]; } Format =
        { { sizeof(BITMAPINFOHEADER), 8, 8, 1, 8, BI_RGB, FRAME_SIZE, 0, 0, 256 } };
    AVISTREAMINFOW Info = { streamtypeVIDEO };
    BYTE Frame[FRAME_SIZE] = { 1 };
    PAVISTREAM Stream = NULL;
    PAVIFILE File = NULL;
    HRESULT Result;
    LONG i;

    Info.dwScale = 1;
    Info.dwRate = 10;
    Info.dwFormatChangeCount = 5;
    DeleteFileW(FileName);
    Result = AVIFileOpenW(&File, FileName, OF_CREATE | OF_READWRITE, (CLSID *)&AviHandler);
    ok(Result == AVIERR_OK, "new file: AVIFileOpenW returned 0x%lx\n", Result);
    if (FAILED(Result))
        return;
    Result = AVIFileCreateStreamW(File, &Stream, &Info);
    ok(Result == AVIERR_OK, "new file: AVIFileCreateStreamW returned 0x%lx\n", Result);
    if (SUCCEEDED(Result))
    {
        for (i = 0; i < 4; i++)
        {
            if (i == 0 || i == 2)
            {
                Format.Colors[1].rgbRed = (BYTE)(1 + i);
                Result = AVIStreamSetFormat(Stream, i, &Format, sizeof(Format));
                ok(Result == AVIERR_OK, "new file: format %ld returned 0x%lx\n", i, Result);
            }
            Result = AVIStreamWrite(Stream, i, 1, Frame, sizeof(Frame), AVIIF_KEYFRAME, NULL, NULL);
            ok(Result == AVIERR_OK, "new file: frame %ld returned 0x%lx\n", i, Result);
        }
        memset(&Info, 0, sizeof(Info));
        Result = AVIStreamInfoW(Stream, &Info, sizeof(Info));
        ok(Result == AVIERR_OK, "new file: AVIStreamInfoW returned 0x%lx\n", Result);
        ok(Info.dwLength == 4, "new file: length %lu\n", Info.dwLength);
        ok(Info.dwFormatChangeCount == 5, "new file: %lu format changes\n", Info.dwFormatChangeCount);
        ok(Info.dwFlags == AVISF_VIDEO_PALCHANGES, "new file: flags 0x%lx\n", Info.dwFlags);
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
    CheckChanges(FileName);
    DeleteFileW(FileName);
}

START_TEST(AviHeaders)
{
    static const WCHAR Extension[] = L".avi";
    WCHAR FileName[MAX_PATH];
    WCHAR *Name;
    ULONG i, Length;

    if (!GetTempPathW(ARRAYSIZE(FileName), FileName))
    {
        skip("No temporary folder: %lu\n", GetLastError());
        return;
    }
    Name = FileName + wcslen(FileName);
    AVIFileInit();
    wcscpy(Name, L"AviHeaders.avi");
    for (i = 0; i < ARRAYSIZE(Cases); i++)
        CheckFile(&Cases[i], FileName, Name);
    CheckWrittenFile(FileName);

    for (Length = 40; Length <= 120; Length += 8)
    {
        for (i = 0; i < Length; i++)
            Name[i] = L'a' + i % 26;
        wcscpy(Name + Length, Extension);
        CheckFile(&Cases[0], FileName, Name);
    }
    AVIFileExit();
}
