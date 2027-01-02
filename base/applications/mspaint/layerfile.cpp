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
static const uint32_t Version = 6;

enum LayerFlag
{
    FlagClipped = 1,
    FlagLocked = 2,
    FlagCover = 4,
    FlagCoverOff = 8,
    FlagAdjust = 16,
    FlagGroup = 32,
    FlagClosed = 64,
    FlagWords = 128
};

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

static void PutRow(const Image *image, int y, uint8_t *line)
{
    const Pixel *row = image->Row(y);

    for (int x = 0; x < image->Width; x++)
    {
        line[x * 4] = (uint8_t)BlueOf(row[x]);
        line[x * 4 + 1] = (uint8_t)GreenOf(row[x]);
        line[x * 4 + 2] = (uint8_t)RedOf(row[x]);
        line[x * 4 + 3] = (uint8_t)AlphaOf(row[x]);
    }
}

static void PutRow(const Mask *mask, int y, uint8_t *line)
{
    memcpy(line, mask->Row(y), (size_t)mask->Width);
}

static void GetRow(Image *image, int y, const uint8_t *line)
{
    Pixel *row = image->Row(y);

    for (int x = 0; x < image->Width; x++)
    {
        unsigned a = line[x * 4 + 3];
        row[x] = MakePixel(a, Min(a, (unsigned)line[x * 4 + 2]), Min(a, (unsigned)line[x * 4 + 1]),
                           Min(a, (unsigned)line[x * 4]));
    }
}

static void GetRow(Mask *mask, int y, const uint8_t *line)
{
    memcpy(mask->Row(y), line, (size_t)mask->Width);
}

template <class T> static bool Pack(const Raster<T> *raster, List<uint8_t> *out)
{
    z_stream stream;
    size_t stride = (size_t)raster->Width * sizeof(T);
    uint8_t chunk[16384], *line = (uint8_t *)Allocate(stride, 1);
    size_t sizeAt = (size_t)out->Count();
    bool good = line && Write(out, 0, 4);
    int code = Z_OK;

    memset(&stream, 0, sizeof(stream));
    if (!good || deflateInit(&stream, 4) != Z_OK)
    {
        Free(line);
        return false;
    }
    for (int y = 0; good && y < raster->Height; y++)
    {
        PutRow(raster, y, line);
        stream.next_in = line;
        stream.avail_in = (uInt)stride;
        do
        {
            stream.next_out = chunk;
            stream.avail_out = sizeof(chunk);
            code = deflate(&stream, y == raster->Height - 1 ? Z_FINISH : Z_NO_FLUSH);
            good = (code == Z_OK || code == Z_STREAM_END || code == Z_BUF_ERROR) &&
                   out->Append(chunk, (int)(sizeof(chunk) - stream.avail_out));
        } while (good && stream.avail_out == 0);
    }
    good = good && code == Z_STREAM_END;
    deflateEnd(&stream);
    Free(line);
    if (good)
    {
        uint32_t size = (uint32_t)((size_t)out->Count() - sizeAt - 4);
        for (int i = 0; i < 4; i++)
            (*out)[(int)sizeAt + i] = (uint8_t)(size >> (i * 8));
    }
    return good;
}

template <class T> static Raster<T> *Unpack(Reader *in, int width, int height)
{
    uint32_t size = in->Read(4);
    size_t stride = (size_t)width * sizeof(T);
    Raster<T> *raster;
    z_stream stream;
    uint8_t *line;
    bool good;

    if (!in->Good || size > in->Size - in->At)
        return NULL;
    raster = Raster<T>::Create(width, height);
    line = (uint8_t *)Allocate(stride, 1);
    good = raster && line;
    memset(&stream, 0, sizeof(stream));
    if (!good || inflateInit(&stream) != Z_OK)
    {
        Free(line);
        Drop(raster);
        return NULL;
    }
    stream.next_in = (Bytef *)(in->Data + in->At);
    stream.avail_in = size;
    for (int y = 0; good && y < height; y++)
    {
        stream.next_out = line;
        stream.avail_out = (uInt)stride;
        while (stream.avail_out)
        {
            int code = inflate(&stream, Z_NO_FLUSH);
            if (code != Z_OK && !(code == Z_STREAM_END && !stream.avail_out))
            {
                good = false;
                break;
            }
        }
        if (good)
            GetRow(raster, y, line);
    }
    inflateEnd(&stream);
    Free(line);
    in->At += size;
    if (!good)
        Drop(raster);
    return raster;
}

static uint32_t BitsOf(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float FloatOf(uint32_t bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool SaveStyles(const Layer &layer, List<uint8_t> *out)
{
    uint32_t used = 0;
    bool good;

    for (int i = 0; i < StyleCount; i++)
        used |= (uint32_t)layer.Styles[i].On << i;
    good = Write(out, used, 1);
    for (int i = 0; good && i < StyleCount; i++)
    {
        const Style &style = layer.Styles[i];
        good = !style.On || (Write(out, style.Opacity, 1) && Write(out, (uint16_t)style.Angle, 2) &&
                             Write(out, (uint16_t)style.Distance, 2) && Write(out, (uint16_t)style.Size, 2) &&
                             Write(out, style.Color, 4));
    }
    return good;
}

static bool LoadStyles(Reader *in, Layer *layer)
{
    uint32_t used = in->Read(1);
    bool good = in->Good && used < 1u << StyleCount;

    for (int i = 0; good && i < StyleCount; i++)
    {
        Style &style = layer->Styles[i];
        if (!(used & 1u << i))
            continue;
        style.On = true;
        style.Opacity = (uint8_t)in->Read(1);
        style.Angle = (int16_t)in->Read(2);
        style.Distance = (int16_t)in->Read(2);
        style.Size = (int16_t)in->Read(2);
        style.Color = in->Read(4) | 0xFF000000;
        good = in->Good && ValidStyle(i, style);
    }
    return good;
}

static bool SaveWords(const Wording *words, List<uint8_t> *out)
{
    bool good = true;

    for (int i = 0; good && i < 32; i++)
        good = Write(out, (uint32_t)words->Font[i], 2);
    good = good && Write(out, BitsOf(words->Size), 4) && Write(out, (uint32_t)words->Weight, 2) &&
           Write(out, (words->Italic ? 1u : 0) | (words->Underline ? 2u : 0), 1) && Write(out, words->Color, 4) &&
           Write(out, (uint32_t)words->Opacity, 1) && Write(out, BitsOf(words->X), 4) &&
           Write(out, BitsOf(words->Y), 4) && Write(out, (uint32_t)words->Count, 2);
    for (int i = 0; good && i < words->Count; i++)
        good = Write(out, (uint32_t)words->Text[i], 2);
    return good;
}

static Wording *LoadWords(Reader *in)
{
    Wording *words = Wording::Create();
    uint32_t flags;

    if (!words)
        return NULL;
    for (int i = 0; i < 32; i++)
        words->Font[i] = (wchar_t)in->Read(2);
    words->Size = FloatOf(in->Read(4));
    words->Weight = (int)in->Read(2);
    flags = in->Read(1);
    words->Italic = (flags & 1) != 0;
    words->Underline = (flags & 2) != 0;
    words->Color = in->Read(4) | 0xFF000000;
    words->Opacity = (int)in->Read(1);
    words->X = FloatOf(in->Read(4));
    words->Y = FloatOf(in->Read(4));
    words->Count = (int)in->Read(2);
    if (in->Good && !words->Font[31] && words->Size >= 4 && words->Size <= 1000 && words->Weight <= 1000 &&
        words->Opacity >= 1 && words->Opacity <= 100 && fabsf(words->X) <= 1e6f && fabsf(words->Y) <= 1e6f &&
        words->Count > 0 && words->Count < MaxTyped)
    {
        for (int i = 0; i < words->Count; i++)
            words->Text[i] = (wchar_t)in->Read(2);
        if (in->Good)
            return words;
    }
    words->Release();
    return NULL;
}

bool SaveLayers(const Document *document, List<uint8_t> *out)
{
    bool good = out->Append(Magic, sizeof(Magic)) && Write(out, Version, 4) && Write(out, (uint32_t)document->Width(), 4) &&
           Write(out, (uint32_t)document->Height(), 4) && Write(out, (uint32_t)document->LayerCount(), 4) &&
           Write(out, (uint32_t)document->ActiveIndex(), 4);
    for (int i = 0; good && i < document->LayerCount(); i++)
    {
        const Layer &layer = document->LayerAt(i);
        int length = (int)wcslen(layer.Name);
        bool adjust = layer.Adjust.Kind != Effect::None;
        uint32_t flags = (layer.Clipped ? FlagClipped : 0) | (layer.Locked ? FlagLocked : 0) |
                         (layer.Cover ? FlagCover : 0) | (layer.CoverOff ? FlagCoverOff : 0) |
                         (adjust ? FlagAdjust : 0) | (layer.Group ? FlagGroup : 0) | (layer.Closed ? FlagClosed : 0) |
                         (layer.Words ? FlagWords : 0);
        good = Write(out, (uint32_t)length, 2);
        for (int k = 0; good && k < length; k++)
            good = Write(out, (uint32_t)layer.Name[k], 2);
        good = good && Write(out, layer.Visible, 1) && Write(out, layer.Opacity, 1) &&
               Write(out, (uint32_t)layer.Mode, 1) && Write(out, flags, 1) && Write(out, layer.Depth, 1) && SaveStyles(layer, out) &&
               Write(out, layer.Fill, 1);
        good = good && (!adjust || (Write(out, (uint32_t)layer.Adjust.Kind, 4) && Write(out, MaxValues, 2)));
        for (int k = 0; good && adjust && k < MaxValues; k++)
            good = Write(out, (uint32_t)layer.Adjust.Values[k], 4);
        good = good && (!layer.Words || SaveWords(layer.Words, out));
        good = good && (!IsPlain(layer) || Pack(layer.Pixels, out)) && (!layer.Cover || Pack(layer.Cover, out));
    }
    return good;
}

Document *LoadLayers(const uint8_t *data, size_t size)
{
    Reader in = { data, size, sizeof(Magic), true };
    Layer layers[MaxLayers];
    int width, height, count, active, read = 0;
    uint32_t version;
    bool good;

    if (!IsLayerFile(data, size))
        return NULL;
    version = in.Read(4);
    if (version < 1 || version > Version)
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
        uint32_t length = in.Read(2), mode, flags;
        good = in.Good && length < (uint32_t)MaxName;
        for (uint32_t k = 0; good && k < length; k++)
            layer.Name[k] = (wchar_t)in.Read(2);
        if (!good)
            break;
        layer.Visible = in.Read(1) != 0;
        layer.Opacity = (uint8_t)in.Read(1);
        mode = in.Read(1);
        flags = in.Read(1);
        layer.Depth = (uint8_t)(version < 4 ? 0 : in.Read(1));
        good = version < 5 || LoadStyles(&in, &layer);
        layer.Fill = (uint8_t)(version < 6 ? 255 : in.Read(1));
        good = good && in.Good && mode < (uint32_t)Blend::Count;
        if (!good)
            break;
        layer.Mode = (Blend)mode;
        if (version == 1)
            flags = 0;
        layer.Group = version >= 4 && (flags & FlagGroup);
        layer.Closed = layer.Group && (flags & FlagClosed);
        if (layer.Group && HasStyles(layer))
        {
            good = false;
            break;
        }
        if ((layer.Group || HasStyles(layer)) && (flags & FlagAdjust))
        {
            good = false;
            break;
        }
        layer.Clipped = (flags & FlagClipped) != 0;
        layer.Locked = (flags & FlagLocked) != 0;
        layer.CoverOff = (flags & FlagCoverOff) != 0;
        if (flags & FlagAdjust)
        {
            uint32_t kind = in.Read(4), values = version < 3 ? OldValues : in.Read(2);
            good = in.Good && kind > 0 && kind < (uint32_t)Effect::Count && values <= (uint32_t)MaxValues &&
                   ClassOf((Effect)kind) == EffectClass::Adjust;
            if (good)
                DefaultTuning((Effect)kind, 0, 0, &layer.Adjust);
            for (uint32_t k = 0; good && k < values; k++)
                layer.Adjust.Values[k] = (int32_t)in.Read(4);
            good = good && in.Good;
            good = good && ValidTuning(&layer.Adjust);
        }
        if (good && version >= 4 && (flags & FlagWords))
            good = IsPlain(layer) && (layer.Words = LoadWords(&in)) != NULL;
        if (good)
            layer.Pixels = !IsPlain(layer) ? Image::Create(width, height) : Unpack<Pixel>(&in, width, height);
        good = layer.Pixels != NULL;
        if (!good)
            Drop(layer.Words);
        read += good;
        if (good && (flags & FlagCover))
            good = (layer.Cover = Unpack<uint8_t>(&in, width, height)) != NULL;
    }
    if (good)
        return Document::FromLayers(width, height, layers, count, active);
    for (int i = 0; i < read; i++)
    {
        Drop(layers[i].Pixels);
        Drop(layers[i].Cover);
        Drop(layers[i].Words);
    }
    return NULL;
}

}
