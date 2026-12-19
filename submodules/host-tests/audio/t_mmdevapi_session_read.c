/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session is read while its writer is held up in the middle of an update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_session.c"
#include <hostcheck.h>

static struct shared_audio_session_registry storage;
static int locks;
static BOOL writer_dies;

/* The writer holds the mutex: the wait ends when its update does, or when it is gone */
DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD timeout)
{
    struct shared_audio_session *session = &storage.sessions[3];

    if (handle != registry_mutex || !timeout)
        abort();
    locks++;
    if (!(session->generation & 1))
        return WAIT_OBJECT_0;
    if (writer_dies)
        return WAIT_ABANDONED;
    session->master_volume = 0.25f;
    finish_record_update(session);
    return WAIT_OBJECT_0;
}

BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN function, PVOID parameter, LPVOID *context)
{
    return TRUE;
}

LPWSTR WINAPI lstrcpynW(LPWSTR to, LPCWSTR from, int size)
{
    to[0] = 0;
    return to;
}

BOOL WINAPI ReleaseMutex(HANDLE mutex)
{
    locks--;
    return TRUE;
}

int main(void)
{
    struct shared_audio_session *session = &storage.sessions[3];
    struct reactos_audio_session_id id = { 3, { 1 } }, other = { 3, { 2 } };
    static struct reactos_audio_session_snapshot snapshot;

    registry = &storage;
    registry_mutex = (HANDLE)1;
    session->occupied = TRUE;
    session->instance_guid = id.instance_guid;
    session->generation = 2;
    session->master_volume = 1.0f;

    HOST_CHECK(reactos_audio_session_read(&id, 0, &snapshot) == S_OK && snapshot.master_volume == 1.0f && !locks);
    HOST_CHECK(reactos_audio_session_read(&id, snapshot.generation, &snapshot) == S_FALSE && !locks);

    begin_record_update(session);
    HOST_CHECK(reactos_audio_session_read(&id, 2, &snapshot) == S_OK && snapshot.master_volume == 0.25f && !locks);
    HOST_CHECK(snapshot.generation == session->generation && !(snapshot.generation & 1));

    writer_dies = TRUE;
    begin_record_update(session);
    HOST_CHECK(reactos_audio_session_read(&id, 0, &snapshot) == S_OK && !locks);
    HOST_CHECK(reactos_audio_session_read(&other, 0, &snapshot) == AUDCLNT_E_DEVICE_INVALIDATED && !locks);
    return HOST_CHECK_DONE();
}
