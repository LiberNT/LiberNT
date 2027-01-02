/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Cross-process shared-mode render engine contract
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#pragma once

struct reactos_shared_render_client;
struct reactos_shared_render_exclusive;

struct reactos_render_transport_ops
{
    HRESULT (*create)(DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format, HANDLE completion_event, void **transport);
    void (*destroy)(void *transport);
    HRESULT (*start)(void *transport);
    HRESULT (*stop)(void *transport);
    UINT32 (*writable_frames)(void *transport);
    UINT32 (*period_frames)(void *transport);
    /* Periods of silence the device gets before the first data, so that its queue does not run dry between two periods */
    UINT32 (*lead_periods)(void *transport);
    BOOL (*completed_frames)(void *transport, UINT64 *frames, UINT64 *qpc_time);
    BOOL (*queue_frames)(void *transport, const BYTE *data, UINT32 frames);
    /* Gets the gains the device does not apply itself. Returns TRUE if the device has a volume control. */
    BOOL (*software_gains)(void *transport, float *gains, WORD channels);
    /* Optional: has the audio service play the endpoint for a program that may not open the device itself */
    HRESULT (*request_host)(DWORD endpoint_index, const WAVEFORMATEXTENSIBLE *format);
    /* Optional: TRUE if the device plays its buffer in a circle, silence where nothing was written. Gets the number of
     * the next period that data can go into. */
    BOOL (*open_period)(void *transport, UINT64 *number);
    /* Writes the first frames of that period, in place of those it has. FALSE if the device may have got to it. */
    BOOL (*write_period)(void *transport, UINT64 number, const BYTE *data, UINT32 frames);
};

/* The float format the clients of a shared endpoint write and its loopback clients read */
void
reactos_render_engine_format(const WAVEFORMATEXTENSIBLE *device_format, WAVEFORMATEXTENSIBLE *format);
HRESULT
reactos_shared_render_create(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    UINT32 requested_buffer_frames,
    const struct reactos_render_transport_ops *transport_ops,
    struct reactos_shared_render_client **client,
    UINT32 *buffer_frames);
void
reactos_shared_render_release(struct reactos_shared_render_client *client);
/* S_OK and the format of the running shared engine of endpoint_index, S_FALSE when none runs */
HRESULT
reactos_shared_render_live_format(DWORD endpoint_index, WAVEFORMATEXTENSIBLE *format);
HRESULT
reactos_shared_render_start(struct reactos_shared_render_client *client);
HRESULT
reactos_shared_render_stop(struct reactos_shared_render_client *client);
HRESULT
reactos_shared_render_reset(struct reactos_shared_render_client *client);
HRESULT
reactos_shared_render_write(struct reactos_shared_render_client *client, const BYTE *data, UINT32 frames);
HRESULT
reactos_shared_render_get_padding(struct reactos_shared_render_client *client, UINT32 *padding);
HRESULT
reactos_shared_render_get_position(struct reactos_shared_render_client *client, UINT64 *position, UINT64 *qpc_time);

HANDLE
reactos_shared_render_get_event(struct reactos_shared_render_client *client);

HRESULT
reactos_shared_render_open_exclusive(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_render_transport_ops *transport_ops,
    struct reactos_shared_render_exclusive **exclusive);
void
reactos_shared_render_close_exclusive(struct reactos_shared_render_exclusive *exclusive);
/* Plays endpoint_index for the clients of another process until none is left; sets ready_event once it owns the device */
HRESULT
reactos_shared_render_host(
    DWORD endpoint_index,
    const WAVEFORMATEXTENSIBLE *format,
    const struct reactos_render_transport_ops *transport_ops,
    HANDLE ready_event);
