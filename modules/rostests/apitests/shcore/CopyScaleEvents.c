/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for IStream_Copy and the scale change events and notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <shellscalingapi.h>

typedef HRESULT (WINAPI *COPY)(IStream *, IStream *, DWORD);
typedef HRESULT (WINAPI *REGISTER)(HANDLE, DWORD_PTR *);
typedef HRESULT (WINAPI *UNREGISTER)(DWORD_PTR);
typedef HRESULT (WINAPI *REGISTER_NOTIFICATIONS)(DISPLAY_DEVICE_TYPE, HWND, UINT, DWORD *);
typedef HRESULT (WINAPI *REVOKE_NOTIFICATIONS)(DISPLAY_DEVICE_TYPE, DWORD);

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

static VOID TestNotifications(HMODULE Shcore)
{
    REGISTER_NOTIFICATIONS Register = (REGISTER_NOTIFICATIONS)GetProcAddress(Shcore, "RegisterScaleChangeNotifications");
    REVOKE_NOTIFICATIONS Revoke = (REVOKE_NOTIFICATIONS)GetProcAddress(Shcore, "RevokeScaleChangeNotifications");
    HWND Window, Second;
    DWORD First = 77, Next = 77, Immersive = 77, Bad = 77, Zero = 77, Later = 77;
    HRESULT hr;

    ok(Register && Revoke, "missing notification exports\n");
    if (!Register || !Revoke)
        return;
    Window = CreateWindowExW(0, L"STATIC", L"first", 0, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    Second = CreateWindowExW(0, L"STATIC", L"second", 0, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    hr = Register(DEVICE_PRIMARY, Window, WM_USER + 1, &First);
    ok(hr == S_OK && First == 1, "primary: %lx %lu\n", hr, First);
    hr = Register(DEVICE_PRIMARY, Window, WM_USER + 2, &Next);
    ok(hr == S_OK && Next == 2, "primary again: %lx %lu\n", hr, Next);
    hr = Register(DEVICE_IMMERSIVE, Window, WM_USER + 1, &Immersive);
    ok(hr == S_OK && Immersive == 1, "immersive: %lx %lu\n", hr, Immersive);
    hr = Register(DEVICE_PRIMARY, NULL, WM_USER + 1, &Bad);
    ok(hr == E_INVALIDARG && Bad == 0, "no window: %lx %lu\n", hr, Bad);
    Bad = 77;
    hr = Register(DEVICE_PRIMARY, (HWND)(ULONG_PTR)0x123456, WM_USER + 1, &Bad);
    ok(hr == E_INVALIDARG && Bad == 0, "bad window: %lx %lu\n", hr, Bad);
    hr = Register(DEVICE_PRIMARY, Window, 0, &Zero);
    ok(hr == S_OK && Zero == 3, "message 0: %lx %lu\n", hr, Zero);
    ok(Revoke(DEVICE_PRIMARY, Zero) == S_OK, "revoke message 0\n");
    ok(Revoke(DEVICE_IMMERSIVE, First) == S_OK, "revoke immersive by its own cookie\n");
    ok(Revoke(DEVICE_PRIMARY, First) == S_OK, "revoke primary\n");
    ok(Revoke(DEVICE_PRIMARY, First) == E_INVALIDARG, "revoke primary again\n");
    ok(Revoke(DEVICE_PRIMARY, Next) == S_OK, "revoke second\n");
    ok(Revoke(DEVICE_IMMERSIVE, Immersive) == E_INVALIDARG, "revoke immersive again\n");
    ok(Revoke(DEVICE_PRIMARY, 0) == E_INVALIDARG, "revoke 0\n");
    ok(Revoke(DEVICE_PRIMARY, 0x12345) == E_INVALIDARG, "revoke unknown\n");
    hr = Register(DEVICE_PRIMARY, Second, WM_USER, &Later);
    ok(hr == S_OK && Later == 4, "cookies are not reused: %lx %lu\n", hr, Later);
    ok(Revoke(DEVICE_PRIMARY, Later) == S_OK, "revoke later\n");
    DestroyWindow(Second);
    DestroyWindow(Window);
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
    ok(hr == S_OK && Cookie != 77 && Cookie != 0, "register: %lx %Ix\n", hr, (UINT_PTR)Cookie);
    hr = Register(Other, &Second);
    ok(hr == S_OK && Second != Cookie, "second: %lx %Ix\n", hr, (UINT_PTR)Second);
    hr = Register(Event, &Third);
    ok(hr == S_OK && Third != Cookie && Third != Second, "same event: %lx %Ix\n", hr, (UINT_PTR)Third);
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
    TestNotifications(Shcore);
    CoUninitialize();
}
