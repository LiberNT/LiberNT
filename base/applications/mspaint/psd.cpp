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
                                     "lgCl", "smud", "fsub", "fdiv", "hue ", "sat ", "colr", "lum ", "pass" };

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

    float Single()
    {
        uint32_t bits = Read(4);
        float value;
        memcpy(&value, &bits, sizeof(value));
        return value;
    }

    double Double()
    {
        uint64_t bits = (uint64_t)Read(4) << 32;
        double value;
        bits |= Read(4);
        memcpy(&value, &bits, sizeof(value));
        return value;
    }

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
    bool Known, Newer;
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

static bool ReadId(Input *in, const char *const *keys, int count, int *which)
{
    uint32_t length = in->Read(4);
    Input id = in->Part(length ? length : 4);

    *which = -1;
    for (int i = 0; id.Good && i < count; i++)
    {
        if (strlen(keys[i]) == id.Size && !memcmp(keys[i], id.Data, id.Size))
            *which = i;
    }
    return id.Good;
}

static void SkipText(Input *in)
{
    uint32_t count = in->Read(4);

    in->Skip((size_t)count * 2);
}

static uint32_t ReadItems(Input *in, const char *const *keys, int count, int32_t *values, int depth)
{
    uint32_t found = 0, items;
    int which;

    SkipText(in);
    ReadId(in, NULL, 0, &which);
    items = in->Read(4);
    for (uint32_t i = 0; in->Good && i < items; i++)
    {
        const uint8_t *type;
        double value = 0;
        bool number = true;
        ReadId(in, keys, count, &which);
        type = in->Data + in->At;
        in->Skip(4);
        if (!in->Good)
            break;
        if (!memcmp(type, "long", 4))
            value = in->Long();
        else if (!memcmp(type, "bool", 4))
            value = in->Read(1) != 0;
        else if (!memcmp(type, "doub", 4))
            value = in->Double();
        else if (!memcmp(type, "UntF", 4))
        {
            in->Skip(4);
            value = in->Double();
        }
        else
        {
            int other;
            number = false;
            if (!memcmp(type, "TEXT", 4))
                SkipText(in);
            else if (!memcmp(type, "enum", 4))
            {
                ReadId(in, NULL, 0, &other);
                ReadId(in, NULL, 0, &other);
            }
            else if (!memcmp(type, "Objc", 4) && depth < 8)
                ReadItems(in, NULL, 0, NULL, depth + 1);
            else
                in->Good = false;
        }
        if (in->Good && number && which >= 0 && value >= -100000 && value <= 100000)
        {
            values[which] = Round((float)value);
            found |= 1u << which;
        }
    }
    return in->Good ? found : 0;
}

static Pixel FromXyz(float x, float y, float z)
{
    const float linear[3] = { 3.1338561f * x - 1.6168667f * y - 0.4906146f * z,
                              -0.9787684f * x + 1.9161415f * y + 0.0334540f * z,
                              0.0719453f * x - 0.2289914f * y + 1.4052427f * z };
    unsigned level[3];

    for (int c = 0; c < 3; c++)
    {
        float v = Clamp(linear[c], 0.0f, 1.0f);
        level[c] = (unsigned)Round((v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f) * 255);
    }
    return MakePixel(255, level[0], level[1], level[2]);
}

static float FromLab(float t)
{
    return t > 6 / 29.0f ? t * t * t : (t - 4 / 29.0f) * 108 / 841;
}

static bool ReadColor(Input *in, Pixel *color)
{
    uint32_t space = in->Read(2), part[4];

    for (int i = 0; i < 4; i++)
        part[i] = in->Read(2);
    if (space == 0)
        *color = MakePixel(255, (part[0] * 255 + 32767) / 65535, (part[1] * 255 + 32767) / 65535,
                           (part[2] * 255 + 32767) / 65535);
    else if (space == 7)
    {
        float y = (part[0] / 100.0f + 16) / 116, x = y + (int16_t)part[1] / 50000.0f;
        float z = y - (int16_t)part[2] / 20000.0f;
        *color = FromXyz(0.9642f * FromLab(x), FromLab(y), 0.8249f * FromLab(z));
    }
    else if (space == 8)
    {
        uint32_t gray = 255 - (Min(part[0], 10000u) * 255 + 5000) / 10000;
        *color = MakePixel(255, gray, gray, gray);
    }
    else
        return false;
    return in->Good;
}

static bool FitCurve(const float *x, const float *y, int count, int32_t *moves)
{
    static const int X[5] = { 0, 64, 128, 192, 255 };
    float bend[19] = { 0 }, rest[19] = { 0 }, wide, part, up;
    uint8_t curve[256], ours[256];
    bool same = count == 5;

    for (int i = 0; i < count; i++)
    {
        same = same && x[i] == X[i];
        if (i && x[i] <= x[i - 1])
            return false;
    }
    for (int i = 1; i < count - 1; i++)
    {
        part = (x[i] - x[i - 1]) / (x[i + 1] - x[i - 1]);
        up = part * bend[i - 1] + 2;
        bend[i] = (part - 1) / up;
        rest[i] = (y[i + 1] - y[i]) / (x[i + 1] - x[i]) - (y[i] - y[i - 1]) / (x[i] - x[i - 1]);
        rest[i] = (6 * rest[i] / (x[i + 1] - x[i - 1]) - part * rest[i - 1]) / up;
    }
    bend[count - 1] = 0;
    for (int i = count - 2; i >= 0; i--)
        bend[i] = bend[i] * bend[i + 1] + rest[i];
    for (int v = 0, i = 0; v < 256; v++)
    {
        while (i < count - 2 && v > x[i + 1])
            i++;
        wide = x[i + 1] - x[i];
        part = Clamp((x[i + 1] - v) / wide, 0.0f, 1.0f);
        up = 1 - part;
        curve[v] = (uint8_t)Clamp(Round(part * y[i] + up * y[i + 1] + ((part * part * part - part) * bend[i] +
                                        (up * up * up - up) * bend[i + 1]) * wide * wide / 6), 0, 255);
    }
    for (int i = 0; i < 5; i++)
        moves[i] = Clamp(Round((curve[X[i]] - X[i]) / 0.64f), -100, 100);
    MakeSpline(moves, ours);
    for (int v = 0; !same && v < 256; v++)
    {
        if (abs(ours[v] - curve[v]) > 6)
            return false;
    }
    return true;
}

static bool ReadCurves(Input *in, int32_t *values)
{
    bool drawn = in->Read(1) != 0;
    uint32_t version = in->Read(2), sets = in->Read(4);
    int count = 0;

    if (drawn || (version != 1 && version != 4))
        return false;
    for (int set = 0; in->Good && set < 32; set++)
    {
        float x[19], y[19];
        if (version == 1 ? !(sets >> set & 1) : (uint32_t)set >= sets)
            continue;
        count = (int)in->Read(2);
        if (count < 2 || count > 19)
            return false;
        for (int i = 0; i < count; i++)
        {
            y[i] = (float)in->Short();
            x[i] = (float)in->Short();
        }
        if (set < 4 && !FitCurve(x, y, count, values + ValueAt(Effect::Curves, set, 0)))
            return false;
    }
    return in->Good;
}

static bool ReadGradient(Input *in, int32_t *values)
{
    uint32_t version = in->Read(2), count;
    Pixel colors[2] = { 0, 0 };

    values[0] = in->Read(1) != 0;
    in->Skip(1);
    if (version == 3 && in->Has(1) && in->Data[in->At])
        in->Skip(4);
    SkipText(in);
    count = in->Read(2);
    if (!in->Good || (version != 1 && version != 3) || count != 2)
        return false;
    for (uint32_t i = 0; i < 2; i++)
    {
        uint32_t place = in->Read(4), middle = in->Read(4);
        if (place != i * 4096 || (i && middle != 50) || !ReadColor(in, &colors[i]))
            return false;
        in->Skip(2);
    }
    values[FirstColor] = (int32_t)colors[0];
    values[SecondColor] = (int32_t)colors[1];
    return in->Good;
}

static bool ReadTone(Input *in, const char *key, Tuning *tuning)
{
    static const char *const Bright[] = { "Brgh", "Cntr", "useLegacy" };
    static const char *const Vivid[] = { "vibrance", "Strt" };
    static const char *const Inks[] = { "Rd  ", "Yllw", "Grn ", "Cyn ", "Bl  ", "Mgnt", "useTint" };
    int32_t *v = tuning->Values, more[7] = { 0 };

    if (!memcmp(key, "CgEd", 4))
    {
        in->Skip(4);
        if ((ReadItems(in, Bright, 3, more, 0) & 3) != 3)
            return false;
        tuning->Kind = Effect::Brightness;
        v[0] = more[0];
        v[1] = more[1];
        return !more[2] || (!more[0] && !more[1]);
    }
    if (!memcmp(key, "brit", 4))
    {
        tuning->Kind = Effect::Brightness;
        v[0] = in->Short();
        v[1] = in->Short();
        return !v[0] && !v[1];
    }
    if (!memcmp(key, "curv", 4))
    {
        tuning->Kind = Effect::Curves;
        return ReadCurves(in, v);
    }
    if (!memcmp(key, "expA", 4))
    {
        float step[3];
        tuning->Kind = Effect::Exposure;
        in->Skip(2);
        for (int i = 0; i < 3; i++)
        {
            step[i] = in->Single();
            if (!(step[i] >= -20 && step[i] <= 20))
                return false;
            v[i] = Round(step[i] * 100);
        }
        return true;
    }
    if (!memcmp(key, "vibA", 4))
    {
        tuning->Kind = Effect::Vibrance;
        in->Skip(4);
        ReadItems(in, Vivid, 2, v, 0);
        return true;
    }
    if (!memcmp(key, "blwh", 4))
    {
        tuning->Kind = Effect::BlackWhite;
        in->Skip(4);
        if ((ReadItems(in, Inks, 7, more, 0) & 63) != 63)
            return false;
        memcpy(v, more, 6 * sizeof(int32_t));
        return !more[6];
    }
    if (!memcmp(key, "blnc", 4))
    {
        tuning->Kind = Effect::ColorBalance;
        for (int i = 0; i < 9; i++)
            v[i] = in->Short();
        return true;
    }
    if (!memcmp(key, "phfl", 4))
    {
        uint32_t version = in->Read(2);
        Pixel color = 0;
        tuning->Kind = Effect::PhotoFilter;
        if (version == 3)
        {
            float x = in->Long() / 32768.0f, y = in->Long() / 32768.0f, z = in->Long() / 32768.0f;
            color = FromXyz(x, y, z);
        }
        else if (version != 2 || !ReadColor(in, &color))
            return false;
        v[0] = in->Long();
        v[FirstColor] = (int32_t)color;
        return true;
    }
    if (!memcmp(key, "mixr", 4))
    {
        bool gray;
        tuning->Kind = Effect::ChannelMixer;
        in->Skip(2);
        gray = in->Read(2) != 0;
        for (int set = 0; set < 3; set++)
        {
            int32_t *own = v + ValueAt(Effect::ChannelMixer, set, 0);
            if (set && gray)
            {
                memcpy(own, v, 4 * sizeof(int32_t));
                continue;
            }
            for (int i = 0; i < 3; i++)
                own[i] = in->Short();
            in->Skip(2);
            own[3] = in->Short();
        }
        return true;
    }
    if (!memcmp(key, "selc", 4))
    {
        int moved = 0;
        bool absolute;
        tuning->Kind = Effect::SelectiveColor;
        in->Skip(2);
        absolute = in->Read(2) != 0;
        in->Skip(8);
        for (int set = 0; set < 9; set++)
        {
            for (int i = 0; i < 4; i++)
            {
                int amount = in->Short();
                v[ValueAt(Effect::SelectiveColor, set, i)] = amount;
                moved |= amount;
            }
        }
        return !absolute || !moved;
    }
    tuning->Kind = Effect::GradientMap;
    return ReadGradient(in, v);
}

static bool IsTone(const char *key)
{
    static const char Keys[] = "britcurvexpAvibAblwhblncphflmixrselcgrdmCgEd";

    for (int i = 0; Keys[i]; i += 4)
    {
        if (!memcmp(key, Keys + i, 4))
            return true;
    }
    return false;
}

static void ReadBlend(Input *in, Blend *mode)
{
    if (!in->Has(4))
        return;
    for (int i = 0; i < (int)Blend::Count; i++)
    {
        if (!memcmp(in->Data + in->At, BlendKeys[i], 4))
            *mode = (Blend)i;
    }
    in->Skip(4);
}

static void ReadBlock(Input *in, const char *key, Record *record)
{
    Tuning *tuning = &record->Item.Adjust;
    int32_t *v = tuning->Values;
    Effect kind = Effect::None;

    if (!memcmp(key, "luni", 4))
        ReadName(in, record->Item.Name);
    else if (!memcmp(key, "iOpa", 4))
        record->Item.Fill = (uint8_t)in->Read(1);
    else if (!memcmp(key, "lsct", 4) || !memcmp(key, "lsdk", 4))
    {
        record->Section = in->Long();
        if (in->Good && in->Has(8) && in->Is("8BIM"))
            ReadBlend(in, &record->Item.Mode);
    }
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
    else if (IsTone(key))
    {
        Tuning tone;
        bool newer = !memcmp(key, "CgEd", 4), good;
        if (!memcmp(key, "brit", 4) && record->Newer)
            return;
        memset(&tone, 0, sizeof(tone));
        good = ReadTone(in, key, &tone);
        if (newer && tone.Kind == Effect::None)
            return;
        good = good && in->Good && ValidTuning(&tone);
        record->Newer = newer;
        record->Known = good;
        *tuning = tone;
        if (!good)
            memset(tuning, 0, sizeof(*tuning));
        return;
    }
    else if (!memcmp(key, "hue ", 4) || !memcmp(key, "clrL", 4))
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
    ReadBlend(in, &record->Item.Mode);
    record->Item.Opacity = (uint8_t)in->Read(1);
    record->Item.Fill = 255;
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
    bool good;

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
        record.Item.Depth = (uint8_t)depth;
        if (record.Section == 1 || record.Section == 2)
        {
            record.Item.Group = true;
            record.Item.Closed = record.Section == 2;
            good = good && ++depth <= MaxDepth;
        }
        else if (record.Section == 3)
            depth = Max(0, depth - 1);
        good = good && record.Known;
        kept += record.Section != 3;
    }
    good = good && kept && kept <= MaxLayers;
    kept = 0;
    for (int i = 0; i < count; i++)
    {
        if (good && records[i].Section != 3)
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

    void Single(float value)
    {
        uint32_t bits;
        memcpy(&bits, &value, sizeof(bits));
        Write(bits, 4);
    }

    void Id(const char *key)
    {
        int length = (int)strlen(key);
        Write(length == 4 ? 0 : (uint32_t)length, 4);
        Good = Good && Bytes->Append((const uint8_t *)key, length);
    }

    void Items(int count)
    {
        Write(16, 4);
        Write(1, 4);
        Write(0, 2);
        Id("null");
        Write((uint32_t)count, 4);
    }

    void Item(const char *key, int value)
    {
        Id(key);
        Key("long");
        Write((uint32_t)value, 4);
    }

    void Flag(const char *key, bool value)
    {
        Id(key);
        Key("bool");
        Write(value, 1);
    }

    void Color(Pixel color)
    {
        Write(0, 2);
        Write(RedOf(color) * 257, 2);
        Write(GreenOf(color) * 257, 2);
        Write(BlueOf(color) * 257, 2);
        Write(0, 2);
    }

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

static const char *KeyOf(Effect kind)
{
    switch (kind)
    {
        case Effect::Brightness: return "CgEd";
        case Effect::Levels: return "levl";
        case Effect::Curves: return "curv";
        case Effect::Exposure: return "expA";
        case Effect::Vibrance: return "vibA";
        case Effect::HueSaturation: return "hue2";
        case Effect::ColorBalance: return "blnc";
        case Effect::BlackWhite: return "blwh";
        case Effect::PhotoFilter: return "phfl";
        case Effect::GradientMap: return "grdm";
        case Effect::Posterize: return "post";
        case Effect::Threshold: return "thrs";
        case Effect::Invert: return "nvrt";
        case Effect::ChannelMixer: return "mixr";
        case Effect::SelectiveColor: return "selc";
        default: return NULL;
    }
}

static void WriteCurves(Output *out, const int32_t *values)
{
    static const int X[5] = { 0, 64, 128, 192, 255 };

    out->Write(0, 1);
    out->Write(1, 2);
    out->Write(15, 4);
    for (int pass = 0; pass < 2; pass++)
    {
        if (pass)
        {
            out->Key("Crv ");
            out->Write(4, 2);
            out->Write(4, 4);
        }
        for (int set = 0; set < 4; set++)
        {
            const int32_t *own = values + ValueAt(Effect::Curves, set, 0);
            if (pass)
                out->Write((uint32_t)set, 2);
            out->Write(5, 2);
            for (int i = 0; i < 5; i++)
            {
                out->Write((uint32_t)Clamp(Round(X[i] + own[i] * 0.64f), 0, 255), 2);
                out->Write((uint32_t)X[i], 2);
            }
        }
    }
}

static void WriteGradient(Output *out, const int32_t *values)
{
    out->Write(1, 2);
    out->Write(values[0] != 0, 1);
    out->Write(0, 1);
    out->Write(1, 4);
    out->Write(0, 2);
    out->Write(2, 2);
    for (int i = 0; i < 2; i++)
    {
        out->Write((uint32_t)i * 4096, 4);
        out->Write(50, 4);
        out->Color((Pixel)values[i ? SecondColor : FirstColor]);
        out->Write(0, 2);
    }
    out->Write(2, 2);
    for (int i = 0; i < 2; i++)
    {
        out->Write((uint32_t)i * 4096, 4);
        out->Write(50, 4);
        out->Write(255, 2);
    }
    out->Write(2, 2);
    out->Write(4096, 2);
    out->Write(32, 2);
    out->Write(0, 2);
    out->Write(0, 4);
    out->Write(0, 2);
    out->Write(0, 2);
    out->Write(2048, 4);
    out->Write(3, 2);
    out->Write(0, 4);
    out->Write(0, 4);
    for (int i = 0; i < 4; i++)
        out->Write(32768, 2);
    out->Write(0, 2);
}

static bool WriteAdjustment(Output *out, const Tuning &tuning)
{
    const int32_t *v = tuning.Values;
    const char *key = KeyOf(tuning.Kind);
    int hole;

    if (!key || (tuning.Kind == Effect::Brightness && v[1] < -50))
        return false;
    if (!out)
        return true;
    if (tuning.Kind == Effect::Brightness)
    {
        out->Key("8BIM");
        out->Key("brit");
        out->Write(8, 4);
        out->Write(0, 4);
        out->Write(127, 2);
        out->Write(0, 2);
    }
    out->Key("8BIM");
    out->Key(key);
    hole = out->Hole();
    switch (tuning.Kind)
    {
        case Effect::Brightness:
            out->Items(7);
            out->Item("Vrsn", 1);
            out->Item("Brgh", v[0]);
            out->Item("Cntr", v[1]);
            out->Item("means", 127);
            out->Flag("Lab ", false);
            out->Flag("useLegacy", false);
            out->Flag("Auto", false);
            break;
        case Effect::Curves:
            WriteCurves(out, v);
            break;
        case Effect::Exposure:
            out->Write(1, 2);
            for (int i = 0; i < 3; i++)
                out->Single(v[i] / 100.0f);
            break;
        case Effect::Vibrance:
            out->Items(2);
            out->Item("vibrance", v[0]);
            out->Item("Strt", v[1]);
            break;
        case Effect::ColorBalance:
            for (int i = 0; i < 9; i++)
                out->Write((uint32_t)v[i], 2);
            out->Write(0, 2);
            break;
        case Effect::BlackWhite:
        {
            static const char *const Inks[] = { "Rd  ", "Yllw", "Grn ", "Cyn ", "Bl  ", "Mgnt" };
            out->Items(7);
            for (int i = 0; i < 6; i++)
                out->Item(Inks[i], v[i]);
            out->Flag("useTint", false);
            break;
        }
        case Effect::PhotoFilter:
            out->Write(2, 2);
            out->Color((Pixel)v[FirstColor]);
            out->Write((uint32_t)v[0], 4);
            out->Write(1, 1);
            break;
        case Effect::GradientMap:
            WriteGradient(out, v);
            break;
        case Effect::ChannelMixer:
            out->Write(1, 2);
            out->Write(0, 2);
            for (int set = 0; set < 4; set++)
            {
                static const int32_t Gray[4] = { 40, 40, 20, 0 };
                const int32_t *own = set < 3 ? v + ValueAt(tuning.Kind, set, 0) : Gray;
                for (int i = 0; i < 5; i++)
                    out->Write(i == 3 ? 0 : (uint32_t)own[i == 4 ? 3 : i], 2);
            }
            break;
        case Effect::SelectiveColor:
            out->Write(1, 2);
            out->Write(0, 2);
            out->Write(0, 4);
            out->Write(0, 4);
            for (int set = 0; set < 9; set++)
            {
                for (int i = 0; i < 4; i++)
                    out->Write((uint32_t)v[ValueAt(tuning.Kind, set, i)], 2);
            }
            break;
        case Effect::Threshold:
        case Effect::Posterize:
            out->Write((uint32_t)v[0], 2);
            out->Write(0, 2);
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

static void WriteRecord(Output *out, const Layer &layer, const Box &box, int *lengths, bool floor)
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
               (layer.Adjust.Kind != Effect::None || layer.Group || floor ? 16u : 0), 1);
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
    if (layer.Fill < 255)
    {
        out->Key("8BIM");
        out->Key("iOpa");
        out->Write(4, 4);
        out->Write(layer.Fill, 1);
        out->Write(0, 3);
    }
    if (layer.Adjust.Kind != Effect::None)
        WriteAdjustment(out, layer.Adjust);
    if (layer.Group || floor)
    {
        out->Key("8BIM");
        out->Key("lsct");
        out->Write(12, 4);
        out->Write(floor ? 3 : layer.Closed ? 2 : 1, 4);
        out->Key("8BIM");
        out->Key(BlendKeys[(int)layer.Mode]);
    }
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

static const wchar_t FloorName[] = L"</Layer group>";

bool SavePsd(const Document *document, List<uint8_t> *bytes)
{
    Output out = { bytes, true };
    const Image *flat = document->Flat();
    int lengths[2 * MaxLayers][5], section, info, sizes, kept[2 * MaxLayers], count = 0;
    Box boxes[2 * MaxLayers];
    Layer floor;

    for (int i = 0; i < document->LayerCount(); i++)
    {
        if (!HasStyles(document->LayerAt(i)))
            continue;
        Document *plain = document->WithoutStyles();
        bool good = plain && SavePsd(plain, bytes);
        delete plain;
        return good;
    }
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
        for (int k = document->LayerCount() - 1; k >= i; k--)
        {
            if (document->LayerAt(k).Group && document->FirstOf(k) == i)
                kept[count++] = -1;
        }
        if (tuning.Kind == Effect::None || WriteAdjustment(NULL, tuning))
            kept[count++] = i;
    }
    memset(&floor, 0, sizeof(floor));
    floor.Visible = true;
    floor.Opacity = floor.Fill = 255;
    for (int i = 0; FloorName[i]; i++)
        floor.Name[i] = FloorName[i];
    section = out.Hole();
    info = out.Hole();
    out.Write((uint32_t)-count, 2);
    for (int i = 0; i < count; i++)
    {
        const Layer &layer = kept[i] < 0 ? floor : document->LayerAt(kept[i]);
        boxes[i] = layer.Pixels ? ImageBounds(layer.Pixels) : MakeBox(0, 0, 0, 0);
        if (boxes[i].Empty())
            boxes[i] = MakeBox(0, 0, 0, 0);
        WriteRecord(&out, layer, boxes[i], lengths[i], kept[i] < 0);
    }
    for (int i = 0; i < count; i++)
        WriteLayerPixels(&out, kept[i] < 0 ? floor : document->LayerAt(kept[i]), boxes[i], lengths[i]);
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
