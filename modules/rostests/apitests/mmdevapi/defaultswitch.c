/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a wave mapper stream that moves to the new default render endpoint while it plays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <mmsystem.h>

#define PREFERRED_KEY L"Software\\Wine\\Drivers\\wdmaud.drv"
#define RATE 44100
#define SHORT_FRAMES 1001
#define LONG_FRAMES (2 * RATE)
#define NOTIFY_WAIT 30000
#define IFEO_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\"
#define FLG_HEAP_ENABLE_FREE_CHECK 0x20

typedef struct _WATCH
{
    IMMNotificationClient IMMNotificationClient_iface;
    HANDLE changed;
    const WCHAR *wanted;
} WATCH;

static WATCH *watch_from(IMMNotificationClient *iface)
{
    return CONTAINING_RECORD(iface, WATCH, IMMNotificationClient_iface);
}

static HRESULT WINAPI watch_QueryInterface(IMMNotificationClient *iface, REFIID iid, void **object)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMMNotificationClient))
    {
        *object = iface;
        return S_OK;
    }
    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI watch_AddRef(IMMNotificationClient *iface)
{
    return 2;
}

static ULONG WINAPI watch_Release(IMMNotificationClient *iface)
{
    return 1;
}

static HRESULT WINAPI watch_OnDeviceStateChanged(IMMNotificationClient *iface, LPCWSTR id, DWORD state)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDeviceAdded(IMMNotificationClient *iface, LPCWSTR id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDeviceRemoved(IMMNotificationClient *iface, LPCWSTR id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDefaultDeviceChanged(IMMNotificationClient *iface, EDataFlow flow, ERole role, LPCWSTR id)
{
    WATCH *watch = watch_from(iface);

    if (flow == eRender && role == eConsole && id && watch->wanted && !lstrcmpW(id, watch->wanted))
        SetEvent(watch->changed);
    return S_OK;
}

static HRESULT WINAPI watch_OnPropertyValueChanged(IMMNotificationClient *iface, LPCWSTR id, const PROPERTYKEY key)
{
    return S_OK;
}

static const IMMNotificationClientVtbl watch_vtbl =
{
    watch_QueryInterface, watch_AddRef, watch_Release, watch_OnDeviceStateChanged, watch_OnDeviceAdded,
    watch_OnDeviceRemoved, watch_OnDefaultDeviceChanged, watch_OnPropertyValueChanged
};

/* The current default render endpoint and another active one */
static BOOL two_endpoints(IMMDeviceEnumerator *enumerator, WCHAR *current, WCHAR *other)
{
    IMMDeviceCollection *collection;
    IMMDevice *device;
    UINT count = 0, i;
    WCHAR *id;
    HRESULT hr;

    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (FAILED(hr)) return FALSE;
    hr = IMMDevice_GetId(device, &id);
    IMMDevice_Release(device);
    if (FAILED(hr)) return FALSE;
    lstrcpynW(current, id, MAX_PATH);
    CoTaskMemFree(id);
    other[0] = 0;
    hr = IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr)) return FALSE;
    IMMDeviceCollection_GetCount(collection, &count);
    for (i = 0; i < count && !other[0]; i++)
    {
        if (FAILED(IMMDeviceCollection_Item(collection, i, &device))) continue;
        if (SUCCEEDED(IMMDevice_GetId(device, &id)))
        {
            if (lstrcmpW(id, current)) lstrcpynW(other, id, MAX_PATH);
            CoTaskMemFree(id);
        }
        IMMDevice_Release(device);
    }
    IMMDeviceCollection_Release(collection);
    return other[0] != 0;
}

static BOOL prefer(const WCHAR *id)
{
    HKEY key;
    LONG error = RegCreateKeyExW(HKEY_CURRENT_USER, PREFERRED_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);

    ok(error == ERROR_SUCCESS, "RegCreateKeyExW %ld\n", error);
    if (error) return FALSE;
    error = RegSetValueExW(key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)id, (lstrlenW(id) + 1) * sizeof(WCHAR));
    ok(error == ERROR_SUCCESS, "RegSetValueExW %ld\n", error);
    RegCloseKey(key);
    return error == ERROR_SUCCESS;
}

/* Makes id the default and returns once the change was delivered to every client registered before the watch */
static BOOL switch_to(WATCH *watch, const WCHAR *id)
{
    DWORD wait;

    ResetEvent(watch->changed);
    watch->wanted = id;
    if (!prefer(id)) return FALSE;
    wait = WaitForSingleObject(watch->changed, NOTIFY_WAIT);
    if (wait != WAIT_OBJECT_0)
        skip("The default render endpoint cannot be changed through the wdmaud.drv preference here\n");
    return wait == WAIT_OBJECT_0;
}

typedef struct _STREAM
{
    HANDLE done;
    DWORD thread;
    volatile LONG in_write;
    volatile LONG done_in_write;
} STREAM;

static void CALLBACK stream_callback(HWAVEOUT wave, UINT message, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR param2)
{
    STREAM *stream = (STREAM *)instance;

    if (message != WOM_DONE) return;
    if (stream->in_write && GetCurrentThreadId() == stream->thread)
        InterlockedExchange(&stream->done_in_write, 1);
    SetEvent(stream->done);
}

static BOOL open_stream(STREAM *stream, HWAVEOUT *wave)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, RATE, RATE * 4, 4, 16, 0 };
    MMRESULT mr;

    stream->done = CreateEventW(NULL, FALSE, FALSE, NULL);
    stream->thread = GetCurrentThreadId();
    stream->in_write = 0;
    stream->done_in_write = 0;
    mr = waveOutOpen(wave, WAVE_MAPPER, &format, (DWORD_PTR)stream_callback, (DWORD_PTR)stream, CALLBACK_FUNCTION);
    ok(mr == MMSYSERR_NOERROR, "waveOutOpen %u\n", mr);
    if (mr != MMSYSERR_NOERROR) CloseHandle(stream->done);
    return mr == MMSYSERR_NOERROR;
}

static void close_stream(STREAM *stream, HWAVEOUT wave, WAVEHDR *headers, ULONG count)
{
    MMRESULT mr;
    ULONG i;

    waveOutReset(wave);
    for (i = 0; i < count; i++)
        waveOutUnprepareHeader(wave, &headers[i], sizeof(headers[i]));
    mr = waveOutClose(wave);
    ok(mr == MMSYSERR_NOERROR, "waveOutClose %u\n", mr);
    CloseHandle(stream->done);
}

static void wait_done(STREAM *stream, WAVEHDR *header)
{
    while (!(header->dwFlags & WHDR_DONE))
        if (WaitForSingleObject(stream->done, NOTIFY_WAIT) != WAIT_OBJECT_0)
            break;
    ok(header->dwFlags & WHDR_DONE, "a buffer did not come back, flags %#lx\n", header->dwFlags);
}

static void queue(STREAM *stream, HWAVEOUT wave, WAVEHDR *header, short *data, ULONG frames)
{
    MMRESULT mr;

    ZeroMemory(header, sizeof(*header));
    header->lpData = (LPSTR)data;
    header->dwBufferLength = frames * 4;
    mr = waveOutPrepareHeader(wave, header, sizeof(*header));
    ok(mr == MMSYSERR_NOERROR, "waveOutPrepareHeader %u\n", mr);
    InterlockedExchange(&stream->in_write, 1);
    mr = waveOutWrite(wave, header, sizeof(*header));
    InterlockedExchange(&stream->in_write, 0);
    ok(mr == MMSYSERR_NOERROR, "waveOutWrite %u\n", mr);
}

static ULONG played_frames(HWAVEOUT wave)
{
    MMTIME time;
    MMRESULT mr;

    time.wType = TIME_SAMPLES;
    mr = waveOutGetPosition(wave, &time, sizeof(time));
    ok(mr == MMSYSERR_NOERROR && time.wType == TIME_SAMPLES, "waveOutGetPosition %u, type %u\n", mr, time.wType);
    return time.u.sample;
}

/* The buffer that plays across the switch comes back once it played, and only it */
static void test_switch(IMMDeviceEnumerator *enumerator, WATCH *watch, const WCHAR *to, short *data)
{
    WAVEHDR headers[3];
    STREAM stream;
    HWAVEOUT wave;
    ULONG played;

    if (!open_stream(&stream, &wave)) return;
    waveOutPause(wave);
    queue(&stream, wave, &headers[0], data, SHORT_FRAMES);
    queue(&stream, wave, &headers[1], data, LONG_FRAMES);
    queue(&stream, wave, &headers[2], data, LONG_FRAMES);
    waveOutRestart(wave);
    wait_done(&stream, &headers[0]);
    if (!switch_to(watch, to)) goto close;
    played = played_frames(wave);
    if (headers[1].dwFlags & WHDR_DONE)
    {
        skip("The switch took longer than a buffer\n");
        goto close;
    }
    wait_done(&stream, &headers[1]);
    ok(!(headers[2].dwFlags & WHDR_DONE), "the buffer after the one that played across the switch came back with it\n");
    played = played_frames(wave);
    ok(played >= LONG_FRAMES, "%lu frames played when the buffer that crossed the switch came back\n", played);
close:
    close_stream(&stream, wave, headers, ARRAYSIZE(headers));
}

/* A seek right after a switch starts the stream anew: a buffer written then cannot have played yet */
static void test_seek(IMMDeviceEnumerator *enumerator, WATCH *watch, const WCHAR *to, short *data)
{
    WAVEHDR headers[3];
    STREAM stream;
    HWAVEOUT wave;
    ULONG before;
    MMRESULT mr;

    if (!open_stream(&stream, &wave)) return;
    waveOutPause(wave);
    queue(&stream, wave, &headers[0], data, SHORT_FRAMES);
    queue(&stream, wave, &headers[1], data, LONG_FRAMES);
    waveOutRestart(wave);
    wait_done(&stream, &headers[0]);
    before = played_frames(wave);
    if (!switch_to(watch, to)) goto close;
    if ((headers[1].dwFlags & WHDR_DONE) || before <= SHORT_FRAMES)
    {
        skip("The stream was not inside the long buffer when the switch happened: %lu frames played\n", before);
        goto close;
    }
    mr = waveOutReset(wave);
    ok(mr == MMSYSERR_NOERROR, "waveOutReset %u\n", mr);
    ok(headers[1].dwFlags & WHDR_DONE, "the reset did not return the buffer, flags %#lx\n", headers[1].dwFlags);
    queue(&stream, wave, &headers[2], data, 1);
    ok(!stream.done_in_write, "the first buffer written after the seek came back before the stream played it\n");
    wait_done(&stream, &headers[2]);
close:
    close_stream(&stream, wave, headers, ARRAYSIZE(headers));
}

static void run_tests(void)
{
    WCHAR current[MAX_PATH], other[MAX_PATH];
    IMMDeviceEnumerator *enumerator;
    WATCH watch;
    short *data;
    HRESULT hr;
    ULONG i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance %#lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }
    if (!two_endpoints(enumerator, current, other))
    {
        skip("Needs two active render endpoints\n");
    }
    else
    {
        watch.IMMNotificationClient_iface.lpVtbl = &watch_vtbl;
        watch.changed = CreateEventW(NULL, TRUE, FALSE, NULL);
        watch.wanted = NULL;
        data = HeapAlloc(GetProcessHeap(), 0, LONG_FRAMES * 4);
        for (i = 0; i < LONG_FRAMES * 2; i++) data[i] = ((i / 200) & 1) ? 3000 : -3000;
        hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(enumerator, &watch.IMMNotificationClient_iface);
        ok(hr == S_OK, "RegisterEndpointNotificationCallback %#lx\n", hr);
        test_switch(enumerator, &watch, other, data);
        test_seek(enumerator, &watch, current, data);
        IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(enumerator, &watch.IMMNotificationClient_iface);
        HeapFree(GetProcessHeap(), 0, data);
        CloseHandle(watch.changed);
        prefer(current);
    }
    IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}

/* Freed heap blocks are filled in the child, so a stream that reads a freed format fails at once */
START_TEST(defaultswitch)
{
    WCHAR path[MAX_PATH], key[MAX_PATH + 96], command[MAX_PATH + 32];
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process = { 0 };
    DWORD flags = FLG_HEAP_ENABLE_FREE_CHECK;
    const WCHAR *name;
    char **argv;
    HKEY options;
    LONG error;

    if (winetest_get_mainargs(&argv) >= 3 && !strcmp(argv[2], "child"))
    {
        run_tests();
        return;
    }
    GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    name = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path;
    lstrcpyW(key, IFEO_KEY);
    lstrcatW(key, name);
    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &options, NULL);
    if (error != ERROR_SUCCESS)
    {
        skip("Cannot set the heap flags for %ls, error %ld\n", name, error);
        return;
    }
    RegSetValueExW(options, L"GlobalFlag", 0, REG_DWORD, (const BYTE *)&flags, sizeof(flags));
    RegCloseKey(options);
    swprintf(command, ARRAYSIZE(command), L"\"%ls\" defaultswitch child", path);
    ok(CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process),
       "CreateProcessW failed, error %lu\n", GetLastError());
    if (process.hProcess)
    {
        winetest_wait_child_process(process.hProcess);
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
    }
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, key);
}
