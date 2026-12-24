/*
 * PROJECT:     LiberNT Windows Media Audio decoder
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of FFmpeg's support code that its WMA decoders use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define av_cold
#define av_warn_unused_result
#define av_assert0(condition) assert(condition)
#define av_assert2(condition) assert(condition)
#define DECLARE_ALIGNED(alignment, type, name) type name

#define FFMIN(a, b) ((a) > (b) ? (b) : (a))
#define FFMAX(a, b) ((a) > (b) ? (a) : (b))
#define FFSWAP(type, a, b) do { type SWAP_tmp = (b); (b) = (a); (a) = SWAP_tmp; } while (0)
#define FF_ARRAY_ELEMS(array) (sizeof(array) / sizeof((array)[0]))

#define AVERROR(error) (-(error))
#define AVERROR_INVALIDDATA (-0x10000)
#define AVERROR_PATCHWELCOME (-0x10001)
#define AVERROR_NEED_MORE_BITS (-0x10002)

#define av_log(...) do { } while (0)
#define ff_dlog(...) do { } while (0)
#define ff_tlog(...) do { } while (0)
#define avpriv_request_sample(...) do { } while (0)

#define AV_INPUT_BUFFER_PADDING_SIZE 64
#define MIN_CACHE_BITS 25

enum AVCodecID
{
    AV_CODEC_ID_WMAV1 = 1,
    AV_CODEC_ID_WMAV2,
    AV_CODEC_ID_WMAPRO,
};

typedef struct AVFrame
{
    int channels;
    int nb_samples;
    int capacity;
    float *buffer;
    float *extended_data[8];
} AVFrame;

typedef struct AVPacket
{
    const uint8_t *data;
    int size;
} AVPacket;

typedef struct AVCodecContext
{
    void *priv_data;
    enum AVCodecID codec_id;
    int sample_rate;
    int channels;
    int64_t bit_rate;
    int block_align;
    uint8_t *extradata;
    int extradata_size;
    int frame_length;
    int skip_samples;
    int lost_samples;    /* that a new start in the middle of a stream leaves out */
    int stamp_offset;    /* from the first sample of a packet to the sample its time belongs to */
    int stamp_start;     /* samples of a packet that come before its time applies */
} AVCodecContext;

typedef struct FFCodec
{
    int priv_data_size;
    int (*init)(AVCodecContext *avctx);
    int (*close)(AVCodecContext *avctx);
    int (*decode)(AVCodecContext *avctx, AVFrame *frame, int *got_frame, AVPacket *packet);
    void (*flush)(AVCodecContext *avctx);
} FFCodec;

extern const FFCodec ff_wmav1_decoder;
extern const FFCodec ff_wmav2_decoder;
extern const FFCodec ff_wmapro_decoder;

/* Makes room for nb_samples samples of every channel and keeps the ones already there. */
int ff_reserve_samples(AVFrame *frame, int nb_samples);

void ff_wma_init_static(void);
void ff_wmapro_init_static(void);

static inline void *av_malloc_array(size_t count, size_t size)
{
    return calloc(count, size);
}

static inline void av_freep(void *pointer)
{
    void **target = pointer;

    free(*target);
    *target = NULL;
}

static inline int av_log2(unsigned int value)
{
    int result = 0;

    while (value >>= 1)
        ++result;
    return result;
}

static inline int av_popcount(uint32_t value)
{
    int count = 0;

    for (; value; value &= value - 1)
        ++count;
    return count;
}

static inline int av_clip(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static inline uint32_t av_float2int(float value)
{
    uint32_t result;

    memcpy(&result, &value, sizeof(result));
    return result;
}

static inline double ff_exp10(double value)
{
    return pow(10.0, value);
}

static inline unsigned int AV_RL16(const uint8_t *data)
{
    return data[0] | data[1] << 8;
}

static inline uint32_t AV_RL32(const uint8_t *data)
{
    return data[0] | data[1] << 8 | data[2] << 16 | (uint32_t)data[3] << 24;
}

static inline void AV_WN32A(void *data, uint32_t value)
{
    memcpy(data, &value, sizeof(value));
}

/* Bits past the end of the buffer read as zero, and get_bits_left turns negative. */
typedef struct GetBitContext
{
    const uint8_t *buffer;
    int index;
    int size_in_bits;
} GetBitContext;

static inline int init_get_bits(GetBitContext *gb, const uint8_t *buffer, int bit_size)
{
    assert(bit_size >= 0);
    gb->buffer = buffer;
    gb->index = 0;
    gb->size_in_bits = bit_size;
    return 0;
}

static inline int init_get_bits8(GetBitContext *gb, const uint8_t *buffer, int byte_size)
{
    if (byte_size < 0 || byte_size > INT32_MAX / 8)
        return AVERROR_INVALIDDATA;
    return init_get_bits(gb, buffer, byte_size * 8);
}

static inline int get_bits_count(const GetBitContext *gb)
{
    return gb->index;
}

static inline int get_bits_left(const GetBitContext *gb)
{
    return gb->size_in_bits - gb->index;
}

static inline void skip_bits_long(GetBitContext *gb, int count)
{
    int limit = gb->size_in_bits + 64;

    gb->index = count > limit - gb->index ? limit : FFMAX(gb->index + count, 0);
}

static inline void skip_bits(GetBitContext *gb, int count)
{
    skip_bits_long(gb, count);
}

static inline unsigned int show_bits_long(const GetBitContext *gb, int count)
{
    int byte = gb->index >> 3, size = (gb->size_in_bits + 7) >> 3, left = get_bits_left(gb), i;
    uint64_t cache = 0;

    assert(count >= 0 && count <= 32);
    if (!count || left <= 0)
        return 0;
    for (i = 0; i < 5; ++i)
        cache = cache << 8 | (byte + i < size ? gb->buffer[byte + i] : 0);
    cache = (cache >> (40 - (gb->index & 7) - count)) & (((uint64_t)1 << count) - 1);
    if (left < count)
        cache &= ~(((uint64_t)1 << (count - left)) - 1);
    return (unsigned int)cache;
}

static inline unsigned int show_bits(const GetBitContext *gb, int count)
{
    return show_bits_long(gb, count);
}

static inline unsigned int get_bits_long(GetBitContext *gb, int count)
{
    unsigned int value = show_bits_long(gb, count);

    skip_bits_long(gb, count);
    return value;
}

static inline unsigned int get_bits(GetBitContext *gb, int count)
{
    return get_bits_long(gb, count);
}

static inline unsigned int get_bitsz(GetBitContext *gb, int count)
{
    return get_bits_long(gb, count);
}

static inline unsigned int get_bits1(GetBitContext *gb)
{
    return get_bits_long(gb, 1);
}

static inline int get_sbits(GetBitContext *gb, int count)
{
    unsigned int value = get_bits_long(gb, count);

    return (int)(value << (32 - count)) >> (32 - count);
}

static inline void align_get_bits(GetBitContext *gb)
{
    skip_bits_long(gb, -gb->index & 7);
}

typedef struct PutBitContext
{
    uint8_t *buffer;
    int index;
    int size_in_bits;
} PutBitContext;

static inline void init_put_bits(PutBitContext *pb, uint8_t *buffer, int byte_size)
{
    pb->buffer = buffer;
    pb->index = 0;
    pb->size_in_bits = byte_size * 8;
}

static inline int put_bits_count(const PutBitContext *pb)
{
    return pb->index;
}

static inline int put_bits_left(const PutBitContext *pb)
{
    return pb->size_in_bits - pb->index;
}

void put_bits(PutBitContext *pb, int count, unsigned int value);
void ff_copy_bits(PutBitContext *pb, const uint8_t *source, int length);

typedef struct VLCElem
{
    int16_t sym;
    int16_t len;
} VLCElem;

typedef struct VLC
{
    int bits;
    VLCElem *table;
    int table_size;
} VLC;

int ff_vlc_init_from_codes(VLC *vlc, int bits, int count, const uint8_t *lengths, const uint32_t *codes);
int ff_vlc_init_from_lengths(VLC *vlc, int bits, int count, const uint8_t *lengths, int length_stride,
        const void *symbols, int symbol_stride, int symbol_size, int offset);
void ff_vlc_free(VLC *vlc);

/* Longer codes continue in a table of their own, which a negative length announces. */
static inline int get_vlc2(GetBitContext *gb, const VLCElem *table, int bits, int max_depth)
{
    VLCElem element = table[show_bits(gb, bits)];

    while (element.len < 0)
    {
        assert(max_depth > 1);
        --max_depth;
        skip_bits(gb, bits);
        bits = -element.len;
        element = table[element.sym + show_bits(gb, bits)];
    }
    skip_bits(gb, element.len);
    return element.sym;
}

typedef struct AVTXContext AVTXContext;

int ff_imdct_init(AVTXContext **out, int length, double scale);
void ff_imdct_half(AVTXContext *context, float *output, const float *input);
void ff_imdct_full(AVTXContext *context, float *output, const float *input);
void ff_imdct_free(AVTXContext **context);

/* Sine windows of 1 << index samples. */
extern const float *ff_sine_windows[14];

void ff_init_sine_windows(void);

void ff_vector_fmul_add(float *dst, const float *src0, const float *src1, const float *src2, int length);
void ff_vector_fmul_reverse(float *dst, const float *src0, const float *src1, int length);
void ff_vector_fmul_scalar(float *dst, const float *src, float scale, int length);
void ff_vector_fmul_window(float *dst, const float *src0, const float *src1, const float *window, int length);
void ff_butterflies_float(float *first, float *second, int length);
