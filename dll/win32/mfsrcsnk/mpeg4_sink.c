/*
 * MPEG-4 media sink
 *
 * Copyright 2023 Ziqing Hui for CodeWeavers
 * Copyright 2026 LiberNT contributors
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdlib.h>
#include <string.h>

#include "mfsrcsnk_private.h"

#include "wine/debug.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

#define MP4_MOVIE_TIMESCALE 1000
#define MP4_VIDEO_TIMESCALE 90000
#define MF_TIMESCALE 10000000

struct mp4_buffer
{
    BYTE *data;
    SIZE_T size;
    SIZE_T capacity;
    BOOL failed;
};

struct mp4_sample
{
    UINT64 offset;
    UINT32 size;
    LONGLONG time;
    LONGLONG duration;
    BOOL has_time;
    BOOL has_duration;
    BOOL sync;
};

enum mp4_codec
{
    MP4_CODEC_H264,
    MP4_CODEC_AAC,
};

struct stream_sink
{
    IMFStreamSink IMFStreamSink_iface;
    IMFMediaTypeHandler IMFMediaTypeHandler_iface;
    LONG refcount;
    DWORD id;

    IMFMediaType *type;
    struct media_sink *media_sink;
    IMFMediaEventQueue *event_queue;
    BOOL removed;
    enum mp4_codec codec;

    struct mp4_sample *samples;
    SIZE_T sample_count;
    SIZE_T sample_capacity;
    UINT64 data_size;
    UINT32 max_sample_size;

    BYTE *sps;
    UINT32 sps_size;
    BYTE *pps;
    UINT32 pps_size;
    BYTE *asc;
    UINT32 asc_size;

    struct list entry;
};

struct media_sink
{
    IMFFinalizableMediaSink IMFFinalizableMediaSink_iface;
    IMFMediaEventGenerator IMFMediaEventGenerator_iface;
    IMFClockStateSink IMFClockStateSink_iface;
    IMFGetService IMFGetService_iface;
    LONG refcount;
    CRITICAL_SECTION cs;

    enum
    {
        STATE_OPENED,
        STATE_STARTED,
        STATE_STOPPED,
        STATE_PAUSED,
        STATE_FINALIZED,
        STATE_SHUTDOWN,
    } state;

    IMFByteStream *bytestream;
    IMFMediaEventQueue *event_queue;
    IMFPresentationClock *clock;

    BOOL header_written;
    QWORD mdat_offset;
    QWORD write_offset;

    struct list stream_sinks;
};

static struct stream_sink *impl_from_IMFStreamSink(IMFStreamSink *iface)
{
    return CONTAINING_RECORD(iface, struct stream_sink, IMFStreamSink_iface);
}

static struct stream_sink *impl_from_IMFMediaTypeHandler(IMFMediaTypeHandler *iface)
{
    return CONTAINING_RECORD(iface, struct stream_sink, IMFMediaTypeHandler_iface);
}

static struct media_sink *impl_from_IMFFinalizableMediaSink(IMFFinalizableMediaSink *iface)
{
    return CONTAINING_RECORD(iface, struct media_sink, IMFFinalizableMediaSink_iface);
}

static struct media_sink *impl_from_IMFMediaEventGenerator(IMFMediaEventGenerator *iface)
{
    return CONTAINING_RECORD(iface, struct media_sink, IMFMediaEventGenerator_iface);
}

static struct media_sink *impl_from_IMFClockStateSink(IMFClockStateSink *iface)
{
    return CONTAINING_RECORD(iface, struct media_sink, IMFClockStateSink_iface);
}

static struct media_sink *impl_from_IMFGetService(IMFGetService *iface)
{
    return CONTAINING_RECORD(iface, struct media_sink, IMFGetService_iface);
}

static void mp4_buffer_reserve(struct mp4_buffer *buffer, SIZE_T size)
{
    SIZE_T capacity;
    BYTE *data;

    if (buffer->failed || buffer->size + size <= buffer->capacity)
        return;

    capacity = max(buffer->capacity * 2, buffer->size + size + 256);
    if (!(data = realloc(buffer->data, capacity)))
    {
        buffer->failed = TRUE;
        return;
    }
    buffer->data = data;
    buffer->capacity = capacity;
}

static void mp4_put_bytes(struct mp4_buffer *buffer, const void *data, SIZE_T size)
{
    mp4_buffer_reserve(buffer, size);
    if (buffer->failed)
        return;
    if (data)
        memcpy(buffer->data + buffer->size, data, size);
    else
        memset(buffer->data + buffer->size, 0, size);
    buffer->size += size;
}

static void mp4_put_u8(struct mp4_buffer *buffer, BYTE value)
{
    mp4_put_bytes(buffer, &value, 1);
}

static void mp4_put_u16(struct mp4_buffer *buffer, UINT16 value)
{
    BYTE data[2] = {value >> 8, value};
    mp4_put_bytes(buffer, data, sizeof(data));
}

static void mp4_put_u24(struct mp4_buffer *buffer, UINT32 value)
{
    BYTE data[3] = {value >> 16, value >> 8, value};
    mp4_put_bytes(buffer, data, sizeof(data));
}

static void mp4_put_u32(struct mp4_buffer *buffer, UINT32 value)
{
    BYTE data[4] = {value >> 24, value >> 16, value >> 8, value};
    mp4_put_bytes(buffer, data, sizeof(data));
}

static void mp4_put_u64(struct mp4_buffer *buffer, UINT64 value)
{
    mp4_put_u32(buffer, value >> 32);
    mp4_put_u32(buffer, value);
}

static void mp4_put_fourcc(struct mp4_buffer *buffer, const char *fourcc)
{
    mp4_put_bytes(buffer, fourcc, 4);
}

static SIZE_T mp4_box_begin(struct mp4_buffer *buffer, const char *type)
{
    SIZE_T offset = buffer->size;

    mp4_put_u32(buffer, 0);
    mp4_put_fourcc(buffer, type);
    return offset;
}

static SIZE_T mp4_full_box_begin(struct mp4_buffer *buffer, const char *type, BYTE version, UINT32 flags)
{
    SIZE_T offset = mp4_box_begin(buffer, type);

    mp4_put_u8(buffer, version);
    mp4_put_u24(buffer, flags);
    return offset;
}

static void mp4_box_end(struct mp4_buffer *buffer, SIZE_T offset)
{
    UINT32 size;

    if (buffer->failed)
        return;

    size = buffer->size - offset;
    buffer->data[offset] = size >> 24;
    buffer->data[offset + 1] = size >> 16;
    buffer->data[offset + 2] = size >> 8;
    buffer->data[offset + 3] = size;
}

static void mp4_put_matrix(struct mp4_buffer *buffer)
{
    static const UINT32 matrix[9] = {0x00010000, 0, 0, 0, 0x00010000, 0, 0, 0, 0x40000000};
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(matrix); i++)
        mp4_put_u32(buffer, matrix[i]);
}

static void mp4_put_descriptor_header(struct mp4_buffer *buffer, BYTE tag, UINT32 size)
{
    mp4_put_u8(buffer, tag);
    mp4_put_u8(buffer, 0x80 | ((size >> 21) & 0x7f));
    mp4_put_u8(buffer, 0x80 | ((size >> 14) & 0x7f));
    mp4_put_u8(buffer, 0x80 | ((size >> 7) & 0x7f));
    mp4_put_u8(buffer, size & 0x7f);
}

static UINT64 mp4_time_to_timescale(LONGLONG time, UINT32 timescale)
{
    UINT64 value = time > 0 ? time : 0;

    return (value / MF_TIMESCALE) * timescale + ((value % MF_TIMESCALE) * timescale + MF_TIMESCALE / 2) / MF_TIMESCALE;
}

static BOOL h264_is_annexb(const BYTE *data, UINT32 size)
{
    if (size >= 3 && !data[0] && !data[1] && data[2] == 1)
        return TRUE;
    return size >= 4 && !data[0] && !data[1] && !data[2] && data[3] == 1;
}

static BOOL h264_next_nal(const BYTE *data, UINT32 size, UINT32 *pos, const BYTE **nal, UINT32 *nal_size)
{
    UINT32 start, end;

    for (;;)
    {
        start = *pos;
        while (start + 3 <= size && (data[start] || data[start + 1] || data[start + 2] != 1))
            start++;
        if (start + 3 > size)
            return FALSE;
        start += 3;

        end = start;
        while (end + 3 <= size && (data[end] || data[end + 1] || data[end + 2] != 1))
            end++;
        if (end + 3 > size)
            end = size;
        *pos = end;

        while (end > start && !data[end - 1])
            end--;
        if (end > start)
            break;
    }

    *nal = data + start;
    *nal_size = end - start;
    return TRUE;
}

static BOOL copy_blob(BYTE **dst, UINT32 *dst_size, const BYTE *src, UINT32 size)
{
    BYTE *data;

    if (!(data = malloc(size)))
        return FALSE;
    memcpy(data, src, size);
    free(*dst);
    *dst = data;
    *dst_size = size;
    return TRUE;
}

static void stream_sink_take_parameter_set(struct stream_sink *stream, const BYTE *nal, UINT32 size)
{
    BYTE type = nal[0] & 0x1f;

    if (type == 7 && !stream->sps && size >= 4)
        copy_blob(&stream->sps, &stream->sps_size, nal, size);
    else if (type == 8 && !stream->pps)
        copy_blob(&stream->pps, &stream->pps_size, nal, size);
}

static void stream_sink_parse_h264_config(struct stream_sink *stream, const BYTE *data, UINT32 size)
{
    const BYTE *nal;
    UINT32 pos = 0, nal_size, count, i, length;

    if (h264_is_annexb(data, size))
    {
        while (h264_next_nal(data, size, &pos, &nal, &nal_size))
            stream_sink_take_parameter_set(stream, nal, nal_size);
        return;
    }

    if (size < 7 || data[0] != 1)
        return;

    pos = 5;
    for (count = data[pos++] & 0x1f, i = 0; i < count && pos + 2 <= size; i++)
    {
        length = (data[pos] << 8) | data[pos + 1];
        pos += 2;
        if (!length || pos + length > size)
            return;
        stream_sink_take_parameter_set(stream, data + pos, length);
        pos += length;
    }
    if (pos >= size)
        return;
    for (count = data[pos++], i = 0; i < count && pos + 2 <= size; i++)
    {
        length = (data[pos] << 8) | data[pos + 1];
        pos += 2;
        if (!length || pos + length > size)
            return;
        stream_sink_take_parameter_set(stream, data + pos, length);
        pos += length;
    }
}

static void stream_sink_parse_media_type(struct stream_sink *stream)
{
    UINT32 size, value;
    BYTE *data;

    if (stream->codec == MP4_CODEC_H264)
    {
        if (SUCCEEDED(IMFMediaType_GetAllocatedBlob(stream->type, &MF_MT_MPEG_SEQUENCE_HEADER, &data, &size)))
        {
            stream_sink_parse_h264_config(stream, data, size);
            CoTaskMemFree(data);
        }
        if (SUCCEEDED(IMFMediaType_GetAllocatedBlob(stream->type, &MF_MT_USER_DATA, &data, &size)))
        {
            stream_sink_parse_h264_config(stream, data, size);
            CoTaskMemFree(data);
        }
        return;
    }

    if (stream->asc)
        return;

    if (SUCCEEDED(IMFMediaType_GetAllocatedBlob(stream->type, &MF_MT_USER_DATA, &data, &size)))
    {
        if (size > 12)
            copy_blob(&stream->asc, &stream->asc_size, data + 12, size - 12);
        CoTaskMemFree(data);
    }
    if (!stream->asc && SUCCEEDED(IMFMediaType_GetUINT32(stream->type, &MF_MT_AAC_PAYLOAD_TYPE, &value)) && value == 1)
        return;
    if (!stream->asc)
    {
        static const UINT32 rates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
        UINT32 rate = 0, channels = 0, index;
        BYTE asc[2];

        IMFMediaType_GetUINT32(stream->type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        IMFMediaType_GetUINT32(stream->type, &MF_MT_AUDIO_NUM_CHANNELS, &channels);
        for (index = 0; index < ARRAY_SIZE(rates); index++)
            if (rates[index] == rate)
                break;
        if (index == ARRAY_SIZE(rates) || !channels || channels > 7)
            return;
        asc[0] = (2 << 3) | (index >> 1);
        asc[1] = ((index & 1) << 7) | (channels << 3);
        copy_blob(&stream->asc, &stream->asc_size, asc, sizeof(asc));
    }
}

static HRESULT media_sink_write(struct media_sink *media_sink, QWORD offset, const BYTE *data, ULONG size)
{
    ULONG written;
    HRESULT hr;

    if (FAILED(hr = IMFByteStream_SetCurrentPosition(media_sink->bytestream, offset)))
        return hr;
    if (FAILED(hr = IMFByteStream_Write(media_sink->bytestream, data, size, &written)))
        return hr;
    return written == size ? S_OK : E_FAIL;
}

static HRESULT media_sink_write_header(struct media_sink *media_sink)
{
    struct mp4_buffer buffer = {0};
    SIZE_T box;
    HRESULT hr;

    if (media_sink->header_written)
        return S_OK;

    box = mp4_box_begin(&buffer, "ftyp");
    mp4_put_fourcc(&buffer, "isom");
    mp4_put_u32(&buffer, 0x200);
    mp4_put_fourcc(&buffer, "isom");
    mp4_put_fourcc(&buffer, "iso2");
    mp4_put_fourcc(&buffer, "avc1");
    mp4_put_fourcc(&buffer, "mp41");
    mp4_box_end(&buffer, box);

    media_sink->mdat_offset = buffer.size;
    mp4_put_u32(&buffer, 1);
    mp4_put_fourcc(&buffer, "mdat");
    mp4_put_u64(&buffer, 16);

    if (buffer.failed)
        hr = E_OUTOFMEMORY;
    else if (SUCCEEDED(hr = media_sink_write(media_sink, 0, buffer.data, buffer.size)))
    {
        media_sink->write_offset = buffer.size;
        media_sink->header_written = TRUE;
    }

    free(buffer.data);
    return hr;
}

static HRESULT stream_sink_add_sample(struct stream_sink *stream, IMFSample *sample, UINT64 offset, UINT32 size, BOOL sync)
{
    struct mp4_sample *entry, *samples;
    SIZE_T capacity;
    UINT32 value;

    if (stream->sample_count == stream->sample_capacity)
    {
        capacity = max(64, stream->sample_capacity * 2);
        if (!(samples = realloc(stream->samples, capacity * sizeof(*samples))))
            return E_OUTOFMEMORY;
        stream->samples = samples;
        stream->sample_capacity = capacity;
    }

    entry = &stream->samples[stream->sample_count++];
    memset(entry, 0, sizeof(*entry));
    entry->offset = offset;
    entry->size = size;
    entry->has_time = SUCCEEDED(IMFSample_GetSampleTime(sample, &entry->time));
    entry->has_duration = SUCCEEDED(IMFSample_GetSampleDuration(sample, &entry->duration));
    entry->sync = sync || (SUCCEEDED(IMFSample_GetUINT32(sample, &MFSampleExtension_CleanPoint, &value)) && value);

    stream->data_size += size;
    stream->max_sample_size = max(stream->max_sample_size, size);
    return S_OK;
}

static HRESULT stream_sink_convert_h264(struct stream_sink *stream, const BYTE *data, UINT32 size,
        struct mp4_buffer *output, BOOL *sync)
{
    const BYTE *nal;
    UINT32 pos = 0, nal_size;
    BYTE type;

    *sync = FALSE;
    while (h264_next_nal(data, size, &pos, &nal, &nal_size))
    {
        type = nal[0] & 0x1f;
        if (type == 5)
            *sync = TRUE;
        if (type == 7 || type == 8)
        {
            stream_sink_take_parameter_set(stream, nal, nal_size);
            continue;
        }
        if (type == 9)
            continue;
        mp4_put_u32(output, nal_size);
        mp4_put_bytes(output, nal, nal_size);
    }

    return output->failed ? E_OUTOFMEMORY : S_OK;
}

static HRESULT stream_sink_convert_aac(struct stream_sink *stream, const BYTE *data, UINT32 size,
        struct mp4_buffer *output)
{
    UINT32 header_size, frame_size, profile, rate_index, channels;
    BYTE asc[2];

    while (size >= 7 && data[0] == 0xff && (data[1] & 0xf0) == 0xf0)
    {
        header_size = (data[1] & 1) ? 7 : 9;
        frame_size = ((data[3] & 3) << 11) | (data[4] << 3) | (data[5] >> 5);
        if (frame_size < header_size || frame_size > size)
            break;

        if (!stream->asc)
        {
            profile = (data[2] >> 6) + 1;
            rate_index = (data[2] >> 2) & 0xf;
            channels = ((data[2] & 1) << 2) | (data[3] >> 6);
            asc[0] = (profile << 3) | (rate_index >> 1);
            asc[1] = ((rate_index & 1) << 7) | (channels << 3);
            copy_blob(&stream->asc, &stream->asc_size, asc, sizeof(asc));
        }

        mp4_put_bytes(output, data + header_size, frame_size - header_size);
        data += frame_size;
        size -= frame_size;
    }
    if (size)
        mp4_put_bytes(output, data, size);

    return output->failed ? E_OUTOFMEMORY : S_OK;
}

static HRESULT media_sink_process(struct media_sink *media_sink, struct stream_sink *stream, IMFSample *sample)
{
    struct mp4_buffer output = {0};
    IMFMediaBuffer *media_buffer;
    DWORD length;
    BOOL sync = FALSE;
    BYTE *data;
    HRESULT hr;

    if (FAILED(hr = media_sink_write_header(media_sink)))
        return hr;

    if (FAILED(hr = IMFSample_ConvertToContiguousBuffer(sample, &media_buffer)))
        return hr;
    if (FAILED(hr = IMFMediaBuffer_Lock(media_buffer, &data, NULL, &length)))
    {
        IMFMediaBuffer_Release(media_buffer);
        return hr;
    }

    if (stream->codec == MP4_CODEC_H264 && h264_is_annexb(data, length))
        hr = stream_sink_convert_h264(stream, data, length, &output, &sync);
    else if (stream->codec == MP4_CODEC_AAC)
    {
        hr = stream_sink_convert_aac(stream, data, length, &output);
        sync = TRUE;
    }
    else
        mp4_put_bytes(&output, data, length);

    IMFMediaBuffer_Unlock(media_buffer);
    IMFMediaBuffer_Release(media_buffer);

    if (SUCCEEDED(hr) && output.failed)
        hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr) && output.size
            && SUCCEEDED(hr = media_sink_write(media_sink, media_sink->write_offset, output.data, output.size)))
    {
        hr = stream_sink_add_sample(stream, sample, media_sink->write_offset, output.size, sync);
        media_sink->write_offset += output.size;
    }

    free(output.data);
    return hr;
}

static UINT32 stream_sink_timescale(struct stream_sink *stream)
{
    UINT32 rate = 0;

    if (stream->codec == MP4_CODEC_AAC && SUCCEEDED(IMFMediaType_GetUINT32(stream->type,
            &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) && rate)
        return rate;
    return MP4_VIDEO_TIMESCALE;
}

static UINT64 stream_sink_default_duration(struct stream_sink *stream)
{
    UINT64 frame_rate;
    UINT32 numerator, denominator;

    if (stream->codec == MP4_CODEC_AAC)
        return MulDiv(1024, MF_TIMESCALE, stream_sink_timescale(stream));
    if (FAILED(IMFMediaType_GetUINT64(stream->type, &MF_MT_FRAME_RATE, &frame_rate)))
        return 0;
    numerator = frame_rate >> 32;
    denominator = (UINT32)frame_rate;
    if (!numerator || !denominator)
        return 0;
    return (UINT64)MF_TIMESCALE * denominator / numerator;
}

static UINT32 stream_sink_sample_delta(struct stream_sink *stream, SIZE_T index, UINT32 timescale)
{
    const struct mp4_sample *sample = &stream->samples[index], *next;
    LONGLONG duration;

    if (index + 1 < stream->sample_count)
    {
        next = &stream->samples[index + 1];
        if (sample->has_time && next->has_time && next->time >= sample->time)
            return mp4_time_to_timescale(next->time, timescale) - mp4_time_to_timescale(sample->time, timescale);
    }

    duration = sample->has_duration ? sample->duration : stream_sink_default_duration(stream);
    if (sample->has_time)
        return mp4_time_to_timescale(sample->time + duration, timescale) - mp4_time_to_timescale(sample->time, timescale);
    return mp4_time_to_timescale(duration, timescale);
}

static UINT64 stream_sink_duration(struct stream_sink *stream, UINT32 timescale)
{
    UINT64 duration = 0;
    SIZE_T i;

    for (i = 0; i < stream->sample_count; i++)
        duration += stream_sink_sample_delta(stream, i, timescale);
    return duration;
}

static void stream_sink_write_avc1(struct stream_sink *stream, struct mp4_buffer *buffer)
{
    UINT64 frame_size = 0;
    SIZE_T box, avcc;

    IMFMediaType_GetUINT64(stream->type, &MF_MT_FRAME_SIZE, &frame_size);

    box = mp4_box_begin(buffer, "avc1");
    mp4_put_bytes(buffer, NULL, 6);
    mp4_put_u16(buffer, 1);
    mp4_put_bytes(buffer, NULL, 16);
    mp4_put_u16(buffer, frame_size >> 32);
    mp4_put_u16(buffer, (UINT32)frame_size);
    mp4_put_u32(buffer, 0x00480000);
    mp4_put_u32(buffer, 0x00480000);
    mp4_put_u32(buffer, 0);
    mp4_put_u16(buffer, 1);
    mp4_put_bytes(buffer, NULL, 32);
    mp4_put_u16(buffer, 0x18);
    mp4_put_u16(buffer, 0xffff);

    avcc = mp4_box_begin(buffer, "avcC");
    mp4_put_u8(buffer, 1);
    mp4_put_u8(buffer, stream->sps ? stream->sps[1] : 0x42);
    mp4_put_u8(buffer, stream->sps ? stream->sps[2] : 0);
    mp4_put_u8(buffer, stream->sps ? stream->sps[3] : 0x1e);
    mp4_put_u8(buffer, 0xff);
    mp4_put_u8(buffer, 0xe0 | (stream->sps ? 1 : 0));
    if (stream->sps)
    {
        mp4_put_u16(buffer, stream->sps_size);
        mp4_put_bytes(buffer, stream->sps, stream->sps_size);
    }
    mp4_put_u8(buffer, stream->pps ? 1 : 0);
    if (stream->pps)
    {
        mp4_put_u16(buffer, stream->pps_size);
        mp4_put_bytes(buffer, stream->pps, stream->pps_size);
    }
    mp4_box_end(buffer, avcc);

    mp4_box_end(buffer, box);
}

static void stream_sink_write_mp4a(struct stream_sink *stream, struct mp4_buffer *buffer, UINT32 track_id,
        UINT64 duration, UINT32 timescale)
{
    UINT32 channels = 0, rate = 0, bits = 16, avg_bitrate = 0, config_size;
    SIZE_T box, esds;

    IMFMediaType_GetUINT32(stream->type, &MF_MT_AUDIO_NUM_CHANNELS, &channels);
    IMFMediaType_GetUINT32(stream->type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    IMFMediaType_GetUINT32(stream->type, &MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
    if (duration)
        avg_bitrate = min(stream->data_size * 8 * timescale / duration, MAXDWORD);

    box = mp4_box_begin(buffer, "mp4a");
    mp4_put_bytes(buffer, NULL, 6);
    mp4_put_u16(buffer, 1);
    mp4_put_bytes(buffer, NULL, 8);
    mp4_put_u16(buffer, channels);
    mp4_put_u16(buffer, bits);
    mp4_put_u32(buffer, 0);
    mp4_put_u32(buffer, rate <= 0xffff ? rate << 16 : 0);

    config_size = 13 + (stream->asc ? 5 + stream->asc_size : 0);
    esds = mp4_full_box_begin(buffer, "esds", 0, 0);
    mp4_put_descriptor_header(buffer, 0x03, 3 + 5 + config_size + 5 + 1);
    mp4_put_u16(buffer, track_id);
    mp4_put_u8(buffer, 0);
    mp4_put_descriptor_header(buffer, 0x04, config_size);
    mp4_put_u8(buffer, 0x40);
    mp4_put_u8(buffer, (0x05 << 2) | 1);
    mp4_put_u24(buffer, stream->max_sample_size);
    mp4_put_u32(buffer, avg_bitrate);
    mp4_put_u32(buffer, avg_bitrate);
    if (stream->asc)
    {
        mp4_put_descriptor_header(buffer, 0x05, stream->asc_size);
        mp4_put_bytes(buffer, stream->asc, stream->asc_size);
    }
    mp4_put_descriptor_header(buffer, 0x06, 1);
    mp4_put_u8(buffer, 0x02);
    mp4_box_end(buffer, esds);

    mp4_box_end(buffer, box);
}

static void stream_sink_write_stbl(struct stream_sink *stream, struct mp4_buffer *buffer, UINT32 track_id,
        UINT64 duration, UINT32 timescale)
{
    SIZE_T stbl, box, count_offset, i;
    UINT32 delta, run_delta = 0, runs = 0, run_count = 0, sync_count = 0;

    stbl = mp4_box_begin(buffer, "stbl");

    box = mp4_full_box_begin(buffer, "stsd", 0, 0);
    mp4_put_u32(buffer, 1);
    if (stream->codec == MP4_CODEC_H264)
        stream_sink_write_avc1(stream, buffer);
    else
        stream_sink_write_mp4a(stream, buffer, track_id, duration, timescale);
    mp4_box_end(buffer, box);

    box = mp4_full_box_begin(buffer, "stts", 0, 0);
    count_offset = buffer->size;
    mp4_put_u32(buffer, 0);
    for (i = 0; i < stream->sample_count; i++)
    {
        delta = stream_sink_sample_delta(stream, i, timescale);
        if (run_count && delta == run_delta)
        {
            run_count++;
            continue;
        }
        if (run_count)
        {
            mp4_put_u32(buffer, run_count);
            mp4_put_u32(buffer, run_delta);
            runs++;
        }
        run_delta = delta;
        run_count = 1;
    }
    if (run_count)
    {
        mp4_put_u32(buffer, run_count);
        mp4_put_u32(buffer, run_delta);
        runs++;
    }
    if (!buffer->failed)
    {
        buffer->data[count_offset] = runs >> 24;
        buffer->data[count_offset + 1] = runs >> 16;
        buffer->data[count_offset + 2] = runs >> 8;
        buffer->data[count_offset + 3] = runs;
    }
    mp4_box_end(buffer, box);

    for (i = 0; i < stream->sample_count; i++)
        if (stream->samples[i].sync)
            sync_count++;
    if (stream->codec == MP4_CODEC_H264 && sync_count != stream->sample_count)
    {
        box = mp4_full_box_begin(buffer, "stss", 0, 0);
        mp4_put_u32(buffer, sync_count);
        for (i = 0; i < stream->sample_count; i++)
            if (stream->samples[i].sync)
                mp4_put_u32(buffer, i + 1);
        mp4_box_end(buffer, box);
    }

    box = mp4_full_box_begin(buffer, "stsc", 0, 0);
    mp4_put_u32(buffer, stream->sample_count ? 1 : 0);
    if (stream->sample_count)
    {
        mp4_put_u32(buffer, 1);
        mp4_put_u32(buffer, 1);
        mp4_put_u32(buffer, 1);
    }
    mp4_box_end(buffer, box);

    box = mp4_full_box_begin(buffer, "stsz", 0, 0);
    mp4_put_u32(buffer, 0);
    mp4_put_u32(buffer, stream->sample_count);
    for (i = 0; i < stream->sample_count; i++)
        mp4_put_u32(buffer, stream->samples[i].size);
    mp4_box_end(buffer, box);

    box = mp4_full_box_begin(buffer, "co64", 0, 0);
    mp4_put_u32(buffer, stream->sample_count);
    for (i = 0; i < stream->sample_count; i++)
        mp4_put_u64(buffer, stream->samples[i].offset);
    mp4_box_end(buffer, box);

    mp4_box_end(buffer, stbl);
}

static void stream_sink_write_trak(struct stream_sink *stream, struct mp4_buffer *buffer, UINT32 track_id)
{
    UINT32 timescale = stream_sink_timescale(stream);
    UINT64 duration = stream_sink_duration(stream, timescale), frame_size = 0;
    BOOL video = stream->codec == MP4_CODEC_H264;
    SIZE_T trak, mdia, minf, box, dref;

    /* FIXME: composition time offsets and an edit list for a non-zero first timestamp are not written. */
    if (video)
        IMFMediaType_GetUINT64(stream->type, &MF_MT_FRAME_SIZE, &frame_size);

    trak = mp4_box_begin(buffer, "trak");

    box = mp4_full_box_begin(buffer, "tkhd", 1, 3);
    mp4_put_u64(buffer, 0);
    mp4_put_u64(buffer, 0);
    mp4_put_u32(buffer, track_id);
    mp4_put_u32(buffer, 0);
    mp4_put_u64(buffer, duration * MP4_MOVIE_TIMESCALE / timescale);
    mp4_put_bytes(buffer, NULL, 8);
    mp4_put_u16(buffer, 0);
    mp4_put_u16(buffer, 0);
    mp4_put_u16(buffer, video ? 0 : 0x0100);
    mp4_put_u16(buffer, 0);
    mp4_put_matrix(buffer);
    mp4_put_u32(buffer, (UINT32)(frame_size >> 32) << 16);
    mp4_put_u32(buffer, (UINT32)frame_size << 16);
    mp4_box_end(buffer, box);

    mdia = mp4_box_begin(buffer, "mdia");

    box = mp4_full_box_begin(buffer, "mdhd", 1, 0);
    mp4_put_u64(buffer, 0);
    mp4_put_u64(buffer, 0);
    mp4_put_u32(buffer, timescale);
    mp4_put_u64(buffer, duration);
    mp4_put_u16(buffer, 0x55c4);
    mp4_put_u16(buffer, 0);
    mp4_box_end(buffer, box);

    box = mp4_full_box_begin(buffer, "hdlr", 0, 0);
    mp4_put_u32(buffer, 0);
    mp4_put_fourcc(buffer, video ? "vide" : "soun");
    mp4_put_bytes(buffer, NULL, 12);
    mp4_put_bytes(buffer, video ? "VideoHandler" : "SoundHandler", 13);
    mp4_box_end(buffer, box);

    minf = mp4_box_begin(buffer, "minf");
    if (video)
    {
        box = mp4_full_box_begin(buffer, "vmhd", 0, 1);
        mp4_put_bytes(buffer, NULL, 8);
    }
    else
    {
        box = mp4_full_box_begin(buffer, "smhd", 0, 0);
        mp4_put_bytes(buffer, NULL, 4);
    }
    mp4_box_end(buffer, box);

    box = mp4_box_begin(buffer, "dinf");
    dref = mp4_full_box_begin(buffer, "dref", 0, 0);
    mp4_put_u32(buffer, 1);
    mp4_box_end(buffer, mp4_full_box_begin(buffer, "url ", 0, 1));
    mp4_box_end(buffer, dref);
    mp4_box_end(buffer, box);

    stream_sink_write_stbl(stream, buffer, track_id, duration, timescale);

    mp4_box_end(buffer, minf);
    mp4_box_end(buffer, mdia);
    mp4_box_end(buffer, trak);
}

static HRESULT media_sink_finalize(struct media_sink *media_sink)
{
    struct mp4_buffer buffer = {0};
    struct stream_sink *stream;
    UINT64 duration = 0, track_duration;
    UINT32 track_id = 0, timescale;
    SIZE_T moov, box;
    BYTE size[8];
    HRESULT hr;

    if (FAILED(hr = media_sink_write_header(media_sink)))
        return hr;

    LIST_FOR_EACH_ENTRY(stream, &media_sink->stream_sinks, struct stream_sink, entry)
    {
        stream_sink_parse_media_type(stream);
        timescale = stream_sink_timescale(stream);
        track_duration = stream_sink_duration(stream, timescale) * MP4_MOVIE_TIMESCALE / timescale;
        duration = max(duration, track_duration);
        track_id++;
    }

    moov = mp4_box_begin(&buffer, "moov");

    box = mp4_full_box_begin(&buffer, "mvhd", 1, 0);
    mp4_put_u64(&buffer, 0);
    mp4_put_u64(&buffer, 0);
    mp4_put_u32(&buffer, MP4_MOVIE_TIMESCALE);
    mp4_put_u64(&buffer, duration);
    mp4_put_u32(&buffer, 0x00010000);
    mp4_put_u16(&buffer, 0x0100);
    mp4_put_bytes(&buffer, NULL, 10);
    mp4_put_matrix(&buffer);
    mp4_put_bytes(&buffer, NULL, 24);
    mp4_put_u32(&buffer, track_id + 1);
    mp4_box_end(&buffer, box);

    track_id = 0;
    LIST_FOR_EACH_ENTRY(stream, &media_sink->stream_sinks, struct stream_sink, entry)
        stream_sink_write_trak(stream, &buffer, ++track_id);

    mp4_box_end(&buffer, moov);

    if (buffer.failed)
        hr = E_OUTOFMEMORY;
    else
    {
        UINT64 mdat_size = media_sink->write_offset - media_sink->mdat_offset;
        unsigned int i;

        for (i = 0; i < 8; i++)
            size[i] = mdat_size >> (56 - 8 * i);
        if (SUCCEEDED(hr = media_sink_write(media_sink, media_sink->mdat_offset + 8, size, sizeof(size)))
                && SUCCEEDED(hr = media_sink_write(media_sink, media_sink->write_offset, buffer.data, buffer.size)))
        {
            media_sink->write_offset += buffer.size;
            hr = IMFByteStream_Flush(media_sink->bytestream);
        }
    }

    free(buffer.data);
    return hr;
}

static HRESULT WINAPI stream_sink_QueryInterface(IMFStreamSink *iface, REFIID riid, void **obj)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, riid %s, obj %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IMFStreamSink) ||
            IsEqualGUID(riid, &IID_IMFMediaEventGenerator) ||
            IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = &stream_sink->IMFStreamSink_iface;
    }
    else if (IsEqualIID(riid, &IID_IMFMediaTypeHandler))
    {
        *obj = &stream_sink->IMFMediaTypeHandler_iface;
    }
    else
    {
        WARN("Unsupported interface %s.\n", debugstr_guid(riid));
        *obj = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*obj);

    return S_OK;
}

static ULONG WINAPI stream_sink_AddRef(IMFStreamSink *iface)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);
    ULONG refcount = InterlockedIncrement(&stream_sink->refcount);
    TRACE("iface %p, refcount %lu.\n", iface, refcount);
    return refcount;
}

static ULONG WINAPI stream_sink_Release(IMFStreamSink *iface)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);
    ULONG refcount = InterlockedDecrement(&stream_sink->refcount);

    TRACE("iface %p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        IMFMediaEventQueue_Release(stream_sink->event_queue);
        IMFFinalizableMediaSink_Release(&stream_sink->media_sink->IMFFinalizableMediaSink_iface);
        IMFMediaType_Release(stream_sink->type);
        free(stream_sink->samples);
        free(stream_sink->sps);
        free(stream_sink->pps);
        free(stream_sink->asc);
        free(stream_sink);
    }

    return refcount;
}

static HRESULT WINAPI stream_sink_GetEvent(IMFStreamSink *iface, DWORD flags, IMFMediaEvent **event)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, flags %#lx, event %p.\n", iface, flags, event);

    return IMFMediaEventQueue_GetEvent(stream_sink->event_queue, flags, event);
}

static HRESULT WINAPI stream_sink_BeginGetEvent(IMFStreamSink *iface, IMFAsyncCallback *callback,
        IUnknown *state)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, callback %p, state %p.\n", iface, callback, state);

    return IMFMediaEventQueue_BeginGetEvent(stream_sink->event_queue, callback, state);
}

static HRESULT WINAPI stream_sink_EndGetEvent(IMFStreamSink *iface, IMFAsyncResult *result,
        IMFMediaEvent **event)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, result %p, event %p.\n", iface, result, event);

    return IMFMediaEventQueue_EndGetEvent(stream_sink->event_queue, result, event);
}

static HRESULT WINAPI stream_sink_QueueEvent(IMFStreamSink *iface, MediaEventType event_type,
        REFGUID ext_type, HRESULT hr, const PROPVARIANT *value)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, event_type %lu, ext_type %s, hr %#lx, value %p.\n",
            iface, event_type, debugstr_guid(ext_type), hr, value);

    return IMFMediaEventQueue_QueueEventParamVar(stream_sink->event_queue, event_type, ext_type, hr, value);
}

static HRESULT WINAPI stream_sink_GetMediaSink(IMFStreamSink *iface, IMFMediaSink **ret)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, ret %p.\n", iface, ret);

    if (!ret)
        return E_POINTER;

    IMFMediaSink_AddRef((*ret = (IMFMediaSink *)&stream_sink->media_sink->IMFFinalizableMediaSink_iface));

    return S_OK;
}

static HRESULT WINAPI stream_sink_GetIdentifier(IMFStreamSink *iface, DWORD *identifier)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, identifier %p.\n", iface, identifier);

    if (!identifier)
        return E_POINTER;

    *identifier = stream_sink->id;

    return S_OK;
}

static HRESULT WINAPI stream_sink_GetMediaTypeHandler(IMFStreamSink *iface, IMFMediaTypeHandler **handler)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);

    TRACE("iface %p, handler %p.\n", iface, handler);

    if (!handler)
        return E_POINTER;

    IMFMediaTypeHandler_AddRef((*handler = &stream_sink->IMFMediaTypeHandler_iface));

    return S_OK;
}

static HRESULT stream_sink_check_state(struct stream_sink *stream_sink)
{
    if (stream_sink->media_sink->state == STATE_SHUTDOWN)
        return MF_E_SHUTDOWN;
    if (stream_sink->removed)
        return MF_E_STREAMSINK_REMOVED;
    return S_OK;
}

static HRESULT WINAPI stream_sink_ProcessSample(IMFStreamSink *iface, IMFSample *sample)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);
    struct media_sink *media_sink = stream_sink->media_sink;
    HRESULT hr;

    TRACE("iface %p, sample %p.\n", iface, sample);

    if (!sample)
        return E_POINTER;

    EnterCriticalSection(&media_sink->cs);

    if (SUCCEEDED(hr = stream_sink_check_state(stream_sink))
            && media_sink->state != STATE_STARTED && media_sink->state != STATE_PAUSED)
        hr = MF_E_INVALIDREQUEST;
    if (SUCCEEDED(hr) && FAILED(hr = media_sink_process(media_sink, stream_sink, sample)))
        WARN("Failed to write sample, hr %#lx.\n", hr);
    if (SUCCEEDED(hr) && media_sink->state == STATE_STARTED)
        hr = IMFMediaEventQueue_QueueEventParamVar(stream_sink->event_queue, MEStreamSinkRequestSample,
                &GUID_NULL, S_OK, NULL);

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI stream_sink_PlaceMarker(IMFStreamSink *iface, MFSTREAMSINK_MARKER_TYPE marker_type,
        const PROPVARIANT *marker_value, const PROPVARIANT *context_value)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);
    struct media_sink *media_sink = stream_sink->media_sink;
    HRESULT hr;

    TRACE("iface %p, marker_type %d, marker_value %p, context_value %p.\n",
            iface, marker_type, marker_value, context_value);

    EnterCriticalSection(&media_sink->cs);

    if (SUCCEEDED(hr = stream_sink_check_state(stream_sink)))
        hr = IMFMediaEventQueue_QueueEventParamVar(stream_sink->event_queue, MEStreamSinkMarker,
                &GUID_NULL, S_OK, context_value);

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI stream_sink_Flush(IMFStreamSink *iface)
{
    struct stream_sink *stream_sink = impl_from_IMFStreamSink(iface);
    struct media_sink *media_sink = stream_sink->media_sink;
    HRESULT hr;

    TRACE("iface %p.\n", iface);

    EnterCriticalSection(&media_sink->cs);
    hr = stream_sink_check_state(stream_sink);
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static const IMFStreamSinkVtbl stream_sink_vtbl =
{
    stream_sink_QueryInterface,
    stream_sink_AddRef,
    stream_sink_Release,
    stream_sink_GetEvent,
    stream_sink_BeginGetEvent,
    stream_sink_EndGetEvent,
    stream_sink_QueueEvent,
    stream_sink_GetMediaSink,
    stream_sink_GetIdentifier,
    stream_sink_GetMediaTypeHandler,
    stream_sink_ProcessSample,
    stream_sink_PlaceMarker,
    stream_sink_Flush,
};

static HRESULT WINAPI stream_sink_type_handler_QueryInterface(IMFMediaTypeHandler *iface, REFIID riid, void **obj)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);
    return IMFStreamSink_QueryInterface(&stream_sink->IMFStreamSink_iface, riid, obj);
}

static ULONG WINAPI stream_sink_type_handler_AddRef(IMFMediaTypeHandler *iface)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);
    return IMFStreamSink_AddRef(&stream_sink->IMFStreamSink_iface);
}

static ULONG WINAPI stream_sink_type_handler_Release(IMFMediaTypeHandler *iface)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);
    return IMFStreamSink_Release(&stream_sink->IMFStreamSink_iface);
}

static HRESULT stream_sink_is_type_supported(struct stream_sink *stream_sink, IMFMediaType *type)
{
    GUID major, subtype, current_major, current_subtype;

    if (FAILED(IMFMediaType_GetGUID(type, &MF_MT_MAJOR_TYPE, &major))
            || FAILED(IMFMediaType_GetGUID(type, &MF_MT_SUBTYPE, &subtype))
            || FAILED(IMFMediaType_GetGUID(stream_sink->type, &MF_MT_MAJOR_TYPE, &current_major))
            || FAILED(IMFMediaType_GetGUID(stream_sink->type, &MF_MT_SUBTYPE, &current_subtype)))
        return MF_E_INVALIDMEDIATYPE;

    if (!IsEqualGUID(&major, &current_major) || !IsEqualGUID(&subtype, &current_subtype))
        return MF_E_INVALIDMEDIATYPE;

    return S_OK;
}

static HRESULT WINAPI stream_sink_type_handler_IsMediaTypeSupported(IMFMediaTypeHandler *iface,
        IMFMediaType *in_type, IMFMediaType **out_type)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);
    HRESULT hr;

    TRACE("iface %p, in_type %p, out_type %p.\n", iface, in_type, out_type);

    if (out_type)
        *out_type = NULL;
    if (!in_type)
        return E_POINTER;

    EnterCriticalSection(&stream_sink->media_sink->cs);
    hr = stream_sink_is_type_supported(stream_sink, in_type);
    LeaveCriticalSection(&stream_sink->media_sink->cs);

    return hr;
}

static HRESULT WINAPI stream_sink_type_handler_GetMediaTypeCount(IMFMediaTypeHandler *iface, DWORD *count)
{
    TRACE("iface %p, count %p.\n", iface, count);

    if (!count)
        return E_POINTER;

    *count = 1;
    return S_OK;
}

static HRESULT WINAPI stream_sink_type_handler_GetMediaTypeByIndex(IMFMediaTypeHandler *iface, DWORD index,
        IMFMediaType **type)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);

    TRACE("iface %p, index %lu, type %p.\n", iface, index, type);

    if (!type)
        return E_POINTER;
    if (index > 0)
        return MF_E_NO_MORE_TYPES;

    EnterCriticalSection(&stream_sink->media_sink->cs);
    IMFMediaType_AddRef((*type = stream_sink->type));
    LeaveCriticalSection(&stream_sink->media_sink->cs);

    return S_OK;
}

static HRESULT WINAPI stream_sink_type_handler_SetCurrentMediaType(IMFMediaTypeHandler *iface, IMFMediaType *type)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);
    HRESULT hr;

    TRACE("iface %p, type %p.\n", iface, type);

    if (!type)
        return E_POINTER;

    EnterCriticalSection(&stream_sink->media_sink->cs);

    if (SUCCEEDED(hr = stream_sink_is_type_supported(stream_sink, type)) && type != stream_sink->type)
    {
        IMFMediaType_Release(stream_sink->type);
        IMFMediaType_AddRef((stream_sink->type = type));
        stream_sink_parse_media_type(stream_sink);
    }

    LeaveCriticalSection(&stream_sink->media_sink->cs);

    return hr;
}

static HRESULT WINAPI stream_sink_type_handler_GetCurrentMediaType(IMFMediaTypeHandler *iface, IMFMediaType **type)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);

    TRACE("iface %p, type %p.\n", iface, type);

    if (!type)
        return E_POINTER;

    EnterCriticalSection(&stream_sink->media_sink->cs);
    IMFMediaType_AddRef((*type = stream_sink->type));
    LeaveCriticalSection(&stream_sink->media_sink->cs);

    return S_OK;
}

static HRESULT WINAPI stream_sink_type_handler_GetMajorType(IMFMediaTypeHandler *iface, GUID *type)
{
    struct stream_sink *stream_sink = impl_from_IMFMediaTypeHandler(iface);
    HRESULT hr;

    TRACE("iface %p, type %p.\n", iface, type);

    if (!type)
        return E_POINTER;

    EnterCriticalSection(&stream_sink->media_sink->cs);
    hr = IMFMediaType_GetMajorType(stream_sink->type, type);
    LeaveCriticalSection(&stream_sink->media_sink->cs);

    return hr;
}

static const IMFMediaTypeHandlerVtbl stream_sink_type_handler_vtbl =
{
    stream_sink_type_handler_QueryInterface,
    stream_sink_type_handler_AddRef,
    stream_sink_type_handler_Release,
    stream_sink_type_handler_IsMediaTypeSupported,
    stream_sink_type_handler_GetMediaTypeCount,
    stream_sink_type_handler_GetMediaTypeByIndex,
    stream_sink_type_handler_SetCurrentMediaType,
    stream_sink_type_handler_GetCurrentMediaType,
    stream_sink_type_handler_GetMajorType,
};

static HRESULT stream_sink_get_codec(IMFMediaType *media_type, enum mp4_codec *codec)
{
    GUID major, subtype;

    if (FAILED(IMFMediaType_GetGUID(media_type, &MF_MT_MAJOR_TYPE, &major))
            || FAILED(IMFMediaType_GetGUID(media_type, &MF_MT_SUBTYPE, &subtype)))
        return MF_E_INVALIDMEDIATYPE;

    if (IsEqualGUID(&major, &MFMediaType_Video) && IsEqualGUID(&subtype, &MFVideoFormat_H264))
    {
        *codec = MP4_CODEC_H264;
        return S_OK;
    }
    if (IsEqualGUID(&major, &MFMediaType_Audio) && IsEqualGUID(&subtype, &MFAudioFormat_AAC))
    {
        *codec = MP4_CODEC_AAC;
        return S_OK;
    }

    /* TODO: HEVC, MPEG-4 part 2 video and the other MPEG-4 audio formats are not muxed. */
    WARN("Unsupported media type %s/%s.\n", debugstr_guid(&major), debugstr_guid(&subtype));
    return MF_E_INVALIDMEDIATYPE;
}

static HRESULT stream_sink_create(DWORD stream_sink_id, IMFMediaType *media_type, struct media_sink *media_sink,
        struct stream_sink **out)
{
    struct stream_sink *stream_sink;
    enum mp4_codec codec;
    HRESULT hr;

    TRACE("stream_sink_id %#lx, media_type %p, media_sink %p, out %p.\n",
            stream_sink_id, media_type, media_sink, out);

    if (!media_type)
        return E_INVALIDARG;
    if (FAILED(hr = stream_sink_get_codec(media_type, &codec)))
        return hr;

    if (!(stream_sink = calloc(1, sizeof(*stream_sink))))
        return E_OUTOFMEMORY;

    if (FAILED(hr = MFCreateEventQueue(&stream_sink->event_queue)))
    {
        free(stream_sink);
        return hr;
    }

    stream_sink->IMFStreamSink_iface.lpVtbl = &stream_sink_vtbl;
    stream_sink->IMFMediaTypeHandler_iface.lpVtbl = &stream_sink_type_handler_vtbl;
    stream_sink->refcount = 1;
    stream_sink->id = stream_sink_id;
    stream_sink->codec = codec;
    IMFMediaType_AddRef((stream_sink->type = media_type));
    stream_sink->media_sink = media_sink;
    IMFFinalizableMediaSink_AddRef(&media_sink->IMFFinalizableMediaSink_iface);
    stream_sink_parse_media_type(stream_sink);

    TRACE("Created stream sink %p.\n", stream_sink);
    *out = stream_sink;

    return S_OK;
}

static struct stream_sink *media_sink_get_stream_sink_by_id(struct media_sink *media_sink, DWORD id)
{
    struct stream_sink *stream_sink;

    LIST_FOR_EACH_ENTRY(stream_sink, &media_sink->stream_sinks, struct stream_sink, entry)
    {
        if (stream_sink->id == id)
            return stream_sink;
    }

    return NULL;
}

static HRESULT media_sink_queue_stream_event(struct media_sink *media_sink, MediaEventType type)
{
    struct stream_sink *stream_sink;
    HRESULT hr;

    LIST_FOR_EACH_ENTRY(stream_sink, &media_sink->stream_sinks, struct stream_sink, entry)
    {
        if (FAILED(hr = IMFMediaEventQueue_QueueEventParamVar(stream_sink->event_queue, type, &GUID_NULL, S_OK, NULL)))
            return hr;
    }

    return S_OK;
}

static void media_sink_set_presentation_clock(struct media_sink *media_sink, IMFPresentationClock *clock)
{
    if (media_sink->clock)
    {
        IMFPresentationClock_RemoveClockStateSink(media_sink->clock, &media_sink->IMFClockStateSink_iface);
        IMFPresentationClock_Release(media_sink->clock);
    }

    media_sink->clock = clock;
    if (media_sink->clock)
    {
        IMFPresentationClock_AddRef(media_sink->clock);
        IMFPresentationClock_AddClockStateSink(media_sink->clock, &media_sink->IMFClockStateSink_iface);
    }
}

static void stream_sink_remove(struct stream_sink *stream_sink)
{
    list_remove(&stream_sink->entry);
    stream_sink->removed = TRUE;
    IMFMediaEventQueue_Shutdown(stream_sink->event_queue);
    IMFStreamSink_Release(&stream_sink->IMFStreamSink_iface);
}

static HRESULT WINAPI media_sink_QueryInterface(IMFFinalizableMediaSink *iface, REFIID riid, void **obj)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);

    TRACE("iface %p, riid %s, obj %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IMFFinalizableMediaSink) ||
            IsEqualIID(riid, &IID_IMFMediaSink) ||
            IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
    }
    else if (IsEqualGUID(riid, &IID_IMFMediaEventGenerator))
    {
        *obj = &media_sink->IMFMediaEventGenerator_iface;
    }
    else if (IsEqualIID(riid, &IID_IMFClockStateSink))
    {
        *obj = &media_sink->IMFClockStateSink_iface;
    }
    else if (IsEqualIID(riid, &IID_IMFGetService))
    {
        *obj = &media_sink->IMFGetService_iface;
    }
    else
    {
        WARN("Unsupported interface %s.\n", debugstr_guid(riid));
        *obj = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*obj);

    return S_OK;
}

static ULONG WINAPI media_sink_AddRef(IMFFinalizableMediaSink *iface)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    ULONG refcount = InterlockedIncrement(&media_sink->refcount);
    TRACE("iface %p, refcount %lu.\n", iface, refcount);
    return refcount;
}

static ULONG WINAPI media_sink_Release(IMFFinalizableMediaSink *iface)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    ULONG refcount = InterlockedDecrement(&media_sink->refcount);

    TRACE("iface %p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        IMFFinalizableMediaSink_Shutdown(iface);
        IMFMediaEventQueue_Release(media_sink->event_queue);
        IMFByteStream_Release(media_sink->bytestream);
        DeleteCriticalSection(&media_sink->cs);
        free(media_sink);
    }

    return refcount;
}

static HRESULT WINAPI media_sink_GetCharacteristics(IMFFinalizableMediaSink *iface, DWORD *flags)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, flags %p.\n", iface, flags);

    if (!flags)
        return E_POINTER;

    EnterCriticalSection(&media_sink->cs);
    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else
        *flags = MEDIASINK_RATELESS;
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_AddStreamSink(IMFFinalizableMediaSink *iface, DWORD stream_sink_id,
    IMFMediaType *media_type, IMFStreamSink **stream_sink)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    struct stream_sink *object;
    HRESULT hr;

    TRACE("iface %p, stream_sink_id %#lx, media_type %p, stream_sink %p.\n",
            iface, stream_sink_id, media_type, stream_sink);

    if (stream_sink)
        *stream_sink = NULL;

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else if (media_sink->state != STATE_OPENED)
        hr = MF_E_INVALIDREQUEST;
    else if (media_sink_get_stream_sink_by_id(media_sink, stream_sink_id))
        hr = MF_E_STREAMSINK_EXISTS;
    else if (SUCCEEDED(hr = stream_sink_create(stream_sink_id, media_type, media_sink, &object)))
    {
        list_add_tail(&media_sink->stream_sinks, &object->entry);
        if (stream_sink)
            IMFStreamSink_AddRef((*stream_sink = &object->IMFStreamSink_iface));
    }

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_RemoveStreamSink(IMFFinalizableMediaSink *iface, DWORD stream_sink_id)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    struct stream_sink *stream_sink;
    HRESULT hr = S_OK;

    TRACE("iface %p, stream_sink_id %#lx.\n", iface, stream_sink_id);

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else if (media_sink->state != STATE_OPENED)
        hr = MF_E_INVALIDREQUEST;
    else if (!(stream_sink = media_sink_get_stream_sink_by_id(media_sink, stream_sink_id)))
        hr = MF_E_INVALIDSTREAMNUMBER;
    else
        stream_sink_remove(stream_sink);

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_GetStreamSinkCount(IMFFinalizableMediaSink *iface, DWORD *count)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, count %p.\n", iface, count);

    if (!count)
        return E_POINTER;

    EnterCriticalSection(&media_sink->cs);
    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else
        *count = list_count(&media_sink->stream_sinks);
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_GetStreamSinkByIndex(IMFFinalizableMediaSink *iface, DWORD index,
        IMFStreamSink **stream)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    struct stream_sink *stream_sink;
    HRESULT hr = MF_E_INVALIDINDEX;
    DWORD entry_index = 0;

    TRACE("iface %p, index %lu, stream %p.\n", iface, index, stream);

    if (!stream)
        return E_POINTER;

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else
    {
        LIST_FOR_EACH_ENTRY(stream_sink, &media_sink->stream_sinks, struct stream_sink, entry)
        {
            if (entry_index++ == index)
            {
                IMFStreamSink_AddRef((*stream = &stream_sink->IMFStreamSink_iface));
                hr = S_OK;
                break;
            }
        }
    }

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_GetStreamSinkById(IMFFinalizableMediaSink *iface, DWORD stream_sink_id,
        IMFStreamSink **stream)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    struct stream_sink *stream_sink;
    HRESULT hr = MF_E_INVALIDSTREAMNUMBER;

    TRACE("iface %p, stream_sink_id %#lx, stream %p.\n", iface, stream_sink_id, stream);

    if (!stream)
        return E_POINTER;

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else if ((stream_sink = media_sink_get_stream_sink_by_id(media_sink, stream_sink_id)))
    {
        IMFStreamSink_AddRef((*stream = &stream_sink->IMFStreamSink_iface));
        hr = S_OK;
    }

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_SetPresentationClock(IMFFinalizableMediaSink *iface, IMFPresentationClock *clock)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, clock %p.\n", iface, clock);

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else
        media_sink_set_presentation_clock(media_sink, clock);

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_GetPresentationClock(IMFFinalizableMediaSink *iface, IMFPresentationClock **clock)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, clock %p.\n", iface, clock);

    if (!clock)
        return E_POINTER;

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    else if (media_sink->clock)
        IMFPresentationClock_AddRef((*clock = media_sink->clock));
    else
        hr = MF_E_NO_CLOCK;

    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_Shutdown(IMFFinalizableMediaSink *iface)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    struct stream_sink *stream_sink, *next;

    TRACE("iface %p.\n", iface);

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
    {
        LeaveCriticalSection(&media_sink->cs);
        return MF_E_SHUTDOWN;
    }

    media_sink_set_presentation_clock(media_sink, NULL);

    LIST_FOR_EACH_ENTRY_SAFE(stream_sink, next, &media_sink->stream_sinks, struct stream_sink, entry)
        stream_sink_remove(stream_sink);

    IMFMediaEventQueue_Shutdown(media_sink->event_queue);

    media_sink->state = STATE_SHUTDOWN;

    LeaveCriticalSection(&media_sink->cs);

    return S_OK;
}

static HRESULT WINAPI media_sink_BeginFinalize(IMFFinalizableMediaSink *iface, IMFAsyncCallback *callback, IUnknown *state)
{
    struct media_sink *media_sink = impl_from_IMFFinalizableMediaSink(iface);
    IMFAsyncResult *result;
    HRESULT hr, status = S_OK;

    TRACE("iface %p, callback %p, state %p.\n", iface, callback, state);

    EnterCriticalSection(&media_sink->cs);

    if (media_sink->state == STATE_SHUTDOWN)
    {
        LeaveCriticalSection(&media_sink->cs);
        return MF_E_SHUTDOWN;
    }

    if (media_sink->state != STATE_FINALIZED)
    {
        if (FAILED(status = media_sink_finalize(media_sink)))
            WARN("Failed to finalize, hr %#lx.\n", status);
        IMFByteStream_Close(media_sink->bytestream);
        media_sink->state = STATE_FINALIZED;
    }

    LeaveCriticalSection(&media_sink->cs);

    if (!callback)
        return S_OK;

    if (FAILED(hr = MFCreateAsyncResult(NULL, callback, state, &result)))
        return hr;
    IMFAsyncResult_SetStatus(result, status);
    hr = MFPutWorkItemEx(MFASYNC_CALLBACK_QUEUE_STANDARD, result);
    IMFAsyncResult_Release(result);

    return hr;
}

static HRESULT WINAPI media_sink_EndFinalize(IMFFinalizableMediaSink *iface, IMFAsyncResult *result)
{
    TRACE("iface %p, result %p.\n", iface, result);

    return result ? IMFAsyncResult_GetStatus(result) : E_INVALIDARG;
}

static const IMFFinalizableMediaSinkVtbl media_sink_vtbl =
{
    media_sink_QueryInterface,
    media_sink_AddRef,
    media_sink_Release,
    media_sink_GetCharacteristics,
    media_sink_AddStreamSink,
    media_sink_RemoveStreamSink,
    media_sink_GetStreamSinkCount,
    media_sink_GetStreamSinkByIndex,
    media_sink_GetStreamSinkById,
    media_sink_SetPresentationClock,
    media_sink_GetPresentationClock,
    media_sink_Shutdown,
    media_sink_BeginFinalize,
    media_sink_EndFinalize,
};

static HRESULT WINAPI media_sink_event_QueryInterface(IMFMediaEventGenerator *iface, REFIID riid, void **obj)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);
    return IMFFinalizableMediaSink_QueryInterface(&media_sink->IMFFinalizableMediaSink_iface, riid, obj);
}

static ULONG WINAPI media_sink_event_AddRef(IMFMediaEventGenerator *iface)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);
    return IMFFinalizableMediaSink_AddRef(&media_sink->IMFFinalizableMediaSink_iface);
}

static ULONG WINAPI media_sink_event_Release(IMFMediaEventGenerator *iface)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);
    return IMFFinalizableMediaSink_Release(&media_sink->IMFFinalizableMediaSink_iface);
}

static HRESULT WINAPI media_sink_event_GetEvent(IMFMediaEventGenerator *iface, DWORD flags, IMFMediaEvent **event)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);

    TRACE("iface %p, flags %#lx, event %p.\n", iface, flags, event);

    return IMFMediaEventQueue_GetEvent(media_sink->event_queue, flags, event);
}

static HRESULT WINAPI media_sink_event_BeginGetEvent(IMFMediaEventGenerator *iface, IMFAsyncCallback *callback,
        IUnknown *state)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);

    TRACE("iface %p, callback %p, state %p.\n", iface, callback, state);

    return IMFMediaEventQueue_BeginGetEvent(media_sink->event_queue, callback, state);
}

static HRESULT WINAPI media_sink_event_EndGetEvent(IMFMediaEventGenerator *iface, IMFAsyncResult *result,
        IMFMediaEvent **event)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);

    TRACE("iface %p, result %p, event %p.\n", iface, result, event);

    return IMFMediaEventQueue_EndGetEvent(media_sink->event_queue, result, event);
}

static HRESULT WINAPI media_sink_event_QueueEvent(IMFMediaEventGenerator *iface, MediaEventType event_type,
        REFGUID ext_type, HRESULT hr, const PROPVARIANT *value)
{
    struct media_sink *media_sink = impl_from_IMFMediaEventGenerator(iface);

    TRACE("iface %p, event_type %lu, ext_type %s, hr %#lx, value %p.\n",
            iface, event_type, debugstr_guid(ext_type), hr, value);

    return IMFMediaEventQueue_QueueEventParamVar(media_sink->event_queue, event_type, ext_type, hr, value);
}

static const IMFMediaEventGeneratorVtbl media_sink_event_vtbl =
{
    media_sink_event_QueryInterface,
    media_sink_event_AddRef,
    media_sink_event_Release,
    media_sink_event_GetEvent,
    media_sink_event_BeginGetEvent,
    media_sink_event_EndGetEvent,
    media_sink_event_QueueEvent,
};

static HRESULT WINAPI media_sink_clock_sink_QueryInterface(IMFClockStateSink *iface, REFIID riid, void **obj)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    return IMFFinalizableMediaSink_QueryInterface(&media_sink->IMFFinalizableMediaSink_iface, riid, obj);
}

static ULONG WINAPI media_sink_clock_sink_AddRef(IMFClockStateSink *iface)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    return IMFFinalizableMediaSink_AddRef(&media_sink->IMFFinalizableMediaSink_iface);
}

static ULONG WINAPI media_sink_clock_sink_Release(IMFClockStateSink *iface)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    return IMFFinalizableMediaSink_Release(&media_sink->IMFFinalizableMediaSink_iface);
}

static HRESULT media_sink_start(struct media_sink *media_sink)
{
    HRESULT hr;

    if (media_sink->state == STATE_SHUTDOWN)
        return MF_E_SHUTDOWN;
    if (media_sink->state == STATE_FINALIZED)
        return MF_E_INVALIDREQUEST;

    if (FAILED(hr = media_sink_write_header(media_sink)))
        return hr;

    media_sink->state = STATE_STARTED;
    if (FAILED(hr = media_sink_queue_stream_event(media_sink, MEStreamSinkStarted)))
        return hr;
    return media_sink_queue_stream_event(media_sink, MEStreamSinkRequestSample);
}

static HRESULT media_sink_change_state(struct media_sink *media_sink, int state, MediaEventType event)
{
    if (media_sink->state == STATE_SHUTDOWN)
        return MF_E_SHUTDOWN;
    if (media_sink->state == STATE_FINALIZED)
        return MF_E_INVALIDREQUEST;

    media_sink->state = state;
    return media_sink_queue_stream_event(media_sink, event);
}

static HRESULT WINAPI media_sink_clock_sink_OnClockStart(IMFClockStateSink *iface, MFTIME systime, LONGLONG offset)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    HRESULT hr;

    TRACE("iface %p, systime %s, offset %s.\n", iface, debugstr_time(systime), debugstr_time(offset));

    EnterCriticalSection(&media_sink->cs);
    hr = media_sink_start(media_sink);
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_clock_sink_OnClockStop(IMFClockStateSink *iface, MFTIME systime)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    HRESULT hr;

    TRACE("iface %p, systime %s.\n", iface, debugstr_time(systime));

    EnterCriticalSection(&media_sink->cs);
    hr = media_sink_change_state(media_sink, STATE_STOPPED, MEStreamSinkStopped);
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_clock_sink_OnClockPause(IMFClockStateSink *iface, MFTIME systime)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    HRESULT hr;

    TRACE("iface %p, systime %s.\n", iface, debugstr_time(systime));

    EnterCriticalSection(&media_sink->cs);
    hr = media_sink_change_state(media_sink, STATE_PAUSED, MEStreamSinkPaused);
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_clock_sink_OnClockRestart(IMFClockStateSink *iface, MFTIME systime)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    HRESULT hr;

    TRACE("iface %p, systime %s.\n", iface, debugstr_time(systime));

    EnterCriticalSection(&media_sink->cs);
    hr = media_sink_start(media_sink);
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static HRESULT WINAPI media_sink_clock_sink_OnClockSetRate(IMFClockStateSink *iface, MFTIME systime, float rate)
{
    struct media_sink *media_sink = impl_from_IMFClockStateSink(iface);
    HRESULT hr = S_OK;

    TRACE("iface %p, systime %s, rate %f.\n", iface, debugstr_time(systime), rate);

    EnterCriticalSection(&media_sink->cs);
    if (media_sink->state == STATE_SHUTDOWN)
        hr = MF_E_SHUTDOWN;
    LeaveCriticalSection(&media_sink->cs);

    return hr;
}

static const IMFClockStateSinkVtbl media_sink_clock_sink_vtbl =
{
    media_sink_clock_sink_QueryInterface,
    media_sink_clock_sink_AddRef,
    media_sink_clock_sink_Release,
    media_sink_clock_sink_OnClockStart,
    media_sink_clock_sink_OnClockStop,
    media_sink_clock_sink_OnClockPause,
    media_sink_clock_sink_OnClockRestart,
    media_sink_clock_sink_OnClockSetRate,
};

static HRESULT WINAPI media_sink_get_service_QueryInterface(IMFGetService *iface, REFIID riid, void **obj)
{
    struct media_sink *media_sink = impl_from_IMFGetService(iface);
    return IMFFinalizableMediaSink_QueryInterface(&media_sink->IMFFinalizableMediaSink_iface, riid, obj);
}

static ULONG WINAPI media_sink_get_service_AddRef(IMFGetService *iface)
{
    struct media_sink *media_sink = impl_from_IMFGetService(iface);
    return IMFFinalizableMediaSink_AddRef(&media_sink->IMFFinalizableMediaSink_iface);
}

static ULONG WINAPI media_sink_get_service_Release(IMFGetService *iface)
{
    struct media_sink *media_sink = impl_from_IMFGetService(iface);
    return IMFFinalizableMediaSink_Release(&media_sink->IMFFinalizableMediaSink_iface);
}

static HRESULT WINAPI media_sink_get_service_GetService(IMFGetService *iface, REFGUID service, REFIID riid, void **obj)
{
    TRACE("iface %p, service %s, riid %s, obj %p.\n", iface, debugstr_guid(service), debugstr_guid(riid), obj);

    if (!obj)
        return E_POINTER;
    *obj = NULL;

    /* TODO: no sink services are exposed. */
    return MF_E_UNSUPPORTED_SERVICE;
}

static const IMFGetServiceVtbl media_sink_get_service_vtbl =
{
    media_sink_get_service_QueryInterface,
    media_sink_get_service_AddRef,
    media_sink_get_service_Release,
    media_sink_get_service_GetService,
};

HRESULT mpeg4_sink_create(IMFByteStream *bytestream, IMFMediaType *video_type, IMFMediaType *audio_type,
        IMFMediaSink **out)
{
    struct media_sink *media_sink;
    HRESULT hr;

    TRACE("bytestream %p, video_type %p, audio_type %p, out %p.\n", bytestream, video_type, audio_type, out);

    if (!bytestream || !out)
        return E_POINTER;

    if (!(media_sink = calloc(1, sizeof(*media_sink))))
        return E_OUTOFMEMORY;

    if (FAILED(hr = MFCreateEventQueue(&media_sink->event_queue)))
    {
        free(media_sink);
        return hr;
    }

    media_sink->IMFFinalizableMediaSink_iface.lpVtbl = &media_sink_vtbl;
    media_sink->IMFMediaEventGenerator_iface.lpVtbl = &media_sink_event_vtbl;
    media_sink->IMFClockStateSink_iface.lpVtbl = &media_sink_clock_sink_vtbl;
    media_sink->IMFGetService_iface.lpVtbl = &media_sink_get_service_vtbl;
    media_sink->refcount = 1;
    media_sink->state = STATE_OPENED;
    InitializeCriticalSection(&media_sink->cs);
    IMFByteStream_AddRef((media_sink->bytestream = bytestream));
    list_init(&media_sink->stream_sinks);

    if (video_type && FAILED(hr = IMFFinalizableMediaSink_AddStreamSink(&media_sink->IMFFinalizableMediaSink_iface,
            1, video_type, NULL)))
    {
        IMFFinalizableMediaSink_Shutdown(&media_sink->IMFFinalizableMediaSink_iface);
        IMFFinalizableMediaSink_Release(&media_sink->IMFFinalizableMediaSink_iface);
        return hr;
    }
    if (audio_type && FAILED(hr = IMFFinalizableMediaSink_AddStreamSink(&media_sink->IMFFinalizableMediaSink_iface,
            2, audio_type, NULL)))
    {
        IMFFinalizableMediaSink_Shutdown(&media_sink->IMFFinalizableMediaSink_iface);
        IMFFinalizableMediaSink_Release(&media_sink->IMFFinalizableMediaSink_iface);
        return hr;
    }

    TRACE("Created media sink %p.\n", media_sink);
    *out = (IMFMediaSink *)&media_sink->IMFFinalizableMediaSink_iface;

    return S_OK;
}
