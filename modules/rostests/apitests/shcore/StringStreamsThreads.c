/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for IStream_ReadStr, IStream_WriteStr and SHCreateThreadWithHandle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <objbase.h>
#include <shlwapi.h>
#include <wchar.h>

typedef HRESULT (WINAPI *WRITE_STR)(IStream *, PCWSTR);
typedef HRESULT (WINAPI *READ_STR)(IStream *, PWSTR *);
typedef BOOL (WINAPI *CREATE_THREAD)(LPTHREAD_START_ROUTINE, void *, DWORD, LPTHREAD_START_ROUTINE, HANDLE *);
typedef IStream *(WINAPI *MEM_STREAM)(const BYTE *, UINT);

static WRITE_STR pWriteStr;
static READ_STR pReadStr;
static CREATE_THREAD pCreateThread;
static MEM_STREAM pMemStream;

static
ULONG
StreamBytes(
    _In_ IStream *Stream,
    _Out_writes_bytes_(Size) BYTE *Bytes,
    _In_ ULONG Size)
{
    LARGE_INTEGER Zero = { { 0 } };
    STATSTG Stat;
    ULONG Read = 0;

    Stream->lpVtbl->Stat(Stream, &Stat, STATFLAG_NONAME);
    Stream->lpVtbl->Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    Stream->lpVtbl->Read(Stream, Bytes, Size, &Read);
    Stream->lpVtbl->Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return (ULONG)Stat.cbSize.QuadPart;
}

static
VOID
TestWrite(
    _In_opt_ PCWSTR String,
    _In_reads_bytes_(ExpectedSize) const BYTE *Expected,
    _In_ ULONG ExpectedSize)
{
    IStream *Stream = pMemStream(NULL, 0);
    BYTE Bytes[64];
    PWSTR Read = (PWSTR)(ULONG_PTR)0x5555;
    HRESULT hr;

    hr = pWriteStr(Stream, String);
    ok(hr == S_OK, "write [%ls]: %lx\n", String ? String : L"(null)", hr);
    ok(StreamBytes(Stream, Bytes, sizeof(Bytes)) == ExpectedSize && !memcmp(Bytes, Expected, ExpectedSize),
       "write [%ls]: wrong bytes\n", String ? String : L"(null)");
    hr = pReadStr(Stream, &Read);
    ok(hr == S_OK, "read back [%ls]: %lx\n", String ? String : L"(null)", hr);
    if (hr == S_OK)
    {
        ok(Read != NULL && !wcscmp(Read, String ? String : L""), "read back: [%ls]\n", Read ? Read : L"(null)");
        CoTaskMemFree(Read);
    }
    Read = (PWSTR)(ULONG_PTR)0x5555;
    hr = pReadStr(Stream, &Read);
    ok(hr == E_FAIL && Read == NULL, "read past the end: %lx %p\n", hr, Read);
    Stream->lpVtbl->Release(Stream);
}

static
VOID
TestRead(
    _In_ PCSTR What,
    _In_reads_bytes_(Size) const BYTE *Bytes,
    _In_ ULONG Size,
    _In_ HRESULT ExpectedResult,
    _In_opt_ PCWSTR ExpectedString,
    _In_ ULONG ExpectedLength)
{
    IStream *Stream = pMemStream(Bytes, Size);
    PWSTR Read = (PWSTR)(ULONG_PTR)0x5555;
    HRESULT hr;

    hr = pReadStr(Stream, &Read);
    ok(hr == ExpectedResult, "%s: %lx\n", What, hr);
    if (hr == S_OK)
    {
        ok(Read != NULL && !memcmp(Read, ExpectedString, (ExpectedLength + 1) * sizeof(WCHAR)), "%s: wrong string\n",
           What);
        CoTaskMemFree(Read);
    }
    else
    {
        ok(Read == NULL, "%s: %p\n", What, Read);
    }
    Stream->lpVtbl->Release(Stream);
}

static LONG Order, CallbackOrder, ProcOrder, ProcCalls;
static DWORD ProcThread, CallbackThread;
static HANDLE Gate;

static DWORD WINAPI ThreadProc(void *Data)
{
    ProcOrder = InterlockedIncrement(&Order);
    InterlockedIncrement(&ProcCalls);
    ProcThread = GetCurrentThreadId();
    WaitForSingleObject(Gate, 5000);
    return 0x1234;
}

static DWORD WINAPI Callback(void *Data)
{
    CallbackOrder = InterlockedIncrement(&Order);
    CallbackThread = GetCurrentThreadId();
    return 7;
}

static
VOID
TestThreads(VOID)
{
    HANDLE Thread = (HANDLE)(ULONG_PTR)0x5555, Duplicate;
    DWORD Code = 0;
    BOOL Result;

    Gate = CreateEventW(NULL, TRUE, FALSE, NULL);
    Result = pCreateThread(ThreadProc, NULL, 0, Callback, &Thread);
    ok(Result, "SHCreateThreadWithHandle failed\n");
    ok(Thread != NULL && Thread != (HANDLE)(ULONG_PTR)0x5555, "no handle: %p\n", Thread);
    ok(CallbackOrder == 1, "the callback ran %ld\n", CallbackOrder);
    SetEvent(Gate);
    if (Result && Thread && Thread != (HANDLE)(ULONG_PTR)0x5555)
    {
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the thread did not end\n");
        ok(ProcOrder == 2, "the procedure ran %ld\n", ProcOrder);
        ok(CallbackThread == ProcThread, "the callback ran on thread %lx, the procedure on %lx\n", CallbackThread,
           ProcThread);
        ok(GetThreadId(Thread) == ProcThread, "the handle is not the new thread\n");
        ok(GetExitCodeThread(Thread, &Code) && Code == 0x1234, "exit code %lx\n", Code);
        ok(DuplicateHandle(GetCurrentProcess(), Thread, GetCurrentProcess(), &Duplicate, 0, FALSE,
                           DUPLICATE_SAME_ACCESS), "the handle cannot be duplicated\n");
        CloseHandle(Duplicate);
        CloseHandle(Thread);
    }

    ResetEvent(Gate);
    ProcCalls = 0;
    SetEvent(Gate);
    Result = pCreateThread(ThreadProc, NULL, 0, NULL, NULL);
    ok(!Result, "SHCreateThreadWithHandle without a handle pointer succeeded\n");
    Sleep(200);
    ok(ProcCalls == 0, "the procedure ran %ld times without a handle pointer\n", ProcCalls);
    CloseHandle(Gate);
}

START_TEST(StringStreamsThreads)
{
    static const BYTE Abc[] = { 3, 0, 'a', 0, 'b', 0, 'c', 0 };
    static const BYTE Empty[] = { 0, 0 };
    static const BYTE Truncated[] = { 5, 0, 'a', 0 };
    static const BYTE OneByte[] = { 1 };
    static const BYTE EmbeddedNull[] = { 2, 0, 0, 0, 'h', 0 };
    HMODULE Shcore = LoadLibraryW(L"shcore.dll");

    pWriteStr = (WRITE_STR)GetProcAddress(Shcore, "IStream_WriteStr");
    pReadStr = (READ_STR)GetProcAddress(Shcore, "IStream_ReadStr");
    pCreateThread = (CREATE_THREAD)GetProcAddress(Shcore, "SHCreateThreadWithHandle");
    pMemStream = (MEM_STREAM)GetProcAddress(Shcore, "SHCreateMemStream");
    ok(pWriteStr && pReadStr && pCreateThread && pMemStream, "missing exports\n");
    if (!pWriteStr || !pReadStr || !pCreateThread || !pMemStream)
        return;
    CoInitialize(NULL);

    TestWrite(L"abc", Abc, sizeof(Abc));
    TestWrite(L"", Empty, sizeof(Empty));
    TestWrite(NULL, Empty, sizeof(Empty));
    TestRead("truncated", Truncated, sizeof(Truncated), E_FAIL, NULL, 0);
    TestRead("one byte", OneByte, sizeof(OneByte), E_FAIL, NULL, 0);
    TestRead("empty stream", NULL, 0, E_FAIL, NULL, 0);
    TestRead("embedded null", EmbeddedNull, sizeof(EmbeddedNull), S_OK, L"\0h", 2);
    {
        static WCHAR Long[70001];
        IStream *Stream = pMemStream(NULL, 0);
        BYTE Bytes[8];
        ULONG Size;
        HRESULT hr;

        wmemset(Long, L'x', 70000);
        Long[70000] = 0;
        hr = pWriteStr(Stream, Long);
        Size = StreamBytes(Stream, Bytes, sizeof(Bytes));
        ok(hr == S_OK, "long string: %lx\n", hr);
        ok(Size == 2 + (70000 & 0xffff) * sizeof(WCHAR) && Bytes[0] == 0x70 && Bytes[1] == 0x11,
           "long string: size %lu prefix %02x %02x\n", Size, Bytes[0], Bytes[1]);
        Stream->lpVtbl->Release(Stream);
    }

    TestThreads();
    CoUninitialize();
}
