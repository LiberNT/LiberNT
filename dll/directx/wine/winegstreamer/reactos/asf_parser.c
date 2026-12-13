/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     In-process parser backend for the Windows Media reader over ASF files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "gst_private.h"
#include "asf.h"
#include "asf_decoder.h"
#include "ks.h"
#include "ksmedia.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

struct asf_buffer
{
    struct list entry;
    UINT64 pts, duration;
    BOOL has_duration;
    BOOL delta;
    BOOL discontinuity;
    DWORD size;
    BYTE data[];
};

struct asf_media_object
{
    BOOL active;
    DWORD number;
    DWORD size;
    DWORD received;
    DWORD presentation_time;
    BOOL key_frame;
    BOOL has_duration;
    DWORD duration_ms;
    BYTE *data;
};

struct asf_parser_stream
{
    struct asf_parser *parser;
    unsigned int index;
    const struct asf_stream_props *props;
    struct wg_format codec_format;
    struct wg_format decoded_format;
    struct wg_format enabled_format;
    struct asf_decoder *decoder;
    DWORD audio_bytes_per_sec;
    BOOL enabled;
    BOOL eos;
    BOOL discontinuity;
    struct list queue;
    struct asf_media_object object;
};

struct asf_parser
{
    CRITICAL_SECTION cs;

    CRITICAL_SECTION read_cs;
    CONDITION_VARIABLE read_cond;
    CONDITION_VARIABLE read_done_cond;
    BOOL shutdown;
    BOOL read_pending;
    BOOL read_issued;
    BOOL read_done;
    UINT64 read_offset;
    UINT32 read_size;
    UINT32 read_got;
    void *read_data;
    wg_parser_read_callback read_callback;
    void *read_callback_context;

    BOOL output_compressed;
    BOOL connected;
    struct asf_file file;
    struct asf_parser_stream *streams;
    unsigned int stream_count;

    BYTE *packet;
    UINT64 next_packet;
    BOOL data_eos;
    UINT64 start_time;
    UINT64 stop_time;
    BOOL has_stop_time;
};

static struct asf_parser *get_parser(wg_parser_t parser)
{
    return (struct asf_parser *)(ULONG_PTR)parser;
}

static struct asf_parser_stream *get_stream(wg_parser_stream_t stream)
{
    return (struct asf_parser_stream *)(ULONG_PTR)stream;
}

static HRESULT request_read(void *context, UINT64 offset, void *data, UINT32 size)
{
    struct asf_parser *parser = context;
    HRESULT hr;

    if (!size)
        return S_OK;

    if (parser->read_callback)
    {
        UINT32 got = 0;

        if (FAILED(hr = parser->read_callback(parser->read_callback_context, offset, size, data, &got)))
            return hr;
        return got == size ? S_OK : E_FAIL;
    }

    EnterCriticalSection(&parser->read_cs);
    while (parser->read_pending && !parser->shutdown)
        SleepConditionVariableCS(&parser->read_done_cond, &parser->read_cs, INFINITE);
    if (parser->shutdown)
    {
        LeaveCriticalSection(&parser->read_cs);
        return VFW_E_WRONG_STATE;
    }

    parser->read_pending = TRUE;
    parser->read_issued = FALSE;
    parser->read_done = FALSE;
    parser->read_offset = offset;
    parser->read_size = size;
    parser->read_got = 0;
    parser->read_data = data;
    WakeAllConditionVariable(&parser->read_cond);

    while (!parser->read_done && !parser->shutdown)
        SleepConditionVariableCS(&parser->read_done_cond, &parser->read_cs, INFINITE);

    if (!parser->read_done)
        hr = VFW_E_WRONG_STATE;
    else if (parser->read_got != size)
        hr = E_FAIL;
    else
        hr = S_OK;

    parser->read_pending = FALSE;
    parser->read_issued = FALSE;
    parser->read_done = FALSE;
    parser->read_data = NULL;
    WakeAllConditionVariable(&parser->read_done_cond);
    LeaveCriticalSection(&parser->read_cs);
    return hr;
}

void wg_parser_set_read_callback(wg_parser_t handle, wg_parser_read_callback callback, void *context)
{
    struct asf_parser *parser = get_parser(handle);

    assert(!parser->connected);
    parser->read_callback = callback;
    parser->read_callback_context = context;
}

bool wg_parser_get_next_read_offset(wg_parser_t handle, uint64_t *offset, uint32_t *size)
{
    struct asf_parser *parser = get_parser(handle);

    EnterCriticalSection(&parser->read_cs);
    while (!parser->shutdown && !(parser->read_pending && !parser->read_issued))
        SleepConditionVariableCS(&parser->read_cond, &parser->read_cs, INFINITE);
    if (parser->shutdown)
    {
        LeaveCriticalSection(&parser->read_cs);
        return false;
    }
    assert(parser->read_pending);
    assert(!parser->read_done);
    parser->read_issued = TRUE;
    *offset = parser->read_offset;
    *size = parser->read_size;
    LeaveCriticalSection(&parser->read_cs);
    return true;
}

void wg_parser_push_data(wg_parser_t handle, const void *data, uint32_t size)
{
    struct asf_parser *parser = get_parser(handle);

    EnterCriticalSection(&parser->read_cs);
    if (parser->read_pending && parser->read_issued && !parser->read_done)
    {
        if (data && size)
        {
            size = min(size, parser->read_size);
            memcpy(parser->read_data, data, size);
            parser->read_got = size;
        }
        parser->read_done = TRUE;
        WakeAllConditionVariable(&parser->read_done_cond);
    }
    LeaveCriticalSection(&parser->read_cs);
}

static DWORD read_dword(const BYTE *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((DWORD)p[3] << 24);
}

static WORD read_word(const BYTE *p)
{
    return p[0] | (p[1] << 8);
}

static UINT32 get_channel_mask(UINT32 channels)
{
    if (channels == 1)
        return KSAUDIO_SPEAKER_MONO;
    if (channels == 2)
        return KSAUDIO_SPEAKER_STEREO;
    /* TODO: default speaker layouts for more than two channels */
    return 0;
}

static void init_video_formats(struct asf_parser_stream *stream)
{
    const struct asf_stream_props *props = stream->props;
    struct wg_format *codec = &stream->codec_format;
    struct wg_format *decoded = &stream->decoded_format;
    const BYTE *bih;
    DWORD bih_size, compression, extra;
    LONG width, height;
    WORD bit_count;

    if (props->type_data_size < 11 + 40)
        return;
    bih_size = read_word(props->type_data + 9);
    if (bih_size < 40 || bih_size > props->type_data_size - 11)
        return;
    bih = props->type_data + 11;
    width = (LONG)read_dword(bih + 4);
    height = (LONG)read_dword(bih + 8);
    bit_count = read_word(bih + 14);
    compression = read_dword(bih + 16);
    extra = bih_size - 40;

    codec->u.video.width = width;
    codec->u.video.height = abs(height);
    if (props->avg_time_per_frame)
    {
        codec->u.video.fps_n = 10000000;
        codec->u.video.fps_d = (uint32_t)props->avg_time_per_frame;
    }
    else
    {
        codec->u.video.fps_n = 0;
        codec->u.video.fps_d = 1;
    }

    switch (compression)
    {
        case MAKEFOURCC('W','M','V','1'): codec->u.video.format = WG_VIDEO_FORMAT_WMV1; break;
        case MAKEFOURCC('W','M','V','2'): codec->u.video.format = WG_VIDEO_FORMAT_WMV2; break;
        case MAKEFOURCC('W','M','V','3'): codec->u.video.format = WG_VIDEO_FORMAT_WMV3; break;
        case MAKEFOURCC('W','M','V','A'): codec->u.video.format = WG_VIDEO_FORMAT_WMVA; break;
        case MAKEFOURCC('W','V','C','1'): codec->u.video.format = WG_VIDEO_FORMAT_WVC1; break;
        case MAKEFOURCC('I','4','2','0'):
        case MAKEFOURCC('I','Y','U','V'): codec->u.video.format = WG_VIDEO_FORMAT_I420; break;
        case MAKEFOURCC('Y','V','1','2'): codec->u.video.format = WG_VIDEO_FORMAT_YV12; break;
        case MAKEFOURCC('N','V','1','2'): codec->u.video.format = WG_VIDEO_FORMAT_NV12; break;
        case MAKEFOURCC('Y','U','Y','2'): codec->u.video.format = WG_VIDEO_FORMAT_YUY2; break;
        case MAKEFOURCC('U','Y','V','Y'): codec->u.video.format = WG_VIDEO_FORMAT_UYVY; break;
        case MAKEFOURCC('Y','V','Y','U'): codec->u.video.format = WG_VIDEO_FORMAT_YVYU; break;
        case BI_RGB:
            if (bit_count == 24)
                codec->u.video.format = WG_VIDEO_FORMAT_BGR;
            else if (bit_count == 32)
                codec->u.video.format = WG_VIDEO_FORMAT_BGRx;
            else if (bit_count == 16)
                codec->u.video.format = WG_VIDEO_FORMAT_RGB15;
            if (height > 0)
                codec->u.video.height = -height;
            break;
        default:
            FIXME("Unsupported video compression %#lx.\n", compression);
            return;
    }

    if (codec->u.video.format == WG_VIDEO_FORMAT_UNKNOWN)
        return;

    if (codec->u.video.format >= WG_VIDEO_FORMAT_WMV1)
    {
        codec->major_type = WG_MAJOR_TYPE_VIDEO_WMV;
        codec->u.video.codec_data_len = min(extra, sizeof(codec->u.video.codec_data));
        memcpy(codec->u.video.codec_data, bih + 40, codec->u.video.codec_data_len);

        *decoded = *codec;
        decoded->major_type = WG_MAJOR_TYPE_VIDEO;
        decoded->u.video.format = WG_VIDEO_FORMAT_I420;
        decoded->u.video.codec_data_len = 0;
    }
    else
    {
        codec->major_type = WG_MAJOR_TYPE_VIDEO;
        *decoded = *codec;
    }
}

static void init_audio_formats(struct asf_parser_stream *stream)
{
    const struct asf_stream_props *props = stream->props;
    struct wg_format *codec = &stream->codec_format;
    struct wg_format *decoded = &stream->decoded_format;
    const BYTE *wfx = props->type_data;
    WORD tag, channels, block_align, bits, extra;
    DWORD rate, avg_bytes;

    if (props->type_data_size < 16)
        return;
    tag = read_word(wfx);
    channels = read_word(wfx + 2);
    rate = read_dword(wfx + 4);
    avg_bytes = read_dword(wfx + 8);
    block_align = read_word(wfx + 12);
    bits = read_word(wfx + 14);
    extra = props->type_data_size >= 18 ? read_word(wfx + 16) : 0;
    if (extra > props->type_data_size - 18)
        extra = 0;
    stream->audio_bytes_per_sec = avg_bytes;

    decoded->major_type = WG_MAJOR_TYPE_AUDIO;
    decoded->u.audio.format = WG_AUDIO_FORMAT_S16LE;
    decoded->u.audio.channels = channels;
    decoded->u.audio.channel_mask = get_channel_mask(channels);
    decoded->u.audio.rate = rate;

    switch (tag)
    {
        case WAVE_FORMAT_MSAUDIO1:
        case WAVE_FORMAT_WMAUDIO2:
        case WAVE_FORMAT_WMAUDIO3:
        case WAVE_FORMAT_WMAUDIO_LOSSLESS:
            codec->major_type = WG_MAJOR_TYPE_AUDIO_WMA;
            codec->u.audio.version = tag - WAVE_FORMAT_MSAUDIO1 + 1;
            codec->u.audio.channels = channels;
            codec->u.audio.rate = rate;
            codec->u.audio.bitrate = avg_bytes * 8;
            codec->u.audio.depth = bits;
            codec->u.audio.block_align = block_align;
            codec->u.audio.codec_data_len = min(extra, sizeof(codec->u.audio.codec_data));
            memcpy(codec->u.audio.codec_data, wfx + 18, codec->u.audio.codec_data_len);
            break;

        case WAVE_FORMAT_MPEGLAYER3:
            codec->major_type = WG_MAJOR_TYPE_AUDIO_MPEG1;
            codec->u.audio.layer = 3;
            codec->u.audio.channels = channels;
            codec->u.audio.rate = rate;
            break;

        case WAVE_FORMAT_PCM:
        case WAVE_FORMAT_IEEE_FLOAT:
            codec->major_type = WG_MAJOR_TYPE_AUDIO;
            if (tag == WAVE_FORMAT_IEEE_FLOAT && bits == 32)
                codec->u.audio.format = WG_AUDIO_FORMAT_F32LE;
            else if (tag == WAVE_FORMAT_IEEE_FLOAT && bits == 64)
                codec->u.audio.format = WG_AUDIO_FORMAT_F64LE;
            else if (tag == WAVE_FORMAT_PCM && bits == 8)
                codec->u.audio.format = WG_AUDIO_FORMAT_U8;
            else if (tag == WAVE_FORMAT_PCM && bits == 16)
                codec->u.audio.format = WG_AUDIO_FORMAT_S16LE;
            else if (tag == WAVE_FORMAT_PCM && bits == 24)
                codec->u.audio.format = WG_AUDIO_FORMAT_S24LE;
            else if (tag == WAVE_FORMAT_PCM && bits == 32)
                codec->u.audio.format = WG_AUDIO_FORMAT_S32LE;
            else
                codec->major_type = WG_MAJOR_TYPE_UNKNOWN;
            codec->u.audio.channels = channels;
            codec->u.audio.channel_mask = get_channel_mask(channels);
            codec->u.audio.rate = rate;
            break;

        default:
            FIXME("Unsupported audio format tag %#x.\n", tag);
            break;
    }
}

static BOOL stream_produces_buffers(const struct asf_parser_stream *stream)
{
    const struct wg_format *codec = &stream->codec_format;
    const struct wg_format *format = &stream->enabled_format;

    if (!stream->enabled || codec->major_type == WG_MAJOR_TYPE_UNKNOWN)
        return FALSE;
    if (stream->parser->output_compressed)
        return TRUE;

    if (codec->major_type == WG_MAJOR_TYPE_VIDEO && format->major_type == WG_MAJOR_TYPE_VIDEO)
        return codec->u.video.format == format->u.video.format
                && codec->u.video.width == format->u.video.width
                && codec->u.video.height == format->u.video.height;
    if (codec->major_type == WG_MAJOR_TYPE_AUDIO && format->major_type == WG_MAJOR_TYPE_AUDIO)
        return codec->u.audio.format == format->u.audio.format
                && codec->u.audio.channels == format->u.audio.channels
                && codec->u.audio.rate == format->u.audio.rate;

    /* TODO: convert raw streams to the requested output format */
    return !!stream->decoder;
}

static void reset_object(struct asf_media_object *object)
{
    free(object->data);
    memset(object, 0, sizeof(*object));
}

static void flush_stream(struct asf_parser_stream *stream)
{
    struct asf_buffer *buffer, *next;

    LIST_FOR_EACH_ENTRY_SAFE(buffer, next, &stream->queue, struct asf_buffer, entry)
    {
        list_remove(&buffer->entry);
        free(buffer);
    }
    reset_object(&stream->object);
    if (stream->decoder)
        asf_decoder_flush(stream->decoder);
}

static void destroy_decoder(struct asf_parser_stream *stream)
{
    asf_decoder_destroy(stream->decoder);
    stream->decoder = NULL;
}

static void update_decoder(struct asf_parser_stream *stream)
{
    const struct wg_format *codec = &stream->codec_format;
    HRESULT hr;

    destroy_decoder(stream);
    if (stream->parser->output_compressed || !stream->enabled)
        return;
    if (codec->major_type != WG_MAJOR_TYPE_VIDEO_WMV && codec->major_type != WG_MAJOR_TYPE_AUDIO_WMA)
        return;
    if (FAILED(hr = asf_decoder_create(codec, &stream->enabled_format, &stream->decoder)))
        WARN("Cannot decode stream %u, hr %#lx.\n", stream->props->number, hr);
}

static struct asf_buffer *decode_buffer(struct asf_parser_stream *stream, struct asf_buffer *compressed)
{
    struct asf_buffer *buffer;
    DWORD size;
    BYTE *data;
    HRESULT hr;

    if (FAILED(hr = asf_decoder_decode(stream->decoder, compressed->data, compressed->size, &data, &size)))
    {
        WARN("Failed to decode %lu bytes of stream %u, hr %#lx.\n", compressed->size, stream->props->number, hr);
        return NULL;
    }
    if (!size)
        return NULL;
    if (!(buffer = malloc(offsetof(struct asf_buffer, data[size]))))
    {
        ERR("Failed to allocate %lu bytes.\n", size);
        free(data);
        return NULL;
    }
    *buffer = *compressed;
    buffer->size = size;
    buffer->delta = FALSE;
    memcpy(buffer->data, data, size);
    free(data);
    return buffer;
}

static void descramble_audio_spread(const struct asf_stream_props *props, BYTE *data, DWORD size)
{
    DWORD chunk = props->spread_chunk_size, packet = props->spread_packet_size, span = props->spread_span;
    DWORD chunks_per_packet, count, i;
    BYTE *copy;

    if (span <= 1 || !chunk || !packet || packet % chunk || size != span * packet)
        return;
    if (!(copy = malloc(size)))
        return;
    memcpy(copy, data, size);

    chunks_per_packet = packet / chunk;
    count = size / chunk;
    for (i = 0; i < count; ++i)
    {
        DWORD row = i / span, column = i % span;
        memcpy(data + i * chunk, copy + (column * chunks_per_packet + row) * chunk, chunk);
    }
    free(copy);
}

static void queue_object(struct asf_parser_stream *stream, const BYTE *data, DWORD size,
        DWORD presentation_time, BOOL key_frame, BOOL has_duration, DWORD duration_ms)
{
    struct asf_parser *parser = stream->parser;
    struct asf_buffer *buffer;
    UINT64 pts;

    pts = presentation_time > parser->file.preroll ? (presentation_time - parser->file.preroll) * (UINT64)10000 : 0;

    if (parser->has_stop_time && pts >= parser->stop_time)
    {
        stream->eos = TRUE;
        return;
    }
    if (pts < parser->start_time)
    {
        /* TODO: start video at the key frame preceding the seek position */
        return;
    }

    if (!(buffer = malloc(offsetof(struct asf_buffer, data[size]))))
    {
        ERR("Failed to allocate %lu bytes.\n", size);
        return;
    }
    buffer->pts = pts;
    buffer->size = size;
    buffer->delta = stream->props->kind != ASF_STREAM_AUDIO && !key_frame;
    buffer->discontinuity = stream->discontinuity;
    stream->discontinuity = FALSE;
    if (!has_duration && stream->props->kind == ASF_STREAM_AUDIO && stream->audio_bytes_per_sec)
    {
        duration_ms = (DWORD)(size * (UINT64)1000 / stream->audio_bytes_per_sec);
        has_duration = TRUE;
    }
    else if (!has_duration && stream->props->kind == ASF_STREAM_VIDEO)
    {
        /* TODO: check whether the average time per frame of the extended stream properties takes precedence */
        duration_ms = 1;
        has_duration = TRUE;
    }
    buffer->has_duration = has_duration;
    buffer->duration = has_duration ? duration_ms * (UINT64)10000 : 0;
    memcpy(buffer->data, data, size);

    if (stream->props->kind == ASF_STREAM_AUDIO && stream->props->spread_span > 1)
        descramble_audio_spread(stream->props, buffer->data, size);

    if (stream->decoder && !parser->output_compressed)
    {
        struct asf_buffer *decoded = decode_buffer(stream, buffer);

        free(buffer);
        if (!decoded)
            return;
        buffer = decoded;
    }

    list_add_tail(&stream->queue, &buffer->entry);
}

static void on_payload(void *context, const struct asf_payload *payload)
{
    struct asf_parser *parser = context;
    struct asf_parser_stream *stream = NULL;
    struct asf_media_object *object;
    unsigned int i;
    DWORD duration_ms = 0;
    BOOL has_duration;

    for (i = 0; i < parser->stream_count; ++i)
    {
        if (parser->streams[i].props->number == payload->stream_number)
        {
            stream = &parser->streams[i];
            break;
        }
    }
    if (!stream || stream->eos || !stream_produces_buffers(stream))
        return;

    if (!payload->replicated && payload->has_presentation_time)
    {
        queue_object(stream, payload->data, payload->size, payload->presentation_time,
                payload->key_frame, FALSE, 0);
        return;
    }
    if (!payload->has_presentation_time)
    {
        /* TODO: payloads without a presentation time */
        WARN("Dropping a payload of stream %u without a presentation time.\n", payload->stream_number);
        return;
    }

    object = &stream->object;
    if (!payload->object_offset)
    {
        if (object->active)
            WARN("Dropping incomplete media object %lu of stream %u.\n", object->number, payload->stream_number);
        reset_object(object);

        has_duration = asf_get_sample_duration(stream->props, payload->replicated,
                payload->replicated_size, &duration_ms);
        if (payload->size == payload->object_size)
        {
            queue_object(stream, payload->data, payload->size, payload->presentation_time,
                    payload->key_frame, has_duration, duration_ms);
            return;
        }

        if (!(object->data = malloc(payload->object_size)))
        {
            ERR("Failed to allocate %lu bytes.\n", payload->object_size);
            return;
        }
        object->active = TRUE;
        object->number = payload->object_number;
        object->size = payload->object_size;
        object->presentation_time = payload->presentation_time;
        object->key_frame = payload->key_frame;
        object->has_duration = has_duration;
        object->duration_ms = duration_ms;
    }
    else if (!object->active || object->number != payload->object_number
            || object->size != payload->object_size || object->received != payload->object_offset)
    {
        WARN("Dropping fragment %lu+%lu of media object %lu of stream %u.\n",
                payload->object_offset, payload->size, payload->object_number, payload->stream_number);
        reset_object(object);
        return;
    }

    assert(object->received + payload->size <= object->size);
    memcpy(object->data + object->received, payload->data, payload->size);
    object->received += payload->size;
    if (object->received == object->size)
    {
        queue_object(stream, object->data, object->size, object->presentation_time,
                object->key_frame, object->has_duration, object->duration_ms);
        reset_object(object);
    }
}

static BOOL demux_next_packet(struct asf_parser *parser)
{
    UINT64 offset;
    HRESULT hr;

    if (parser->data_eos || parser->next_packet >= parser->file.data_packets)
        return FALSE;

    offset = parser->file.data_offset + parser->next_packet * parser->file.packet_size;
    ++parser->next_packet;
    if (FAILED(hr = request_read(parser, offset, parser->packet, parser->file.packet_size)))
    {
        WARN("Failed to read packet at %I64u, hr %#lx.\n", offset, hr);
        return FALSE;
    }
    if (FAILED(hr = asf_parse_packet(&parser->file, parser->packet, parser->file.packet_size, on_payload, parser)))
        WARN("Skipping invalid packet at %I64u, hr %#lx.\n", offset, hr);
    return TRUE;
}

static void shutdown_reads(struct asf_parser *parser)
{
    EnterCriticalSection(&parser->read_cs);
    parser->shutdown = TRUE;
    WakeAllConditionVariable(&parser->read_cond);
    WakeAllConditionVariable(&parser->read_done_cond);
    LeaveCriticalSection(&parser->read_cs);
}

static void mark_data_eos(struct asf_parser *parser)
{
    unsigned int i;

    parser->data_eos = TRUE;
    for (i = 0; i < parser->stream_count; ++i)
    {
        if (parser->streams[i].object.active)
            WARN("Dropping incomplete media object at the end of stream %u.\n", parser->streams[i].props->number);
        reset_object(&parser->streams[i].object);
        parser->streams[i].eos = TRUE;
    }
}

wg_parser_t wg_parser_create(bool output_compressed)
{
    struct asf_parser *parser;

    if (!(parser = calloc(1, sizeof(*parser))))
        return 0;

    InitializeCriticalSection(&parser->cs);
    InitializeCriticalSection(&parser->read_cs);
    InitializeConditionVariable(&parser->read_cond);
    InitializeConditionVariable(&parser->read_done_cond);
    parser->output_compressed = output_compressed;

    TRACE("Created parser %p, output_compressed %d.\n", parser, output_compressed);
    return (wg_parser_t)(ULONG_PTR)parser;
}

void wg_parser_destroy(wg_parser_t handle)
{
    struct asf_parser *parser = get_parser(handle);

    TRACE("parser %p.\n", parser);

    if (parser->connected)
        wg_parser_disconnect(handle);
    assert(!parser->read_pending);
    DeleteCriticalSection(&parser->read_cs);
    DeleteCriticalSection(&parser->cs);
    free(parser);
}

HRESULT wg_parser_connect(wg_parser_t handle, uint64_t file_size, const WCHAR *uri)
{
    struct asf_parser *parser = get_parser(handle);
    unsigned int i;
    HRESULT hr;

    TRACE("parser %p, file_size %I64u, uri %s.\n", parser, file_size, debugstr_w(uri));

    EnterCriticalSection(&parser->cs);
    assert(!parser->connected);

    if (FAILED(hr = asf_parse_header(&parser->file, request_read, parser, file_size)))
    {
        LeaveCriticalSection(&parser->cs);
        shutdown_reads(parser);
        return hr;
    }

    if (!(parser->packet = malloc(parser->file.packet_size))
            || !(parser->streams = calloc(parser->file.stream_count, sizeof(*parser->streams))))
    {
        free(parser->packet);
        parser->packet = NULL;
        asf_free_file(&parser->file);
        LeaveCriticalSection(&parser->cs);
        shutdown_reads(parser);
        return E_OUTOFMEMORY;
    }

    parser->stream_count = parser->file.stream_count;
    for (i = 0; i < parser->stream_count; ++i)
    {
        struct asf_parser_stream *stream = &parser->streams[i];

        stream->parser = parser;
        stream->index = i;
        stream->props = &parser->file.streams[i];
        stream->discontinuity = TRUE;
        list_init(&stream->queue);
        if (stream->props->kind == ASF_STREAM_VIDEO)
            init_video_formats(stream);
        else if (stream->props->kind == ASF_STREAM_AUDIO)
            init_audio_formats(stream);
        if (stream->props->encrypted)
        {
            /* TODO: protected content */
            FIXME("Stream %u is encrypted.\n", stream->props->number);
            stream->codec_format.major_type = WG_MAJOR_TYPE_UNKNOWN;
        }
        TRACE("Stream %u, kind %u, codec major type %u.\n", stream->props->number,
                stream->props->kind, stream->codec_format.major_type);
    }

    parser->connected = TRUE;
    LeaveCriticalSection(&parser->cs);
    return S_OK;
}

void wg_parser_disconnect(wg_parser_t handle)
{
    struct asf_parser *parser = get_parser(handle);
    unsigned int i;

    TRACE("parser %p.\n", parser);

    shutdown_reads(parser);

    EnterCriticalSection(&parser->cs);
    for (i = 0; i < parser->stream_count; ++i)
    {
        flush_stream(&parser->streams[i]);
        destroy_decoder(&parser->streams[i]);
    }
    free(parser->streams);
    parser->streams = NULL;
    parser->stream_count = 0;
    free(parser->packet);
    parser->packet = NULL;
    asf_free_file(&parser->file);
    parser->connected = FALSE;
    LeaveCriticalSection(&parser->cs);
}

uint32_t wg_parser_get_stream_count(wg_parser_t handle)
{
    return get_parser(handle)->stream_count;
}

wg_parser_stream_t wg_parser_get_stream(wg_parser_t handle, uint32_t index)
{
    struct asf_parser *parser = get_parser(handle);

    assert(index < parser->stream_count);
    return (wg_parser_stream_t)(ULONG_PTR)&parser->streams[index];
}

void wg_parser_stream_get_current_format(wg_parser_stream_t handle, struct wg_format *format)
{
    struct asf_parser_stream *stream = get_stream(handle);

    if (stream->parser->output_compressed)
        *format = stream->codec_format;
    else
        *format = stream->decoded_format;
}

void wg_parser_stream_get_codec_format(wg_parser_stream_t handle, struct wg_format *format)
{
    *format = get_stream(handle)->codec_format;
}

void wg_parser_stream_enable(wg_parser_stream_t handle, const struct wg_format *format)
{
    struct asf_parser_stream *stream = get_stream(handle);
    struct asf_parser *parser = stream->parser;

    EnterCriticalSection(&parser->cs);
    if (!stream->enabled || memcmp(&stream->enabled_format, format, sizeof(*format)))
    {
        if (stream->enabled)
            flush_stream(stream);
        stream->enabled = TRUE;
        stream->enabled_format = *format;
        update_decoder(stream);
    }
    LeaveCriticalSection(&parser->cs);
}

void wg_parser_stream_disable(wg_parser_stream_t handle)
{
    struct asf_parser_stream *stream = get_stream(handle);
    struct asf_parser *parser = stream->parser;

    EnterCriticalSection(&parser->cs);
    stream->enabled = FALSE;
    flush_stream(stream);
    destroy_decoder(stream);
    LeaveCriticalSection(&parser->cs);
}

static struct asf_buffer *get_head(struct asf_parser_stream *stream)
{
    struct list *head = list_head(&stream->queue);
    return head ? LIST_ENTRY(head, struct asf_buffer, entry) : NULL;
}

static struct asf_parser_stream *find_next_stream(struct asf_parser *parser, struct asf_parser_stream *requested,
        BOOL *need_data)
{
    struct asf_parser_stream *best = NULL;
    unsigned int i;

    *need_data = FALSE;

    if (requested)
    {
        if (!stream_produces_buffers(requested))
            return NULL;
        if (get_head(requested))
            return requested;
        *need_data = !requested->eos;
        return NULL;
    }

    for (i = 0; i < parser->stream_count; ++i)
    {
        struct asf_parser_stream *stream = &parser->streams[i];
        struct asf_buffer *head;

        if (!stream_produces_buffers(stream))
            continue;
        if (!(head = get_head(stream)))
        {
            if (!stream->eos)
            {
                *need_data = TRUE;
                return NULL;
            }
            continue;
        }
        if (!best || head->pts < get_head(best)->pts)
            best = stream;
    }
    return best;
}

bool wg_parser_stream_get_buffer(wg_parser_t handle, wg_parser_stream_t stream_handle,
        struct wg_parser_buffer *buffer)
{
    struct asf_parser *parser = get_parser(handle);
    struct asf_parser_stream *requested = stream_handle ? get_stream(stream_handle) : NULL;
    struct asf_parser_stream *stream;
    struct asf_buffer *head;
    BOOL need_data;

    EnterCriticalSection(&parser->cs);
    if (!parser->connected)
    {
        LeaveCriticalSection(&parser->cs);
        return false;
    }

    while (!(stream = find_next_stream(parser, requested, &need_data)) && need_data)
    {
        if (!demux_next_packet(parser))
            mark_data_eos(parser);
    }

    if (!stream)
    {
        LeaveCriticalSection(&parser->cs);
        return false;
    }

    head = get_head(stream);
    memset(buffer, 0, sizeof(*buffer));
    buffer->pts = head->pts;
    buffer->duration = head->duration;
    buffer->size = head->size;
    buffer->stream = stream->index;
    buffer->discontinuity = head->discontinuity;
    buffer->delta = head->delta;
    buffer->has_pts = TRUE;
    buffer->has_duration = head->has_duration;
    LeaveCriticalSection(&parser->cs);
    return true;
}

bool wg_parser_stream_copy_buffer(wg_parser_stream_t handle, void *data, uint32_t offset, uint32_t size)
{
    struct asf_parser_stream *stream = get_stream(handle);
    struct asf_parser *parser = stream->parser;
    struct asf_buffer *head;

    EnterCriticalSection(&parser->cs);
    if (!(head = get_head(stream)) || offset > head->size || size > head->size - offset)
    {
        LeaveCriticalSection(&parser->cs);
        return false;
    }
    memcpy(data, head->data + offset, size);
    LeaveCriticalSection(&parser->cs);
    return true;
}

void wg_parser_stream_release_buffer(wg_parser_stream_t handle)
{
    struct asf_parser_stream *stream = get_stream(handle);
    struct asf_parser *parser = stream->parser;
    struct asf_buffer *head;

    EnterCriticalSection(&parser->cs);
    if ((head = get_head(stream)))
    {
        list_remove(&head->entry);
        free(head);
    }
    LeaveCriticalSection(&parser->cs);
}

void wg_parser_stream_notify_qos(wg_parser_stream_t handle,
        bool underflow, double proportion, int64_t diff, uint64_t timestamp)
{
    TRACE("stream %p, underflow %d, proportion %.16e, diff %I64d, timestamp %I64u.\n",
            get_stream(handle), underflow, proportion, diff, timestamp);
}

uint64_t wg_parser_stream_get_duration(wg_parser_stream_t handle)
{
    const struct asf_file *file = &get_stream(handle)->parser->file;
    UINT64 preroll = file->preroll * 10000;

    return file->play_duration > preroll ? file->play_duration - preroll : 0;
}

char *wg_parser_stream_get_tag(wg_parser_stream_t handle, enum wg_parser_tag tag)
{
    /* TODO: stream name and language tags from the extended stream properties */
    return NULL;
}

void wg_parser_stream_seek(wg_parser_stream_t handle, double rate,
        uint64_t start_pos, uint64_t stop_pos, DWORD start_flags, DWORD stop_flags)
{
    struct asf_parser *parser = get_stream(handle)->parser;
    unsigned int i;

    TRACE("parser %p, rate %.16e, start %I64u, stop %I64u, start_flags %#lx, stop_flags %#lx.\n",
            parser, rate, start_pos, stop_pos, start_flags, stop_flags);

    if (rate != 1.0)
        FIXME("Ignoring rate %.16e.\n", rate);

    EnterCriticalSection(&parser->cs);
    if ((stop_flags & AM_SEEKING_PositioningBitsMask) != AM_SEEKING_NoPositioning)
    {
        parser->stop_time = stop_pos;
        parser->has_stop_time = TRUE;
    }
    if ((start_flags & AM_SEEKING_PositioningBitsMask) != AM_SEEKING_NoPositioning)
    {
        /* TODO: seek through the simple index instead of parsing from the first packet */
        parser->start_time = start_pos;
        if ((stop_flags & AM_SEEKING_PositioningBitsMask) == AM_SEEKING_NoPositioning)
            parser->has_stop_time = FALSE;
        parser->next_packet = 0;
        parser->data_eos = FALSE;
        for (i = 0; i < parser->stream_count; ++i)
        {
            flush_stream(&parser->streams[i]);
            parser->streams[i].eos = FALSE;
            parser->streams[i].discontinuity = TRUE;
        }
    }
    LeaveCriticalSection(&parser->cs);
}
