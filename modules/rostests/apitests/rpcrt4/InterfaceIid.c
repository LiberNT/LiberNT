/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the IID an object receives when a stub marshals it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#define CONST_VTABLE
#include <objbase.h>
#include <rpcproxy.h>
#include <ndrtypes.h>

static ULONG Calls;

static void CheckIid(REFIID Iid)
{
    Calls++;
    ok(!((ULONG_PTR)Iid % TYPE_ALIGNMENT(IID)), "The IID is at %p\n", Iid);
    ok(!memcmp(Iid, &IID_IPersist, sizeof(IID)), "Unexpected IID\n");
}

static HRESULT STDMETHODCALLTYPE QueryInterface(IMarshal *This, REFIID Iid, void **Object)
{
    ok(!((ULONG_PTR)Iid % TYPE_ALIGNMENT(IID)), "The IID is at %p\n", Iid);
    *Object = !memcmp(Iid, &IID_IUnknown, sizeof(IID)) || !memcmp(Iid, &IID_IMarshal, sizeof(IID)) ? This : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE AddRef(IMarshal *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Release(IMarshal *This)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE GetUnmarshalClass(IMarshal *This, REFIID Iid, void *Object, DWORD Context,
                                                   void *ContextData, DWORD Flags, CLSID *Class)
{
    CheckIid(Iid);
    *Class = IID_IPersist;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE GetMarshalSizeMax(IMarshal *This, REFIID Iid, void *Object, DWORD Context,
                                                   void *ContextData, DWORD Flags, DWORD *Size)
{
    CheckIid(Iid);
    *Size = sizeof(ULONG);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE MarshalInterface(IMarshal *This, IStream *Stream, REFIID Iid, void *Object,
                                                  DWORD Context, void *ContextData, DWORD Flags)
{
    ULONG Data = 0;

    CheckIid(Iid);
    return IStream_Write(Stream, &Data, sizeof(Data), NULL);
}

static HRESULT STDMETHODCALLTYPE UnmarshalInterface(IMarshal *This, IStream *Stream, REFIID Iid, void **Object)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE ReleaseMarshalData(IMarshal *This, IStream *Stream)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE DisconnectObject(IMarshal *This, DWORD Reserved)
{
    return S_OK;
}

static const IMarshalVtbl MarshalVtbl =
{
    QueryInterface, AddRef, Release, GetUnmarshalClass, GetMarshalSizeMax, MarshalInterface, UnmarshalInterface,
    ReleaseMarshalData, DisconnectObject
};
static IMarshal Object = { &MarshalVtbl };

static void *__RPC_USER Allocate(SIZE_T Size)
{
    return CoTaskMemAlloc(Size);
}

static void __RPC_USER Free(void *Memory)
{
    CoTaskMemFree(Memory);
}

static const MIDL_STUB_DESC StubDesc = { NULL, Allocate, Free, { NULL }, NULL, NULL, NULL, NULL, NULL, 1, 0x50002 };

static void TestMarshal(ULONG Offset)
{
    DECLSPEC_ALIGN(8) UCHAR FormatBuffer[32] = { 0 };
    PUCHAR Format = FormatBuffer + Offset, End;
    MIDL_STUB_MESSAGE Stub = { 0 };
    RPC_MESSAGE Rpc = { 0 };

    winetest_push_context("offset %lu", Offset);
    Format[0] = FC_IP;
    Format[1] = FC_CONSTANT_IID;
    memcpy(Format + 2, &IID_IPersist, sizeof(IID));

    NdrClientInitializeNew(&Rpc, &Stub, (PMIDL_STUB_DESC)&StubDesc, 0);
    Stub.dwDestContext = MSHCTX_INPROC;
    Calls = 0;
    NdrInterfacePointerBufferSize(&Stub, (PUCHAR)&Object, Format);
    ok(Calls != 0, "The object was not asked for its size\n");
    ok(Stub.BufferLength >= sizeof(ULONG), "The size is %lu\n", Stub.BufferLength);

    Rpc.Buffer = Stub.BufferStart = Stub.Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Stub.BufferLength);
    Rpc.BufferLength = Stub.BufferLength;
    Stub.BufferEnd = Stub.BufferStart + Stub.BufferLength;
    Calls = 0;
    End = NdrInterfacePointerMarshall(&Stub, (PUCHAR)&Object, Format);
    ok(End == NULL, "NdrInterfacePointerMarshall returned %p\n", End);
    ok(Calls != 0, "The object was not marshaled\n");
    ok(Stub.Buffer > Stub.BufferStart, "Nothing was written\n");
    HeapFree(GetProcessHeap(), 0, Rpc.Buffer);
    winetest_pop_context();
}

START_TEST(InterfaceIid)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestMarshal(2);
    TestMarshal(0);
    CoUninitialize();
}
