/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for IStream_Copy and the scale change events
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>

typedef HRESULT (WINAPI *COPY)(IStream *, IStream *, DWORD);
typedef HRESULT (WINAPI *REGISTER)(HANDLE, DWORD_PTR *);
typedef HRESULT (WINAPI *UNREGISTER)(DWORD_PTR);

static IStream *CreateStream(const char *Data, ULONG Size)
{
    LARGE_INTEGER Zero = { { 0 } };
    IStream *Stream = NULL;

    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (Stream && Size)
        IStream_Write(Stream, Data, Size, NULL);
    if (Stream)
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return Stream;
}

static ULONG Position(IStream *Stream)
{
    LARGE_INTEGER Zero = { { 0 } };
    ULARGE_INTEGER Current = { { 0 } };

    IStream_Seek(Stream, Zero, STREAM_SEEK_CUR, &Current);
    return Current.LowPart;
}

static VOID TestCopy(PCSTR What, COPY Copy)
{
    LARGE_INTEGER Zero = { { 0 } };
    IStream *From, *To;
    char Buffer[16] = { 0 };
    ULONG Read = 0;
    HRESULT hr;

    From = CreateStream("hello world", 11);
    To = CreateStream(NULL, 0);
    ok(From && To, "%s: no streams\n", What);
    if (!From || !To)
        return;
    hr = Copy(From, To, 5);
    ok(hr == S_OK && Position(From) == 5 && Position(To) == 5, "%s: 5 bytes %lx %lu %lu\n", What, hr, Position(From),
       Position(To));
    hr = Copy(From, To, 100);
    ok(hr == E_FAIL && Position(From) == 11 && Position(To) == 11, "%s: past the end %lx %lu %lu\n", What, hr,
       Position(From), Position(To));
    hr = Copy(From, To, 0);
    ok(hr == S_OK && Position(From) == 11 && Position(To) == 11, "%s: nothing %lx\n", What, hr);
    IStream_Seek(To, Zero, STREAM_SEEK_SET, NULL);
    IStream_Read(To, Buffer, sizeof(Buffer), &Read);
    ok(Read == 11 && !memcmp(Buffer, "hello world", 11), "%s: copied %lu bytes\n", What, Read);
    IStream_Release(From);
    IStream_Release(To);
}

START_TEST(CopyScaleEvents)
{
    HMODULE Shcore = LoadLibraryW(L"shcore.dll");
    COPY Copy = (COPY)GetProcAddress(Shcore, "IStream_Copy");
    COPY ShlwapiCopy = (COPY)GetProcAddress(LoadLibraryW(L"shlwapi.dll"), "IStream_Copy");
    REGISTER Register = (REGISTER)GetProcAddress(Shcore, "RegisterScaleChangeEvent");
    UNREGISTER Unregister = (UNREGISTER)GetProcAddress(Shcore, "UnregisterScaleChangeEvent");
    DWORD_PTR Cookie = 77, Second = 77, Third = 77;
    HANDLE Event, Other;
    HRESULT hr;

    ok(Copy && ShlwapiCopy && Register && Unregister, "missing exports\n");
    if (!Copy || !ShlwapiCopy || !Register || !Unregister)
        return;
    CoInitialize(NULL);
    TestCopy("shcore", Copy);
    TestCopy("shlwapi", ShlwapiCopy);

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = Register(Event, &Cookie);
    ok(hr == S_OK && Cookie != 77 && Cookie != 0, "register: %lx %Ix\n", hr, Cookie);
    hr = Register(Other, &Second);
    ok(hr == S_OK && Second != Cookie, "second: %lx %Ix\n", hr, Second);
    hr = Register(Event, &Third);
    ok(hr == S_OK && Third != Cookie && Third != Second, "same event: %lx %Ix\n", hr, Third);
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "event signaled\n");
    ok(Unregister(Cookie) == S_OK, "unregister\n");
    ok(Unregister(Cookie) == E_INVALIDARG, "unregister again\n");
    ok(Unregister(0) == E_INVALIDARG, "unregister 0\n");
    ok(Unregister((DWORD_PTR)0x12345) == E_INVALIDARG, "unregister unknown\n");
    ok(Unregister(Second) == S_OK, "unregister second\n");
    ok(Unregister(Third) == S_OK, "unregister third\n");
    Cookie = 77;
    ok(Register(NULL, &Cookie) == E_HANDLE && Cookie == 77, "NULL event\n");
    CloseHandle(Event);
    CloseHandle(Other);
    CoUninitialize();
}
