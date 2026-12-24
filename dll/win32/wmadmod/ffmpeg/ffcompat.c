/*
 * PROJECT:     LiberNT Windows Media Audio decoder
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of FFmpeg's support code that its WMA decoders use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ffcompat.h"

int ff_reserve_samples(AVFrame *frame, int nb_samples)
{
    int capacity, channel;
    float *buffer;

    assert(frame->channels > 0 && frame->channels <= (int)FF_ARRAY_ELEMS(frame->extended_data));
    assert(frame->nb_samples >= 0 && frame->nb_samples <= frame->capacity);

    if (nb_samples > frame->capacity)
    {
        capacity = FFMAX(nb_samples, frame->capacity * 2);
        if (!(buffer = calloc((size_t)capacity * frame->channels, sizeof(*buffer))))
            return AVERROR(ENOMEM);
        for (channel = 0; channel < frame->channels; ++channel)
        {
            if (frame->nb_samples)
                memcpy(buffer + (size_t)channel * capacity, frame->extended_data[channel],
                        frame->nb_samples * sizeof(*buffer));
        }
        free(frame->buffer);
        frame->buffer = buffer;
        frame->capacity = capacity;
        for (channel = 0; channel < frame->channels; ++channel)
            frame->extended_data[channel] = buffer + (size_t)channel * capacity;
    }
    return 0;
}

void put_bits(PutBitContext *pb, int count, unsigned int value)
{
    int byte, shift;

    assert(count >= 0 && count <= put_bits_left(pb));

    while (count--)
    {
        byte = pb->index >> 3;
        shift = 7 - (pb->index & 7);
        if (shift == 7)
            pb->buffer[byte] = 0;
        pb->buffer[byte] |= ((value >> count) & 1) << shift;
        ++pb->index;
    }
}

void ff_copy_bits(PutBitContext *pb, const uint8_t *source, int length)
{
    int bytes = length >> 3;

    assert(length >= 0 && length <= put_bits_left(pb));

    if (!(pb->index & 7))
    {
        memcpy(pb->buffer + (pb->index >> 3), source, bytes);
        pb->index += bytes * 8;
        source += bytes;
    }
    else
    {
        for (; bytes; --bytes)
            put_bits(pb, 8, *source++);
    }
    if (length & 7)
        put_bits(pb, length & 7, *source >> (8 - (length & 7)));
}

/* A code sits in the most significant bits of its word. */
struct vlc_code
{
    uint32_t code;
    int length;
    int symbol;
};

static int compare_codes(const void *a, const void *b)
{
    const struct vlc_code *first = a, *second = b;

    return (first->code > second->code) - (first->code < second->code);
}

static int build_vlc_table(VLC *vlc, int bits, const struct vlc_code *codes, int count, int consumed)
{
    int base = vlc->table_size, size = 1 << bits, i, j, first, last, length, longest, child;
    VLCElem *table;

    if (base + size > INT16_MAX || !(table = realloc(vlc->table, (base + size) * sizeof(*table))))
        return AVERROR(ENOMEM);
    vlc->table = table;
    vlc->table_size = base + size;
    for (i = 0; i < size; ++i)
    {
        table[base + i].sym = -1;
        table[base + i].len = 0;
    }

    for (i = 0; i < count; i = j)
    {
        first = (codes[i].code << consumed) >> (32 - bits);
        length = codes[i].length - consumed;
        assert(length > 0);
        if (length <= bits)
        {
            last = first + (1 << (bits - length));
            assert(last <= size);
            for (; first < last; ++first)
            {
                assert(!vlc->table[base + first].len);
                vlc->table[base + first].sym = codes[i].symbol;
                vlc->table[base + first].len = length;
            }
            j = i + 1;
            continue;
        }

        longest = length;
        for (j = i + 1; j < count && (int)((codes[j].code << consumed) >> (32 - bits)) == first; ++j)
            longest = FFMAX(longest, codes[j].length - consumed);
        longest = FFMIN(longest - bits, bits);
        if ((child = build_vlc_table(vlc, longest, codes + i, j - i, consumed + bits)) < 0)
            return child;
        vlc->table[base + first].sym = child;
        vlc->table[base + first].len = -longest;
    }
    return base;
}

static int build_vlc(VLC *vlc, int bits, struct vlc_code *codes, int count)
{
    int ret;

    vlc->bits = bits;
    vlc->table = NULL;
    vlc->table_size = 0;
    qsort(codes, count, sizeof(*codes), compare_codes);
    if ((ret = build_vlc_table(vlc, bits, codes, count, 0)) < 0)
        ff_vlc_free(vlc);
    free(codes);
    return ret;
}

int ff_vlc_init_from_codes(VLC *vlc, int bits, int count, const uint8_t *lengths, const uint32_t *codes)
{
    struct vlc_code *list;
    int i, used = 0;

    if (!(list = calloc(count, sizeof(*list))))
        return AVERROR(ENOMEM);
    for (i = 0; i < count; ++i)
    {
        if (!lengths[i])
            continue;
        list[used].code = codes[i] << (32 - lengths[i]);
        list[used].length = lengths[i];
        list[used++].symbol = i;
    }
    return build_vlc(vlc, bits, list, used);
}

int ff_vlc_init_from_lengths(VLC *vlc, int bits, int count, const uint8_t *lengths, int length_stride,
        const void *symbols, int symbol_stride, int symbol_size, int offset)
{
    const uint8_t *symbol = symbols;
    struct vlc_code *list;
    uint64_t code = 0;
    int i;

    if (!(list = calloc(count, sizeof(*list))))
        return AVERROR(ENOMEM);
    for (i = 0; i < count; ++i, symbol += symbol_stride)
    {
        list[i].code = (uint32_t)code;
        list[i].length = lengths[i * length_stride];
        list[i].symbol = (symbol_size == 1 ? *symbol : *(const uint16_t *)symbol) + offset;
        code += (uint64_t)1 << (32 - list[i].length);
        assert(code <= (uint64_t)1 << 32);
    }
    return build_vlc(vlc, bits, list, count);
}

void ff_vlc_free(VLC *vlc)
{
    free(vlc->table);
    vlc->table = NULL;
    vlc->table_size = 0;
}

struct complex_float
{
    float re, im;
};

struct AVTXContext
{
    int length;
    float scale;
    struct complex_float *twiddle;
    struct complex_float *roots;
    struct complex_float *work;
    uint16_t *order;
};

void ff_imdct_free(AVTXContext **context)
{
    if (*context)
    {
        free((*context)->twiddle);
        free((*context)->roots);
        free((*context)->work);
        free((*context)->order);
        av_freep(context);
    }
}

int ff_imdct_init(AVTXContext **out, int length, double scale)
{
    int half = length / 2, i, bit, reversed;
    AVTXContext *context;

    assert(length >= 4 && !(length & (length - 1)));

    if (!(*out = context = calloc(1, sizeof(*context))))
        return AVERROR(ENOMEM);
    context->length = length;
    context->scale = scale;
    context->twiddle = calloc(half, sizeof(*context->twiddle));
    context->roots = calloc(half, sizeof(*context->roots));
    context->work = calloc(half, sizeof(*context->work));
    context->order = calloc(half, sizeof(*context->order));
    if (!context->twiddle || !context->roots || !context->work || !context->order)
    {
        ff_imdct_free(out);
        return AVERROR(ENOMEM);
    }

    for (i = 0; i < half; ++i)
    {
        context->twiddle[i].re = cos(M_PI * (8 * i + 1) / (8.0 * length));
        context->twiddle[i].im = -sin(M_PI * (8 * i + 1) / (8.0 * length));
        context->roots[i].re = cos(2 * M_PI * i / half);
        context->roots[i].im = -sin(2 * M_PI * i / half);
        for (bit = 1, reversed = 0; bit < half; bit <<= 1)
            reversed = reversed << 1 | !!(i & bit);
        context->order[i] = reversed;
    }
    return 0;
}

static inline struct complex_float multiply(struct complex_float a, struct complex_float b)
{
    struct complex_float result = {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};

    return result;
}

/* Writes the middle half of the inverse transform, a reversed DCT-IV, through a complex FFT of half the length. */
void ff_imdct_half(AVTXContext *context, float *output, const float *input)
{
    struct complex_float *work = context->work, value, other;
    int length = context->length, half = length / 2, size, step, start, i;

    for (i = 0; i < half; ++i)
    {
        value.re = input[2 * i] * context->scale;
        value.im = input[length - 1 - 2 * i] * context->scale;
        work[context->order[i]] = multiply(value, context->twiddle[i]);
    }

    for (size = 1; size < half; size *= 2)
    {
        step = half / (2 * size);
        for (start = 0; start < half; start += 2 * size)
        {
            for (i = 0; i < size; ++i)
            {
                value = work[start + i];
                other = multiply(work[start + i + size], context->roots[i * step]);
                work[start + i].re = value.re + other.re;
                work[start + i].im = value.im + other.im;
                work[start + i + size].re = value.re - other.re;
                work[start + i + size].im = value.im - other.im;
            }
        }
    }

    for (i = 0; i < half; ++i)
    {
        value = multiply(work[i], context->twiddle[i]);
        output[length - 1 - 2 * i] = value.re;
        output[2 * i] = -value.im;
    }
}

void ff_imdct_full(AVTXContext *context, float *output, const float *input)
{
    int length = context->length, i;

    ff_imdct_half(context, output + length / 2, input);
    for (i = 0; i < length / 2; ++i)
    {
        output[i] = -output[length - 1 - i];
        output[2 * length - 1 - i] = output[length + i];
    }
}

static float sine_window_data[1 << 14];
const float *ff_sine_windows[14];

void ff_init_sine_windows(void)
{
    float *window;
    int bits, i;

    for (bits = 5; bits < (int)FF_ARRAY_ELEMS(ff_sine_windows); ++bits)
    {
        window = sine_window_data + (1 << bits);
        for (i = 0; i < 1 << bits; ++i)
            window[i] = sin((i + 0.5) * (M_PI / (2.0 * (1 << bits))));
        ff_sine_windows[bits] = window;
    }
}

void ff_vector_fmul_add(float *dst, const float *src0, const float *src1, const float *src2, int length)
{
    int i;

    for (i = 0; i < length; ++i)
        dst[i] = src0[i] * src1[i] + src2[i];
}

void ff_vector_fmul_reverse(float *dst, const float *src0, const float *src1, int length)
{
    int i;

    for (i = 0; i < length; ++i)
        dst[i] = src0[i] * src1[length - 1 - i];
}

void ff_vector_fmul_scalar(float *dst, const float *src, float scale, int length)
{
    int i;

    for (i = 0; i < length; ++i)
        dst[i] = src[i] * scale;
}

/* The window overlaps the last length samples of src0 with src1 reversed, and dst may be src0. */
void ff_vector_fmul_window(float *dst, const float *src0, const float *src1, const float *window, int length)
{
    float first, second, rising, falling;
    int i, mirror;

    for (i = 0; i < length; ++i)
    {
        mirror = 2 * length - 1 - i;
        first = src0[i];
        second = src1[length - 1 - i];
        rising = window[i];
        falling = window[mirror];
        dst[i] = first * falling - second * rising;
        dst[mirror] = first * rising + second * falling;
    }
}

void ff_butterflies_float(float *first, float *second, int length)
{
    float difference;
    int i;

    for (i = 0; i < length; ++i)
    {
        difference = first[i] - second[i];
        first[i] += second[i];
        second[i] = difference;
    }
}
