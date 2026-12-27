/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Photoshop files (.psd)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "psd.h"

#include <wchar.h>
#include <zlib.h>

namespace Paint
{

static const char BlendKeys[][5] = { "norm", "mul ", "scrn", "over", "sLit", "hLit", "dark", "lite", "div ",
                                     "idiv", "diff", "lddg", "lbrn", "vLit", "lLit", "pLit", "hMix", "dkCl",
                                     "lgCl", "smud", "fsub", "fdiv", "hue ", "sat ", "colr", "lum " };

static_assert(sizeof(BlendKeys) / sizeof(BlendKeys[0]) == (size_t)Blend::Count, "Every blend mode needs a key");

enum ColorMode
{
    ModeGray = 1,
    ModeIndexed = 2,
    ModeRgb = 3,
    ModeCmyk = 4
};

struct Input
{
    const uint8_t *Data;
    size_t Size, At;
    bool Good;

    bool Has(size_t bytes)
    {
        Good = Good && bytes <= Size - At;
        return Good;
    }

    uint32_t Read(int bytes)
    {
        uint32_t value = 0;
        if (!Has((size_t)bytes))
            return 0;
        for (int i = 0; i < bytes; i++)
            value = value << 8 | Data[At++];
        return value;
    }

    int Short() { return (int16_t)Read(2); }
    int Long() { return (int32_t)Read(4); }

    void Skip(size_t bytes)
    {
        if (Has(bytes))
            At += bytes;
    }

    Input Part(size_t bytes)
    {
        Input part = { Data + At, 0, 0, false };
        if (Has(bytes))
        {
            part.Size = bytes;
            part.Good = true;
            At += bytes;
        }
        return part;
    }

    bool Is(const char *key)
    {
        bool same = Has(4) && !memcmp(Data + At, key, 4);
        if (Good)
            At += 4;
        return same;
    }
};

struct Header
{
    int Width, Height, Channels, Depth, Mode;
};

struct Channel
{
    int Id;
    uint32_t Length;
};

struct Record
{
    Box Area, CoverArea;
    Channel Channels[16];
    int ChannelCount;
    uint8_t CoverFill;
    int Section;
    bool Known;
    Layer Item;
};

bool IsPsd(const uint8_t *data, size_t size)
{
    return size >= 26 && !memcmp(data, "8BPS\0\1", 6);
}

static bool UnpackBits(const uint8_t *from, size_t size, uint8_t *to, size_t room)
{
    size_t in = 0, out = 0;

    while (out < room)
    {
        int code;
        if (in >= size)
            return false;
        code = (int8_t)from[in++];
        if (code >= 0)
        {
            size_t count = (size_t)code + 1;
            if (count > size - in || count > room - out)
                return false;
            memcpy(to + out, from + in, count);
            in += count;
            out += count;
        }
        else if (code != -128)
        {
            size_t count = (size_t)(1 - code);
            if (in >= size || count > room - out)
                return false;
            memset(to + out, from[in++], count);
            out += count;
        }
    }
    return true;
}

static bool ReadPlanes(Input *in, int width, int height, int planes, int depth, uint8_t **out)
{
    size_t bytes = (size_t)depth / 8, stride = (size_t)width * bytes, rows = (size_t)height * planes;
    uint32_t code = in->Read(2);
    uint8_t *raw = (uint8_t *)Allocate(rows * stride, 1);

    *out = NULL;
    if (!in->Good || !raw)
    {
        Free(raw);
        return false;
    }
    if (code == 0)
    {
        if (in->Has(rows * stride))
        {
            memcpy(raw, in->Data + in->At, rows * stride);
            in->At += rows * stride;
        }
    }
    else if (code == 1)
    {
        Input sizes = in->Part(rows * 2);
        for (size_t y = 0; in->Good && y < rows; y++)
        {
            Input row = in->Part(sizes.Read(2));
            in->Good = in->Good && UnpackBits(row.Data, row.Size, raw + y * stride, stride);
        }
    }
    else if (code <= 3)
    {
        z_stream stream;
        int result;
        memset(&stream, 0, sizeof(stream));
        stream.next_in = (Bytef *)(in->Data + in->At);
        stream.avail_in = (uInt)Min(in->Size - in->At, (size_t)0x7FFFFFFF);
        stream.next_out = raw;
        stream.avail_out = (uInt)(rows * stride);
        in->Good = rows * stride <= 0x7FFFFFFF && inflateInit(&stream) == Z_OK;
        if (in->Good)
        {
            result = inflate(&stream, Z_FINISH);
            in->Good = !stream.avail_out && (result == Z_STREAM_END || result == Z_BUF_ERROR || result == Z_OK);
            in->At += stream.total_in;
            inflateEnd(&stream);
        }
        for (size_t y = 0; in->Good && code == 3 && y < rows; y++)
        {
            uint8_t *row = raw + y * stride;
            for (size_t x = bytes; x < stride; x += bytes)
            {
                unsigned value = bytes == 1 ? row[x] + row[x - 1] :
                                 (unsigned)(row[x] << 8 | row[x + 1]) + (unsigned)(row[x - 2] << 8 | row[x - 1]);
                row[x] = (uint8_t)(bytes == 1 ? value : value >> 8);
                if (bytes == 2)
                    row[x + 1] = (uint8_t)value;
            }
        }
    }
    else
        in->Good = false;
    for (size_t i = 0; in->Good && bytes == 2 && i < rows * width; i++)
        raw[i] = raw[i * 2];
    if (!in->Good)
    {
        Free(raw);
        return false;
    }
    *out = raw;
    return true;
}

static void ReadName(Input *in, wchar_t *name)
{
    uint32_t count = in->Read(4);
    int at = 0;

    for (uint32_t i = 0; in->Good && i < count && i < 256; i++)
    {
        wchar_t ch = (wchar_t)in->Read(2);
        if (ch && in->Good && at < MaxName - 1)
            name[at++] = ch;
    }
    if (at)
        name[at] = 0;
}

static void ReadBlock(Input *in, const char *key, Record *record)
{
    Tuning *tuning = &record->Item.Adjust;
    int32_t *v = tuning->Values;
    Effect kind = Effect::None;

    if (!memcmp(key, "luni", 4))
        ReadName(in, record->Item.Name);
    else if (!memcmp(key, "lsct", 4) || !memcmp(key, "lsdk", 4))
        record->Section = in->Long();
    else if (!memcmp(key, "nvrt", 4))
        kind = Effect::Invert;
    else if (!memcmp(key, "thrs", 4))
    {
        kind = Effect::Threshold;
        v[0] = in->Short();
    }
    else if (!memcmp(key, "post", 4))
    {
        kind = Effect::Posterize;
        v[0] = in->Short();
    }
    else if (!memcmp(key, "levl", 4))
    {
        kind = Effect::Levels;
        in->Skip(2);
        v[0] = in->Short();
        v[2] = in->Short();
        v[3] = in->Short();
        v[4] = in->Short();
        v[1] = in->Short();
        for (int set = 1; set < 4; set++)
        {
            int32_t *own = v + ValueAt(kind, set, 0);
            own[0] = in->Short();
            own[2] = in->Short();
            own[3] = in->Short();
            own[4] = in->Short();
            own[1] = in->Short();
        }
    }
    else if (!memcmp(key, "hue2", 4))
    {
        int at;
        kind = Effect::HueSaturation;
        in->Skip(2);
        v[3] = in->Read(1) != 0;
        in->Skip(1);
        at = v[3] ? 0 : 6;
        in->Skip((size_t)at);
        v[0] = in->Short();
        v[1] = in->Short();
        v[2] = in->Short();
        if (v[3])
        {
            v[0] = v[0] > 180 ? v[0] - 360 : v[0];
            v[1] = v[1] * 2 - 100;
        }
    }
    else if (!memcmp(key, "brit", 4) || !memcmp(key, "curv", 4) || !memcmp(key, "expA", 4) ||
             !memcmp(key, "vibA", 4) || !memcmp(key, "hue ", 4) || !memcmp(key, "blnc", 4) ||
             !memcmp(key, "blwh", 4) || !memcmp(key, "phfl", 4) || !memcmp(key, "mixr", 4) ||
             !memcmp(key, "clrL", 4) || !memcmp(key, "grdm", 4) || !memcmp(key, "selc", 4))
        record->Known = false;
    if (kind == Effect::None)
        return;
    tuning->Kind = kind;
    if (!in->Good || !ValidTuning(tuning))
    {
        memset(tuning, 0, sizeof(*tuning));
        record->Known = false;
    }
}

static bool ReadRecord(Input *in, Record *record)
{
    uint32_t length;
    uint8_t flags;
    Input extra, part;
    int name;

    memset(record, 0, sizeof(*record));
    record->Known = true;
    record->Area.Top = in->Long();
    record->Area.Left = in->Long();
    record->Area.Bottom = in->Long();
    record->Area.Right = in->Long();
    record->ChannelCount = (int)in->Read(2);
    if (!in->Good || record->ChannelCount > 16)
        return false;
    for (int i = 0; i < record->ChannelCount; i++)
    {
        record->Channels[i].Id = in->Short();
        record->Channels[i].Length = in->Read(4);
    }
    if (!in->Is("8BIM") || !in->Has(4))
        return false;
    for (int i = 0; i < (int)Blend::Count; i++)
    {
        if (!memcmp(in->Data + in->At, BlendKeys[i], 4))
            record->Item.Mode = (Blend)i;
    }
    in->Skip(4);
    record->Item.Opacity = (uint8_t)in->Read(1);
    record->Item.Clipped = in->Read(1) != 0;
    flags = (uint8_t)in->Read(1);
    record->Item.Locked = (flags & 1) != 0;
    record->Item.Visible = !(flags & 2);
    in->Skip(1);
    extra = in->Part(in->Read(4));
    length = extra.Read(4);
    part = extra.Part(length);
    if (length >= 18)
    {
        record->CoverArea.Top = part.Long();
        record->CoverArea.Left = part.Long();
        record->CoverArea.Bottom = part.Long();
        record->CoverArea.Right = part.Long();
        record->CoverFill = (uint8_t)part.Read(1);
        record->Item.CoverOff = (part.Read(1) & 2) != 0;
    }
    extra.Skip(extra.Read(4));
    name = (int)extra.Read(1);
    part = extra.Part((size_t)((name + 4) & ~3) - 1);
    for (int i = 0; part.Good && i < Min(name, MaxName - 1); i++)
        record->Item.Name[i] = part.Data[i];
    while (extra.Good && extra.Size - extra.At >= 12)
    {
        char key[4];
        extra.Skip(4);
        memcpy(key, extra.Data + extra.At, 4);
        extra.Skip(4);
        length = extra.Read(4);
        part = extra.Part(Min((size_t)length, extra.Size - extra.At));
        ReadBlock(&part, key, record);
        if (length & 1 && extra.At < extra.Size && !(extra.Data[extra.At]))
            extra.Skip(1);
    }
    return in->Good;
}

static bool ReadLayerPixels(Input *in, const Header &header, Record *record)
{
    Image *pixels = Image::Create(header.Width, header.Height);
    Box area = record->Area, seen = Intersect(area, pixels ? pixels->Bounds() : area);
    bool alpha = false, good = pixels != NULL;
    int inks = header.Mode == ModeCmyk ? 4 : header.Mode == ModeGray ? 1 : 3;
    Image *extra = good && inks == 4 ? Image::Create(header.Width, header.Height) : NULL;

    good = good && (inks != 4 || extra);
    for (int i = 0; i < record->ChannelCount; i++)
    {
        int id = record->Channels[i].Id;
        Input data = in->Part(record->Channels[i].Length);
        Box box = id == -2 ? record->CoverArea : area;
        uint8_t *plane;
        if (!good || !data.Good)
        {
            good = false;
            continue;
        }
        if (box.Empty() || (id < -2) || id >= inks)
            continue;
        if (box.Width() > MaxSide * 4 || box.Height() > MaxSide * 4 ||
            (int64_t)box.Width() * box.Height() > MaxPixels * 2 ||
            !ReadPlanes(&data, box.Width(), box.Height(), 1, header.Depth, &plane))
        {
            good = false;
            continue;
        }
        if (id == -2)
        {
            Mask *cover = Mask::Create(header.Width, header.Height);
            Box part = Intersect(box, pixels->Bounds());
            if (cover)
                memset(cover->Data, record->CoverFill, cover->Bytes());
            for (int y = part.Top; cover && y < part.Bottom && !part.Empty(); y++)
                memcpy(cover->Row(y) + part.Left,
                       plane + (size_t)(y - box.Top) * box.Width() + part.Left - box.Left, (size_t)part.Width());
            Drop(record->Item.Cover);
            record->Item.Cover = cover;
            good = cover != NULL;
        }
        else
        {
            alpha |= id == -1;
            for (int y = seen.Top; y < seen.Bottom; y++)
            {
                const uint8_t *from = plane + (size_t)(y - area.Top) * area.Width() - area.Left;
                Pixel *row = (id == 3 ? extra : pixels)->Row(y);
                for (int x = seen.Left; x < seen.Right; x++)
                {
                    if (id == -1)
                        row[x] |= (Pixel)from[x] << 24;
                    else if (id == 3)
                        row[x] = from[x];
                    else
                        row[x] |= from[x] * (inks == 1 ? 0x010101u : id == 0 ? 0x010000u : id == 1 ? 0x0100u : 1u);
                }
            }
        }
        Free(plane);
    }
    for (int y = seen.Top; good && y < seen.Bottom; y++)
    {
        Pixel *row = pixels->Row(y);
        for (int x = seen.Left; x < seen.Right; x++)
        {
            Pixel p = alpha ? row[x] : row[x] | 0xFF000000;
            if (extra)
            {
                unsigned k = extra->Row(y)[x];
                p = MakePixel(AlphaOf(p), Mul255(RedOf(p), k), Mul255(GreenOf(p), k), Mul255(BlueOf(p), k));
            }
            row[x] = Premultiply(p);
        }
    }
    Drop(extra);
    if (!good)
        Drop(pixels);
    record->Item.Pixels = pixels;
    return good;
}

static Document *ReadLayers(Input in, const Header &header)
{
    int count = abs(in.Short()), kept = 0, depth = 0;
    Record *records;
    Layer layers[MaxLayers];
    Document *document = NULL;
    bool good, hidden[33] = { false };
    unsigned faded[33] = { 255 };

    if (!in.Good || !count || !(records = (Record *)Allocate((size_t)count, sizeof(Record))))
        return NULL;
    good = true;
    for (int i = 0; good && i < count; i++)
        good = ReadRecord(&in, &records[i]);
    for (int i = 0; good && i < count; i++)
        good = ReadLayerPixels(&in, header, &records[i]);
    for (int i = count - 1; good && i >= 0; i--)
    {
        Record &record = records[i];
        if (record.Section == 1 || record.Section == 2)
        {
            if (depth == 32)
                good = false;
            else
            {
                hidden[depth + 1] = hidden[depth] || !record.Item.Visible;
                faded[depth + 1] = Mul255(faded[depth], record.Item.Opacity);
                depth++;
            }
        }
        else if (record.Section == 3)
            depth = Max(0, depth - 1);
        else
        {
            record.Item.Visible = record.Item.Visible && !hidden[depth];
            record.Item.Opacity = (uint8_t)Mul255(record.Item.Opacity, faded[depth]);
        }
        good = good && record.Known;
        kept += !record.Section;
    }
    good = good && kept && kept <= MaxLayers;
    kept = 0;
    for (int i = 0; i < count; i++)
    {
        if (good && !records[i].Section)
            layers[kept++] = records[i].Item;
        else
        {
            Drop(records[i].Item.Pixels);
            Drop(records[i].Item.Cover);
        }
    }
    if (good)
        document = Document::FromLayers(header.Width, header.Height, layers, kept, kept - 1);
    Free(records);
    return document;
}

static Document *ReadMerged(Input in, const Header &header, const uint8_t *palette, bool alpha, const wchar_t *name)
{
    int inks = header.Mode == ModeCmyk ? 4 : header.Mode == ModeRgb ? 3 : 1;
    int planes = Min(header.Channels, inks + (alpha ? 1 : 0));
    size_t count = (size_t)header.Width * header.Height;
    uint8_t *data;
    Image *image;

    if (header.Channels < inks || (header.Mode == ModeIndexed && !palette) ||
        !(image = Image::Create(header.Width, header.Height)))
        return NULL;
    if (header.Channels > planes && in.Good && in.Size - in.At >= 2 && in.Data[in.At + 1] == 1 && !in.Data[in.At])
    {
        size_t rows = (size_t)header.Height * header.Channels, body = 0, used = (size_t)header.Height * planes;
        Input sizes = in;
        uint8_t *part = NULL;
        sizes.Skip(2);
        for (size_t i = 0; sizes.Good && i < rows; i++)
        {
            uint32_t length = sizes.Read(2);
            body += i < used ? length : 0;
        }
        if (sizes.Has(body))
            part = (uint8_t *)Allocate(2 + used * 2 + body, 1);
        if (part)
        {
            memcpy(part, in.Data + in.At, 2 + used * 2);
            memcpy(part + 2 + used * 2, sizes.Data + sizes.At, body);
            Input packed = { part, 2 + used * 2 + body, 0, true };
            if (!ReadPlanes(&packed, header.Width, header.Height, planes, header.Depth, &data))
                data = NULL;
            Free(part);
        }
        else
            data = NULL;
    }
    else if (!ReadPlanes(&in, header.Width, header.Height, planes, header.Depth, &data))
        data = NULL;
    if (!data)
    {
        image->Release();
        return NULL;
    }
    for (size_t i = 0; i < count; i++)
    {
        unsigned r = data[i], g = r, b = r, a = planes > inks ? data[count * inks + i] : 255;
        if (header.Mode == ModeIndexed)
        {
            r = palette[r];
            g = palette[256 + g];
            b = palette[512 + b];
        }
        else if (inks >= 3)
        {
            g = data[count + i];
            b = data[count * 2 + i];
        }
        if (inks == 4)
        {
            unsigned k = data[count * 3 + i];
            r = Mul255(r, k);
            g = Mul255(g, k);
            b = Mul255(b, k);
        }
        r = Min(a, r - Min(r, 255 - a));
        g = Min(a, g - Min(g, 255 - a));
        b = Min(a, b - Min(b, 255 - a));
        image->Data[i] = MakePixel(a, r, g, b);
    }
    Free(data);
    return Document::FromImage(image, name);
}

Document *LoadPsd(const uint8_t *data, size_t size, const wchar_t *background)
{
    Input in = { data, size, 6, true }, part, layers;
    Header header;
    const uint8_t *palette = NULL;
    Document *document = NULL;
    bool alpha = false;
    uint32_t length;

    if (!IsPsd(data, size))
        return NULL;
    in.Skip(6);
    header.Channels = (int)in.Read(2);
    header.Height = in.Long();
    header.Width = in.Long();
    header.Depth = (int)in.Read(2);
    header.Mode = (int)in.Read(2);
    if (header.Width < 1 || header.Height < 1 || header.Width > MaxSide || header.Height > MaxSide ||
        (int64_t)header.Width * header.Height > MaxPixels || header.Channels < 1 || header.Channels > 56 ||
        (header.Depth != 8 && header.Depth != 16) || header.Mode < ModeGray || header.Mode > ModeCmyk)
        return NULL;
    part = in.Part(in.Read(4));
    if (part.Good && part.Size >= 768)
        palette = part.Data;
    in.Skip(in.Read(4));
    part = in.Part(in.Read(4));
    if (part.Good && part.Size >= 4)
    {
        length = part.Read(4);
        if (length)
        {
            layers = part.Part(length);
            alpha = layers.Good && layers.Size >= 2 && (layers.Data[0] & 0x80);
            document = header.Mode == ModeIndexed ? NULL : ReadLayers(layers, header);
        }
        part.Skip(part.At < part.Size ? part.Read(4) : 0);
        while (!document && part.Good && part.Size - part.At >= 12)
        {
            bool deep;
            part.Skip(4);
            deep = !memcmp(part.Data + part.At, "Lr16", 4);
            part.Skip(4);
            layers = part.Part(part.Read(4));
            if (deep && layers.Good && layers.Size >= 2)
            {
                alpha = (layers.Data[0] & 0x80) != 0;
                document = ReadLayers(layers, header);
            }
            part.Skip(Min((size_t)(-(int)(layers.Size & 3) & 3), part.Size - part.At));
        }
    }
    return document ? document : ReadMerged(in, header, palette, alpha, background);
}

struct Output
{
    List<uint8_t> *Bytes;
    bool Good;

    void Write(uint32_t value, int bytes)
    {
        for (int i = bytes - 1; i >= 0; i--)
            Good = Good && Bytes->Add((uint8_t)(value >> (i * 8)));
    }

    void Key(const char *key) { Good = Good && Bytes->Append((const uint8_t *)key, 4); }
    int Hole()
    {
        Write(0, 4);
        return Bytes->Count();
    }

    void Patch(int at, uint32_t value, int bytes)
    {
        for (int i = 0; Good && i < bytes; i++)
            (*Bytes)[at + i] = (uint8_t)(value >> ((bytes - 1 - i) * 8));
    }

    void Close(int hole, int align)
    {
        while (Good && (Bytes->Count() - hole) % align)
            Write(0, 1);
        Patch(hole - 4, (uint32_t)(Bytes->Count() - hole), 4);
    }
};

static void PackBits(const uint8_t *row, int count, Output *out)
{
    for (int at = 0; at < count;)
    {
        int run = 1, plain;
        while (at + run < count && run < 128 && row[at + run] == row[at])
            run++;
        if (run >= 3)
        {
            out->Write((uint32_t)(1 - run) & 255, 1);
            out->Write(row[at], 1);
            at += run;
            continue;
        }
        plain = run;
        while (at + plain < count && plain < 128 &&
               !(at + plain + 2 < count && row[at + plain] == row[at + plain + 1] &&
                 row[at + plain] == row[at + plain + 2]))
            plain++;
        out->Write((uint32_t)plain - 1, 1);
        out->Good = out->Good && out->Bytes->Append(row + at, plain);
        at += plain;
    }
}

template <class F> static void WritePlane(Output *out, const Box &box, int sizes, F value)
{
    uint8_t *line = (uint8_t *)Allocate((size_t)Max(1, box.Width()), 1);

    out->Good = out->Good && line;
    for (int y = box.Top; out->Good && y < box.Bottom; y++)
    {
        int start = out->Bytes->Count();
        for (int x = box.Left; x < box.Right; x++)
            line[x - box.Left] = (uint8_t)value(x, y);
        PackBits(line, box.Width(), out);
        out->Patch(sizes + (y - box.Top) * 2, (uint32_t)(out->Bytes->Count() - start), 2);
    }
    Free(line);
}

static int WriteSizes(Output *out, int rows)
{
    int at = out->Bytes->Count();

    for (int i = 0; out->Good && i < rows; i++)
        out->Write(0, 2);
    return at;
}

static bool WriteAdjustment(Output *out, const Tuning &tuning)
{
    const int32_t *v = tuning.Values;
    const char *key = tuning.Kind == Effect::Invert ? "nvrt" : tuning.Kind == Effect::Threshold ? "thrs" :
                      tuning.Kind == Effect::Posterize ? "post" : tuning.Kind == Effect::Levels ? "levl" :
                      tuning.Kind == Effect::HueSaturation ? "hue2" : NULL;
    int hole;

    if (!key)
        return false;
    if (!out)
        return true;
    out->Key("8BIM");
    out->Key(key);
    hole = out->Hole();
    switch (tuning.Kind)
    {
        case Effect::Threshold:
        case Effect::Posterize:
            out->Write((uint32_t)v[0], 2);
            break;
        case Effect::Levels:
            out->Write(2, 2);
            for (int i = 0; i < 29; i++)
            {
                const int32_t *own = i < 4 ? v + ValueAt(tuning.Kind, i, 0) : NULL;
                out->Write(own ? (uint32_t)own[0] : 0, 2);
                out->Write(own ? (uint32_t)own[2] : 255, 2);
                out->Write(own ? (uint32_t)own[3] : 0, 2);
                out->Write(own ? (uint32_t)own[4] : 255, 2);
                out->Write(own ? (uint32_t)own[1] : 100, 2);
            }
            break;
        case Effect::HueSaturation:
        {
            static const int16_t Ranges[6][4] = { { 315, 345, 15, 45 },    { 15, 45, 75, 105 },
                                                  { 75, 105, 135, 165 },   { 135, 165, 195, 225 },
                                                  { 195, 225, 255, 285 },  { 255, 285, 315, 345 } };
            out->Write(2, 2);
            out->Write((uint32_t)v[3], 1);
            out->Write(0, 1);
            out->Write(v[3] ? (uint32_t)((v[0] + 360) % 360) : 0, 2);
            out->Write(v[3] ? (uint32_t)((v[1] + 100) / 2) : 25, 2);
            out->Write(v[3] ? (uint32_t)v[2] : 0, 2);
            for (int i = 0; i < 3; i++)
                out->Write(v[3] ? 0 : (uint32_t)v[i], 2);
            for (int i = 0; i < 6; i++)
            {
                for (int k = 0; k < 4; k++)
                    out->Write((uint32_t)Ranges[i][k], 2);
                out->Write(0, 4);
                out->Write(0, 2);
            }
            break;
        }
        default:
            break;
    }
    out->Close(hole, 2);
    return true;
}

static void WriteRecord(Output *out, const Layer &layer, const Box &box, int *lengths)
{
    int planes = layer.Cover ? 5 : 4, extra, hole, name = 0;
    char plain[MaxName];

    out->Write((uint32_t)box.Top, 4);
    out->Write((uint32_t)box.Left, 4);
    out->Write((uint32_t)box.Bottom, 4);
    out->Write((uint32_t)box.Right, 4);
    out->Write((uint32_t)planes, 2);
    for (int i = 0; i < planes; i++)
    {
        out->Write((uint32_t)(i == 0 ? -1 : i == 4 ? -2 : i - 1), 2);
        lengths[i] = out->Hole() - 4;
    }
    out->Key("8BIM");
    out->Key(BlendKeys[(int)layer.Mode]);
    out->Write(layer.Opacity, 1);
    out->Write(layer.Clipped, 1);
    out->Write((layer.Locked ? 1u : 0) | (layer.Visible ? 0 : 2u) | 8u |
               (layer.Adjust.Kind != Effect::None ? 16u : 0), 1);
    out->Write(0, 1);
    extra = out->Hole();
    out->Write(layer.Cover ? 20 : 0, 4);
    if (layer.Cover)
    {
        out->Write(0, 4);
        out->Write(0, 4);
        out->Write((uint32_t)layer.Cover->Height, 4);
        out->Write((uint32_t)layer.Cover->Width, 4);
        out->Write(255, 1);
        out->Write(layer.CoverOff ? 2 : 0, 1);
        out->Write(0, 2);
    }
    out->Write(0, 4);
    for (; layer.Name[name] && name < MaxName - 1; name++)
        plain[name] = layer.Name[name] < 128 ? (char)layer.Name[name] : '?';
    out->Write((uint32_t)name, 1);
    out->Good = out->Good && out->Bytes->Append((const uint8_t *)plain, name);
    for (int i = name + 1; i & 3; i++)
        out->Write(0, 1);
    out->Key("8BIM");
    out->Key("luni");
    hole = out->Hole();
    out->Write((uint32_t)name, 4);
    for (int i = 0; i < name; i++)
        out->Write((uint32_t)layer.Name[i], 2);
    out->Close(hole, 4);
    if (layer.Adjust.Kind != Effect::None)
        WriteAdjustment(out, layer.Adjust);
    out->Close(extra, 2);
}

static unsigned ChannelIn(Pixel p, int plane)
{
    p = plane ? Unpremultiply(p) : p;
    return plane == 0 ? AlphaOf(p) : plane == 1 ? RedOf(p) : plane == 2 ? GreenOf(p) : BlueOf(p);
}

static void WriteLayerPixels(Output *out, const Layer &layer, const Box &box, const int *lengths)
{
    for (int i = 0; i < (layer.Cover ? 5 : 4); i++)
    {
        int start = out->Bytes->Count(), sizes;
        Box area = i == 4 ? layer.Cover->Bounds() : box;
        out->Write(1, 2);
        sizes = WriteSizes(out, area.Height());
        if (i == 4)
            WritePlane(out, area, sizes, [&](int x, int y) { return (unsigned)layer.Cover->Row(y)[x]; });
        else
            WritePlane(out, area, sizes, [&](int x, int y) { return ChannelIn(layer.Pixels->Row(y)[x], i); });
        out->Patch(lengths[i], (uint32_t)(out->Bytes->Count() - start), 4);
    }
}

bool FitsPsd(const Document *document)
{
    for (int i = 0; i < document->LayerCount(); i++)
    {
        const Tuning &tuning = document->LayerAt(i).Adjust;
        if (tuning.Kind != Effect::None && !WriteAdjustment(NULL, tuning))
            return false;
    }
    return true;
}

bool SavePsd(const Document *document, List<uint8_t> *bytes)
{
    Output out = { bytes, true };
    const Image *flat = document->Flat();
    int lengths[MaxLayers][5], section, info, sizes, kept[MaxLayers], count = 0;
    Box boxes[MaxLayers];

    out.Key("8BPS");
    out.Write(1, 2);
    out.Write(0, 4);
    out.Write(0, 2);
    out.Write(4, 2);
    out.Write((uint32_t)document->Height(), 4);
    out.Write((uint32_t)document->Width(), 4);
    out.Write(8, 2);
    out.Write(ModeRgb, 2);
    out.Write(0, 4);
    out.Write(0, 4);
    for (int i = 0; i < document->LayerCount(); i++)
    {
        const Tuning &tuning = document->LayerAt(i).Adjust;
        if (tuning.Kind == Effect::None || WriteAdjustment(NULL, tuning))
            kept[count++] = i;
    }
    section = out.Hole();
    info = out.Hole();
    out.Write((uint32_t)-count, 2);
    for (int i = 0; i < count; i++)
    {
        const Layer &layer = document->LayerAt(kept[i]);
        boxes[i] = ImageBounds(layer.Pixels);
        if (boxes[i].Empty())
            boxes[i] = MakeBox(0, 0, 0, 0);
        WriteRecord(&out, layer, boxes[i], lengths[i]);
    }
    for (int i = 0; i < count; i++)
        WriteLayerPixels(&out, document->LayerAt(kept[i]), boxes[i], lengths[i]);
    out.Close(info, 4);
    out.Write(0, 4);
    out.Close(section, 2);
    out.Write(1, 2);
    sizes = WriteSizes(&out, flat->Height * 4);
    for (int i = 0; i < 4; i++)
        WritePlane(&out, flat->Bounds(), sizes + i * flat->Height * 2, [&](int x, int y) {
            Pixel p = flat->Row(y)[x];
            return i < 3 ? ((p >> (16 - i * 8)) & 255) + 255 - AlphaOf(p) : AlphaOf(p);
        });
    return out.Good;
}

}
