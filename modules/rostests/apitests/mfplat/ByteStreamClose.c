/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check file and IStream byte streams across Close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>

STDAPI RtwqStartup(void);
STDAPI RtwqShutdown(void);

static HANDLE Completed;
static IMFAsyncResult *Result;

static HRESULT WINAPI QueryInterface(IMFAsyncCallback *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IMFAsyncCallback))
        return E_NOINTERFACE;
    *Object = This;
    IMFAsyncCallback_AddRef(This);
    return S_OK;
}

static ULONG WINAPI AddRef(IMFAsyncCallback *This)
{
    return 2;
}

static ULONG WINAPI Release(IMFAsyncCallback *This)
{
    return 1;
}

static HRESULT WINAPI GetParameters(IMFAsyncCallback *This, DWORD *Flags, DWORD *Queue)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Invoke(IMFAsyncCallback *This, IMFAsyncResult *AsyncResult)
{
    IMFAsyncResult_AddRef(AsyncResult);
    Result = AsyncResult;
    SetEvent(Completed);
    return S_OK;
}

static const IMFAsyncCallbackVtbl CallbackVtbl = { QueryInterface, AddRef, Release, GetParameters, Invoke };
static IMFAsyncCallback Callback = { &CallbackVtbl };

static void CheckExclusive(const WCHAR *Path, BOOL Available)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Error = GetLastError();

    ok((File != INVALID_HANDLE_VALUE) == Available, "Expected exclusive access %d, error %lu\n", Available, Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    else if (!Available)
        ok_long(Error, ERROR_SHARING_VIOLATION);
}

static void CheckClosed(IMFByteStream *Stream, const WCHAR *Path, BOOL Async)
{
    HRESULT hr, Expected = Path ? MF_E_INVALIDREQUEST : S_OK;
    QWORD Position = Async ? 2 : 1, Value = ~0ULL;
    BYTE Byte = 0xcc;
    DWORD Caps = ~0u;
    BOOL End = -1;
    ULONG Count = ~0u;

    ok_hr(IMFByteStream_SetCurrentPosition(Stream, 1), S_OK);
    if (Path)
        CheckExclusive(Path, FALSE);
    if (Async)
    {
        hr = IMFByteStream_BeginRead(Stream, &Byte, 1, &Callback, NULL);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            return;
        WaitForSingleObject(Completed, INFINITE);
        ok_hr(IMFAsyncResult_GetStatus(Result), S_OK);
    }

    ok_hr(IMFByteStream_Close(Stream), S_OK);
    if (Path)
        CheckExclusive(Path, TRUE);
    if (Async)
    {
        ok_hr(IMFByteStream_EndRead(Stream, Result, &Count), S_OK);
        ok_long(Count, 1);
        ok_int(Byte, 'b');
        IMFAsyncResult_Release(Result);
    }

    ok_hr(IMFByteStream_GetCurrentPosition(Stream, &Value), S_OK);
    ok_eq_ulonglong(Value, Position);
    Value = ~0ULL;
    ok_hr(IMFByteStream_GetLength(Stream, &Value), Expected);
    ok_eq_ulonglong(Value, Path ? ~0ULL : 4);
    ok_hr(IMFByteStream_IsEndOfStream(Stream, &End), Expected);
    ok_int(End, Path ? -1 : FALSE);
    ok_hr(IMFByteStream_GetCapabilities(Stream, &Caps), S_OK);
    ok_long(Caps, Path ? 0 : (MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE));

    Byte = 0xcc;
    Count = ~0u;
    ok_hr(IMFByteStream_Read(Stream, &Byte, 1, &Count), Expected);
    ok_long(Count, Path ? ~0u : 1);
    ok_int(Byte, Path ? 0xcc : (Async ? 'c' : 'b'));
    Value = ~0ULL;
    ok_hr(IMFByteStream_Seek(Stream, msoBegin, 2, 0, &Value), Expected);
    ok_eq_ulonglong(Value, Path ? ~0ULL : 2);
    ok_hr(IMFByteStream_GetCurrentPosition(Stream, &Value), S_OK);
    ok_eq_ulonglong(Value, Path ? Position : 2);
    ok_hr(IMFByteStream_SetCurrentPosition(Stream, 3), S_OK);
    ok_hr(IMFByteStream_GetCurrentPosition(Stream, &Value), S_OK);
    ok_eq_ulonglong(Value, 3);
    ok_hr(IMFByteStream_Close(Stream), Path ? E_INVALIDARG : S_OK);

    Byte = 0xcc;
    hr = IMFByteStream_BeginRead(Stream, &Byte, 1, &Callback, NULL);
    ok_hr(hr, Expected);
    if (SUCCEEDED(hr))
    {
        WaitForSingleObject(Completed, INFINITE);
        ok_hr(IMFByteStream_EndRead(Stream, Result, &Count), S_OK);
        ok_long(Count, 1);
        ok_int(Byte, 'd');
        IMFAsyncResult_Release(Result);
    }
    if (Path)
    {
        ok_hr(IMFByteStream_GetLength(Stream, NULL), E_INVALIDARG);
        ok_hr(IMFByteStream_GetCurrentPosition(Stream, NULL), E_INVALIDARG);
        hr = IMFByteStream_BeginWrite(Stream, (const BYTE *)"x", 1, &Callback, NULL);
        ok_hr(hr, MF_E_INVALIDREQUEST);
        if (SUCCEEDED(hr))
        {
            WaitForSingleObject(Completed, INFINITE);
            IMFByteStream_EndWrite(Stream, Result, &Count);
            IMFAsyncResult_Release(Result);
        }
        Count = ~0u;
        ok_hr(IMFByteStream_Write(Stream, (const BYTE *)"x", 1, &Count), MF_E_INVALIDREQUEST);
        ok_long(Count, ~0u);
        ok_hr(IMFByteStream_Flush(Stream), E_INVALIDARG);
        ok_hr(IMFByteStream_SetLength(Stream, 4), E_UNEXPECTED);
    }
}

static void TestFile(BOOL Async)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    IMFByteStream *Stream;
    HANDLE File;
    DWORD Count;
    HRESULT hr;

    if (!GetTempPathW(ARRAYSIZE(Directory), Directory) || !GetTempFileNameW(Directory, L"mfb", 0, Path))
    {
        ok(0, "Temporary file failed, error %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "abcd", 4, &Count, NULL) && Count == 4, "WriteFile failed\n");
        CloseHandle(File);
        hr = MFCreateFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, Path, &Stream);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            CheckClosed(Stream, Path, Async);
            IMFByteStream_Release(Stream);
        }
    }
    ok(DeleteFileW(Path), "DeleteFile failed, error %lu\n", GetLastError());
}

static void TestWrapper(BOOL Async)
{
    IMFByteStream *Stream;
    IStream *Backing;
    ULONG Count;
    HRESULT hr = CreateStreamOnHGlobal(NULL, TRUE, &Backing);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    ok_hr(IStream_Write(Backing, "abcd", 4, &Count), S_OK);
    ok_long(Count, 4);
    hr = MFCreateMFByteStreamOnStream(Backing, &Stream);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        CheckClosed(Stream, NULL, Async);
        IMFByteStream_Release(Stream);
    }
    IStream_Release(Backing);
}

START_TEST(ByteStreamClose)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = RtwqStartup();
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        Completed = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(Completed != NULL, "CreateEvent failed, error %lu\n", GetLastError());
        if (Completed)
        {
            TestFile(FALSE);
            TestFile(TRUE);
            TestWrapper(FALSE);
            TestWrapper(TRUE);
            CloseHandle(Completed);
        }
        ok_hr(RtwqShutdown(), S_OK);
    }
    CoUninitialize();
}
