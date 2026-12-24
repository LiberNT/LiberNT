/*
 * PROJECT:     LiberNT Windows Media Audio decoder
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface of the WMA 1, 2 and 9 Professional codecs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ffmpeg/ffcompat.h"
#include "wmacodec.h"

struct wma_codec
{
    const FFCodec *codec;
    AVCodecContext context;
    AVFrame frame;
    int read;
    int opened;
};

void wma_codec_init_tables(void)
{
    ff_init_sine_windows();
    ff_wmapro_init_static();
}

int wma_codec_create(const struct wma_codec_format *format, struct wma_codec **out)
{
    struct wma_codec *codec;
    int ret = AVERROR(ENOMEM);

    *out = NULL;
    if (!format->channels || format->channels > FF_ARRAY_ELEMS(codec->frame.extended_data)
            || format->sample_rate < 8000 || format->sample_rate > 96000
            || !format->block_align || format->block_align > 1 << 20
            || format->bytes_per_second > INT32_MAX / 8 || format->user_data_size > 1 << 16)
        return AVERROR_INVALIDDATA;

    if (!(codec = calloc(1, sizeof(*codec))))
        return AVERROR(ENOMEM);

    switch (format->version)
    {
        case WMA_CODEC_V1:
            codec->codec = &ff_wmav1_decoder;
            codec->context.codec_id = AV_CODEC_ID_WMAV1;
            break;
        case WMA_CODEC_V2:
            codec->codec = &ff_wmav2_decoder;
            codec->context.codec_id = AV_CODEC_ID_WMAV2;
            break;
        case WMA_CODEC_PRO:
            codec->codec = &ff_wmapro_decoder;
            codec->context.codec_id = AV_CODEC_ID_WMAPRO;
            break;
        default:
            free(codec);
            return AVERROR_INVALIDDATA;
    }

    codec->context.sample_rate = format->sample_rate;
    codec->context.channels = format->channels;
    codec->context.bit_rate = (int64_t)format->bytes_per_second * 8;
    codec->context.block_align = format->block_align;
    codec->context.extradata_size = format->user_data_size;
    codec->frame.channels = format->channels;

    if ((codec->context.priv_data = calloc(1, codec->codec->priv_data_size))
            && (codec->context.extradata = calloc(1, format->user_data_size + 1)))
    {
        if (format->user_data_size)
            memcpy(codec->context.extradata, format->user_data, format->user_data_size);
        codec->opened = 1;
        ret = codec->codec->init(&codec->context);
    }
    if (ret < 0)
    {
        wma_codec_destroy(codec);
        return ret;
    }
    codec->codec->flush(&codec->context);

    *out = codec;
    return 0;
}

void wma_codec_destroy(struct wma_codec *codec)
{
    if (!codec)
        return;
    if (codec->opened)
        codec->codec->close(&codec->context);
    free(codec->context.priv_data);
    free(codec->context.extradata);
    free(codec->frame.buffer);
    free(codec);
}

int wma_codec_decode(struct wma_codec *codec, const uint8_t *data, unsigned int size,
        struct wma_codec_timing *timing)
{
    AVPacket packet = {data, codec->context.block_align};
    int got_frame, ret, stalled = 0;

    timing->lost_samples = timing->stamp_start = timing->stamp_offset = 0;
    if (size != (unsigned int)codec->context.block_align)
        return AVERROR_INVALIDDATA;

    assert(codec->read <= codec->frame.nb_samples);
    if (codec->read == codec->frame.nb_samples)
        codec->read = codec->frame.nb_samples = 0;

    codec->context.lost_samples = codec->context.stamp_start = codec->context.stamp_offset = 0;
    while (packet.size > 0)
    {
        if ((ret = codec->codec->decode(&codec->context, &codec->frame, &got_frame, &packet)) < 0)
            return ret;
        assert(ret <= packet.size);
        if (!ret && ++stalled > 1)
            break;
        if (ret)
            stalled = 0;
        packet.data += ret;
        packet.size -= ret;
    }
    timing->lost_samples = codec->context.lost_samples;
    timing->stamp_start = codec->context.stamp_start;
    timing->stamp_offset = codec->context.stamp_offset;
    return 0;
}

unsigned int wma_codec_get_frame_length(const struct wma_codec *codec)
{
    return codec->context.frame_length;
}

void wma_codec_flush(struct wma_codec *codec)
{
    codec->codec->flush(&codec->context);
    codec->read = codec->frame.nb_samples = 0;
}

unsigned int wma_codec_get_available(const struct wma_codec *codec)
{
    assert(codec->read <= codec->frame.nb_samples);
    return codec->frame.nb_samples - codec->read;
}

unsigned int wma_codec_read(struct wma_codec *codec, float *samples, unsigned int count)
{
    unsigned int channels = codec->frame.channels, i, channel;

    count = FFMIN(count, wma_codec_get_available(codec));
    for (i = 0; i < count; ++i, ++codec->read)
    {
        for (channel = 0; channel < channels; ++channel)
            *samples++ = codec->frame.extended_data[channel][codec->read];
    }
    return count;
}
