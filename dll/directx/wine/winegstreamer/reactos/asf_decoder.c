/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decoding of compressed ASF streams through FFmpeg
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "gst_private.h"
#include "asf_decoder.h"

#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>

#include <ffmpeg_runtime.h>

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

static void (*p_av_channel_layout_default)(AVChannelLayout *ch_layout, int nb_channels);
static AVFrame *(*p_av_frame_alloc)(void);
static void (*p_av_frame_free)(AVFrame **frame);
static void (*p_av_frame_unref)(AVFrame *frame);
static void *(*p_av_mallocz)(size_t size);
static AVPacket *(*p_av_packet_alloc)(void);
static void (*p_av_packet_free)(AVPacket **pkt);
static AVCodecContext *(*p_avcodec_alloc_context3)(const AVCodec *codec);
static const AVCodec *(*p_avcodec_find_decoder)(enum AVCodecID id);
static void (*p_avcodec_flush_buffers)(AVCodecContext *avctx);
static void (*p_avcodec_free_context)(AVCodecContext **avctx);
static int (*p_avcodec_open2)(AVCodecContext *avctx, const AVCodec *codec, AVDictionary **options);
static int (*p_avcodec_receive_frame)(AVCodecContext *avctx, AVFrame *frame);
static int (*p_avcodec_send_packet)(AVCodecContext *avctx, const AVPacket *avpkt);

struct asf_decoder
{
    AVCodecContext *context;
    AVPacket *packet;
    AVFrame *frame;
    struct wg_format output;
    BYTE *input;
    DWORD input_capacity;
};

static INIT_ONCE ffmpeg_once = INIT_ONCE_STATIC_INIT;
static BOOL ffmpeg_loaded;

static BOOL CALLBACK load_ffmpeg(INIT_ONCE *once, void *param, void **context)
{
    static PCWSTR const libraries[] =
    {
        FFMPEG_RUNTIME_LIBRARY("avutil", LIBAVUTIL_VERSION_MAJOR),
        FFMPEG_RUNTIME_LIBRARY("avcodec", LIBAVCODEC_VERSION_MAJOR),
    };
#define ASF_FFMPEG_IMPORT(name) { #name, (PVOID *)&p_##name }
    static const FFMPEG_RUNTIME_IMPORT imports[] =
    {
        ASF_FFMPEG_IMPORT(av_channel_layout_default),
        ASF_FFMPEG_IMPORT(av_frame_alloc),
        ASF_FFMPEG_IMPORT(av_frame_free),
        ASF_FFMPEG_IMPORT(av_frame_unref),
        ASF_FFMPEG_IMPORT(av_mallocz),
        ASF_FFMPEG_IMPORT(av_packet_alloc),
        ASF_FFMPEG_IMPORT(av_packet_free),
        ASF_FFMPEG_IMPORT(avcodec_alloc_context3),
        ASF_FFMPEG_IMPORT(avcodec_find_decoder),
        ASF_FFMPEG_IMPORT(avcodec_flush_buffers),
        ASF_FFMPEG_IMPORT(avcodec_free_context),
        ASF_FFMPEG_IMPORT(avcodec_open2),
        ASF_FFMPEG_IMPORT(avcodec_receive_frame),
        ASF_FFMPEG_IMPORT(avcodec_send_packet),
    };
#undef ASF_FFMPEG_IMPORT

    ffmpeg_loaded = FFmpegRuntimeBind(libraries, ARRAYSIZE(libraries), imports, ARRAYSIZE(imports));
    if (!ffmpeg_loaded)
        WARN("FFmpeg is not available; compressed streams cannot be decoded.\n");
    return TRUE;
}

static BOOL ffmpeg_available(void)
{
    InitOnceExecuteOnce(&ffmpeg_once, load_ffmpeg, NULL, NULL);
    return ffmpeg_loaded;
}

static enum AVCodecID get_codec_id(const struct wg_format *codec)
{
    if (codec->major_type == WG_MAJOR_TYPE_VIDEO_WMV)
    {
        switch (codec->u.video.format)
        {
            case WG_VIDEO_FORMAT_WMV1: return AV_CODEC_ID_WMV1;
            case WG_VIDEO_FORMAT_WMV2: return AV_CODEC_ID_WMV2;
            case WG_VIDEO_FORMAT_WMV3: return AV_CODEC_ID_WMV3;
            /* TODO: decode WMVA and WVC1 streams */
            default: return AV_CODEC_ID_NONE;
        }
    }
    if (codec->major_type == WG_MAJOR_TYPE_AUDIO_WMA)
    {
        switch (codec->u.audio.version)
        {
            case 1: return AV_CODEC_ID_WMAV1;
            case 2: return AV_CODEC_ID_WMAV2;
            /* TODO: decode WMA Pro and WMA Lossless streams */
            default: return AV_CODEC_ID_NONE;
        }
    }
    return AV_CODEC_ID_NONE;
}

static BOOL output_supported(const struct wg_format *codec, const struct wg_format *output)
{
    if (codec->major_type == WG_MAJOR_TYPE_VIDEO_WMV)
    {
        if (output->major_type != WG_MAJOR_TYPE_VIDEO
                || output->u.video.width != codec->u.video.width
                || abs(output->u.video.height) != abs(codec->u.video.height))
            return FALSE;
        switch (output->u.video.format)
        {
            case WG_VIDEO_FORMAT_BGRA:
            case WG_VIDEO_FORMAT_BGRx:
            case WG_VIDEO_FORMAT_BGR:
            case WG_VIDEO_FORMAT_RGB15:
            case WG_VIDEO_FORMAT_RGB16:
            case WG_VIDEO_FORMAT_RGBA:
            case WG_VIDEO_FORMAT_AYUV:
            case WG_VIDEO_FORMAT_I420:
            case WG_VIDEO_FORMAT_NV12:
            case WG_VIDEO_FORMAT_UYVY:
            case WG_VIDEO_FORMAT_YUY2:
            case WG_VIDEO_FORMAT_YV12:
            case WG_VIDEO_FORMAT_YVYU:
                return TRUE;
            default:
                /* TODO: convert decoded video to P010 */
                return FALSE;
        }
    }

    if (output->major_type != WG_MAJOR_TYPE_AUDIO
            || output->u.audio.channels != codec->u.audio.channels
            || output->u.audio.rate != codec->u.audio.rate)
    {
        /* TODO: resample and remix decoded audio to the requested layout */
        return FALSE;
    }
    switch (output->u.audio.format)
    {
        case WG_AUDIO_FORMAT_U8:
        case WG_AUDIO_FORMAT_S16LE:
        case WG_AUDIO_FORMAT_S32LE:
        case WG_AUDIO_FORMAT_F32LE:
            return TRUE;
        default:
            /* TODO: convert decoded audio to S24LE and F64LE */
            return FALSE;
    }
}

HRESULT asf_decoder_create(const struct wg_format *codec, const struct wg_format *output,
        struct asf_decoder **out)
{
    enum AVCodecID codec_id = get_codec_id(codec);
    const AVCodec *av_codec;
    struct asf_decoder *decoder;
    const unsigned char *codec_data;
    uint32_t codec_data_len;
    int ret;

    *out = NULL;

    if (codec_id == AV_CODEC_ID_NONE || !output_supported(codec, output))
        return VFW_E_TYPE_NOT_ACCEPTED;
    if (!ffmpeg_available())
        return E_NOTIMPL;
    if (!(av_codec = p_avcodec_find_decoder(codec_id)))
    {
        WARN("FFmpeg has no decoder for codec %u.\n", codec_id);
        return E_NOTIMPL;
    }

    if (!(decoder = calloc(1, sizeof(*decoder))))
        return E_OUTOFMEMORY;
    decoder->output = *output;
    if (!(decoder->context = p_avcodec_alloc_context3(av_codec))
            || !(decoder->packet = p_av_packet_alloc())
            || !(decoder->frame = p_av_frame_alloc()))
    {
        asf_decoder_destroy(decoder);
        return E_OUTOFMEMORY;
    }

    if (codec->major_type == WG_MAJOR_TYPE_VIDEO_WMV)
    {
        decoder->context->width = codec->u.video.width;
        decoder->context->height = abs(codec->u.video.height);
        codec_data = codec->u.video.codec_data;
        codec_data_len = codec->u.video.codec_data_len;
    }
    else
    {
        decoder->context->sample_rate = codec->u.audio.rate;
        decoder->context->bit_rate = codec->u.audio.bitrate;
        decoder->context->block_align = codec->u.audio.block_align;
        decoder->context->bits_per_coded_sample = codec->u.audio.depth;
        p_av_channel_layout_default(&decoder->context->ch_layout, codec->u.audio.channels);
        codec_data = codec->u.audio.codec_data;
        codec_data_len = codec->u.audio.codec_data_len;
    }

    if (codec_data_len)
    {
        if (!(decoder->context->extradata = p_av_mallocz(codec_data_len + AV_INPUT_BUFFER_PADDING_SIZE)))
        {
            asf_decoder_destroy(decoder);
            return E_OUTOFMEMORY;
        }
        memcpy(decoder->context->extradata, codec_data, codec_data_len);
        decoder->context->extradata_size = codec_data_len;
    }

    if ((ret = p_avcodec_open2(decoder->context, av_codec, NULL)) < 0)
    {
        WARN("Failed to open the decoder for codec %u, error %d.\n", codec_id, ret);
        asf_decoder_destroy(decoder);
        return E_FAIL;
    }

    *out = decoder;
    return S_OK;
}

void asf_decoder_destroy(struct asf_decoder *decoder)
{
    if (!decoder)
        return;
    p_av_frame_free(&decoder->frame);
    p_av_packet_free(&decoder->packet);
    p_avcodec_free_context(&decoder->context);
    free(decoder->input);
    free(decoder);
}

void asf_decoder_flush(struct asf_decoder *decoder)
{
    p_avcodec_flush_buffers(decoder->context);
}

static BYTE clip_byte(int value)
{
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

static void yuv_to_rgb(BYTE y, BYTE u, BYTE v, BYTE *r, BYTE *g, BYTE *b)
{
    int c = 298 * (y - 16), d = u - 128, e = v - 128;

    *r = clip_byte((c + 409 * e + 128) >> 8);
    *g = clip_byte((c - 100 * d - 208 * e + 128) >> 8);
    *b = clip_byte((c + 516 * d + 128) >> 8);
}

static DWORD align4(DWORD value)
{
    return (value + 3) & ~3u;
}

static DWORD video_frame_size(const struct wg_format *format)
{
    DWORD width = format->u.video.width, height = abs(format->u.video.height);

    switch (format->u.video.format)
    {
        case WG_VIDEO_FORMAT_BGRA:
        case WG_VIDEO_FORMAT_BGRx:
        case WG_VIDEO_FORMAT_RGBA:
        case WG_VIDEO_FORMAT_AYUV:
            return width * 4 * height;
        case WG_VIDEO_FORMAT_BGR:
            return align4(width * 3) * height;
        case WG_VIDEO_FORMAT_I420:
        case WG_VIDEO_FORMAT_YV12:
            return align4(width) * ((height + 1) & ~1u) + 2 * align4((width + 1) / 2) * ((height + 1) / 2);
        case WG_VIDEO_FORMAT_NV12:
            return align4(width) * ((height + 1) & ~1u) + align4(width) * ((height + 1) / 2);
        default:
            return align4(width * 2) * height;
    }
}

static void convert_packed_row(const struct wg_format *format, const AVFrame *frame, DWORD row, BYTE *dst)
{
    const BYTE *y = frame->data[0] + row * frame->linesize[0];
    const BYTE *u = frame->data[1] + (row / 2) * frame->linesize[1];
    const BYTE *v = frame->data[2] + (row / 2) * frame->linesize[2];
    DWORD x, width = format->u.video.width;
    BYTE r, g, b;
    WORD pixel;

    for (x = 0; x < width; ++x)
    {
        BYTE yy = y[x], uu = u[x / 2], vv = v[x / 2];

        switch (format->u.video.format)
        {
            case WG_VIDEO_FORMAT_BGRA:
            case WG_VIDEO_FORMAT_BGRx:
                yuv_to_rgb(yy, uu, vv, &r, &g, &b);
                dst[x * 4] = b;
                dst[x * 4 + 1] = g;
                dst[x * 4 + 2] = r;
                dst[x * 4 + 3] = 0xff;
                break;
            case WG_VIDEO_FORMAT_RGBA:
                yuv_to_rgb(yy, uu, vv, &r, &g, &b);
                dst[x * 4] = r;
                dst[x * 4 + 1] = g;
                dst[x * 4 + 2] = b;
                dst[x * 4 + 3] = 0xff;
                break;
            case WG_VIDEO_FORMAT_AYUV:
                dst[x * 4] = vv;
                dst[x * 4 + 1] = uu;
                dst[x * 4 + 2] = yy;
                dst[x * 4 + 3] = 0xff;
                break;
            case WG_VIDEO_FORMAT_BGR:
                yuv_to_rgb(yy, uu, vv, &r, &g, &b);
                dst[x * 3] = b;
                dst[x * 3 + 1] = g;
                dst[x * 3 + 2] = r;
                break;
            case WG_VIDEO_FORMAT_RGB15:
                yuv_to_rgb(yy, uu, vv, &r, &g, &b);
                pixel = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
                memcpy(dst + x * 2, &pixel, sizeof(pixel));
                break;
            case WG_VIDEO_FORMAT_RGB16:
                yuv_to_rgb(yy, uu, vv, &r, &g, &b);
                pixel = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
                memcpy(dst + x * 2, &pixel, sizeof(pixel));
                break;
            case WG_VIDEO_FORMAT_YUY2:
                dst[x * 2] = yy;
                dst[x * 2 + 1] = (x & 1) ? vv : uu;
                break;
            case WG_VIDEO_FORMAT_UYVY:
                dst[x * 2] = (x & 1) ? vv : uu;
                dst[x * 2 + 1] = yy;
                break;
            case WG_VIDEO_FORMAT_YVYU:
                dst[x * 2] = yy;
                dst[x * 2 + 1] = (x & 1) ? uu : vv;
                break;
            default:
                assert(0);
                return;
        }
    }
}

static void copy_plane(BYTE *dst, DWORD dst_stride, const BYTE *src, int src_stride, DWORD width, DWORD rows)
{
    DWORD row;

    for (row = 0; row < rows; ++row)
        memcpy(dst + row * dst_stride, src + row * src_stride, width);
}

static HRESULT convert_video(struct asf_decoder *decoder, const AVFrame *frame, BYTE **output, DWORD *output_size)
{
    const struct wg_format *format = &decoder->output;
    DWORD width = format->u.video.width, height = abs(format->u.video.height);
    DWORD size = video_frame_size(format), row, stride, chroma_stride;
    BYTE *data;

    if (frame->format != AV_PIX_FMT_YUV420P && frame->format != AV_PIX_FMT_YUVJ420P)
    {
        /* TODO: convert decoder pixel formats other than 4:2:0 planar */
        WARN("Unsupported decoded pixel format %d.\n", frame->format);
        return E_NOTIMPL;
    }
    if ((DWORD)frame->width != width || (DWORD)frame->height != height)
    {
        /* FIXME: decoded frames are expected at the stream size; size changes are not followed */
        WARN("Decoded frame size %dx%d does not match %lux%lu.\n", frame->width, frame->height, width, height);
        return E_FAIL;
    }
    if (!(data = calloc(1, size)))
        return E_OUTOFMEMORY;

    switch (format->u.video.format)
    {
        case WG_VIDEO_FORMAT_I420:
        case WG_VIDEO_FORMAT_YV12:
        {
            BOOL yv12 = format->u.video.format == WG_VIDEO_FORMAT_YV12;
            BYTE *chroma = data + align4(width) * ((height + 1) & ~1u);

            chroma_stride = align4((width + 1) / 2);
            copy_plane(data, align4(width), frame->data[0], frame->linesize[0], width, height);
            copy_plane(chroma, chroma_stride, frame->data[yv12 ? 2 : 1], frame->linesize[yv12 ? 2 : 1],
                    (width + 1) / 2, (height + 1) / 2);
            copy_plane(chroma + chroma_stride * ((height + 1) / 2), chroma_stride,
                    frame->data[yv12 ? 1 : 2], frame->linesize[yv12 ? 1 : 2], (width + 1) / 2, (height + 1) / 2);
            break;
        }

        case WG_VIDEO_FORMAT_NV12:
        {
            BYTE *chroma = data + align4(width) * ((height + 1) & ~1u);
            DWORD x;

            copy_plane(data, align4(width), frame->data[0], frame->linesize[0], width, height);
            for (row = 0; row < (height + 1) / 2; ++row)
            {
                for (x = 0; x < (width + 1) / 2; ++x)
                {
                    chroma[row * align4(width) + x * 2] = frame->data[1][row * frame->linesize[1] + x];
                    chroma[row * align4(width) + x * 2 + 1] = frame->data[2][row * frame->linesize[2] + x];
                }
            }
            break;
        }

        default:
            stride = size / height;
            for (row = 0; row < height; ++row)
            {
                DWORD dst_row = format->u.video.height < 0 ? height - 1 - row : row;
                convert_packed_row(format, frame, row, data + dst_row * stride);
            }
            break;
    }

    *output = data;
    *output_size = size;
    return S_OK;
}

static float read_sample(const AVFrame *frame, int channel, int index, int channels)
{
    switch (frame->format)
    {
        case AV_SAMPLE_FMT_FLTP: return ((const float *)frame->extended_data[channel])[index];
        case AV_SAMPLE_FMT_FLT: return ((const float *)frame->extended_data[0])[index * channels + channel];
        case AV_SAMPLE_FMT_S16P: return ((const INT16 *)frame->extended_data[channel])[index] / 32768.0f;
        case AV_SAMPLE_FMT_S16: return ((const INT16 *)frame->extended_data[0])[index * channels + channel] / 32768.0f;
        default:
            assert(0);
            return 0.0f;
    }
}

static HRESULT convert_audio(struct asf_decoder *decoder, const AVFrame *frame, BYTE **output, DWORD *output_size)
{
    const struct wg_format *format = &decoder->output;
    int channels = format->u.audio.channels, i, c;
    DWORD sample_size, size, offset;
    BYTE *data;

    if (frame->format != AV_SAMPLE_FMT_FLTP && frame->format != AV_SAMPLE_FMT_FLT
            && frame->format != AV_SAMPLE_FMT_S16P && frame->format != AV_SAMPLE_FMT_S16)
    {
        /* TODO: convert other decoded sample formats */
        WARN("Unsupported decoded sample format %d.\n", frame->format);
        return E_NOTIMPL;
    }
    if (frame->ch_layout.nb_channels != channels)
    {
        WARN("Decoded %d channels, expected %d.\n", frame->ch_layout.nb_channels, channels);
        return E_FAIL;
    }

    switch (format->u.audio.format)
    {
        case WG_AUDIO_FORMAT_U8: sample_size = 1; break;
        case WG_AUDIO_FORMAT_S16LE: sample_size = 2; break;
        default: sample_size = 4; break;
    }
    size = frame->nb_samples * channels * sample_size;
    if (!(data = malloc(size)))
        return E_OUTOFMEMORY;

    offset = 0;
    for (i = 0; i < frame->nb_samples; ++i)
    {
        for (c = 0; c < channels; ++c)
        {
            float value = read_sample(frame, c, i, channels);

            if (value > 1.0f)
                value = 1.0f;
            else if (value < -1.0f)
                value = -1.0f;

            switch (format->u.audio.format)
            {
                case WG_AUDIO_FORMAT_U8:
                    data[offset] = (BYTE)(value * 127.0f + 128.0f);
                    break;
                case WG_AUDIO_FORMAT_S16LE:
                {
                    INT16 sample = (INT16)(value * 32767.0f);
                    memcpy(data + offset, &sample, sizeof(sample));
                    break;
                }
                case WG_AUDIO_FORMAT_S32LE:
                {
                    INT32 sample = (INT32)(value * 2147483647.0);
                    memcpy(data + offset, &sample, sizeof(sample));
                    break;
                }
                default:
                    memcpy(data + offset, &value, sizeof(value));
                    break;
            }
            offset += sample_size;
        }
    }
    assert(offset == size);

    *output = data;
    *output_size = size;
    return S_OK;
}

static HRESULT append_output(BYTE **output, DWORD *output_size, BYTE *data, DWORD size)
{
    BYTE *grown;

    if (!*output)
    {
        *output = data;
        *output_size = size;
        return S_OK;
    }
    if (!(grown = realloc(*output, *output_size + size)))
    {
        free(data);
        return E_OUTOFMEMORY;
    }
    memcpy(grown + *output_size, data, size);
    free(data);
    *output = grown;
    *output_size += size;
    return S_OK;
}

HRESULT asf_decoder_decode(struct asf_decoder *decoder, const BYTE *input, DWORD input_size,
        BYTE **output, DWORD *output_size)
{
    HRESULT hr = S_OK;
    BYTE *data;
    DWORD size;
    int ret;

    *output = NULL;
    *output_size = 0;

    if (input_size + AV_INPUT_BUFFER_PADDING_SIZE > decoder->input_capacity)
    {
        free(decoder->input);
        decoder->input_capacity = input_size + AV_INPUT_BUFFER_PADDING_SIZE;
        if (!(decoder->input = malloc(decoder->input_capacity)))
        {
            decoder->input_capacity = 0;
            return E_OUTOFMEMORY;
        }
    }
    memcpy(decoder->input, input, input_size);
    memset(decoder->input + input_size, 0, AV_INPUT_BUFFER_PADDING_SIZE);

    decoder->packet->data = decoder->input;
    decoder->packet->size = input_size;
    ret = p_avcodec_send_packet(decoder->context, decoder->packet);
    decoder->packet->data = NULL;
    decoder->packet->size = 0;
    if (ret < 0 && ret != AVERROR(EAGAIN))
    {
        WARN("Failed to send %lu bytes to the decoder, error %d.\n", input_size, ret);
        return E_FAIL;
    }

    while (SUCCEEDED(hr) && (ret = p_avcodec_receive_frame(decoder->context, decoder->frame)) >= 0)
    {
        if (decoder->output.major_type == WG_MAJOR_TYPE_VIDEO)
            hr = convert_video(decoder, decoder->frame, &data, &size);
        else
            hr = convert_audio(decoder, decoder->frame, &data, &size);
        p_av_frame_unref(decoder->frame);
        if (SUCCEEDED(hr))
            hr = append_output(output, output_size, data, size);
    }

    if (FAILED(hr))
    {
        free(*output);
        *output = NULL;
        *output_size = 0;
        return hr;
    }
    if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF)
        WARN("Failed to receive a decoded frame, error %d.\n", ret);
    return S_OK;
}
