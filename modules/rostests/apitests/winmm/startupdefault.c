/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wave mapper selects a default device that was set while winmm enumerated the wave devices
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <ndk/umtypes.h>
#include <ndk/extypes.h>
#include <ndk/exfuncs.h>
#include <ndk/ketypes.h>

#define GUARD_TIMEOUT 60000

struct endpoint
{
    IMMDevice IMMDevice_iface;
    IPropertyStore IPropertyStore_iface;
    const WCHAR *id;
    const WCHAR *name;
};

static IMMNotificationClient *winmm_client;
static ULONG enumerators_created;
static BOOL no_default;
static const struct failure
{
    const char *name;
    EDataFlow flow;
    enum { FAIL_ENUMERATION = 1, FAIL_ITEM, FAIL_ID, FAIL_NAME, FAIL_LOCK } step;
    UINT index;
} *failure;
static const struct endpoint *opened, *initialized;
static WCHAR *live_ids[16];
static BOOL fail_lock;

static struct endpoint *impl_from_device(IMMDevice *iface)
{
    return CONTAINING_RECORD(iface, struct endpoint, IMMDevice_iface);
}

static struct endpoint *impl_from_store(IPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, struct endpoint, IPropertyStore_iface);
}

static HRESULT copy_string(const WCHAR *string, WCHAR **copy)
{
    SIZE_T size = (wcslen(string) + 1) * sizeof(WCHAR);

    *copy = CoTaskMemAlloc(size);
    if (!*copy)
        return E_OUTOFMEMORY;
    memcpy(*copy, string, size);
    return S_OK;
}

static BOOL fails_at(const struct endpoint *endpoint, int step);

static HRESULT WINAPI store_QueryInterface(IPropertyStore *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI store_AddRef(IPropertyStore *iface)
{
    return 2;
}

static ULONG WINAPI store_Release(IPropertyStore *iface)
{
    return 1;
}

static HRESULT WINAPI store_GetCount(IPropertyStore *iface, DWORD *count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI store_GetAt(IPropertyStore *iface, DWORD index, PROPERTYKEY *key)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI store_GetValue(IPropertyStore *iface, REFPROPERTYKEY key, PROPVARIANT *value)
{
    if (fails_at(impl_from_store(iface), FAIL_NAME))
        return E_FAIL;
    value->vt = VT_LPWSTR;
    return copy_string(impl_from_store(iface)->name, &value->pwszVal);
}

static HRESULT WINAPI store_SetValue(IPropertyStore *iface, REFPROPERTYKEY key, REFPROPVARIANT value)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI store_Commit(IPropertyStore *iface)
{
    return E_NOTIMPL;
}

static IPropertyStoreVtbl store_vtbl =
{
    store_QueryInterface,
    store_AddRef,
    store_Release,
    store_GetCount,
    store_GetAt,
    store_GetValue,
    store_SetValue,
    store_Commit,
};

static HRESULT WINAPI device_QueryInterface(IMMDevice *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI device_AddRef(IMMDevice *iface)
{
    return 2;
}

static ULONG WINAPI device_Release(IMMDevice *iface)
{
    return 1;
}

static HRESULT WINAPI device_Activate(IMMDevice *iface, REFIID riid, DWORD context, PROPVARIANT *params, void **ppv)
{
    *ppv = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI device_OpenPropertyStore(IMMDevice *iface, DWORD access, IPropertyStore **store)
{
    *store = &impl_from_device(iface)->IPropertyStore_iface;
    return S_OK;
}

static HRESULT WINAPI device_GetId(IMMDevice *iface, WCHAR **id)
{
    HRESULT hr;
    UINT i;

    *id = NULL;
    if (fails_at(impl_from_device(iface), FAIL_ID))
        return E_FAIL;
    initialized = impl_from_device(iface);
    hr = copy_string(initialized->id, id);
    for (i = 0; i < ARRAYSIZE(live_ids) && live_ids[i]; i++)
        ;
    if (SUCCEEDED(hr) && i < ARRAYSIZE(live_ids))
        live_ids[i] = *id;
    return hr;
}

static HRESULT WINAPI device_GetState(IMMDevice *iface, DWORD *state)
{
    *state = DEVICE_STATE_ACTIVE;
    return S_OK;
}

static IMMDeviceVtbl device_vtbl =
{
    device_QueryInterface,
    device_AddRef,
    device_Release,
    device_Activate,
    device_OpenPropertyStore,
    device_GetId,
    device_GetState,
};

/* Indexed by EDataFlow: the first endpoint is the default until the second one replaces it */
static struct endpoint endpoints[2][2] =
{
    {
        { { &device_vtbl }, { &store_vtbl }, L"{0.0.0.00000000}.{00000000-0000-0000-0000-000000000001}", L"Output 1" },
        { { &device_vtbl }, { &store_vtbl }, L"{0.0.0.00000000}.{00000000-0000-0000-0000-000000000002}", L"Output 2" },
    },
    {
        { { &device_vtbl }, { &store_vtbl }, L"{0.0.1.00000000}.{00000000-0000-0000-0000-000000000003}", L"Input 1" },
        { { &device_vtbl }, { &store_vtbl }, L"{0.0.1.00000000}.{00000000-0000-0000-0000-000000000004}", L"Input 2" },
    },
};

static BOOL fails_at(const struct endpoint *endpoint, int step)
{
    return failure && failure->step == step && endpoint == &endpoints[failure->flow][failure->index];
}

/* winmm gets no lock for the endpoint whose id it has just read, or for a device that it opens */
static BOOL WINAPI init_lock(CRITICAL_SECTION *lock, DWORD spin, DWORD flags)
{
    if (fail_lock || (initialized && fails_at(initialized, FAIL_LOCK)))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    return InitializeCriticalSectionEx(lock, spin, flags);
}

static void WINAPI free_id(void *memory)
{
    UINT i;

    for (i = 0; memory && i < ARRAYSIZE(live_ids); i++)
    {
        if (live_ids[i] == memory)
            live_ids[i] = NULL;
    }
    CoTaskMemFree(memory);
}

static BOOL hook_winmm_import(const char *name, void *function)
{
    BYTE *base = (BYTE *)GetModuleHandleW(L"winmm.dll");
    const IMAGE_NT_HEADERS *headers = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_IMPORT_DESCRIPTOR *import;
    const IMAGE_THUNK_DATA *names;
    IMAGE_THUNK_DATA *thunk;
    DWORD old;

    import = (IMAGE_IMPORT_DESCRIPTOR *)(base +
             headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; import->Name; import++)
    {
        if (!import->OriginalFirstThunk)
            continue;
        names = (IMAGE_THUNK_DATA *)(base + import->OriginalFirstThunk);
        thunk = (IMAGE_THUNK_DATA *)(base + import->FirstThunk);
        for (; names->u1.AddressOfData; names++, thunk++)
        {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) ||
                strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, name))
                continue;
            if (!VirtualProtect(thunk, sizeof(*thunk), PAGE_READWRITE, &old))
                return FALSE;
            thunk->u1.Function = (ULONG_PTR)function;
            return VirtualProtect(thunk, sizeof(*thunk), old, &old);
        }
    }
    return FALSE;
}

struct collection
{
    IMMDeviceCollection IMMDeviceCollection_iface;
    EDataFlow flow;
};

static HRESULT WINAPI collection_QueryInterface(IMMDeviceCollection *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI collection_AddRef(IMMDeviceCollection *iface)
{
    return 2;
}

static ULONG WINAPI collection_Release(IMMDeviceCollection *iface)
{
    return 1;
}

static HRESULT WINAPI collection_GetCount(IMMDeviceCollection *iface, UINT *count)
{
    *count = ARRAYSIZE(endpoints[0]);
    return S_OK;
}

static HRESULT WINAPI collection_Item(IMMDeviceCollection *iface, UINT index, IMMDevice **device)
{
    struct collection *collection = CONTAINING_RECORD(iface, struct collection, IMMDeviceCollection_iface);

    if (index >= ARRAYSIZE(endpoints[0]))
        return E_INVALIDARG;
    *device = NULL;
    if (fails_at(&endpoints[collection->flow][index], FAIL_ITEM))
        return E_FAIL;
    *device = &endpoints[collection->flow][index].IMMDevice_iface;
    return S_OK;
}

static IMMDeviceCollectionVtbl collection_vtbl =
{
    collection_QueryInterface,
    collection_AddRef,
    collection_Release,
    collection_GetCount,
    collection_Item,
};

static struct collection collections[2] = { { { &collection_vtbl }, eRender }, { { &collection_vtbl }, eCapture } };

static HRESULT WINAPI enumerator_QueryInterface(IMMDeviceEnumerator *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMMDeviceEnumerator))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI enumerator_AddRef(IMMDeviceEnumerator *iface)
{
    return 2;
}

static ULONG WINAPI enumerator_Release(IMMDeviceEnumerator *iface)
{
    return 1;
}

static HRESULT WINAPI enumerator_EnumAudioEndpoints(IMMDeviceEnumerator *iface, EDataFlow flow, DWORD mask,
                                                    IMMDeviceCollection **devices)
{
    if (flow != eRender && flow != eCapture)
        return E_INVALIDARG;
    if (fails_at(&endpoints[flow][0], FAIL_ENUMERATION))
    {
        *devices = NULL;
        return E_FAIL;
    }
    *devices = &collections[flow].IMMDeviceCollection_iface;
    return S_OK;
}

static HRESULT WINAPI enumerator_GetDefaultAudioEndpoint(IMMDeviceEnumerator *iface, EDataFlow flow, ERole role,
                                                         IMMDevice **device)
{
    if (flow != eRender && flow != eCapture)
        return E_INVALIDARG;
    *device = NULL;
    if (no_default)
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    *device = &endpoints[flow][0].IMMDevice_iface;
    /* winmm has already looked up the console default here, and has not published its devices yet */
    if (role == eCommunications && winmm_client)
        IMMNotificationClient_OnDefaultDeviceChanged(winmm_client, flow, eConsole, endpoints[flow][1].id);
    return S_OK;
}

static HRESULT WINAPI enumerator_GetDevice(IMMDeviceEnumerator *iface, const WCHAR *id, IMMDevice **device)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(endpoints) * ARRAYSIZE(endpoints[0]); i++)
    {
        const struct endpoint *endpoint = &endpoints[i / ARRAYSIZE(endpoints[0])][i % ARRAYSIZE(endpoints[0])];

        if (!wcscmp(endpoint->id, id))
            opened = endpoint;
    }
    *device = NULL;
    return E_FAIL;
}

static HRESULT WINAPI enumerator_Register(IMMDeviceEnumerator *iface, IMMNotificationClient *client)
{
    winmm_client = client;
    return S_OK;
}

static HRESULT WINAPI enumerator_Unregister(IMMDeviceEnumerator *iface, IMMNotificationClient *client)
{
    winmm_client = NULL;
    return S_OK;
}

static IMMDeviceEnumeratorVtbl enumerator_vtbl =
{
    enumerator_QueryInterface,
    enumerator_AddRef,
    enumerator_Release,
    enumerator_EnumAudioEndpoints,
    enumerator_GetDefaultAudioEndpoint,
    enumerator_GetDevice,
    enumerator_Register,
    enumerator_Unregister,
};

static IMMDeviceEnumerator enumerator = { &enumerator_vtbl };

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **ppv)
{
    enumerators_created++;
    return IMMDeviceEnumerator_QueryInterface(&enumerator, riid, ppv);
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_CreateInstance,
    factory_LockServer,
};

static IClassFactory factory = { &factory_vtbl };

static void check_default(const struct endpoint *out, const struct endpoint *in)
{
    DWORD voice, flags;
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, 48000, 48000 * 4, 4, 16, 0 };
    WAVEOUTCAPSW out_caps;
    WAVEINCAPSW in_caps;
    HWAVEOUT wave_out;
    HWAVEIN wave_in;
    MMRESULT mr;

    mr = waveOutGetDevCapsW(0, &out_caps, sizeof(out_caps));
    ok(mr == MMSYSERR_NOERROR, "waveOutGetDevCaps %u\n", mr);
    if (mr == MMSYSERR_NOERROR)
        ok(!wcscmp(out_caps.szPname, out->name), "output 0 is %ls, expected %ls\n", out_caps.szPname, out->name);
    mr = waveInGetDevCapsW(0, &in_caps, sizeof(in_caps));
    ok(mr == MMSYSERR_NOERROR, "waveInGetDevCaps %u\n", mr);
    if (mr == MMSYSERR_NOERROR)
        ok(!wcscmp(in_caps.szPname, in->name), "input 0 is %ls, expected %ls\n", in_caps.szPname, in->name);

    /* The default device for communications never changes */
    voice = 0xdeadbeef;
    mr = waveOutMessage((HWAVEOUT)(UINT_PTR)WAVE_MAPPER, DRVM_MAPPER_CONSOLEVOICECOM_GET, (DWORD_PTR)&voice, (DWORD_PTR)&flags);
    ok(mr == MMSYSERR_NOERROR && voice == (out == &endpoints[eRender][0] ? 0 : 1), "voice output %u, device %ld\n", mr, (LONG)voice);
    voice = 0xdeadbeef;
    mr = waveInMessage((HWAVEIN)(UINT_PTR)WAVE_MAPPER, DRVM_MAPPER_CONSOLEVOICECOM_GET, (DWORD_PTR)&voice, (DWORD_PTR)&flags);
    ok(mr == MMSYSERR_NOERROR && voice == (in == &endpoints[eCapture][0] ? 0 : 1), "voice input %u, device %ld\n", mr, (LONG)voice);

    opened = NULL;
    mr = waveOutOpen(&wave_out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    ok(mr == MMSYSERR_NODRIVER, "waveOutOpen %u\n", mr);
    ok(opened == out, "WAVE_MAPPER selected %ls, expected %ls\n", opened ? opened->name : L"no output", out->name);
    opened = NULL;
    mr = waveInOpen(&wave_in, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    ok(mr == MMSYSERR_NODRIVER, "waveInOpen %u\n", mr);
    ok(opened == in, "WAVE_MAPPER selected %ls, expected %ls\n", opened ? opened->name : L"no input", in->name);
}

/* winmm could not enumerate all endpoints, so it publishes none and starts over the next time it is used */
static void check_failed_start(void)
{
    WCHAR id[128];
    MMRESULT mr;
    UINT i;

    memset(live_ids, 0, sizeof(live_ids));

    ok(waveOutGetNumDevs() == 0, "%s: waveOutGetNumDevs returned devices\n", failure->name);
    ok(waveInGetNumDevs() == 0, "%s: waveInGetNumDevs returned devices\n", failure->name);
    ok(winmm_client == NULL, "%s: winmm left its notification client registered\n", failure->name);
    mr = waveOutMessage((HWAVEOUT)0, DRV_QUERYFUNCTIONINSTANCEID, (DWORD_PTR)id, sizeof(id));
    ok(mr == MMSYSERR_INVALHANDLE, "%s: output 0: %u\n", failure->name, mr);
    mr = waveInMessage((HWAVEIN)0, DRV_QUERYFUNCTIONINSTANCEID, (DWORD_PTR)id, sizeof(id));
    ok(mr == MMSYSERR_INVALHANDLE, "%s: input 0: %u\n", failure->name, mr);
    for (i = 0; i < ARRAYSIZE(live_ids); i++)
        ok(!live_ids[i], "%s: winmm kept the id %ls\n", failure->name, live_ids[i]);
}

/* The open fails before winmm reaches the endpoint, and the next one works */
static void check_failed_open(void)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, 48000, 48000 * 4, 4, 16, 0 };
    HWAVEOUT wave_out;
    HWAVEIN wave_in;
    MMRESULT mr;

    opened = NULL;
    fail_lock = TRUE;
    mr = waveOutOpen(&wave_out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    ok(mr == MMSYSERR_ALLOCATED, "waveOutOpen without a lock: %u\n", mr);
    if (mr == MMSYSERR_NOERROR)
        waveOutClose(wave_out);
    mr = waveInOpen(&wave_in, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    ok(mr == MMSYSERR_ALLOCATED, "waveInOpen without a lock: %u\n", mr);
    if (mr == MMSYSERR_NOERROR)
        waveInClose(wave_in);
    fail_lock = FALSE;
    ok(opened == NULL, "winmm opened %ls without a lock\n", opened ? opened->name : L"nothing");
}

static const struct failure failures[] =
{
    { "no inputs", eCapture, FAIL_ENUMERATION },
    { "no second output", eRender, FAIL_ITEM, 1 },
    { "no default output", eRender, FAIL_ITEM, 0 },
    { "second output without an id", eRender, FAIL_ID, 1 },
    { "second output without a name", eRender, FAIL_NAME, 1 },
    { "second output without a lock", eRender, FAIL_LOCK, 1 },
    { "no second input", eCapture, FAIL_ITEM, 1 },
    { "no default input", eCapture, FAIL_ITEM, 0 },
    { "second input without an id", eCapture, FAIL_ID, 1 },
    { "second input without a name", eCapture, FAIL_NAME, 1 },
    { "second input without a lock", eCapture, FAIL_LOCK, 1 },
};

/* Without a default device the endpoints keep the order in which they were enumerated */
static void check_no_default(void)
{
    WAVEOUTCAPSW out_caps;
    WAVEINCAPSW in_caps;
    MMRESULT mr;
    UINT i;

    no_default = TRUE;
    ok(waveOutGetNumDevs() == ARRAYSIZE(endpoints[eRender]), "waveOutGetNumDevs %u\n", waveOutGetNumDevs());
    if (!enumerators_created)
    {
        skip("winmm does not create its device enumerator through COM in this process\n");
        return;
    }
    ok(waveInGetNumDevs() == ARRAYSIZE(endpoints[eCapture]), "waveInGetNumDevs %u\n", waveInGetNumDevs());
    for (i = 0; i < ARRAYSIZE(endpoints[eRender]); i++)
    {
        mr = waveOutGetDevCapsW(i, &out_caps, sizeof(out_caps));
        ok(mr == MMSYSERR_NOERROR && !wcscmp(out_caps.szPname, endpoints[eRender][i].name), "output %u: %u\n", i, mr);
        mr = waveInGetDevCapsW(i, &in_caps, sizeof(in_caps));
        ok(mr == MMSYSERR_NOERROR && !wcscmp(in_caps.szPname, endpoints[eCapture][i].name), "input %u: %u\n", i, mr);
    }
}

static void run_no_default(const char *path)
{
    char command[MAX_PATH + 64];
    STARTUPINFOA startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    BOOL ret;

    sprintf(command, "\"%s\" startupdefault nodefault", path);
    ret = CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process);
    ok(ret, "CreateProcess failed, error %lu\n", GetLastError());
    if (!ret)
        return;
    winetest_wait_child_process(process.hProcess);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

static WCHAR *faulting_id;
static HANDLE update_paused, update_continue, reader_ready, reader_start;
static LONG reader_reads;

struct voicecom_read
{
    BOOL is_out;
    MMRESULT mr;
    DWORD device;
};

static MMRESULT read_voicecom(BOOL is_out, DWORD *device)
{
    DWORD flags;

    if (is_out)
        return waveOutMessage((HWAVEOUT)(UINT_PTR)WAVE_MAPPER, DRVM_MAPPER_CONSOLEVOICECOM_GET, (DWORD_PTR)device,
                              (DWORD_PTR)&flags);
    return waveInMessage((HWAVEIN)(UINT_PTR)WAVE_MAPPER, DRVM_MAPPER_CONSOLEVOICECOM_GET, (DWORD_PTR)device,
                         (DWORD_PTR)&flags);
}

static DWORD WINAPI voicecom_reader(void *param)
{
    struct voicecom_read *read = param;

    read->mr = read_voicecom(read->is_out, &read->device);
    SetEvent(reader_ready);
    WaitForSingleObject(reader_start, INFINITE);
    InterlockedExchange(&reader_reads, TRUE);
    read->mr = read_voicecom(read->is_out, &read->device);
    return 0;
}

static DWORD WINAPI default_changer(void *param)
{
    EDataFlow flow = (EDataFlow)(ULONG_PTR)param;

    IMMNotificationClient_OnDefaultDeviceChanged(winmm_client, flow, eConsole, faulting_id);
    return 0;
}

/* Stops winmm where it first reads the new default's id, which is inside its update of the device map */
static LONG WINAPI pause_update(EXCEPTION_POINTERS *info)
{
    DWORD old;

    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION ||
        info->ExceptionRecord->ExceptionInformation[1] != (ULONG_PTR)faulting_id)
        return EXCEPTION_CONTINUE_SEARCH;
    SetEvent(update_paused);
    WaitForSingleObject(update_continue, INFINITE);
    if (!VirtualProtect(faulting_id, 1, PAGE_READWRITE, &old))
    {
        ok(FALSE, "VirtualProtect failed, error %lu\n", GetLastError());
        return EXCEPTION_CONTINUE_SEARCH;
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}

static NTSTATUS query_lock_wait(void *buffer, ULONG size, DWORD id, BOOL *waits)
{
    SYSTEM_PROCESS_INFORMATION *process = buffer;
    NTSTATUS status;
    ULONG i;

    *waits = FALSE;
    status = NtQuerySystemInformation(SystemProcessInformation, buffer, size, NULL);
    if (!NT_SUCCESS(status))
        return status;
    while ((ULONG_PTR)process->UniqueProcessId != GetCurrentProcessId())
    {
        if (!process->NextEntryOffset)
            return STATUS_NOT_FOUND;
        process = (SYSTEM_PROCESS_INFORMATION *)((BYTE *)process + process->NextEntryOffset);
    }
    for (i = 0; i < process->NumberOfThreads; i++)
    {
        const SYSTEM_THREAD_INFORMATION *thread = (SYSTEM_THREAD_INFORMATION *)(process + 1) + i;

        if ((ULONG_PTR)thread->ClientId.UniqueThread == id)
        {
            *waits = thread->ThreadState == Waiting && (thread->WaitReason == UserRequest || thread->WaitReason == WrKeyedEvent ||
                                                        thread->WaitReason == WrAlertByThreadId);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NOT_FOUND;
}

/* The index of the communications device belongs to the map: nobody reads it in the middle of an update.
   Returns FALSE when a thread still runs, which then keeps using the events and the memory of this check */
static BOOL check_read_during_update(EDataFlow flow, const struct endpoint *new_default, DWORD expected)
{
    static struct voicecom_read read;
    HANDLE reader = NULL, changer = NULL, waits[2];
    ULONG size = 4 * 1024 * 1024;
    BOOL returned = FALSE, waiting = FALSE, ready, paused = FALSE, ended = TRUE;
    NTSTATUS status = STATUS_SUCCESS;
    void *buffer, *handler;
    DWORD reader_id, old;
    ULONGLONG deadline;

    memset(&read, 0, sizeof(read));
    read.is_out = flow == eRender;
    reader_reads = FALSE;
    update_paused = CreateEventW(NULL, TRUE, FALSE, NULL);
    update_continue = CreateEventW(NULL, TRUE, FALSE, NULL);
    reader_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    reader_start = CreateEventW(NULL, TRUE, FALSE, NULL);
    buffer = VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    faulting_id = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    handler = AddVectoredExceptionHandler(TRUE, pause_update);
    ok(update_paused && update_continue && reader_ready && reader_start && buffer && faulting_id && handler,
       "flow %u: setup failed, error %lu\n", flow, GetLastError());
    if (!update_paused || !update_continue || !reader_ready || !reader_start || !buffer || !faulting_id || !handler)
        goto done;
    wcscpy(faulting_id, new_default->id);
    if (!VirtualProtect(faulting_id, 1, PAGE_NOACCESS, &old))
    {
        ok(FALSE, "flow %u: VirtualProtect failed, error %lu\n", flow, GetLastError());
        goto done;
    }

    reader = CreateThread(NULL, 0, voicecom_reader, &read, 0, &reader_id);
    ok(reader != NULL, "flow %u: CreateThread failed, error %lu\n", flow, GetLastError());
    if (!reader)
        goto done;
    ready = WaitForSingleObject(reader_ready, GUARD_TIMEOUT) == WAIT_OBJECT_0;
    ok(ready, "flow %u: the reader did not get the communications device\n", flow);
    if (ready)
    {
        changer = CreateThread(NULL, 0, default_changer, (void *)(ULONG_PTR)flow, 0, NULL);
        ok(changer != NULL, "flow %u: CreateThread failed, error %lu\n", flow, GetLastError());
    }
    if (changer)
    {
        waits[0] = update_paused;
        waits[1] = changer;
        paused = WaitForMultipleObjects(2, waits, FALSE, GUARD_TIMEOUT) == WAIT_OBJECT_0;
        ok(paused, "flow %u: the update did not stop\n", flow);
    }
    SetEvent(reader_start);
    if (paused)
    {
        deadline = GetTickCount64() + GUARD_TIMEOUT;
        while (NT_SUCCESS(status) && !waiting && !returned && GetTickCount64() < deadline)
        {
            if (InterlockedCompareExchange(&reader_reads, 0, 0))
                status = query_lock_wait(buffer, size, reader_id, &waiting);
            returned = WaitForSingleObject(reader, 0) != WAIT_TIMEOUT;
            SwitchToThread();
        }
        ok(returned || waiting, "flow %u: the state of the reader is unknown, status %#lx\n", flow, status);
        ok(!returned, "flow %u: the communications device was read during an update of the device map\n", flow);
    }
    SetEvent(update_continue);
    if (changer && WaitForSingleObject(changer, GUARD_TIMEOUT) != WAIT_OBJECT_0)
        ended = FALSE;
    if (WaitForSingleObject(reader, GUARD_TIMEOUT) != WAIT_OBJECT_0)
        ended = FALSE;
    ok(ended, "flow %u: a thread did not end\n", flow);
    if (!ended)
        return FALSE;
    ok(read.mr == MMSYSERR_NOERROR && read.device == expected, "flow %u: result %u, device %ld, expected %lu\n", flow,
       read.mr, (LONG)read.device, expected);

done:
    if (handler)
        RemoveVectoredExceptionHandler(handler);
    if (changer)
        CloseHandle(changer);
    if (reader)
        CloseHandle(reader);
    if (faulting_id)
        VirtualFree(faulting_id, 0, MEM_RELEASE);
    if (buffer)
        VirtualFree(buffer, 0, MEM_RELEASE);
    if (reader_start)
        CloseHandle(reader_start);
    if (reader_ready)
        CloseHandle(reader_ready);
    if (update_continue)
        CloseHandle(update_continue);
    if (update_paused)
        CloseHandle(update_paused);
    return TRUE;
}

START_TEST(startupdefault)
{
    DWORD cookie;
    HRESULT hr;
    UINT count, i;
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    BOOL hooked = FALSE;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoRegisterClassObject(&CLSID_MMDeviceEnumerator, (IUnknown *)&factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE,
                               &cookie);
    ok(hr == S_OK, "CoRegisterClassObject %08lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    if (argc >= 3 && !strcmp(argv[2], "nodefault"))
    {
        check_no_default();
        CoRevokeClassObject(cookie);
        CoUninitialize();
        return;
    }

    failure = &failures[0];
    count = waveOutGetNumDevs();
    if (enumerators_created)
    {
        ok(count == 0, "waveOutGetNumDevs %u after a failed start\n", count);
        hooked = hook_winmm_import("InitializeCriticalSectionEx", init_lock) && hook_winmm_import("CoTaskMemFree", free_id);
        ok(hooked, "winmm's imports could not be replaced, error %lu\n", GetLastError());
        for (i = 0; i < ARRAYSIZE(failures); i++)
        {
            failure = &failures[i];
            if (hooked)
                check_failed_start();
        }
        failure = NULL;
        run_no_default(argv[0]);
        enumerators_created = 0;
        count = waveOutGetNumDevs();
        ok(enumerators_created == 1, "winmm created %lu device enumerators for the retry\n", enumerators_created);
    }
    if (!enumerators_created)
    {
        skip("winmm does not create its device enumerator through COM in this process\n");
    }
    else
    {
        ok(count == 2, "waveOutGetNumDevs %u\n", count);
        ok(waveInGetNumDevs() == 2, "waveInGetNumDevs %u\n", waveInGetNumDevs());
        ok(winmm_client != NULL, "winmm registered no notification client\n");
        if (count == 2 && winmm_client)
        {
            if (hooked)
                check_failed_open();
            check_default(&endpoints[eRender][1], &endpoints[eCapture][1]);
            IMMNotificationClient_OnDefaultDeviceChanged(winmm_client, eRender, eConsole, endpoints[eRender][0].id);
            IMMNotificationClient_OnDefaultDeviceChanged(winmm_client, eCapture, eConsole, endpoints[eCapture][0].id);
            check_default(&endpoints[eRender][0], &endpoints[eCapture][0]);
            if (check_read_during_update(eRender, &endpoints[eRender][1], 1) &&
                check_read_during_update(eCapture, &endpoints[eCapture][1], 1))
            {
                check_default(&endpoints[eRender][1], &endpoints[eCapture][1]);
            }
        }
    }

    CoRevokeClassObject(cookie);
    CoUninitialize();
}
