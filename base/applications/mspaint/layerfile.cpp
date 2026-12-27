/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Layered file format (.lpaint)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "layerfile.h"

#include <wchar.h>
#include <zlib.h>

namespace Paint
{

static const uint8_t Magic[8] = { 'L', 'P', 'A', 'I', 'N', 'T', '\r', '\n' };
static const uint32_t Version = 1;

static bool Write(List<uint8_t> *out, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; i++)
    {
        if (!out->Add((uint8_t)(value >> (i * 8))))
            return false;
    }
    return true;
}

struct Reader
{
    const uint8_t *Data;
    size_t Size, At;
    bool Good;

    uint32_t Read(int bytes)
    {
        uint32_t value = 0;
        if (!Good || Size - At < (size_t)bytes)
        {
            Good = false;
            return 0;
        }
        for (int i = 0; i < bytes; i++)
            value |= (uint32_t)Data[At++] << (i * 8);
        return value;
    }
};

bool IsLayerFile(const uint8_t *data, size_t size)
{
    return size >= sizeof(Magic) && !memcmp(data, Magic, sizeof(Magic));
}

static bool PackPixels(const Image *image, List<uint8_t> *out)
{
    z_stream stream;
    uint8_t chunk[16384], *line = (uint8_t *)malloc((size_t)image->Width * 4);
    size_t sizeAt = (size_t)out->Count();
    bool good = line && Write(out, 0, 4);
    int code = Z_OK;

    memset(&stream, 0, sizeof(stream));
    if (!good || deflateInit(&stream, 4) != Z_OK)
    {
        free(line);
        return false;
    }
    for (int y = 0; good && y < image->Height; y++)
    {
        const Pixel *row = image->Row(y);
        for (int x = 0; x < image->Width; x++)
        {
            line[x * 4] = (uint8_t)BlueOf(row[x]);
            line[x * 4 + 1] = (uint8_t)GreenOf(row[x]);
            line[x * 4 + 2] = (uint8_t)RedOf(row[x]);
            line[x * 4 + 3] = (uint8_t)AlphaOf(row[x]);
        }
        stream.next_in = line;
        stream.avail_in = (uInt)image->Width * 4;
        do
        {
            stream.next_out = chunk;
            stream.avail_out = sizeof(chunk);
            code = deflate(&stream, y == image->Height - 1 ? Z_FINISH : Z_NO_FLUSH);
            for (size_t i = 0; good && i < sizeof(chunk) - stream.avail_out; i++)
                good = out->Add(chunk[i]);
        } while (good && stream.avail_out == 0);
    }
    good = good && code == Z_STREAM_END;
    deflateEnd(&stream);
    free(line);
    if (good)
    {
        uint32_t size = (uint32_t)((size_t)out->Count() - sizeAt - 4);
        for (int i = 0; i < 4; i++)
            (*out)[(int)sizeAt + i] = (uint8_t)(size >> (i * 8));
    }
    return good;
}

static Image *UnpackPixels(const uint8_t *data, uint32_t size, int width, int height)
{
    Image *image = Image::Create(width, height);
    z_stream stream;
    uint8_t *line = (uint8_t *)malloc((size_t)width * 4);
    bool good = image && line;

    memset(&stream, 0, sizeof(stream));
    if (!good || inflateInit(&stream) != Z_OK)
    {
        free(line);
        Drop(image);
        return NULL;
    }
    stream.next_in = (Bytef *)data;
    stream.avail_in = size;
    for (int y = 0; good && y < height; y++)
    {
        stream.next_out = line;
        stream.avail_out = (uInt)width * 4;
        while (stream.avail_out)
        {
            int code = inflate(&stream, Z_NO_FLUSH);
            if (code != Z_OK && !(code == Z_STREAM_END && !stream.avail_out))
            {
                good = false;
                break;
            }
        }
        Pixel *row = image->Row(y);
        for (int x = 0; good && x < width; x++)
        {
            unsigned a = line[x * 4 + 3];
            row[x] = MakePixel(a, Min(a, (unsigned)line[x * 4 + 2]), Min(a, (unsigned)line[x * 4 + 1]),
                               Min(a, (unsigned)line[x * 4]));
        }
    }
    inflateEnd(&stream);
    free(line);
    if (!good)
        Drop(image);
    return image;
}

bool SaveLayers(const Document *document, List<uint8_t> *out)
{
    bool good = true;

    for (int i = 0; i < 8; i++)
        good = good && out->Add(Magic[i]);
    good = good && Write(out, Version, 4) && Write(out, (uint32_t)document->Width(), 4) &&
           Write(out, (uint32_t)document->Height(), 4) && Write(out, (uint32_t)document->LayerCount(), 4) &&
           Write(out, (uint32_t)document->ActiveIndex(), 4);
    for (int i = 0; good && i < document->LayerCount(); i++)
    {
        const Layer &layer = document->LayerAt(i);
        int length = (int)wcslen(layer.Name);
        good = Write(out, (uint32_t)length, 2);
        for (int k = 0; good && k < length; k++)
            good = Write(out, (uint32_t)layer.Name[k], 2);
        good = good && Write(out, layer.Visible, 1) && Write(out, layer.Opacity, 1) &&
               Write(out, (uint32_t)layer.Mode, 1) && Write(out, 0, 1) && PackPixels(layer.Pixels, out);
    }
    return good;
}

Document *LoadLayers(const uint8_t *data, size_t size)
{
    Reader in = { data, size, sizeof(Magic), true };
    Layer layers[MaxLayers];
    int width, height, count, active, read = 0;
    bool good;

    if (!IsLayerFile(data, size) || in.Read(4) != Version)
        return NULL;
    width = (int)in.Read(4);
    height = (int)in.Read(4);
    count = (int)in.Read(4);
    active = (int)in.Read(4);
    good = in.Good && width > 0 && height > 0 && width <= MaxSide && height <= MaxSide && count > 0 &&
           count <= MaxLayers && active >= 0 && active < count;
    memset(layers, 0, sizeof(layers));
    while (good && read < count)
    {
        Layer &layer = layers[read];
        uint32_t length = in.Read(2), packed;
        good = in.Good && length < (uint32_t)MaxName;
        for (uint32_t k = 0; good && k < length; k++)
            layer.Name[k] = (wchar_t)in.Read(2);
        if (!good)
            break;
        layer.Visible = in.Read(1) != 0;
        layer.Opacity = (uint8_t)in.Read(1);
        packed = in.Read(1);
        good = packed < (uint32_t)Blend::Count;
        layer.Mode = (Blend)packed;
        in.Read(1);
        packed = in.Read(4);
        good = good && in.Good && packed <= in.Size - in.At;
        if (!good)
            break;
        layer.Pixels = UnpackPixels(in.Data + in.At, packed, width, height);
        in.At += packed;
        good = layer.Pixels != NULL;
        read += good;
    }
    if (good)
        return Document::FromLayers(width, height, layers, count, active);
    for (int i = 0; i < read; i++)
        layers[i].Pixels->Release();
    return NULL;
}

}
