/*
 * PROJECT:     LiberNT Windows Media Audio decoder
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface of the WMA 1, 2 and 9 Professional codecs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>

enum wma_codec_version
{
    WMA_CODEC_V1 = 1,
    WMA_CODEC_V2,
    WMA_CODEC_PRO,
};

struct wma_codec_format
{
    enum wma_codec_version version;
    unsigned int sample_rate;
    unsigned int channels;
    unsigned int bytes_per_second;
    unsigned int block_align;
    const uint8_t *user_data;
    unsigned int user_data_size;
};

struct wma_codec;

void wma_codec_init_tables(void);

int wma_codec_create(const struct wma_codec_format *format, struct wma_codec **codec);
void wma_codec_destroy(struct wma_codec *codec);

struct wma_codec_timing
{
    unsigned int lost_samples;
    unsigned int stamp_start;
    int stamp_offset;
};

int wma_codec_decode(struct wma_codec *codec, const uint8_t *data, unsigned int size, struct wma_codec_timing *timing);

unsigned int wma_codec_get_frame_length(const struct wma_codec *codec);

void wma_codec_flush(struct wma_codec *codec);

unsigned int wma_codec_get_available(const struct wma_codec *codec);
unsigned int wma_codec_read(struct wma_codec *codec, float *samples, unsigned int count);
