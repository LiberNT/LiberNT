/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Session records whose texts do not end and that change while they are read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
static void *allocate(size_t size);
#define malloc allocate
#include "dll/win32/audioses/reactos_session.c"
#undef malloc
#include <hostcheck.h>

#define NAME_SIZE (2 * MAX_PATH + 48)

static struct shared_audio_session_registry *storage;
static WCHAR stored_name[4096];
static BOOL fill_on_open, add_on_match;
static int writes;

/* another process adds records between the count and the copy */
static void *allocate(size_t size)
{
    UINT32 slot;

    for (slot = 0; add_on_match && slot < SESSION_REGISTRY_CAPACITY; slot++)
        storage->sessions[slot] = storage->sessions[SESSION_REGISTRY_CAPACITY - 1];
    return malloc(size);
}

static size_t length(const WCHAR *text)
{
    size_t count = 0;

    while (text[count])
        count++;
    return count;
}

static void fill_texts(struct shared_audio_session *session)
{
    size_t i;

    for (i = 0; i < ARRAYSIZE(session->endpoint_id); i++)
        session->endpoint_id[i] = 'e';
    for (i = 0; i < ARRAYSIZE(session->process_path); i++)
        session->process_path[i] = 'p';
    for (i = 0; i < ARRAYSIZE(session->display_name); i++)
        session->display_name[i] = 'd';
    for (i = 0; i < ARRAYSIZE(session->icon_path); i++)
        session->icon_path[i] = 'i';
}

DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE mutex) { return TRUE; }
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN function, PVOID parameter, LPVOID *context) { return TRUE; }
DWORD WINAPI GetCurrentProcessId(void) { return 1; }

LPWSTR WINAPI lstrcpynW(LPWSTR to, LPCWSTR from, int size)
{
    int i;

    for (i = 0; i < size - 1 && from[i]; i++)
        to[i] = from[i];
    to[i] = 0;
    return to;
}

LPWSTR WINAPI lstrcpyW(LPWSTR to, LPCWSTR from)
{
    size_t i = 0;

    do
        to[i] = from[i];
    while (from[i++]);
    return to;
}

LPWSTR WINAPI lstrcatW(LPWSTR to, LPCWSTR from)
{
    lstrcpyW(to + length(to), from);
    return to;
}

int WINAPI lstrcmpW(LPCWSTR left, LPCWSTR right)
{
    return length(left) != length(right) || memcmp(left, right, length(left) * sizeof(WCHAR));
}

int __cdecl swprintf(WCHAR *buffer, size_t size, const WCHAR *format, ...)
{
    size_t count = 0;
    va_list args;

    va_start(args, format);
    for (; *format; format++)
    {
        const WCHAR *text = NULL;

        if (*format == '%')
        {
            text = va_arg(args, const WCHAR *);
            format++;
            for (; *text && count < size - 1; text++)
                buffer[count++] = *text;
        }
        else if (count < size - 1)
            buffer[count++] = *format;
    }
    va_end(args);
    buffer[count] = 0;
    return count;
}

int WINAPI StringFromGUID2(REFGUID guid, LPOLESTR text, int size)
{
    int i;

    for (i = 0; i < 38; i++)
        text[i] = 'g';
    text[38] = 0;
    return 39;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY key, LPCWSTR name, DWORD options, REGSAM access, PHKEY result)
{
    if (fill_on_open)
        fill_texts(&storage->sessions[3]);
    *result = (HKEY)1;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCreateKeyExW(HKEY key, LPCWSTR name, DWORD reserved, LPWSTR class, DWORD options, REGSAM access,
                               const LPSECURITY_ATTRIBUTES attributes, PHKEY result, LPDWORD disposition)
{
    *result = (HKEY)1;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY key) { return ERROR_SUCCESS; }

LSTATUS WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    static const struct persisted_session_volume value = { 0.5f, TRUE };

    lstrcpynW(stored_name, name, ARRAYSIZE(stored_name));
    *type = REG_BINARY;
    memcpy(data, &value, sizeof(value));
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegSetValueExW(HKEY key, LPCWSTR name, DWORD reserved, DWORD type, const BYTE *data, DWORD size)
{
    lstrcpynW(stored_name, name, ARRAYSIZE(stored_name));
    writes++;
    return ERROR_SUCCESS;
}

static HRESULT WINAPI device_get_id(IMMDevice *device, LPWSTR *id)
{
    if (!(*id = malloc(2 * sizeof(WCHAR))))
        abort();
    (*id)[0] = 'x';
    (*id)[1] = 0;
    return S_OK;
}

void WINAPI CoTaskMemFree(LPVOID block) { free(block); }

int main(void)
{
    static IMMDeviceVtbl methods = { .GetId = device_get_id };
    IMMDevice device = { &methods };
    struct reactos_audio_session_id id = { 3, { 1 } }, *ids;
    static struct reactos_audio_session_snapshot snapshot;
    struct shared_audio_session *session;
    int count;

    storage = calloc(1, sizeof(*storage));
    registry = storage;
    registry_mutex = (HANDLE)1;
    session = &storage->sessions[3];
    session->occupied = TRUE;
    session->process_id = 1;
    session->instance_guid = id.instance_guid;
    session->generation = 2;
    session->channel_count = 1000;
    fill_texts(session);

    HOST_CHECK(reactos_audio_session_set_master(&id, 0.5f) == S_OK && writes == 1);
    HOST_CHECK(length(stored_name) == 2 * (MAX_PATH - 1) + 38 + 2);
    HOST_CHECK(reactos_audio_session_set_mute(&id, TRUE) == S_OK && writes == 2);
    HOST_CHECK(length(stored_name) < NAME_SIZE);

    HOST_CHECK(reactos_audio_session_read(&id, 0, &snapshot) == S_OK);
    HOST_CHECK(snapshot.channel_count == REACTOS_AUDIO_SESSION_MAX_CHANNELS);
    HOST_CHECK(length(snapshot.process_path) == MAX_PATH - 1 && length(snapshot.icon_path) == MAX_PATH - 1);

    session->endpoint_id[1] = session->process_path[1] = session->display_name[1] = session->icon_path[1] = 0;
    session->master_volume = 1.0f;
    load_persisted_volume(session);
    HOST_CHECK(length(stored_name) == 42 && session->master_volume == 0.5f && session->mute == TRUE);
    fill_on_open = TRUE;
    load_persisted_volume(session);
    HOST_CHECK(length(stored_name) == 42);

    ZeroMemory(storage->sessions, sizeof(storage->sessions));
    session = &storage->sessions[SESSION_REGISTRY_CAPACITY - 1];
    session->occupied = TRUE;
    session->process_id = 1;
    session->endpoint_id[0] = 'x';
    HOST_CHECK(reactos_audio_session_enumerate(&device, &ids, &count) == S_OK && count == 1 &&
               ids[0].slot == SESSION_REGISTRY_CAPACITY - 1);
    free(ids);
    add_on_match = TRUE;
    HOST_CHECK(reactos_audio_session_enumerate(&device, &ids, &count) == S_OK && count == 1);
    free(ids);
    free(storage);
    return HOST_CHECK_DONE();
}
