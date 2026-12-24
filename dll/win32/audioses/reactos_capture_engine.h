/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Cross-process shared-mode capture engine contract
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

struct reactos_shared_capture_client;
struct reactos_shared_capture_sink;

struct reactos_shared_capture_read_result
{
    UINT64 lost_frames;
    BOOL discontinuity;
    BOOL invalidated;
    BOOL device_action;
};

struct reactos_capture_transport_ops
{
    HRESULT (*create)(DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format,
                      struct reactos_shared_capture_sink *sink, void **transport);
    void (*destroy)(void *transport);
    HRESULT (*start)(void *transport);
};

HRESULT
reactos_shared_capture_create(
    DWORD endpoint_index,
    BOOL loopback,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_capture_transport_ops *transport_ops,
    struct reactos_shared_capture_client **client);
void
reactos_shared_capture_release(struct reactos_shared_capture_client *client);
HANDLE
reactos_shared_capture_get_event(const struct reactos_shared_capture_client *client);
/* S_OK and the format of the running shared engine of endpoint_index, S_FALSE when none runs */
HRESULT
reactos_shared_capture_live_format(DWORD endpoint_index, WAVEFORMATEXTENSIBLE *format);
HRESULT
reactos_shared_capture_start(struct reactos_shared_capture_client *client);
void
reactos_shared_capture_stop(struct reactos_shared_capture_client *client);
UINT32
reactos_shared_capture_read(
    struct reactos_shared_capture_client *client,
    BYTE *data,
    UINT32 frames,
    struct reactos_shared_capture_read_result *result);
void
reactos_shared_capture_service_device(struct reactos_shared_capture_client *client);
BOOL
reactos_shared_capture_invalidated(const struct reactos_shared_capture_client *client);
void
reactos_shared_capture_write(struct reactos_shared_capture_sink *sink, const BYTE *data, UINT32 frames);
HRESULT
reactos_shared_capture_open_exclusive(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_capture_transport_ops *transport_ops,
    BOOL priority,
    struct reactos_shared_capture_sink **endpoint);
BOOL
reactos_shared_capture_has_loopback_clients(DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format);
void
reactos_shared_capture_close_exclusive(struct reactos_shared_capture_sink *endpoint);
void
reactos_shared_capture_invalidate_clients(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_capture_transport_ops *transport_ops);
SECURITY_ATTRIBUTES *
reactos_shared_object_security(void);
float
reactos_audio_session_duck_level(UINT32 slot);
/* The directory the shared audio objects are named in: Local\ of the caller, or the session an engine host serves */
const WCHAR *
reactos_audio_namespace(void);
void
reactos_audio_set_session(DWORD session_id);

HRESULT
reactos_shared_capture_open_loopback_sink(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    struct reactos_shared_capture_sink **sink);
void
reactos_shared_capture_close_sink(struct reactos_shared_capture_sink *sink);
