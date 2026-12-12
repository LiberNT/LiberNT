/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test AVC420 (MS-RDPEGFX 2.2.4.4) encoding through the OpenH264 library
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdlib.h>
#include <freerdp/codec/h264.h>
#include <freerdp/codec/color.h>

#define WIDTH 320
#define HEIGHT 240

static UINT32 Source[WIDTH * HEIGHT];
static UINT32 Decoded[WIDTH * HEIGHT];

static void FillFrame(UINT32 frame)
{
    UINT32 x, y;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x)
        {
            UINT32 r = (x + frame * 4) & 0xFF, g = (y * 2 + frame) & 0xFF, b = ((x + y) / 2) & 0xFF;
            if (x >= 100 + frame * 6 && x < 160 + frame * 6 && y >= 80 && y < 140) r = g = b = 0xF0;
            Source[y * WIDTH + x] = 0xFF000000u | r << 16 | g << 8 | b;
        }
}

static double MeanError(void)
{
    ULONGLONG total = 0;
    UINT32 i, shift;
    for (i = 0; i < WIDTH * HEIGHT; ++i)
        for (shift = 0; shift < 24; shift += 8)
        {
            int a = (Source[i] >> shift) & 0xFF, b = (Decoded[i] >> shift) & 0xFF;
            total += a > b ? a - b : b - a;
        }
    return (double)total / (WIDTH * HEIGHT * 3);
}

typedef struct _BIT_READER
{
    BYTE Data[256];
    UINT32 Size, Bit;
} BIT_READER;

static UINT32 ReadBits(BIT_READER *reader, UINT32 count)
{
    UINT32 value = 0;
    while (count--)
    {
        UINT32 bit = reader->Bit < reader->Size * 8 ? (reader->Data[reader->Bit / 8] >> (7 - reader->Bit % 8)) & 1 : 0;
        reader->Bit++;
        value = value << 1 | bit;
    }
    return value;
}

static UINT32 ReadUe(BIT_READER *reader)
{
    UINT32 zeros = 0;
    while (!ReadBits(reader, 1) && zeros < 31) zeros++;
    return (1u << zeros) - 1 + ReadBits(reader, zeros);
}

static BOOL FindSps(const BYTE *stream, UINT32 size, BIT_READER *reader)
{
    UINT32 i, zeros = 0;
    for (i = 0; i + 3 < size; ++i)
        if (stream[i] == 0 && stream[i + 1] == 0 && stream[i + 2] == 1 && (stream[i + 3] & 0x1F) == 7)
        {
            reader->Size = reader->Bit = 0;
            for (i += 4; i < size && reader->Size < sizeof(reader->Data); ++i)
            {
                if (zeros >= 2 && stream[i] == 3) { zeros = 0; continue; }
                if (zeros >= 2 && stream[i] <= 1) break;
                zeros = stream[i] ? 0 : zeros + 1;
                reader->Data[reader->Size++] = stream[i];
            }
            return TRUE;
        }
    return FALSE;
}

static void CheckColorSignal(const BYTE *stream, UINT32 size)
{
    BIT_READER sps;
    UINT32 profile, pocType, i;

    if (!FindSps(stream, size, &sps))
    {
        ok(FALSE, "the first frame has no sequence parameter set\n");
        return;
    }
    profile = ReadBits(&sps, 8);
    ReadBits(&sps, 16);
    ReadUe(&sps);
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 ||
        profile == 86 || profile == 118 || profile == 128 || profile == 138 || profile == 139 || profile == 134)
    {
        if (ReadUe(&sps) == 3) ReadBits(&sps, 1);
        ReadUe(&sps);
        ReadUe(&sps);
        ReadBits(&sps, 1);
        ok(!ReadBits(&sps, 1), "profile %lu: scaling matrices are not parsed\n", (ULONG)profile);
    }
    ReadUe(&sps);
    pocType = ReadUe(&sps);
    if (pocType == 0) ReadUe(&sps);
    else if (pocType == 1)
    {
        ReadBits(&sps, 1);
        ReadUe(&sps);
        ReadUe(&sps);
        for (i = ReadUe(&sps); i; --i) ReadUe(&sps);
    }
    ReadUe(&sps);
    ReadBits(&sps, 1);
    ReadUe(&sps);
    ReadUe(&sps);
    if (!ReadBits(&sps, 1)) ReadBits(&sps, 1);
    ReadBits(&sps, 1);
    if (ReadBits(&sps, 1)) for (i = 0; i < 4; ++i) ReadUe(&sps);
    ok(ReadBits(&sps, 1), "the sequence parameter set has no VUI\n");
    if (ReadBits(&sps, 1) && ReadBits(&sps, 8) == 255) ReadBits(&sps, 32);
    if (ReadBits(&sps, 1)) ReadBits(&sps, 1);
    ok(ReadBits(&sps, 1), "the VUI has no video signal type\n");
    ReadBits(&sps, 3);
    ok(ReadBits(&sps, 1) == 1, "the video is not marked full range\n");
    ok(ReadBits(&sps, 1) == 1, "the VUI has no colour description\n");
    ok(ReadBits(&sps, 8) == 1, "the colour primaries are not BT.709\n");
    ok(ReadBits(&sps, 8) == 1, "the transfer characteristics are not BT.709\n");
    ok(ReadBits(&sps, 8) == 1, "the matrix coefficients are not BT.709\n");
    ok(sps.Bit <= sps.Size * 8, "the sequence parameter set ended after %lu of %lu bits\n", (ULONG)sps.Bit, (ULONG)sps.Size * 8);
}

START_TEST(Avc420)
{
    H264_CONTEXT *encoder = h264_context_new(TRUE), *decoder;
    RECTANGLE_16 whole = { 0, 0, WIDTH, HEIGHT };
    UINT32 frame;

    if (!encoder)
    {
        skip("openh264.dll is not available\n");
        return;
    }
    decoder = h264_context_new(FALSE);
    ok(decoder != NULL, "the decoder did not start\n");
    ok(h264_context_reset(encoder, WIDTH, HEIGHT), "h264_context_reset of the encoder failed\n");
    ok(decoder && h264_context_reset(decoder, WIDTH, HEIGHT), "h264_context_reset of the decoder failed\n");
    ok(h264_context_set_option(encoder, H264_CONTEXT_OPTION_USAGETYPE, H264_SCREEN_CONTENT_REAL_TIME) &&
       h264_context_set_option(encoder, H264_CONTEXT_OPTION_RATECONTROL, H264_RATECONTROL_CQP) &&
       h264_context_set_option(encoder, H264_CONTEXT_OPTION_QP, 22) &&
       h264_context_set_option(encoder, H264_CONTEXT_OPTION_FRAMERATE, 30),
       "setting the encoder options failed\n");
    if (!decoder) goto done;

    for (frame = 0; frame < 4; ++frame)
    {
        RDPGFX_H264_METABLOCK meta = {0};
        BYTE *stream = NULL;
        UINT32 size = 0;
        INT32 status;
        FillFrame(frame);
        status = avc420_compress(encoder, (const BYTE *)Source, PIXEL_FORMAT_BGRX32, WIDTH * 4, WIDTH, HEIGHT, &whole,
                                 &stream, &size, &meta);
        ok(status > 0, "frame %lu: avc420_compress returned %ld\n", (ULONG)frame, (long)status);
        ok(meta.numRegionRects > 0, "frame %lu: no region was reported as changed\n", (ULONG)frame);
        ok(size > 0 && size < WIDTH * HEIGHT, "frame %lu: %lu bytes of H.264\n", (ULONG)frame, (ULONG)size);
        if (!frame && status > 0 && size) CheckColorSignal(stream, size);
        if (status > 0 && size)
        {
            if (!frame) memset(Decoded, 0, sizeof(Decoded));
            status = avc420_decompress(decoder, stream, size, (BYTE *)Decoded, PIXEL_FORMAT_BGRX32, WIDTH * 4, WIDTH,
                                       HEIGHT, meta.regionRects, meta.numRegionRects);
            ok(status >= 0, "frame %lu: avc420_decompress returned %ld\n", (ULONG)frame, (long)status);
            ok(MeanError() < 6.0, "frame %lu: decoded pixels differ by %.2f on average\n", (ULONG)frame, MeanError());
        }
        free_h264_metablock(&meta);
    }

done:
    h264_context_free(decoder);
    h264_context_free(encoder);
}
