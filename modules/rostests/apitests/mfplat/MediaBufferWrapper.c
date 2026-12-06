/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test MFCreateMediaBufferWrapper
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>

static ULONG
GetRefCount(IUnknown *Object)
{
    IUnknown_AddRef(Object);
    return IUnknown_Release(Object);
}

static IMFMediaBuffer *
CreateFilledBuffer(DWORD MaxLength, DWORD CurrentLength)
{
    IMFMediaBuffer *Buffer = NULL;
    BYTE *Data;
    DWORD Index;

    if (FAILED(MFCreateMemoryBuffer(MaxLength, &Buffer)))
        return NULL;
    if (SUCCEEDED(IMFMediaBuffer_Lock(Buffer, &Data, NULL, NULL)))
    {
        for (Index = 0; Index < MaxLength; Index++)
            Data[Index] = (BYTE)Index;
        IMFMediaBuffer_Unlock(Buffer);
    }
    IMFMediaBuffer_SetCurrentLength(Buffer, CurrentLength);
    return Buffer;
}

static void
TestRanges(IMFMediaBuffer *Buffer)
{
    static const struct
    {
        DWORD Offset, Length;
        HRESULT Expected;
    } Cases[] =
    {
        { 0, 12, S_OK },
        { 0, 0, S_OK },
        { 12, 0, S_OK },
        { 11, 1, S_OK },
        { 4, 6, S_OK },
        { 0, 13, S_OK },
        { 12, 1, S_OK },
        { 13, 0, S_OK },
        { 16, 0, S_OK },
        { 1, 0xffffffff, S_OK },
        { 0xffffffff, 2, S_OK },
        { 0x80000000, 0x80000000, S_OK },
    };
    IMFMediaBuffer *Wrapper;
    DWORD Index, Length;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Wrapper = (IMFMediaBuffer *)0xdeadbeef;
        hr = MFCreateMediaBufferWrapper(Buffer, Cases[Index].Offset, Cases[Index].Length, &Wrapper);
        ok(hr == Cases[Index].Expected, "offset %lu length %lu: 0x%lx, expected 0x%lx\n",
           Cases[Index].Offset, Cases[Index].Length, hr, Cases[Index].Expected);
        if (SUCCEEDED(hr) && Cases[Index].Offset <= 12 && Cases[Index].Length <= 12 - Cases[Index].Offset)
        {
            Length = 0xdeadbeef;
            ok(IMFMediaBuffer_GetMaxLength(Wrapper, &Length) == S_OK && Length == Cases[Index].Length,
               "offset %lu: max length %lu\n", Cases[Index].Offset, Length);
            Length = 0xdeadbeef;
            ok(IMFMediaBuffer_GetCurrentLength(Wrapper, &Length) == S_OK && Length == Cases[Index].Length,
               "offset %lu: current length %lu\n", Cases[Index].Offset, Length);
            IMFMediaBuffer_Release(Wrapper);
        }
        else if (SUCCEEDED(hr))
        {
            IMFMediaBuffer_Release(Wrapper);
        }
        else
        {
            ok(Wrapper == (IMFMediaBuffer *)0xdeadbeef, "offset %lu length %lu: wrapper %p\n", Cases[Index].Offset, Cases[Index].Length, Wrapper);
        }
    }
}

static void
TestData(IMFMediaBuffer *Buffer)
{
    IMFMediaBuffer *Wrapper = NULL, *Unknown;
    BYTE *Inner, *Outer;
    DWORD MaxLength, CurrentLength;
    ULONG InnerRef;
    HRESULT hr;

    InnerRef = GetRefCount((IUnknown *)Buffer);
    hr = MFCreateMediaBufferWrapper(Buffer, 4, 6, &Wrapper);
    ok(hr == S_OK, "MFCreateMediaBufferWrapper returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    ok(GetRefCount((IUnknown *)Buffer) == InnerRef + 1, "the wrapper holds %lu references to the buffer, expected one\n",
       GetRefCount((IUnknown *)Buffer) - InnerRef);
    ok(GetRefCount((IUnknown *)Wrapper) == 1, "wrapper refcount %lu\n", GetRefCount((IUnknown *)Wrapper));

    ok(IMFMediaBuffer_QueryInterface(Wrapper, &IID_IUnknown, (void **)&Unknown) == S_OK, "no IUnknown\n");
    IUnknown_Release((IUnknown *)Unknown);
    ok(IMFMediaBuffer_QueryInterface(Wrapper, &IID_IMFMediaBuffer, (void **)&Unknown) == S_OK, "no IMFMediaBuffer\n");
    IMFMediaBuffer_Release(Unknown);

    hr = IMFMediaBuffer_Lock(Wrapper, NULL, &MaxLength, &CurrentLength);
    ok(hr == E_POINTER, "Lock(NULL): 0x%lx\n", hr);

    IMFMediaBuffer_Lock(Buffer, &Inner, NULL, NULL);
    MaxLength = CurrentLength = 0xdeadbeef;
    hr = IMFMediaBuffer_Lock(Wrapper, &Outer, &MaxLength, &CurrentLength);
    ok(hr == S_OK, "Lock returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(Outer == Inner + 4, "wrapper data %p, buffer data %p\n", Outer, Inner);
        ok(MaxLength == 6, "max length %lu\n", MaxLength);
        ok(CurrentLength == 6, "current length %lu\n", CurrentLength);
        ok(Outer[0] == 4 && Outer[5] == 9, "wrapper sees %u..%u\n", Outer[0], Outer[5]);
        Outer[0] = 0xaa;
        ok(Inner[4] == 0xaa, "a write through the wrapper is not in the buffer\n");
        Inner[9] = 0xbb;
        ok(Outer[5] == 0xbb, "a write to the buffer is not in the wrapper\n");
        ok(IMFMediaBuffer_Unlock(Wrapper) == S_OK, "Unlock failed\n");
    }
    IMFMediaBuffer_Unlock(Buffer);

    hr = IMFMediaBuffer_Lock(Wrapper, &Outer, NULL, NULL);
    ok(hr == S_OK, "Lock without lengths returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        IMFMediaBuffer_Unlock(Wrapper);

    trace("GetCurrentLength(NULL): 0x%lx, GetMaxLength(NULL): 0x%lx\n", IMFMediaBuffer_GetCurrentLength(Wrapper, NULL),
          IMFMediaBuffer_GetMaxLength(Wrapper, NULL));
    hr = IMFMediaBuffer_SetCurrentLength(Wrapper, 7);
    ok(hr == E_INVALIDARG, "SetCurrentLength beyond the maximum: 0x%lx\n", hr);
    ok(IMFMediaBuffer_SetCurrentLength(Wrapper, 3) == S_OK, "SetCurrentLength(3) failed\n");
    IMFMediaBuffer_GetCurrentLength(Wrapper, &CurrentLength);
    ok(CurrentLength == 3, "current length %lu after SetCurrentLength(3)\n", CurrentLength);
    IMFMediaBuffer_GetCurrentLength(Buffer, &CurrentLength);
    ok(CurrentLength == 12, "the buffer's current length changed to %lu\n", CurrentLength);
    ok(IMFMediaBuffer_SetCurrentLength(Wrapper, 0) == S_OK, "SetCurrentLength(0) failed\n");
    ok(IMFMediaBuffer_SetCurrentLength(Wrapper, 6) == S_OK, "SetCurrentLength(6) failed\n");

    IMFMediaBuffer_SetCurrentLength(Buffer, 2);
    MaxLength = 0;
    IMFMediaBuffer_GetMaxLength(Wrapper, &MaxLength);
    ok(MaxLength == 6, "shrinking the buffer changed the wrapper's max length to %lu\n", MaxLength);
    IMFMediaBuffer_SetCurrentLength(Buffer, 12);

    ok(IMFMediaBuffer_Release(Wrapper) == 0, "wrapper still referenced\n");
    ok(GetRefCount((IUnknown *)Buffer) == InnerRef, "releasing the wrapper left %lu references to the buffer\n",
       GetRefCount((IUnknown *)Buffer) - InnerRef);
}

static void
TestNested(IMFMediaBuffer *Buffer)
{
    IMFMediaBuffer *Outer = NULL, *Inner = NULL, *TooLong = (IMFMediaBuffer *)0xdeadbeef;
    BYTE *Data, *Base;
    HRESULT hr;

    ok(MFCreateMediaBufferWrapper(Buffer, 2, 8, &Outer) == S_OK, "outer wrapper failed\n");
    if (!Outer)
        return;
    hr = MFCreateMediaBufferWrapper(Outer, 3, 5, &Inner);
    ok(hr == S_OK, "wrapper of a wrapper: 0x%lx\n", hr);
    hr = MFCreateMediaBufferWrapper(Outer, 3, 6, &TooLong);
    ok(hr == E_OUTOFMEMORY, "wrapper past the wrapper's length: 0x%lx\n", hr);
    ok(TooLong == (IMFMediaBuffer *)0xdeadbeef, "wrapper past the wrapper's length: %p\n", TooLong);
    if (Inner)
    {
        IMFMediaBuffer_Lock(Buffer, &Base, NULL, NULL);
        ok(IMFMediaBuffer_Lock(Inner, &Data, NULL, NULL) == S_OK, "nested Lock failed\n");
        ok(Data == Base + 5, "nested wrapper data %p, buffer %p\n", Data, Base);
        IMFMediaBuffer_Unlock(Inner);
        IMFMediaBuffer_Unlock(Buffer);
        IMFMediaBuffer_Release(Inner);
    }
    IMFMediaBuffer_Release(Outer);
}

START_TEST(MediaBufferWrapper)
{
    IMFMediaBuffer *Buffer;

    ok(MFStartup(MF_VERSION, MFSTARTUP_FULL) == S_OK, "MFStartup failed\n");
    Buffer = CreateFilledBuffer(16, 12);
    ok(Buffer != NULL, "MFCreateMemoryBuffer failed\n");
    if (Buffer)
    {
        TestRanges(Buffer);
        TestData(Buffer);
        TestNested(Buffer);
        ok(IMFMediaBuffer_Release(Buffer) == 0, "the buffer is still referenced\n");
    }
    MFShutdown();
}
