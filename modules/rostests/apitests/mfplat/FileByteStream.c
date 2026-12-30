/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test flushing, resizing and closing a file byte stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <stdio.h>

START_TEST(FileByteStream)
{
    static const BYTE Data[] = "0123456789";
    static const QWORD Positions[] = {10, 2, 0};
    WCHAR Path[MAX_PATH], Folder[MAX_PATH];
    IMFByteStream *Stream;
    BYTE Buffer[16];
    HANDLE File;
    QWORD Value;
    ULONG Done;
    DWORD Size;
    BOOL End;
    UINT i;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned %#lx\n", hr);
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    _snwprintf(Path, ARRAYSIZE(Path), L"%lsstream%lu.bin", Folder, GetCurrentProcessId());

    hr = MFCreateFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_DELETE_IF_EXIST, MF_FILEFLAGS_NONE, Path, &Stream);
    ok(hr == S_OK, "MFCreateFile returned %#lx\n", hr);
    if (FAILED(hr))
    {
        skip("There is no stream\n");
        return;
    }
    hr = IMFByteStream_Write(Stream, Data, 10, &Done);
    ok(hr == S_OK && Done == 10, "Write returned %#lx with %lu bytes\n", hr, Done);
    hr = IMFByteStream_Flush(Stream);
    ok(hr == S_OK, "Flush returned %#lx\n", hr);

    for (i = 0; i < ARRAYSIZE(Positions); i++)
    {
        IMFByteStream_SetCurrentPosition(Stream, Positions[i]);
        hr = IMFByteStream_SetLength(Stream, 8 - 2 * i);
        ok(hr == S_OK, "SetLength %u returned %#lx\n", i, hr);
        Value = 0;
        hr = IMFByteStream_GetCurrentPosition(Stream, &Value);
        ok(hr == S_OK && Value == min(Positions[i], 8 - 2 * i), "The position %u returned %#lx with %lu\n", i, hr, (ULONG)Value);
    }

    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE, "The file of the open stream could be opened alone\n");
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    hr = IMFByteStream_Close(Stream);
    ok(hr == S_OK, "Close returned %#lx\n", hr);
    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The file of the closed stream is still in use, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(ReadFile(File, Buffer, sizeof(Buffer), &Size, NULL) && Size == 4 && !memcmp(Buffer, Data, 4),
           "The file has %lu bytes\n", Size);
        CloseHandle(File);
    }

    hr = IMFByteStream_Close(Stream);
    ok(hr == E_INVALIDARG, "Close after Close returned %#lx\n", hr);
    hr = IMFByteStream_Flush(Stream);
    ok(hr == E_INVALIDARG, "Flush after Close returned %#lx\n", hr);
    hr = IMFByteStream_GetLength(Stream, &Value);
    ok(hr == MF_E_INVALIDREQUEST, "GetLength after Close returned %#lx\n", hr);
    hr = IMFByteStream_SetLength(Stream, 4);
    ok(hr == E_UNEXPECTED, "SetLength after Close returned %#lx\n", hr);
    hr = IMFByteStream_SetCurrentPosition(Stream, 0);
    ok(hr == S_OK, "SetCurrentPosition after Close returned %#lx\n", hr);
    hr = IMFByteStream_GetCurrentPosition(Stream, &Value);
    ok(hr == S_OK, "GetCurrentPosition after Close returned %#lx\n", hr);
    hr = IMFByteStream_IsEndOfStream(Stream, &End);
    ok(hr == MF_E_INVALIDREQUEST, "IsEndOfStream after Close returned %#lx\n", hr);
    hr = IMFByteStream_GetCapabilities(Stream, &Size);
    ok(hr == S_OK, "GetCapabilities after Close returned %#lx\n", hr);
    hr = IMFByteStream_Read(Stream, Buffer, 4, &Done);
    ok(hr == MF_E_INVALIDREQUEST, "Read after Close returned %#lx\n", hr);
    hr = IMFByteStream_Write(Stream, Data, 4, &Done);
    ok(hr == MF_E_INVALIDREQUEST, "Write after Close returned %#lx\n", hr);

    IMFByteStream_Release(Stream);
    ok(DeleteFileW(Path), "Deleting the file failed with %lu\n", GetLastError());
    MFShutdown();
    CoUninitialize();
}
