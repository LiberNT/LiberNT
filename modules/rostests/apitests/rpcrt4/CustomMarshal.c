/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test arrays of objects with a marshaller of their own across COM apartments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#define CONST_VTABLE
#include <objbase.h>

typedef struct _TEST_OBJECT
{
    IUnknown IUnknown_iface;
    IUnknown *Marshaler;
} TEST_OBJECT;

static TEST_OBJECT Objects[3];

static
HRESULT
STDMETHODCALLTYPE
Object_QueryInterface(IUnknown *This, REFIID Iid, void **Object)
{
    TEST_OBJECT *Test = CONTAINING_RECORD(This, TEST_OBJECT, IUnknown_iface);

    if (IsEqualGUID(Iid, &IID_IMarshal) && Test->Marshaler)
        return IUnknown_QueryInterface(Test->Marshaler, Iid, Object);
    *Object = IsEqualGUID(Iid, &IID_IUnknown) ? This : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static
ULONG
STDMETHODCALLTYPE
Object_AddRef(IUnknown *This)
{
    return 2;
}

static
ULONG
STDMETHODCALLTYPE
Object_Release(IUnknown *This)
{
    return 1;
}

static const IUnknownVtbl ObjectVtbl = { Object_QueryInterface, Object_AddRef, Object_Release };

static
HRESULT
STDMETHODCALLTYPE
Enum_QueryInterface(IEnumUnknown *This, REFIID Iid, void **Object)
{
    *Object = IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IEnumUnknown) ? This : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static
ULONG
STDMETHODCALLTYPE
Enum_AddRef(IEnumUnknown *This)
{
    return 2;
}

static
ULONG
STDMETHODCALLTYPE
Enum_Release(IEnumUnknown *This)
{
    return 1;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Next(IEnumUnknown *This, ULONG Count, IUnknown **Elements, ULONG *Fetched)
{
    ULONG Index;

    for (Index = 0; Index < Count && Index < ARRAYSIZE(Objects); Index++)
        Elements[Index] = &Objects[Index].IUnknown_iface;
    if (Fetched)
        *Fetched = Index;
    return Index == Count ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Skip(IEnumUnknown *This, ULONG Count)
{
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Reset(IEnumUnknown *This)
{
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Enum_Clone(IEnumUnknown *This, IEnumUnknown **Enum)
{
    return E_NOTIMPL;
}

static const IEnumUnknownVtbl EnumVtbl =
{
    Enum_QueryInterface,
    Enum_AddRef,
    Enum_Release,
    Enum_Next,
    Enum_Skip,
    Enum_Reset,
    Enum_Clone
};
static IEnumUnknown Enum = { &EnumVtbl };

typedef struct _MARSHAL_THREAD
{
    IStream *Stream;
    HRESULT Status;
    HANDLE Ready;
    HANDLE Stop;
} MARSHAL_THREAD;

static
DWORD
WINAPI
MarshalThread(void *Parameter)
{
    MARSHAL_THREAD *Thread = Parameter;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Thread->Status = CoMarshalInterThreadInterfaceInStream(&IID_IEnumUnknown, (IUnknown *)&Enum, &Thread->Stream);
    SetEvent(Thread->Ready);
    WaitForSingleObject(Thread->Stop, INFINITE);
    CoUninitialize();
    return 0;
}

START_TEST(CustomMarshal)
{
    IUnknown *Elements[ARRAYSIZE(Objects) + 1];
    MARSHAL_THREAD Thread = { 0 };
    IEnumUnknown *Remote = NULL;
    ULONG Count, Fetched, Index;
    HANDLE Handle;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Objects); Index++)
    {
        Objects[Index].IUnknown_iface.lpVtbl = &ObjectVtbl;
        hr = CoCreateFreeThreadedMarshaler(&Objects[Index].IUnknown_iface, &Objects[Index].Marshaler);
        ok(hr == S_OK, "CoCreateFreeThreadedMarshaler returned 0x%08lx\n", hr);
    }
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    Thread.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Handle = CreateThread(NULL, 0, MarshalThread, &Thread, 0, NULL);
    WaitForSingleObject(Thread.Ready, INFINITE);

    ok(Thread.Status == S_OK, "Marshalling the enumerator returned 0x%08lx\n", Thread.Status);
    if (Thread.Status == S_OK)
    {
        hr = CoGetInterfaceAndReleaseStream(Thread.Stream, &IID_IEnumUnknown, (void **)&Remote);
        ok(hr == S_OK, "Unmarshalling the enumerator returned 0x%08lx\n", hr);
    }
    for (Count = 1; Remote && Count <= ARRAYSIZE(Elements); Count++)
    {
        ULONG Expected = min(Count, ARRAYSIZE(Objects));

        memset(Elements, 0, sizeof(Elements));
        Fetched = 99;
        hr = IEnumUnknown_Next(Remote, Count, Elements, &Fetched);
        ok(hr == (Expected == Count ? S_OK : S_FALSE), "Next(%lu) returned 0x%08lx\n", Count, hr);
        ok(Fetched == Expected, "Next(%lu) returned %lu elements, expected %lu\n", Count, Fetched, Expected);
        for (Index = 0; Index < Expected; Index++)
            ok(Elements[Index] == &Objects[Index].IUnknown_iface, "Next(%lu): element %lu is %p, expected %p\n", Count,
               Index, Elements[Index], &Objects[Index].IUnknown_iface);
    }
    if (Remote)
        IEnumUnknown_Release(Remote);

    SetEvent(Thread.Stop);
    WaitForSingleObject(Handle, INFINITE);
    CloseHandle(Handle);
    CloseHandle(Thread.Ready);
    CloseHandle(Thread.Stop);
    CoUninitialize();
}
