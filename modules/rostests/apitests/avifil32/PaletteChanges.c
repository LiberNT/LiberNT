/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check palette changes and records of new video files, and streams edited out of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <ole2.h>
#include <vfw.h>

#define CHECK ok
#include "palcases.h"

static const CLSID AviHandler = { 0x00020000, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static BYTE Data[32768];
static const PARTIAL_CHANGE *Change;
static const HEADER_CASE *Header;

static DWORD
ReadBack(
    _In_ PCWSTR FileName)
{
    DWORD Size = 0;
    HANDLE Handle;

    Handle = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Cannot open the file: %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return 0;
    ok(ReadFile(Handle, Data, sizeof(Data), &Size, NULL), "ReadFile failed: %lu\n", GetLastError());
    CloseHandle(Handle);
    return Size;
}

static VOID
ChangeFile(
    _In_ PCWSTR FileName)
{
    DWORD Size = ReadBack(FileName);
    HANDLE Handle;

    if (Change)
        SetPartialChange(Data, Size, Change);
    else
        SetHeader(Data, Size, Header);
    Handle = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Cannot open the file: %lu\n", GetLastError());
    ok(WriteFile(Handle, Data, Size, &Size, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(Handle);
}

static PAVIFILE
OpenFileMode(
    _In_ PCWSTR FileName,
    _In_ UINT Mode)
{
    HRESULT Result, Expected = Header ? Header->Open : AVIERR_OK;
    PAVIFILE File = NULL;

    if (Mode & OF_CREATE)
        DeleteFileW(FileName);
    Result = AVIFileOpenW(&File, FileName, Mode, (CLSID *)&AviHandler);
    ok(Result == Expected, "AVIFileOpenW returned 0x%lx, expected 0x%lx\n", Result, Expected);
    return SUCCEEDED(Result) ? File : NULL;
}

static VOID
CheckReadBack(
    _In_ PCWSTR FileName,
    _In_ UINT Mode,
    _In_ DWORD Type,
    _In_ VOID (*Check)(PAVISTREAM))
{
    PAVIFILE File = OpenFileMode(FileName, Mode);
    PAVISTREAM Stream = NULL;
    HRESULT Result;

    if (!File)
        return;
    Result = AVIFileGetStream(File, &Stream, Type, 0);
    ok(Result == AVIERR_OK, "AVIFileGetStream returned 0x%lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Check(Stream);
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
}

static VOID
CheckChangedVideo(
    _In_ PAVISTREAM Stream)
{
    CheckPartialChange(Stream, Change);
}

static VOID
CheckChangedHeader(
    _In_ PAVISTREAM Stream)
{
    CheckHeader(Stream, Header);
}

START_TEST(PaletteChanges)
{
    WCHAR FileName[MAX_PATH];
    PAVIFILE File;
    ULONG i;

    if (!GetTempPathW(ARRAYSIZE(FileName) - 20, FileName))
    {
        skip("No temporary folder: %lu\n", GetLastError());
        return;
    }
    wcscat(FileName, L"PaletteChanges.avi");
    AVIFileInit();

    File = OpenFileMode(FileName, OF_CREATE | OF_READWRITE);
    if (File)
    {
        WriteVideo(File, TRUE);
        AVIFileRelease(File);
        CheckIndex("palette changes", Data, ReadBack(FileName), VIDEO_INDEX);
        CheckReadBack(FileName, OF_READ, streamtypeVIDEO, CheckReadVideo);
        CheckReadBack(FileName, OF_READ, streamtypeVIDEO, CheckDeltaFrame);
        CheckReadBack(FileName, OF_READWRITE, streamtypeVIDEO, UpdateVideo);
        CheckIndex("updated file", Data, ReadBack(FileName), UPDATED_INDEX);
        CheckReadBack(FileName, OF_READ, streamtypeVIDEO, CheckUpdatedVideo);
    }

    File = OpenFileMode(FileName, OF_CREATE | OF_READWRITE);
    if (File)
    {
        WriteVideo(File, FALSE);
        AVIFileRelease(File);
        for (i = 0; i < ARRAYSIZE(PartialChanges); i++)
        {
            Change = &PartialChanges[i];
            ChangeFile(FileName);
            CheckReadBack(FileName, OF_READ, streamtypeVIDEO, CheckChangedVideo);
        }
        Change = NULL;
        for (i = 0; i < ARRAYSIZE(HeaderCases); i++)
        {
            Header = &HeaderCases[i];
            ChangeFile(FileName);
            CheckReadBack(FileName, OF_READ, streamtypeVIDEO, CheckChangedHeader);
        }
        Header = NULL;
    }

    File = OpenFileMode(FileName, OF_CREATE | OF_READWRITE);
    if (File)
    {
        WriteRecords(File, TRUE);
        AVIFileRelease(File);
        CheckIndex("records", Data, ReadBack(FileName), RECORD_INDEX);
        CheckReadBack(FileName, OF_READ, streamtypeAUDIO, CheckReadSound);
    }

    for (i = 0; i < 2; i++)
    {
        Plain = i;
        File = OpenFileMode(FileName, OF_CREATE | OF_READWRITE);
        if (!File)
            continue;
        WriteVideo(File, FALSE);
        AVIFileRelease(File);
        CheckReadBack(FileName, OF_READ, streamtypeVIDEO, CheckEditedStreams);
    }

    DeleteFileW(FileName);
    AVIFileExit();
}
