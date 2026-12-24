/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Streams of the audio device layer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct audio_stream;

struct stream_request
{
    GUID endpoint;
    EDataFlow flow; /* of the endpoint; a loopback stream records a render endpoint */
    AUDCLNT_SHAREMODE share;
    DWORD flags;
    REFERENCE_TIME duration;
    REFERENCE_TIME period;
    const WAVEFORMATEX *format;
    UINT32 session;
    BOOL priority;
};

/* With AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED aligned_frames is the next possible size, otherwise 0 */
HRESULT stream_create(const struct stream_request *request, struct audio_stream **stream, UINT32 *aligned_frames);
void stream_destroy(struct audio_stream *stream);
HRESULT stream_start(struct audio_stream *stream);
HRESULT stream_stop(struct audio_stream *stream);
HRESULT stream_reset(struct audio_stream *stream);
HRESULT stream_set_event(struct audio_stream *stream, HANDLE event);

HRESULT stream_get_buffer_size(struct audio_stream *stream, UINT32 *frames);
HRESULT stream_get_latency(struct audio_stream *stream, REFERENCE_TIME *latency);
HRESULT stream_get_padding(struct audio_stream *stream, UINT32 *frames);
HRESULT stream_get_frequency(struct audio_stream *stream, UINT64 *frequency);
HRESULT stream_get_position(struct audio_stream *stream, UINT64 *position, UINT64 *time);

HRESULT stream_get_render_buffer(struct audio_stream *stream, UINT32 frames, BYTE **data);
HRESULT stream_release_render_buffer(struct audio_stream *stream, UINT32 frames, DWORD flags, float *peak);
HRESULT stream_get_capture_buffer(struct audio_stream *stream, BYTE **data, UINT32 *frames, DWORD *flags, UINT64 *position, UINT64 *time);
HRESULT stream_release_capture_buffer(struct audio_stream *stream, UINT32 frames);
HRESULT stream_get_next_packet(struct audio_stream *stream, UINT32 *frames);

/* session may be NULL for full volume */
void stream_set_volumes(struct audio_stream *stream, float master, const float *channels, const float *session);

HRESULT stream_get_mix_format(const GUID *endpoint, EDataFlow flow, WAVEFORMATEXTENSIBLE *format);
HRESULT stream_get_periods(const GUID *endpoint, EDataFlow flow, REFERENCE_TIME *normal, REFERENCE_TIME *minimum);
HRESULT stream_supports_format(const GUID *endpoint, EDataFlow flow, AUDCLNT_SHAREMODE share, const WAVEFORMATEX *format);
BOOL stream_takes_channels(const GUID *endpoint, EDataFlow flow, WORD channels);
