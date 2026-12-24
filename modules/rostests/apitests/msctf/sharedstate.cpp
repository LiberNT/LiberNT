/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the text services state that threads and cleared compartments share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <olectl.h>

#define THREADS 8
#define ROUNDS 60
#define ATOMS 16
#define FILL_BLOCKS 256

static const GUID GUID_Base = { 0x91c4be10, 0x72a5, 0x4d31, { 0x8e, 0x0b, 0x5f, 0x22, 0x96, 0xd1, 0x40, 0x00 } };

static HANDLE g_start;

struct ThreadResult
{
    TfClientId client;
    TfGuidAtom atoms[ATOMS];
    ULONG failures;
    HRESULT hr;
};

static GUID
TestGuid(ULONG group, ULONG index)
{
    GUID guid = GUID_Base;

    guid.Data2 = (USHORT)group;
    guid.Data1 += index;
    return guid;
}

static void
Expect(ThreadResult *result, HRESULT hr)
{
    if (hr == S_OK)
        return;
    if (!result->failures++)
        result->hr = hr;
}

static void
UseThreadManager(ThreadResult *result, ULONG round)
{
    ITfDocumentMgr *document = NULL;
    ITfCategoryMgr *category = NULL;
    ITfCompartmentMgr *global = NULL;
    ITfThreadMgr *manager = NULL;
    ITfContext *context = NULL;
    TfEditCookie cookie;
    TfClientId client;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&manager);
    Expect(result, hr);
    if (FAILED(hr))
        return;
    Expect(result, manager->Activate(&client));
    result->client = client;
    Expect(result, CoCreateInstance(CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void **)&category));
    if (category)
    {
        for (ULONG i = 0; i < ATOMS; ++i)
        {
            TfGuidAtom atom = 0;
            GUID guid = TestGuid(1, i), found;

            Expect(result, category->RegisterGUID(guid, &atom));
            if (round && atom != result->atoms[i])
                Expect(result, E_FAIL);
            result->atoms[i] = atom;
            Expect(result, category->GetGUID(atom, &found));
            if (found != guid)
                Expect(result, E_FAIL);
        }
        category->Release();
    }
    Expect(result, manager->GetGlobalCompartment(&global));
    if (global)
        global->Release();
    Expect(result, manager->CreateDocumentMgr(&document));
    if (document)
    {
        Expect(result, document->CreateContext(client, 0, NULL, &context, &cookie));
        if (context)
        {
            Expect(result, document->Push(context));
            Expect(result, document->Pop(TF_POPF_ALL));
            context->Release();
        }
        document->Release();
    }
    Expect(result, manager->Deactivate());
    manager->Release();
}

static DWORD WINAPI
SharingThread(void *parameter)
{
    ThreadResult *result = static_cast<ThreadResult *>(parameter);

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    WaitForSingleObject(g_start, INFINITE);
    for (ULONG round = 0; round < ROUNDS; ++round)
        UseThreadManager(result, round);
    CoUninitialize();
    return 0;
}

static void
TestThreads(void)
{
    static ThreadResult results[THREADS];
    HANDLE threads[THREADS];

    g_start = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (ULONG i = 0; i < THREADS; ++i)
        threads[i] = CreateThread(NULL, 0, SharingThread, &results[i], 0, NULL);
    SetEvent(g_start);
    WaitForMultipleObjects(THREADS, threads, TRUE, INFINITE);
    for (ULONG i = 0; i < THREADS; ++i)
    {
        CloseHandle(threads[i]);
        ok(!results[i].failures, "thread %lu: %lu failures, the first 0x%lx\n", i, results[i].failures, results[i].hr);
        ok(results[i].client == results[0].client, "thread %lu: client %lu, expected %lu\n", i, results[i].client, results[0].client);
        for (ULONG j = 0; j < ATOMS; ++j)
            ok(results[i].atoms[j] == results[0].atoms[j], "thread %lu: atom %lu is %lu, expected %lu\n", i, j, results[i].atoms[j], results[0].atoms[j]);
    }
    CloseHandle(g_start);
}

class CGuidSink : public ITfCompartmentEventSink
{
    LONG m_refs;

public:
    GUID m_guid;
    ULONG m_calls;

    CGuidSink() : m_refs(1), m_guid(), m_calls(0) {}

    LONG Refs() const { return m_refs; }

    STDMETHODIMP QueryInterface(REFIID iid, void **object) override
    {
        if (iid != IID_IUnknown && iid != IID_ITfCompartmentEventSink)
        {
            *object = NULL;
            return E_NOINTERFACE;
        }
        *object = static_cast<ITfCompartmentEventSink *>(this);
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return ++m_refs; }
    STDMETHODIMP_(ULONG) Release() override { return --m_refs; }

    STDMETHODIMP OnChange(REFGUID guid) override
    {
        m_guid = guid;
        ++m_calls;
        return S_OK;
    }
};

/* Fill what the process heap has just freed, so that a use of it shows */
static void
FillFreedMemory(void)
{
    static void *blocks[FILL_BLOCKS];

    for (SIZE_T size = 16; size <= 64; size += 8)
    {
        for (ULONG i = 0; i < FILL_BLOCKS; ++i)
        {
            blocks[i] = HeapAlloc(GetProcessHeap(), 0, size);
            if (blocks[i])
                memset(blocks[i], 0xCC, size);
        }
        for (ULONG i = 0; i < FILL_BLOCKS; ++i)
            HeapFree(GetProcessHeap(), 0, blocks[i]);
    }
}

static HRESULT
SetInteger(ITfCompartment *compartment, TfClientId client, LONG value)
{
    VARIANT variant;

    VariantInit(&variant);
    V_VT(&variant) = VT_I4;
    V_I4(&variant) = value;
    return compartment->SetValue(client, &variant);
}

static void
TestClearedCompartment(ITfCompartmentMgr *manager, TfClientId client)
{
    const GUID guid = TestGuid(2, 0);
    ITfCompartment *compartment = NULL, *again = NULL;
    ITfSource *source = NULL;
    CGuidSink sink;
    VARIANT value;
    DWORD cookie;
    HRESULT hr;

    hr = manager->GetCompartment(guid, &compartment);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok_hex(compartment->QueryInterface(IID_ITfSource, (void **)&source), S_OK);
    ok_hex(source->AdviseSink(IID_ITfCompartmentEventSink, &sink, &cookie), S_OK);
    ok_hex(SetInteger(compartment, client, 1), S_OK);
    ok_int(sink.m_calls, 1);
    ok(sink.m_guid == guid, "a compartment reports another GUID\n");
    ok_hex(manager->ClearCompartment(client + 1, guid), S_OK);
    ok_hex(manager->ClearCompartment(client, guid), CONNECT_E_NOCONNECTION);
    FillFreedMemory();

    VariantInit(&value);
    hr = compartment->GetValue(&value);
    ok(hr == E_UNEXPECTED, "GetValue on a cleared compartment returned 0x%lx\n", hr);
    ok(V_VT(&value) == VT_EMPTY, "a cleared compartment holds type %u\n", V_VT(&value));
    hr = SetInteger(compartment, client, 2);
    ok(hr == E_UNEXPECTED, "SetValue on a cleared compartment returned 0x%lx\n", hr);
    ok(sink.m_calls == 1, "a cleared compartment notified %lu times\n", sink.m_calls);
    hr = manager->GetCompartment(guid, &again);
    ok_hex(hr, S_OK);
    ok(again != compartment, "a cleared compartment came back\n");
    if (again)
    {
        VariantInit(&value);
        hr = again->GetValue(&value);
        ok(hr == S_FALSE, "GetValue on a new compartment returned 0x%lx\n", hr);
        again->Release();
        manager->ClearCompartment(client, guid);
    }
    ok_hex(source->UnadviseSink(cookie), S_OK);
    source->Release();
    compartment->Release();
}

static void
TestDeadCookie(ITfCompartmentMgr *manager, TfClientId client)
{
    ITfCompartment *dying = NULL, *other = NULL;
    ITfSource *source = NULL;
    CGuidSink sink;
    DWORD cookie = 0;
    HRESULT hr;
    LONG refs;

    ok_hex(manager->GetCompartment(TestGuid(4, 0), &other), S_OK);
    ok_hex(manager->GetCompartment(TestGuid(4, 1), &dying), S_OK);
    if (!other || !dying)
        return;
    ok_hex(dying->QueryInterface(IID_ITfSource, (void **)&source), S_OK);
    ok_hex(source->AdviseSink(IID_ITfCompartmentEventSink, &sink, &cookie), S_OK);
    ok(sink.Refs() == 2, "%ld references to an advised sink\n", sink.Refs());
    source->Release();
    dying->Release();
    ok_hex(manager->ClearCompartment(client, TestGuid(4, 1)), S_OK);
    refs = sink.Refs();
    FillFreedMemory();

    ok_hex(other->QueryInterface(IID_ITfSource, (void **)&source), S_OK);
    hr = source->UnadviseSink(cookie);
    ok(FAILED(hr), "unadvising a dead sink returned 0x%lx\n", hr);
    ok(sink.Refs() == refs, "%ld references to an unadvised dead sink, expected %ld\n", sink.Refs(), refs);
    source->Release();
    other->Release();
    manager->ClearCompartment(client, TestGuid(4, 0));
}

static ULONG
CountGroup(IEnumGUID *guids, ULONG group, ULONG *mask)
{
    ULONG count = 0, fetched;
    GUID guid;

    *mask = 0;
    while (guids->Next(1, &guid, &fetched) == S_OK && fetched == 1 && count < 1000)
    {
        if (guid.Data2 != group || guid.Data3 != GUID_Base.Data3)
            continue;
        ++count;
        *mask |= 1UL << (guid.Data1 - GUID_Base.Data1);
    }
    return count;
}

static void
TestEnumerator(ITfCompartmentMgr *manager, TfClientId client)
{
    ITfCompartment *compartment;
    IEnumGUID *guids = NULL, *clone = NULL;
    ULONG count, mask;

    for (ULONG i = 0; i < 4; ++i)
    {
        ok_hex(manager->GetCompartment(TestGuid(3, i), &compartment), S_OK);
        ok_hex(SetInteger(compartment, client, i), S_OK);
        compartment->Release();
    }
    ok_hex(manager->EnumCompartments(&guids), S_OK);
    if (!guids)
        return;
    count = CountGroup(guids, 3, &mask);
    ok(count == 4 && mask == 0xf, "enumerated %lu compartments, mask 0x%lx\n", count, mask);
    ok_hex(guids->Reset(), S_OK);
    ok_hex(guids->Clone(&clone), S_OK);

    for (ULONG i = 0; i < 3; ++i)
        ok_hex(manager->ClearCompartment(client, TestGuid(3, i)), S_OK);
    ok_hex(manager->GetCompartment(TestGuid(3, 5), &compartment), S_OK);
    ok_hex(SetInteger(compartment, client, 5), S_OK);
    compartment->Release();
    FillFreedMemory();

    count = CountGroup(guids, 3, &mask);
    ok(count == 4 && mask == 0xf, "an old enumerator returned %lu compartments, mask 0x%lx\n", count, mask);
    ok_hex(guids->Reset(), S_OK);
    count = CountGroup(guids, 3, &mask);
    ok(count == 4 && mask == 0xf, "a reset enumerator returned %lu compartments, mask 0x%lx\n", count, mask);
    guids->Release();
    if (clone)
    {
        count = CountGroup(clone, 3, &mask);
        ok(count == 4 && mask == 0xf, "a cloned enumerator returned %lu compartments, mask 0x%lx\n", count, mask);
        clone->Release();
    }
    manager->ClearCompartment(client, TestGuid(3, 3));
    manager->ClearCompartment(client, TestGuid(3, 5));
}

START_TEST(sharedstate)
{
    ITfCompartmentMgr *manager = NULL;
    ITfThreadMgr *thread = NULL;
    TfClientId client;
    HRESULT hr;

    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&thread);
    if (FAILED(hr))
    {
        skip("No thread manager: 0x%lx\n", hr);
        CoUninitialize();
        return;
    }
    TestThreads();
    ok_hex(thread->Activate(&client), S_OK);
    ok_hex(thread->QueryInterface(IID_ITfCompartmentMgr, (void **)&manager), S_OK);
    if (manager)
    {
        TestClearedCompartment(manager, client);
        TestEnumerator(manager, client);
        TestDeadCookie(manager, client);
        manager->Release();
    }
    thread->Deactivate();
    thread->Release();
    CoUninitialize();
}
