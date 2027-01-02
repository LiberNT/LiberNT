/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Layered document with history
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "document.h"

#include <wchar.h>

namespace Paint
{

static const size_t HistoryLimit = (size_t)256 * 1024 * 1024;

static float BlendChannel(float top, float bottom, Blend mode)
{
    switch (mode)
    {
        case Blend::Multiply: return top * bottom;
        case Blend::Screen: return top + bottom - top * bottom;
        case Blend::Overlay: return BlendChannel(bottom, top, Blend::HardLight);
        case Blend::HardLight: return top <= 0.5f ? 2 * top * bottom : 1 - 2 * (1 - top) * (1 - bottom);
        case Blend::Darken: return Min(top, bottom);
        case Blend::Lighten: return Max(top, bottom);
        case Blend::Dodge: return bottom <= 0 ? 0 : top >= 1 ? 1 : Min(1.0f, bottom / (1 - top));
        case Blend::Burn: return bottom >= 1 ? 1 : top <= 0 ? 0 : 1 - Min(1.0f, (1 - bottom) / top);
        case Blend::Difference: return fabsf(top - bottom);
        case Blend::Add: return Min(1.0f, top + bottom);
        case Blend::LinearBurn: return Max(0.0f, top + bottom - 1);
        case Blend::VividLight:
            return top <= 0.5f ? BlendChannel(2 * top, bottom, Blend::Burn) :
                                 BlendChannel(2 * top - 1, bottom, Blend::Dodge);
        case Blend::LinearLight: return Clamp(bottom + 2 * top - 1, 0.0f, 1.0f);
        case Blend::PinLight: return top <= 0.5f ? Min(bottom, 2 * top) : Max(bottom, 2 * top - 1);
        case Blend::HardMix: return top + bottom >= 1 ? 1.0f : 0.0f;
        case Blend::Exclusion: return top + bottom - 2 * top * bottom;
        case Blend::Subtract: return Max(0.0f, bottom - top);
        case Blend::Divide: return top <= 0 ? (bottom > 0 ? 1.0f : 0.0f) : Min(1.0f, bottom / top);
        case Blend::SoftLight:
        {
            float root;
            if (top <= 0.5f)
                return bottom - (1 - 2 * top) * bottom * (1 - bottom);
            root = bottom <= 0.25f ? ((16 * bottom - 12) * bottom + 4) * bottom : sqrtf(bottom);
            return bottom + (2 * top - 1) * (root - bottom);
        }
        default: return top;
    }
}

static float LumaIn(const float *c)
{
    return 0.11f * c[0] + 0.59f * c[1] + 0.3f * c[2];
}

static void SetLuma(const float *color, float luma, float *out)
{
    float move = luma - LumaIn(color), low, high, middle;

    for (int c = 0; c < 3; c++)
        out[c] = color[c] + move;
    middle = LumaIn(out);
    low = Min(out[0], Min(out[1], out[2]));
    high = Max(out[0], Max(out[1], out[2]));
    for (int c = 0; c < 3; c++)
    {
        if (low < 0)
            out[c] = middle + (out[c] - middle) * middle / (middle - low);
        if (high > 1)
            out[c] = middle + (out[c] - middle) * (1 - middle) / (high - middle);
        out[c] = Clamp(out[c], 0.0f, 1.0f);
    }
}

static void SetSaturation(const float *color, const float *from, float *out)
{
    float low = Min(color[0], Min(color[1], color[2])), high = Max(color[0], Max(color[1], color[2]));
    float want = Max(from[0], Max(from[1], from[2])) - Min(from[0], Min(from[1], from[2]));

    for (int c = 0; c < 3; c++)
        out[c] = high > low ? (color[c] - low) * want / (high - low) : 0;
}

static void MixColors(const float *top, const float *bottom, Blend mode, float *out)
{
    float part[3];

    switch (mode)
    {
        case Blend::Hue:
            SetSaturation(top, bottom, part);
            SetLuma(part, LumaIn(bottom), out);
            break;
        case Blend::Saturation:
            SetSaturation(bottom, top, part);
            SetLuma(part, LumaIn(bottom), out);
            break;
        case Blend::Color: SetLuma(top, LumaIn(bottom), out); break;
        case Blend::Luminosity: SetLuma(bottom, LumaIn(top), out); break;
        case Blend::DarkerColor:
        case Blend::LighterColor:
            memcpy(out, (LumaIn(top) < LumaIn(bottom)) == (mode == Blend::DarkerColor) ? top : bottom, sizeof(part));
            break;
        default:
            for (int c = 0; c < 3; c++)
                out[c] = BlendChannel(top[c], bottom[c], mode);
            break;
    }
}

static Pixel MixPixel(Pixel top, Pixel bottom, Blend mode, unsigned a, bool clip)
{
    unsigned back = AlphaOf(bottom), whole = clip ? back : a + back - Mul255(a, back), out[3];
    float at = a / 255.0f, ab = back / 255.0f, ct[3], cb[3], mixed[3];

    for (int c = 0; c < 3; c++)
    {
        ct[c] = Min(1.0f, ((top >> (c * 8)) & 255) / (float)AlphaOf(top));
        cb[c] = Min(1.0f, ((bottom >> (c * 8)) & 255) / (float)back);
    }
    MixColors(ct, cb, mode, mixed);
    for (int c = 0; c < 3; c++)
        out[c] = (unsigned)Clamp(Round(255 * ((clip ? 0 : (1 - ab) * at * ct[c]) + (1 - at) * ab * cb[c] +
                                              at * ab * mixed[c])), 0, (int)whole);
    return MakePixel(whole, out[2], out[1], out[0]);
}

Pixel BlendPixel(Pixel top, Pixel bottom, Blend mode, unsigned opacity)
{
    unsigned a = Mul255(AlphaOf(top), opacity);

    if (mode == Blend::Normal || AlphaOf(bottom) == 0)
        return Over(ScalePixel(top, opacity), bottom);
    return a ? MixPixel(top, bottom, mode, a, false) : bottom;
}

Pixel ClipPixel(Pixel top, Pixel bottom, Blend mode, unsigned opacity)
{
    unsigned a = Mul255(AlphaOf(top), opacity);

    if (!a || !AlphaOf(bottom))
        return bottom;
    return mode == Blend::Normal ? Atop(ScalePixel(top, opacity), bottom) : MixPixel(top, bottom, mode, a, true);
}

void BlendRow(Pixel *bottom, const Pixel *top, int count, Blend mode, unsigned opacity)
{
    if (mode == Blend::Normal && opacity == 255)
    {
        for (int i = 0; i < count; i++)
            bottom[i] = Over(top[i], bottom[i]);
        return;
    }
    for (int i = 0; i < count; i++)
    {
        if (AlphaOf(top[i]))
            bottom[i] = BlendPixel(top[i], bottom[i], mode, opacity);
    }
}

static void CopyName(wchar_t *to, const wchar_t *from)
{
    int i = 0;
    for (; from[i] && i < MaxName - 1; i++)
        to[i] = from[i];
    to[i] = 0;
}

static void InitLayer(Layer *layer, Image *pixels, const wchar_t *name)
{
    memset(layer, 0, sizeof(*layer));
    layer->Pixels = pixels;
    layer->Visible = true;
    layer->Opacity = layer->Fill = 255;
    layer->Mode = Blend::Normal;
    CopyName(layer->Name, name);
}

Wording *Wording::Create()
{
    Wording *words = (Wording *)Allocate(1, sizeof(Wording));

    if (words)
        words->Refs = 1;
    return words;
}

Wording *Wording::Moved(int dx, int dy) const
{
    Wording *words = Create();

    if (!words)
        return NULL;
    memcpy(words, this, sizeof(*words));
    words->Refs = 1;
    words->X += dx;
    words->Y += dy;
    return words;
}

bool Wording::Same(const Wording *other) const
{
    return !wcscmp(Font, other->Font) && Size == other->Size && Weight == other->Weight && Italic == other->Italic &&
           Underline == other->Underline && Color == other->Color && Opacity == other->Opacity && X == other->X &&
           Y == other->Y && Count == other->Count && !memcmp(Text, other->Text, (size_t)Count * sizeof(wchar_t));
}

static void FreeLayer(Layer *layer)
{
    Drop(layer->Words);
    Drop(layer->Pixels);
    Drop(layer->Cover);
}

static const Effect StyleKinds[StyleCount] =
{
    Effect::Shadow, Effect::OuterGlow, Effect::InnerShadow, Effect::ColorOverlay, Effect::Rim
};

int StyleSlot(Effect kind)
{
    for (int i = 0; i < StyleCount; i++)
    {
        if (StyleKinds[i] == kind)
            return i;
    }
    return -1;
}

Effect StyleKind(int slot)
{
    return StyleKinds[slot];
}

static bool Casts(int slot)
{
    return StyleKinds[slot] == Effect::Shadow || StyleKinds[slot] == Effect::InnerShadow;
}

static Blend StyleMode(int slot)
{
    return Casts(slot) ? Blend::Multiply : StyleKinds[slot] == Effect::OuterGlow ? Blend::Screen : Blend::Normal;
}

bool HasStyles(const Layer &layer)
{
    bool any = false;

    for (int i = 0; i < StyleCount; i++)
        any |= layer.Styles[i].On;
    return any;
}

LayerLook LookOf(const Layer &layer)
{
    LayerLook look;

    look.Mode = layer.Mode;
    look.Opacity = layer.Opacity;
    look.Fill = layer.Fill;
    memcpy(look.Styles, layer.Styles, sizeof(look.Styles));
    return look;
}

bool LayerLook::Same(const LayerLook &other) const
{
    bool same = Mode == other.Mode && Opacity == other.Opacity && Fill == other.Fill;

    for (int i = 0; i < StyleCount; i++)
        same = same && Styles[i].Same(other.Styles[i]);
    return same;
}

Style ToStyle(const Tuning &tuning)
{
    int slot = StyleSlot(tuning.Kind);
    Style style = { true, (uint8_t)tuning.Values[0], 0, 0, 0, (Pixel)tuning.Values[FirstColor] | 0xFF000000 };

    if (Casts(slot))
    {
        style.Angle = (int16_t)tuning.Values[1];
        style.Distance = (int16_t)tuning.Values[2];
        style.Size = (int16_t)tuning.Values[3];
    }
    else if (tuning.Kind == Effect::OuterGlow || tuning.Kind == Effect::Rim)
        style.Size = (int16_t)tuning.Values[1];
    if (tuning.Kind == Effect::Rim)
        style.Distance = (int16_t)tuning.Values[2];
    return style;
}

void ToTuning(int slot, const Style &style, Tuning *tuning)
{
    DefaultTuning(StyleKinds[slot], style.Color, 0, tuning);
    tuning->Values[0] = style.Opacity;
    if (Casts(slot))
    {
        tuning->Values[1] = style.Angle;
        tuning->Values[2] = style.Distance;
        tuning->Values[3] = style.Size;
    }
    else if (tuning->Kind == Effect::OuterGlow || tuning->Kind == Effect::Rim)
        tuning->Values[1] = style.Size;
    if (tuning->Kind == Effect::Rim)
        tuning->Values[2] = style.Distance;
}

bool ValidStyle(int slot, const Style &style)
{
    const Slider *sliders;
    Tuning tuning;
    int count = SlidersOf(StyleKinds[slot], &sliders);

    ToTuning(slot, style, &tuning);
    for (int i = 0; i < count; i++)
    {
        if (tuning.Values[i] < sliders[i].Low || tuning.Values[i] > sliders[i].High)
            return false;
    }
    return style.Same(ToStyle(tuning));
}

static Image *DrawRim(const Layer &layer, const Style &style)
{
    const Mask *cover = layer.Cover && !layer.CoverOff ? layer.Cover : NULL;
    int outer = style.Distance < 0 ? 0 : style.Distance > 0 ? style.Size : (style.Size + 1) / 2;
    unsigned opacity = (unsigned)(style.Opacity * 255 + 50) / 100;
    Mask *shape = AlphaMask(layer.Pixels), *big, *small;
    Image *pixels;

    for (size_t i = 0; shape && cover && i < shape->Bytes(); i++)
        shape->Data[i] = (uint8_t)Mul255(shape->Data[i], cover->Data[i]);
    big = shape ? GrownMask(shape, outer) : NULL;
    small = big ? GrownMask(shape, outer - style.Size) : NULL;
    pixels = small ? Image::Create(shape->Width, shape->Height) : NULL;
    for (size_t i = 0; pixels && i < shape->Bytes(); i++)
        pixels->Data[i] = ScalePixel(style.Color, Mul255(Mul255(big->Data[i], 255 - small->Data[i]), opacity));
    Drop(shape);
    Drop(big);
    Drop(small);
    return pixels;
}

static uint8_t Seen(const Layer &layer, unsigned shape)
{
    unsigned strength = Strength(layer);

    return strength == 255 ? 255 : (uint8_t)((255 - shape) * 65025 / (65025 - shape * strength));
}

static Image *DrawStyle(const Layer &layer, int slot)
{
    if (slot == RimSlot)
        return DrawRim(layer, layer.Styles[slot]);
    const Style &style = layer.Styles[slot];
    const Mask *cover = layer.Cover && !layer.CoverOff ? layer.Cover : NULL;
    bool inner = StyleKinds[slot] == Effect::InnerShadow, fill = StyleKinds[slot] == Effect::ColorOverlay;
    float angle = style.Angle * 0.01745329252f;
    int dx = -Round(cosf(angle) * style.Distance), dy = Round(sinf(angle) * style.Distance);
    unsigned opacity = (unsigned)(style.Opacity * 255 + 50) / 100;
    Image *pixels = Image::Create(layer.Pixels->Width, layer.Pixels->Height);
    Box bounds = layer.Pixels->Bounds();

    for (int y = 0; pixels && y < pixels->Height; y++)
    {
        for (int x = 0; x < pixels->Width; x++)
        {
            int u = x - dx, v = y - dy;
            unsigned a = 0;
            if (bounds.Contains(u, v))
            {
                a = AlphaOf(layer.Pixels->Row(v)[u]);
                if (cover)
                    a = Mul255(a, cover->Row(v)[u]);
            }
            pixels->Row(y)[x] = ScalePixel(style.Color, inner ? 255 - a : fill ? 255 : a);
        }
    }
    if (pixels && style.Size && !BlurImage(pixels, style.Size / 2.0f))
        Drop(pixels);
    for (size_t i = 0; pixels && i < pixels->Bytes() / sizeof(Pixel); i++)
    {
        Pixel p = pixels->Data[i];
        if (StyleKinds[slot] == Effect::OuterGlow && AlphaOf(p))
            p = ScalePixel(Unpremultiply(p) | 0xFF000000, Min(255u, AlphaOf(p) * 2));
        pixels->Data[i] = ScalePixel(p, opacity);
    }
    return pixels;
}

static void OpenSlot(State *state, int at)
{
    memmove(&state->Layers[at + 1], &state->Layers[at], (size_t)(state->Count - at) * sizeof(Layer));
    state->Count++;
    state->Active = at;
}

static void SettleGroups(Layer *layers, int count)
{
    int most = 0;

    for (int i = count - 1; i >= 0; i--)
    {
        Layer &layer = layers[i];
        layer.Depth = (uint8_t)Min((int)layer.Depth, most);
        most = Min(layer.Depth + layer.Group, MaxDepth);
        if (layer.Mode == Blend::Through && !layer.Group)
            layer.Mode = Blend::Normal;
        if (layer.Group)
            layer.Clipped = false;
    }
}

Document::Document() :
    m_State(NULL), m_Flat(NULL), m_Rows(NULL), m_Tuners(NULL), m_Looks(NULL), m_OldLooks(NULL), m_Before(NULL), m_Work(NULL), m_CoverTarget(false), m_Bare(false),
    m_LastSelection(NULL), m_Dirty(MakeBox(0, 0, 0, 0)), m_Position(0), m_SavedAt(0), m_HistorySize(0), m_Stamp(0), m_Label(0)
{
}

Document::~Document()
{
    Drop(m_Before);
    Drop(m_Work);
    for (int i = 0; i < m_Steps.Count(); i++)
        FreeStep(m_Steps[i]);
    FreeState(m_State);
    Drop(m_Flat);
    Drop(m_Rows);
    Drop(m_LastSelection);
    Free(m_Tuners);
    for (int i = 0; m_Looks && i < MaxLayers; i++)
        FreeLook(&m_Looks[i]);
    Free(m_Looks);
    Free(m_OldLooks);
}

void Document::FreeLook(Look *look)
{
    Drop(look->Pixels);
    Drop(look->Cover);
    for (int i = 0; i < StyleCount; i++)
        Drop(look->Images[i]);
}

void Document::Dress()
{
    Look *old = m_Looks;

    m_Looks = m_OldLooks;
    m_OldLooks = old;
    m_Bare = false;
    memset(m_Looks, 0, MaxLayers * sizeof(Look));
    for (int i = 0; i < m_State->Count; i++)
    {
        const Layer &layer = m_State->Layers[i];
        Mask *cover = layer.Cover && !layer.CoverOff ? layer.Cover : NULL;
        Look &look = m_Looks[i];
        if (!IsPlain(layer) || !HasStyles(layer))
            continue;
        look.Pixels = layer.Pixels->AddRef();
        look.Cover = cover ? cover->AddRef() : NULL;
        memcpy(look.Styles, layer.Styles, sizeof(look.Styles));
        for (int k = 0; k < StyleCount; k++)
        {
            for (int j = 0; layer.Styles[k].On && !look.Images[k] && j < MaxLayers; j++)
            {
                if (old[j].Pixels == layer.Pixels && old[j].Cover == cover && old[j].Images[k] &&
                    old[j].Styles[k].Same(layer.Styles[k]))
                    look.Images[k] = old[j].Images[k]->AddRef();
            }
            if (layer.Styles[k].On && !look.Images[k])
                look.Images[k] = DrawStyle(layer, k);
            m_Bare |= layer.Styles[k].On && !look.Images[k];
        }
    }
    for (int i = 0; i < MaxLayers; i++)
        FreeLook(&old[i]);
}

bool Document::Undress(const void *changed)
{
    bool any = false;

    for (int i = 0; i < MaxLayers; i++)
    {
        if (!m_Looks[i].Pixels || (m_Looks[i].Pixels != changed && m_Looks[i].Cover != changed))
            continue;
        for (int k = 0; k < StyleCount; k++)
            Drop(m_Looks[i].Images[k]);
        any = true;
    }
    return any;
}

State *Document::CopyState(const State *from)
{
    State *state = (State *)Allocate(1, sizeof(State));

    if (!state)
        return NULL;
    memcpy(state, from, sizeof(State));
    for (int i = 0; i < state->Count; i++)
    {
        state->Layers[i].Pixels->AddRef();
        if (state->Layers[i].Cover)
            state->Layers[i].Cover->AddRef();
        if (state->Layers[i].Words)
            state->Layers[i].Words->AddRef();
    }
    if (state->Selection)
        state->Selection->AddRef();
    return state;
}

void Document::FreeState(State *state)
{
    if (!state)
        return;
    for (int i = 0; i < state->Count; i++)
        FreeLayer(&state->Layers[i]);
    Drop(state->Selection);
    Free(state);
}

bool Document::MakeFlat(const State *state, Image **flat, Image **rows) const
{
    if (m_Flat && state->Width == m_Flat->Width && state->Height == m_Flat->Height)
    {
        *flat = m_Flat->AddRef();
        *rows = m_Rows->AddRef();
        return true;
    }
    *flat = Image::Create(state->Width, state->Height);
    *rows = *flat ? Image::Create(state->Width, 3 * (MaxDepth + 1)) : NULL;
    if (*rows)
        return true;
    Drop(*flat);
    return false;
}

void Document::Show(State *state, Image *flat, Image *rows)
{
    if (m_State && Selection() && !state->Selection)
    {
        Drop(m_LastSelection);
        m_LastSelection = m_State->Selection->AddRef();
    }
    FreeState(m_State);
    Drop(m_Flat);
    Drop(m_Rows);
    m_State = state;
    m_Flat = flat;
    m_Rows = rows;
    for (int i = 0; i < state->Count; i++)
        m_Tuners[i].Prepare(state->Layers[i].Adjust);
    if (!ActiveLayer().Cover)
        m_CoverTarget = false;
    Dress();
    Compose(Bounds());
}

bool Document::Start(State *state)
{
    Image *flat, *rows;

    m_Tuners = (Tuner *)Allocate(MaxLayers, sizeof(Tuner));
    m_Looks = (Look *)Allocate(MaxLayers, sizeof(Look));
    m_OldLooks = (Look *)Allocate(MaxLayers, sizeof(Look));
    if (!m_Tuners || !m_Looks || !m_OldLooks || !MakeFlat(state, &flat, &rows))
    {
        FreeState(state);
        return false;
    }
    Show(state, flat, rows);
    return true;
}

Document *Document::FromLayers(int width, int height, Layer *layers, int count, int active)
{
    State *state = (State *)Allocate(1, sizeof(State));
    Document *document;

    if (!state)
    {
        for (int i = 0; i < count; i++)
            FreeLayer(&layers[i]);
        return NULL;
    }
    state->Width = width;
    state->Height = height;
    state->Count = count;
    state->Active = active;
    memcpy(state->Layers, layers, (size_t)count * sizeof(Layer));
    SettleGroups(state->Layers, count);
    document = new Document;
    if (!document)
    {
        FreeState(state);
        return NULL;
    }
    if (document->Start(state))
        return document;
    delete document;
    return NULL;
}

Document *Document::FromImage(Image *image, const wchar_t *name)
{
    Layer layer;

    if (!image)
        return NULL;
    InitLayer(&layer, image, name);
    return FromLayers(image->Width, image->Height, &layer, 1, 0);
}

Document *Document::Create(int width, int height, const wchar_t *background, bool filled)
{
    Image *image = Image::Create(width, height);

    if (!image)
        return NULL;
    if (filled)
        memset(image->Data, 255, image->Bytes());
    return FromImage(image, background);
}

static void ScaleRow(Pixel *out, const Pixel *in, const uint8_t *cover, int count)
{
    for (int i = 0; i < count; i++)
        out[i] = cover ? ScalePixel(in[i], cover[i]) : in[i];
}

static void ClipRow(Pixel *bottom, const Pixel *top, const uint8_t *cover, int count, Blend mode, unsigned opacity)
{
    for (int i = 0; i < count; i++)
    {
        if (AlphaOf(top[i]))
            bottom[i] = ClipPixel(top[i], bottom[i], mode, cover ? Mul255(opacity, cover[i]) : opacity);
    }
}

static void TuneRow(Pixel *bottom, const Tuner &tuner, const uint8_t *cover, int count, Blend mode, unsigned opacity)
{
    for (int i = 0; i < count; i++)
    {
        unsigned a = AlphaOf(bottom[i]), amount = cover ? Mul255(opacity, cover[i]) : opacity;
        Pixel p;
        if (!a || !amount)
            continue;
        p = tuner.Tune(Unpremultiply(bottom[i]));
        bottom[i] = mode == Blend::Normal ? Mix(bottom[i], Premultiply(p), amount) :
                                            ClipPixel(p | 0xFF000000, bottom[i], mode, amount);
    }
}

void Document::Underlay(int index, int y, int left, int width, Pixel *out, Pixel *room, bool clip) const
{
    const Layer &layer = m_State->Layers[index];
    const uint8_t *cover = layer.Cover && !layer.CoverOff ? layer.Cover->Row(y) + left : NULL;
    const Pixel *shape = layer.Pixels->Row(y) + left;

    for (int i = 0; i < StylesBelow; i++)
    {
        const Image *image = m_Looks[index].Images[i];
        const Pixel *row;
        if (!image)
            continue;
        row = image->Row(y) + left;
        for (int x = 0; Strength(layer) < 255 && x < width; x++)
        {
            unsigned a = AlphaOf(shape[x]);
            room[x] = ScalePixel(row[x], Seen(layer, cover ? Mul255(a, cover[x]) : a));
        }
        if (Strength(layer) < 255)
            row = room;
        if (clip)
            ClipRow(out, row, NULL, width, StyleMode(i), layer.Opacity);
        else
            BlendRow(out, row, width, StyleMode(i), layer.Opacity);
    }
}

void Document::Edge(int index, int y, int left, int width, Pixel *out, bool clip) const
{
    const Image *image = m_Looks[index].Images[RimSlot];

    if (image && clip)
        ClipRow(out, image->Row(y) + left, NULL, width, Blend::Normal, m_State->Layers[index].Opacity);
    else if (image)
        BlendRow(out, image->Row(y) + left, width, Blend::Normal, m_State->Layers[index].Opacity);
}

const Pixel *Document::Overlay(int index, int y, int left, int width, Pixel *room, bool open) const
{
    const Layer &layer = m_State->Layers[index];
    const uint8_t *cover = layer.Cover && !layer.CoverOff ? layer.Cover->Row(y) + left : NULL;
    const Pixel *pixels = layer.Pixels->Row(y) + left;
    const Look &look = m_Looks[index];

    if (layer.Fill < 255)
    {
        for (int x = 0; x < width; x++)
            room[x] = AlphaOf(pixels[x]) ? ScalePixel(Unpremultiply(pixels[x]) | 0xFF000000, layer.Fill) : 0;
        for (int i = StylesBelow; i < RimSlot; i++)
        {
            if (look.Images[i])
                BlendRow(room, look.Images[i]->Row(y) + left, width, StyleMode(i), 255);
        }
        if (!open)
            Close(index, y, left, width, room);
        return room;
    }
    for (int i = StylesBelow; i < RimSlot; i++)
    {
        if (!look.Images[i])
            continue;
        if (pixels != room)
            ScaleRow(room, pixels, cover, width);
        pixels = room;
        ClipRow(room, look.Images[i]->Row(y) + left, NULL, width, StyleMode(i), 255);
    }
    if (pixels != room && cover)
    {
        ScaleRow(room, pixels, cover, width);
        pixels = room;
    }
    return pixels;
}

void Document::Close(int index, int y, int left, int width, Pixel *row) const
{
    const Layer &layer = m_State->Layers[index];
    const uint8_t *cover = layer.Cover && !layer.CoverOff ? layer.Cover->Row(y) + left : NULL;
    const Pixel *shape = layer.Pixels->Row(y) + left;

    for (int x = 0; x < width; x++)
        row[x] = ScalePixel(row[x], cover ? Mul255(AlphaOf(shape[x]), cover[x]) : AlphaOf(shape[x]));
}

void Document::ComposeGroup(int y, int left, int width, Pixel *out, int from, int header)
{
    const Layer &group = m_State->Layers[header];
    const uint8_t *cover = group.Cover && !group.CoverOff ? group.Cover->Row(y) + left : NULL;
    Pixel *row = m_Rows->Row(3 * group.Depth + 1);
    unsigned strength = Strength(group);

    if (!group.Visible || !strength || from == header)
        return;
    if (group.Mode != Blend::Through)
    {
        memset(row, 0, (size_t)width * sizeof(Pixel));
        ComposeRow(y, left, width, row, from, header, group.Depth + 1);
        ScaleRow(row, row, cover, width);
        BlendRow(out, row, width, group.Mode, strength);
        return;
    }
    if (!cover && strength == 255)
    {
        ComposeRow(y, left, width, out, from, header, group.Depth + 1);
        return;
    }
    memcpy(row, out, (size_t)width * sizeof(Pixel));
    ComposeRow(y, left, width, row, from, header, group.Depth + 1);
    for (int x = 0; x < width; x++)
        out[x] = Mix(out[x], row[x], cover ? Mul255(strength, cover[x]) : strength);
}

void Document::ComposeRow(int y, int left, int width, Pixel *out, int from, int end, int level)
{
    Pixel *group = m_Rows->Row(3 * level);

    for (int i = from, next; i < end; i = next)
    {
        const Layer &base = m_State->Layers[i];
        const uint8_t *cover = base.Cover && !base.CoverOff ? base.Cover->Row(y) + left : NULL;
        const Pixel *pixels;
        bool grouped = false, open = base.Fill < 255;
        next = i + 1;
        if (base.Depth > level || base.Group)
        {
            int header = i;
            while (m_State->Layers[header].Depth > level)
                header++;
            ComposeGroup(y, left, width, out, i, header);
            next = header + 1;
            continue;
        }
        while (IsPlain(base) && next < end && m_State->Layers[next].Clipped && m_State->Layers[next].Depth == level)
        {
            grouped |= m_State->Layers[next].Visible && m_State->Layers[next].Opacity;
            next++;
        }
        if (!base.Visible || !base.Opacity)
            continue;
        if (!IsPlain(base))
        {
            TuneRow(out, m_Tuners[i], cover, width, base.Mode, Strength(base));
            continue;
        }
        Underlay(i, y, left, width, out, group, false);
        pixels = Overlay(i, y, left, width, group, grouped);
        if (grouped && pixels != group)
        {
            ScaleRow(group, pixels, NULL, width);
            pixels = group;
        }
        for (int k = i + 1; grouped && k < next; k++)
        {
            const Layer &top = m_State->Layers[k];
            const uint8_t *hide = top.Cover && !top.CoverOff ? top.Cover->Row(y) + left : NULL;
            if (!top.Visible || !top.Opacity)
                continue;
            if (IsPlain(top))
            {
                Pixel *room = m_Rows->Row(3 * level + 2);
                Underlay(k, y, left, width, group, room, !open);
                if (open)
                    BlendRow(group, Overlay(k, y, left, width, room, false), width, top.Mode, top.Opacity);
                else
                    ClipRow(group, Overlay(k, y, left, width, room, false), NULL, width, top.Mode, top.Opacity);
                Edge(k, y, left, width, group, !open);
            }
            else
                TuneRow(group, m_Tuners[k], hide, width, top.Mode, Strength(top));
        }
        if (grouped && open)
            Close(i, y, left, width, group);
        BlendRow(out, pixels, width, base.Mode, base.Opacity);
        Edge(i, y, left, width, out, false);
    }
}

void Document::Compose(const Box &area)
{
    Box box = Intersect(area, Bounds());

    for (int y = box.Top; !box.Empty() && y < box.Bottom; y++)
    {
        Pixel *row = m_Flat->Row(y) + box.Left;
        memset(row, 0, (size_t)box.Width() * sizeof(Pixel));
        ComposeRow(y, box.Left, box.Width(), row, 0, m_State->Count, 0);
    }
}

void Document::FreeStep(Step &step)
{
    FreeState(step.Old);
    FreeState(step.New);
    Drop(step.Pixels);
    Drop(step.Cover);
    Free(step.OldBits);
    Free(step.NewBits);
}

void Document::DropRedo()
{
    while (m_Steps.Count() > m_Position)
    {
        m_HistorySize -= m_Steps.Last().Size;
        FreeStep(m_Steps.Last());
        m_Steps.Remove(m_Steps.Count() - 1);
    }
    if (m_SavedAt > m_Position)
        m_SavedAt = -1;
}

void Document::Push(const Step &step)
{
    DropRedo();
    m_Steps.Add(step);
    m_Steps.Last().Name = m_Label;
    m_Label = 0;
    m_Stamp++;
    m_Position++;
    m_HistorySize += step.Size;
    while (m_HistorySize > HistoryLimit && m_Steps.Count() > 1)
    {
        m_HistorySize -= m_Steps[0].Size;
        FreeStep(m_Steps[0]);
        m_Steps.Remove(0);
        m_Position--;
        m_SavedAt = m_SavedAt > 0 ? m_SavedAt - 1 : -1;
    }
}

size_t Document::Dropped(const State *from, const State *to)
{
    size_t size = 0;

    for (int i = 0; i < from->Count; i++)
    {
        const Layer &old = from->Layers[i];
        bool pixels = false, cover = old.Cover == NULL;
        for (int k = 0; k < to->Count; k++)
        {
            pixels |= to->Layers[k].Pixels == old.Pixels;
            cover |= to->Layers[k].Cover == old.Cover;
        }
        size += pixels ? 0 : old.Pixels->Bytes();
        size += cover ? 0 : old.Cover->Bytes();
    }
    if (from->Selection && from->Selection != to->Selection)
        size += from->Selection->Bytes();
    return size;
}

bool Document::Replace(State *state)
{
    Step step = { 0, NULL, NULL, NULL, NULL, MakeBox(0, 0, 0, 0), NULL, NULL, 0 };
    State *mine;
    Image *flat, *rows;

    if (!state)
        return false;
    step.New = state;
    step.Old = CopyState(m_State);
    mine = step.Old ? CopyState(state) : NULL;
    if (!mine || !m_Steps.Reserve(1) || !MakeFlat(state, &flat, &rows))
    {
        FreeState(mine);
        FreeStep(step);
        return false;
    }
    step.Size = sizeof(State) * 2 + Dropped(step.Old, step.New);
    Show(mine, flat, rows);
    Push(step);
    return true;
}

void Document::Activate(int index)
{
    if (index < 0 || index >= m_State->Count || m_Before || index == m_State->Active)
        return;
    m_State->Active = index;
    m_CoverTarget = false;
}

bool Document::AddLayer(const wchar_t *name, Image *pixels)
{
    State *state;
    int at = m_State->Active + 1;

    if (!pixels)
        pixels = Image::Create(Width(), Height());
    else if (pixels->Width != Width() || pixels->Height != Height())
    {
        int left = (pixels->Width - Width()) / 2, top = (pixels->Height - Height()) / 2;
        Image *fitted = Cropped(pixels, MakeBox(left, top, left + Width(), top + Height()));
        pixels->Release();
        pixels = fitted;
    }
    if (!pixels)
        return false;
    if (m_State->Count == MaxLayers || !(state = CopyState(m_State)))
    {
        pixels->Release();
        return false;
    }
    OpenSlot(state, at);
    InitLayer(&state->Layers[at], pixels, name);
    state->Layers[at].Depth = ActiveLayer().Depth;
    state->Layers[at].Clipped = at + 1 < state->Count && state->Layers[at + 1].Clipped;
    return Replace(state);
}

bool Document::AddAdjustment(const wchar_t *name, const Tuning &tuning)
{
    Image *pixels = Image::Create(Width(), Height());
    Mask *cover = Selection() ? Selection()->Clone() : Mask::Create(Width(), Height());
    State *state = pixels && cover && m_State->Count < MaxLayers ? CopyState(m_State) : NULL;
    int at = m_State->Active + 1;

    if (!state)
    {
        Drop(pixels);
        Drop(cover);
        return false;
    }
    if (!Selection())
        memset(cover->Data, 255, cover->Bytes());
    OpenSlot(state, at);
    InitLayer(&state->Layers[at], pixels, name);
    state->Layers[at].Cover = cover;
    state->Layers[at].Adjust = tuning;
    state->Layers[at].Depth = ActiveLayer().Depth;
    state->Layers[at].Clipped = at + 1 < state->Count && state->Layers[at + 1].Clipped;
    return Replace(state);
}

bool Document::SetAdjustment(int index, const Tuning &tuning)
{
    State *state;

    if (IsPlain(m_State->Layers[index]) || !memcmp(&m_State->Layers[index].Adjust, &tuning, sizeof(tuning)))
        return true;
    if (!(state = CopyState(m_State)))
        return false;
    state->Layers[index].Adjust = tuning;
    return Replace(state);
}

void Document::TryAdjustment(const Tuning &tuning)
{
    if (IsPlain(ActiveLayer()))
        return;
    m_State->Layers[m_State->Active].Adjust = tuning;
    m_Tuners[m_State->Active].Prepare(tuning);
    Compose(Bounds());
}

bool Document::SetStyle(int slot, const Style &style)
{
    State *state;

    if (!IsPlain(ActiveLayer()))
        return false;
    if (ActiveLayer().Styles[slot].Same(style))
        return true;
    if (!(state = CopyState(m_State)))
        return false;
    state->Layers[state->Active].Styles[slot] = style;
    return Replace(state);
}

bool Document::ClearStyles()
{
    State *state = HasStyles(ActiveLayer()) ? CopyState(m_State) : NULL;

    if (!state)
        return false;
    memset(state->Layers[state->Active].Styles, 0, sizeof(state->Layers[state->Active].Styles));
    return Replace(state);
}

bool Document::Unfold(State *state, int index, const wchar_t *const *names)
{
    Layer base = state->Layers[index];
    Image *images[StyleCount] = { NULL };
    int need = 0, active = state->Active;
    bool good = true;

    for (int i = 0; i < StyleCount; i++)
        need += base.Styles[i].On;
    if (state->Count + need > MaxLayers)
        return false;
    for (int i = 0; good && i < StyleCount; i++)
    {
        if (base.Styles[i].On)
            good = (images[i] = DrawStyle(base, i)) != NULL;
    }
    if (!good)
    {
        for (int i = 0; i < StyleCount; i++)
            Drop(images[i]);
        return false;
    }
    memset(state->Layers[index].Styles, 0, sizeof(state->Layers[index].Styles));
    for (int i = StyleCount - 1; i >= 0; i--)
    {
        if (!images[i])
            continue;
        bool above = i >= StylesBelow && i < RimSlot;
        int at = index + (i >= StylesBelow);
        while (i == RimSlot && !base.Clipped && at < state->Count && state->Layers[at].Clipped &&
               state->Layers[at].Depth == base.Depth)
            at++;
        for (int y = 0; i < StylesBelow && Strength(base) < 255 && y < state->Height; y++)
        {
            const uint8_t *cover = base.Cover && !base.CoverOff ? base.Cover->Row(y) : NULL;
            Pixel *row = images[i]->Row(y);
            for (int x = 0; x < state->Width; x++)
            {
                unsigned a = AlphaOf(base.Pixels->Row(y)[x]);
                row[x] = ScalePixel(row[x], Seen(base, cover ? Mul255(a, cover[x]) : a));
            }
        }
        for (int y = 0; above && base.Clipped && y < state->Height; y++)
        {
            const uint8_t *cover = base.Cover && !base.CoverOff ? base.Cover->Row(y) : NULL;
            Pixel *row = images[i]->Row(y);
            for (int x = 0; x < state->Width; x++)
            {
                unsigned a = AlphaOf(base.Pixels->Row(y)[x]);
                row[x] = ScalePixel(row[x], cover ? Mul255(a, cover[x]) : a);
            }
        }
        OpenSlot(state, at);
        InitLayer(&state->Layers[at], images[i], names ? names[i] : base.Name);
        state->Layers[at].Depth = base.Depth;
        state->Layers[at].Mode = StyleMode(i);
        state->Layers[at].Clipped = above || base.Clipped;
        state->Layers[at].Visible = base.Visible;
        state->Layers[at].Opacity = above && !base.Clipped ? 255 : base.Opacity;
        active += active >= at;
    }
    state->Active = active;
    return true;
}

bool Document::StylesToLayers(const wchar_t *const *names)
{
    State *state = HasStyles(ActiveLayer()) ? CopyState(m_State) : NULL;

    if (state && Unfold(state, state->Active, names))
        return Replace(state);
    FreeState(state);
    return false;
}

Document *Document::WithoutStyles() const
{
    State *state = CopyState(m_State);
    Document *document = NULL;
    bool good = state != NULL;

    for (int i = good ? state->Count - 1 : -1; good && i >= 0; i--)
        good = !HasStyles(state->Layers[i]) || Unfold(state, i, NULL);
    if (good)
    {
        document = FromLayers(state->Width, state->Height, state->Layers, state->Count, state->Active);
        state->Count = 0;
    }
    FreeState(state);
    return document;
}

bool Document::DuplicateLayer(const wchar_t *name)
{
    int from = m_State->Active, first = FirstOf(from), count = from - first + 1;
    State *state = m_State->Count + count <= MaxLayers ? CopyState(m_State) : NULL;
    bool good = state != NULL;

    if (!state)
        return false;
    memmove(&state->Layers[from + 1 + count], &state->Layers[from + 1],
            (size_t)(state->Count - from - 1) * sizeof(Layer));
    state->Count += count;
    for (int i = 0; i < count; i++)
    {
        Layer &layer = state->Layers[from + 1 + i];
        layer = state->Layers[first + i];
        layer.Pixels->AddRef();
        if (layer.Cover)
            layer.Cover->AddRef();
        if (layer.Words)
            layer.Words->AddRef();
    }
    for (int i = 0; good && i < count; i++)
    {
        Layer &layer = state->Layers[from + 1 + i];
        Image *pixels = layer.Pixels->Clone();
        Mask *cover = layer.Cover ? layer.Cover->Clone() : NULL;
        good = pixels && (cover || !layer.Cover);
        if (!good)
        {
            Drop(pixels);
            Drop(cover);
            break;
        }
        layer.Pixels->Release();
        Drop(layer.Cover);
        layer.Pixels = pixels;
        layer.Cover = cover;
    }
    if (!good)
    {
        FreeState(state);
        return false;
    }
    state->Active = from + count;
    CopyName(state->Layers[state->Active].Name, name);
    return Replace(state);
}

bool Document::LayerFromSelection(const wchar_t *name, bool cut)
{
    const Mask *mask = Selection();
    Image *lifted, *left;
    State *state;

    if (!mask || !IsPlain(ActiveLayer()) || m_State->Count == MaxLayers)
        return false;
    lifted = Image::Create(Width(), Height());
    left = cut ? ActiveLayer().Pixels->Clone() : ActiveLayer().Pixels->AddRef();
    state = lifted && left ? CopyState(m_State) : NULL;
    if (!state)
    {
        Drop(lifted);
        Drop(left);
        return false;
    }
    for (size_t i = 0; i < mask->Bytes(); i++)
    {
        Pixel p = ActiveLayer().Pixels->Data[i];
        lifted->Data[i] = ScalePixel(p, mask->Data[i]);
        if (cut)
            left->Data[i] = ScalePixel(p, 255 - mask->Data[i]);
    }
    state->Layers[state->Active].Pixels->Release();
    state->Layers[state->Active].Pixels = left;
    if (cut)
        Drop(state->Layers[state->Active].Words);
    OpenSlot(state, state->Active + 1);
    InitLayer(&state->Layers[state->Active], lifted, name);
    state->Layers[state->Active].Depth = ActiveLayer().Depth;
    Drop(state->Selection);
    return Replace(state);
}

int Document::FirstOf(int index) const
{
    int first = index;

    while (m_State->Layers[index].Group && first > 0 &&
           m_State->Layers[first - 1].Depth > m_State->Layers[index].Depth)
        first--;
    return first;
}

int Document::ParentOf(int index) const
{
    int depth = m_State->Layers[index].Depth;

    if (!depth)
        return -1;
    while (m_State->Layers[index].Depth >= depth)
        index++;
    return index;
}

bool Document::Shown(int index) const
{
    while (index >= 0 && m_State->Layers[index].Visible)
        index = ParentOf(index);
    return index < 0;
}

Box Document::GroupBox() const
{
    Box box = { 0, 0, 0, 0 };

    for (int i = FirstOf(m_State->Active); i < m_State->Active; i++)
        box = Unite(box, ImageBounds(m_State->Layers[i].Pixels));
    return box;
}

static Mask *Slid(const Mask *mask, int dx, int dy)
{
    Mask *out = Mask::Create(mask->Width, mask->Height);

    for (int y = 0; out && y < out->Height; y++)
    {
        const uint8_t *from = mask->Row(Clamp(y - dy, 0, mask->Height - 1));
        for (int x = 0; x < out->Width; x++)
            out->Row(y)[x] = from[Clamp(x - dx, 0, mask->Width - 1)];
    }
    return out;
}

bool Document::MoveGroup(int dx, int dy)
{
    State *state;

    if (!dx && !dy)
        return true;
    state = CopyState(m_State);
    for (int i = FirstOf(m_State->Active); state && i <= m_State->Active; i++)
    {
        const Layer &old = m_State->Layers[i];
        Layer &layer = state->Layers[i];
        Image *pixels = IsPlain(old) ? Cropped(old.Pixels, Offset(Bounds(), -dx, -dy)) : old.Pixels->AddRef();
        Mask *cover = old.Cover ? Slid(old.Cover, dx, dy) : NULL;
        Wording *words = old.Words ? old.Words->Moved(dx, dy) : NULL;
        if (!pixels || (old.Cover && !cover) || (old.Words && !words))
        {
            Drop(pixels);
            Drop(cover);
            Drop(words);
            FreeState(state);
            return false;
        }
        FreeLayer(&layer);
        layer.Pixels = pixels;
        layer.Cover = cover;
        layer.Words = words;
    }
    return state && Replace(state);
}

static void TakeLayers(State *state, int first, int count)
{
    memmove(&state->Layers[first], &state->Layers[first + count],
            (size_t)(state->Count - first - count) * sizeof(Layer));
    state->Count -= count;
}

bool Document::DeleteLayer()
{
    int at = m_State->Active, first = FirstOf(at);
    State *state;

    if (!CanDelete() || !(state = CopyState(m_State)))
        return false;
    for (int i = first; i <= at; i++)
        FreeLayer(&state->Layers[i]);
    TakeLayers(state, first, at - first + 1);
    state->Active = Max(0, first - 1);
    return Replace(state);
}

bool Document::PlaceLayer(int from, int at, int depth)
{
    int first = FirstOf(from), count = from - first + 1, most, least, change;
    State *state;
    Layer *moved;
    bool good = true;

    at = at > from ? at - count : Min(at, first);
    if (at < 0 || at > m_State->Count - count)
        return false;
    moved = (Layer *)Allocate((size_t)count, sizeof(Layer));
    state = moved ? CopyState(m_State) : NULL;
    if (!state)
    {
        Free(moved);
        return false;
    }
    memcpy(moved, &state->Layers[first], (size_t)count * sizeof(Layer));
    TakeLayers(state, first, count);
    most = at < state->Count ? state->Layers[at].Depth + state->Layers[at].Group : 0;
    least = at > 0 ? state->Layers[at - 1].Depth : 0;
    change = Clamp(depth, least, Max(least, most)) - m_State->Layers[from].Depth;
    memmove(&state->Layers[at + count], &state->Layers[at], (size_t)(state->Count - at) * sizeof(Layer));
    state->Count += count;
    for (int i = 0; i < count; i++)
    {
        good = good && moved[i].Depth + change + moved[i].Group <= MaxDepth;
        moved[i].Depth = (uint8_t)(moved[i].Depth + change);
        state->Layers[at + i] = moved[i];
    }
    state->Active = at + count - 1;
    Free(moved);
    if (good && (at != first || change))
        return Replace(state);
    FreeState(state);
    return false;
}

bool Document::MoveLayer(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_State->Count || to >= m_State->Count)
        return false;
    return PlaceLayer(from, to > from ? to + 1 : to, m_State->Layers[from].Depth);
}

bool Document::CanShiftLayer(bool up) const
{
    return up ? m_State->Active + 1 < m_State->Count : FirstOf(m_State->Active) > 0 || ActiveLayer().Depth;
}

bool Document::ShiftLayer(bool up)
{
    int at = m_State->Active, first = FirstOf(at), depth = ActiveLayer().Depth, next = up ? at + 1 : first - 1;

    if (!CanShiftLayer(up))
        return false;
    if (next < 0 || m_State->Layers[next].Depth < depth)
        return up ? PlaceLayer(at, next + 1, m_State->Layers[next].Depth) : PlaceLayer(at, first, depth - 1);
    while (up && m_State->Layers[next].Depth > depth)
        next++;
    if (m_State->Layers[next].Group && !m_State->Layers[next].Closed)
        return PlaceLayer(at, up ? first : next, depth + 1);
    return PlaceLayer(at, up ? next + 1 : FirstOf(next), depth);
}

void Document::CloseGroup(int index, bool closed)
{
    m_State->Layers[index].Closed = closed;
    if (closed && m_State->Active < index && m_State->Active >= FirstOf(index))
        Activate(index);
}

bool Document::CanGroup() const
{
    int at = m_State->Active;

    if (m_State->Count == MaxLayers)
        return false;
    for (int i = FirstOf(at); i <= at; i++)
    {
        if (m_State->Layers[i].Depth + m_State->Layers[i].Group >= MaxDepth)
            return false;
    }
    return true;
}

bool Document::GroupLayer(const wchar_t *name)
{
    int first = FirstOf(m_State->Active), end = m_State->Active + 1, depth = ActiveLayer().Depth;
    Image *pixels = CanGroup() ? Image::Create(Width(), Height()) : NULL;
    State *state = pixels ? CopyState(m_State) : NULL;

    if (!state)
    {
        Drop(pixels);
        return false;
    }
    while (state->Layers[first].Clipped && first > 0 && state->Layers[first - 1].Depth == depth &&
           !state->Layers[first - 1].Group)
        first--;
    while (!ActiveLayer().Group && end < state->Count && state->Layers[end].Clipped && state->Layers[end].Depth == depth)
        end++;
    for (int i = first; i < end; i++)
        state->Layers[i].Depth++;
    OpenSlot(state, end);
    InitLayer(&state->Layers[end], pixels, name);
    state->Layers[end].Group = true;
    state->Layers[end].Depth = (uint8_t)depth;
    state->Layers[end].Mode = Blend::Through;
    return Replace(state);
}

bool Document::Ungroup()
{
    int at = ActiveLayer().Group ? m_State->Active : ParentOf(m_State->Active), first = at < 0 ? 0 : FirstOf(at);
    State *state = at >= 0 && first < at ? CopyState(m_State) : NULL;

    if (!state)
        return false;
    for (int i = first; i < at; i++)
        state->Layers[i].Depth--;
    FreeLayer(&state->Layers[at]);
    TakeLayers(state, at, 1);
    state->Active -= state->Active == at;
    return Replace(state);
}

bool Document::CanMergeDown() const
{
    int at = m_State->Active;

    if (ActiveLayer().Group)
        return FirstOf(at) < at;
    return at > 0 && IsPlain(m_State->Layers[at - 1]) && m_State->Layers[at - 1].Depth == ActiveLayer().Depth;
}

bool Document::MergeGroup()
{
    int at = m_State->Active, first = FirstOf(at);
    Image *merged = Image::Create(Width(), Height());
    State *state = merged ? CopyState(m_State) : NULL;

    if (!state)
    {
        Drop(merged);
        return false;
    }
    for (int y = 0; y < Height(); y++)
        ComposeRow(y, 0, Width(), merged->Row(y), first, at, ActiveLayer().Depth + 1);
    for (int i = first; i < at; i++)
        FreeLayer(&state->Layers[i]);
    TakeLayers(state, first, at - first);
    Layer &layer = state->Layers[first];
    layer.Pixels->Release();
    layer.Pixels = merged;
    layer.Group = layer.Closed = false;
    layer.Mode = layer.Mode == Blend::Through ? Blend::Normal : layer.Mode;
    state->Active = first;
    return Replace(state);
}

bool Document::MergeDown()
{
    int at = m_State->Active;
    Image *merged;
    State *state;

    if (CanMergeDown() && ActiveLayer().Group)
        return MergeGroup();
    if (!CanMergeDown() || !(merged = Image::Create(Width(), Height())))
        return false;
    for (int y = 0; y < Height(); y++)
        ComposeRow(y, 0, Width(), merged->Row(y), at - 1, at + 1, ActiveLayer().Depth);
    if (!(state = CopyState(m_State)))
    {
        merged->Release();
        return false;
    }
    FreeLayer(&state->Layers[at - 1]);
    state->Layers[at - 1].Pixels = merged;
    state->Layers[at - 1].Opacity = state->Layers[at - 1].Fill = 255;
    state->Layers[at - 1].Visible = true;
    state->Layers[at - 1].CoverOff = false;
    memset(state->Layers[at - 1].Styles, 0, sizeof(state->Layers[at - 1].Styles));
    FreeLayer(&state->Layers[at]);
    memmove(&state->Layers[at], &state->Layers[at + 1], (size_t)(state->Count - at - 1) * sizeof(Layer));
    state->Count--;
    state->Active = at - 1;
    return Replace(state);
}

bool Document::Flatten(const wchar_t *name)
{
    Image *flat = m_Flat->Clone();
    State *state = flat ? CopyState(m_State) : NULL;

    if (!state)
    {
        Drop(flat);
        return false;
    }
    for (int i = 0; i < state->Count; i++)
        FreeLayer(&state->Layers[i]);
    InitLayer(&state->Layers[0], flat, name);
    state->Count = 1;
    state->Active = 0;
    return Replace(state);
}

bool Document::RenameLayer(int index, const wchar_t *name)
{
    State *state;

    if (!name[0] || !wcscmp(name, m_State->Layers[index].Name) || !(state = CopyState(m_State)))
        return false;
    CopyName(state->Layers[index].Name, name);
    return Replace(state);
}

bool Document::ShowLayer(int index, bool visible)
{
    State *state = CopyState(m_State);

    if (!state)
        return false;
    state->Layers[index].Visible = visible;
    return Replace(state);
}

bool Document::SetLayerBlend(int index, Blend mode)
{
    State *state;

    if (m_State->Layers[index].Mode == mode || (mode == Blend::Through && !m_State->Layers[index].Group) ||
        !(state = CopyState(m_State)))
        return false;
    state->Layers[index].Mode = mode;
    return Replace(state);
}

bool Document::SetLayerOpacity(int index, uint8_t opacity)
{
    State *state;

    if (m_State->Layers[index].Opacity == opacity || !(state = CopyState(m_State)))
        return false;
    state->Layers[index].Opacity = opacity;
    return Replace(state);
}

bool Document::SetLayerFill(int index, uint8_t fill)
{
    State *state;

    if (m_State->Layers[index].Fill == fill || !(state = CopyState(m_State)))
        return false;
    state->Layers[index].Fill = fill;
    return Replace(state);
}

static void Wear(Layer *layer, const LayerLook &look)
{
    layer->Mode = look.Mode;
    layer->Opacity = look.Opacity;
    layer->Fill = look.Fill;
    if (IsPlain(*layer))
        memcpy(layer->Styles, look.Styles, sizeof(layer->Styles));
}

bool Document::SetLook(const LayerLook &look)
{
    State *state;

    if (look.Mode == Blend::Through && !ActiveLayer().Group)
        return false;
    if (look.Same(LookOf(ActiveLayer())))
        return true;
    if (!(state = CopyState(m_State)))
        return false;
    Wear(&state->Layers[state->Active], look);
    return Replace(state);
}

void Document::TryLook(const LayerLook &look)
{
    if (look.Same(LookOf(ActiveLayer())))
        return;
    Wear(&m_State->Layers[m_State->Active], look);
    Dress();
    Compose(Bounds());
}

bool Document::ShowOnly(int index)
{
    State *state = CopyState(m_State);

    if (!state)
        return false;
    for (int i = 0; i < state->Count; i++)
    {
        if (i > index || i < FirstOf(index))
            state->Layers[i].Visible = false;
    }
    for (int i = index; i >= 0; i = ParentOf(i))
        state->Layers[i].Visible = true;
    return Replace(state);
}

bool Document::ClipLayer(int index, bool clipped)
{
    State *state;

    if (index < 1 || m_State->Layers[index].Group || m_State->Layers[index].Clipped == clipped || !(state = CopyState(m_State)))
        return false;
    state->Layers[index].Clipped = clipped;
    return Replace(state);
}

bool Document::LockLayer(int index, bool locked)
{
    State *state;

    if (m_State->Layers[index].Locked == locked || !(state = CopyState(m_State)))
        return false;
    state->Layers[index].Locked = locked;
    return Replace(state);
}

bool Document::CoverWith(Mask *cover)
{
    const Mask *old = ActiveLayer().Cover;
    State *state = cover ? CopyState(m_State) : NULL;

    if (!state)
    {
        Drop(cover);
        return false;
    }
    for (size_t i = 0; old && i < cover->Bytes(); i++)
        cover->Data[i] = Min(cover->Data[i], old->Data[i]);
    Drop(state->Layers[state->Active].Cover);
    state->Layers[state->Active].Cover = cover;
    state->Layers[state->Active].CoverOff = false;
    if (!Replace(state))
        return false;
    m_CoverTarget = false;
    return true;
}

bool Document::AddCover(bool hide)
{
    Mask *cover;
    State *state;

    if (ActiveLayer().Cover)
        return false;
    cover = Selection() ? Selection()->Clone() : Mask::Create(Width(), Height());
    state = cover ? CopyState(m_State) : NULL;
    if (!state)
    {
        Drop(cover);
        return false;
    }
    for (size_t i = 0; i < cover->Bytes(); i++)
        cover->Data[i] = Selection() ? (hide ? 255 - cover->Data[i] : cover->Data[i]) : hide ? 0 : 255;
    state->Layers[state->Active].Cover = cover;
    state->Layers[state->Active].CoverOff = false;
    if (!Replace(state))
        return false;
    m_CoverTarget = true;
    return true;
}

bool Document::RemoveCover(bool apply)
{
    const Layer &old = ActiveLayer();
    Image *pixels = NULL;
    State *state;

    if (!old.Cover)
        return false;
    if (apply && IsPlain(old) && !(pixels = old.Pixels->Clone()))
        return false;
    if (!(state = CopyState(m_State)))
    {
        Drop(pixels);
        return false;
    }
    Layer &layer = state->Layers[state->Active];
    if (pixels)
    {
        for (size_t i = 0; i < layer.Cover->Bytes(); i++)
            pixels->Data[i] = ScalePixel(pixels->Data[i], layer.Cover->Data[i]);
        layer.Pixels->Release();
        layer.Pixels = pixels;
        Drop(layer.Words);
    }
    Drop(layer.Cover);
    layer.CoverOff = false;
    return Replace(state);
}

bool Document::UseCover(bool use)
{
    State *state;

    if (!ActiveLayer().Cover || ActiveLayer().CoverOff != use || !(state = CopyState(m_State)))
        return false;
    state->Layers[state->Active].CoverOff = !use;
    return Replace(state);
}

bool Document::InvertCover()
{
    Mask *cover = ActiveLayer().Cover ? ActiveLayer().Cover->Clone() : NULL;
    State *state = cover ? CopyState(m_State) : NULL;

    if (!state)
    {
        Drop(cover);
        return false;
    }
    for (size_t i = 0; i < cover->Bytes(); i++)
        cover->Data[i] = 255 - cover->Data[i];
    state->Layers[state->Active].Cover->Release();
    state->Layers[state->Active].Cover = cover;
    return Replace(state);
}

bool Document::Select(Mask *mask, Combine how)
{
    const Mask *old = m_State->Selection;
    State *state;
    size_t count = (size_t)Width() * Height();

    if (!mask)
        return false;
    if (how == Combine::Add && old)
    {
        for (size_t i = 0; i < count; i++)
            mask->Data[i] = Max(mask->Data[i], old->Data[i]);
    }
    else if (how == Combine::Subtract)
    {
        for (size_t i = 0; i < count; i++)
            mask->Data[i] = (uint8_t)Mul255(255 - mask->Data[i], old ? old->Data[i] : 255);
    }
    else if (how == Combine::Intersect && old)
    {
        for (size_t i = 0; i < count; i++)
            mask->Data[i] = Min(mask->Data[i], old->Data[i]);
    }
    if (!m_State->Quick && MaskBounds(mask).Empty())
        Drop(mask);
    if (!mask && !old)
        return true;
    if (!(state = CopyState(m_State)))
    {
        Drop(mask);
        return false;
    }
    Drop(state->Selection);
    state->Selection = mask;
    return Replace(state);
}

bool Document::SelectAll()
{
    Mask *mask = Mask::Create(Width(), Height());

    if (mask)
        memset(mask->Data, 255, mask->Bytes());
    return Select(mask, Combine::Replace);
}

bool Document::Deselect()
{
    State *state;

    if (!m_State->Selection || !(state = CopyState(m_State)))
        return false;
    Drop(state->Selection);
    return Replace(state);
}

bool Document::Reselect()
{
    if (!CanReselect())
        return false;
    if (m_LastSelection->Width != Width() || m_LastSelection->Height != Height())
        return Select(CroppedMask(m_LastSelection, Bounds()), Combine::Replace);
    return Select(m_LastSelection->Clone(), Combine::Replace);
}

bool Document::InvertSelection()
{
    Mask *mask;

    if (!m_State->Selection)
        return SelectAll();
    if (!(mask = m_State->Selection->Clone()))
        return false;
    for (size_t i = 0; i < mask->Bytes(); i++)
        mask->Data[i] = 255 - mask->Data[i];
    return Select(mask, Combine::Replace);
}

bool Document::UseQuickMask(bool use)
{
    const Mask *from = m_State->Selection;
    Mask *mask = !use ? m_State->Selection : from ? from->Clone() : Mask::Create(Width(), Height());
    State *state = use != m_State->Quick && mask ? CopyState(m_State) : NULL;
    bool all = true;

    if (!state)
    {
        if (use)
            Drop(mask);
        return false;
    }
    if (use)
    {
        if (!from)
            memset(mask->Data, 255, mask->Bytes());
        Drop(state->Selection);
        state->Selection = mask;
    }
    else
    {
        for (size_t i = 0; all && i < mask->Bytes(); i++)
            all = mask->Data[i] == 255;
        if (all || MaskBounds(mask).Empty())
            Drop(state->Selection);
    }
    state->Quick = use;
    return Replace(state);
}

Image *Document::BeginEdit()
{
    const Layer &layer = ActiveLayer();
    const Mask *cover = Target();

    if (m_Before || !CanEdit())
        return NULL;
    if (cover)
    {
        m_Work = Image::Create(Width(), Height());
        for (size_t i = 0; m_Work && i < cover->Bytes(); i++)
            m_Work->Data[i] = 0xFF000000 | cover->Data[i] * 0x010101u;
    }
    else
        m_Work = layer.Pixels->AddRef();
    m_Before = m_Work ? m_Work->Clone() : NULL;
    if (!m_Before)
        Drop(m_Work);
    m_Dirty = MakeBox(0, 0, 0, 0);
    return m_Work;
}

void Document::PutCover(const Box &area)
{
    Mask *cover = Target();

    for (int y = area.Top; y < area.Bottom; y++)
    {
        for (int x = area.Left; x < area.Right; x++)
            cover->Row(y)[x] = (uint8_t)LumaOf(m_Work->Row(y)[x]);
    }
}

void Document::Edited(const Box &area, bool moved)
{
    Box box = Intersect(area, Bounds());

    if (box.Empty())
        return;
    m_Dirty = Unite(m_Dirty, box);
    if (Target())
        PutCover(box);
    for (int y = box.Top; !moved && Locked() && y < box.Bottom; y++)
    {
        Pixel *row = m_Work->Row(y);
        const Pixel *old = m_Before->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            unsigned a = AlphaOf(old[x]);
            if (AlphaOf(row[x]) == a)
                continue;
            row[x] = AlphaOf(row[x]) ? ScalePixel(Unpremultiply(row[x]) | 0xFF000000, a) : old[x];
        }
    }
    Compose(box);
}

void Document::ResetEdit()
{
    for (int y = m_Dirty.Top; y < m_Dirty.Bottom; y++)
        memcpy(m_Work->Row(y) + m_Dirty.Left, m_Before->Row(y) + m_Dirty.Left,
               (size_t)m_Dirty.Width() * sizeof(Pixel));
    if (Target())
        PutCover(m_Dirty);
    Compose(m_Dirty);
}

void Document::CancelEdit()
{
    if (!m_Before)
        return;
    ResetEdit();
    Drop(m_Before);
    Drop(m_Work);
}

static Pixel *CopyBits(const Image *image, const Box &area)
{
    Pixel *bits = (Pixel *)Allocate((size_t)area.Width() * area.Height(), sizeof(Pixel));

    for (int y = area.Top; bits && y < area.Bottom; y++)
        memcpy(bits + (size_t)(y - area.Top) * area.Width(), image->Row(y) + area.Left,
               (size_t)area.Width() * sizeof(Pixel));
    return bits;
}

bool Document::CommitEdit()
{
    return Commit(false, NULL, NULL, NULL);
}

bool Document::CommitText(Wording *words, const wchar_t *name)
{
    return Commit(false, NULL, words, name);
}

bool Document::CommitMove(Mask *selection, Wording *words)
{
    if (selection && MaskBounds(selection).Empty())
        Drop(selection);
    return Commit(true, selection, words, NULL);
}

bool Document::Commit(bool move, Mask *selection, Wording *words, const wchar_t *name)
{
    Step step = { 0, NULL, NULL, NULL, NULL, m_Dirty, NULL, NULL, 0 };
    bool good = m_Before && (m_Dirty.Empty() || m_Steps.Reserve(1));

    bool reword = !Target() && (words || ActiveLayer().Words);

    move = move && !m_State->Quick;
    if (good && !m_Dirty.Empty())
    {
        step.OldBits = CopyBits(m_Before, m_Dirty);
        step.NewBits = CopyBits(m_Work, m_Dirty);
        step.Size = sizeof(Step) + (size_t)m_Dirty.Width() * m_Dirty.Height() * sizeof(Pixel) * 2;
        good = step.OldBits && step.NewBits;
        if (good && (move || reword))
        {
            step.Old = CopyState(m_State);
            step.New = CopyState(m_State);
            good = step.Old && step.New;
        }
    }
    if (!good)
    {
        FreeStep(step);
        Drop(selection);
        Drop(words);
        CancelEdit();
        return false;
    }
    if (!m_Dirty.Empty())
    {
        if (Target())
            step.Cover = Target()->AddRef();
        else
            step.Pixels = ActiveLayer().Pixels->AddRef();
        if (move)
        {
            Drop(step.New->Selection);
            step.New->Selection = selection;
            Drop(m_State->Selection);
            m_State->Selection = selection ? selection->AddRef() : NULL;
            selection = NULL;
        }
        for (int i = 0; reword && i < 2; i++)
        {
            Layer &layer = (i ? m_State : step.New)->Layers[m_State->Active];
            Drop(layer.Words);
            layer.Words = words ? words->AddRef() : NULL;
            if (name)
                CopyName(layer.Name, name);
        }
        if (step.New)
            step.Size += sizeof(State) * 2 + Dropped(step.Old, step.New);
        Push(step);
    }
    Drop(selection);
    Drop(words);
    Drop(m_Before);
    Drop(m_Work);
    if (Undress(Target() ? (const void *)Target() : ActiveLayer().Pixels))
    {
        Dress();
        Compose(Bounds());
    }
    return true;
}

template <class F> bool Document::EachPixel(F change)
{
    const Mask *mask = Selection();
    Box box = mask ? MaskBounds(mask) : Bounds();

    for (int y = box.Top; y < box.Bottom; y++)
    {
        const Pixel *old = m_Before->Row(y);
        Pixel *row = m_Work->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            unsigned amount = mask ? mask->Row(y)[x] : 255;
            row[x] = amount ? Mix(old[x], change(old[x], x, y), amount) : old[x];
        }
    }
    Edited(box);
    return true;
}

bool Document::ApplyAdjust(const Tuning &tuning)
{
    Tuner tuner;

    tuner.Prepare(tuning);
    return EachPixel([&](Pixel p, int, int) {
        return AlphaOf(p) ? Premultiply(tuner.Tune(Unpremultiply(p))) : p;
    });
}

bool Document::ApplyFilter(const Tuning &tuning)
{
    Box box = Selection() ? MaskBounds(Selection()) : Bounds();
    Image *made = Filtered(m_Before, box, tuning);

    if (!made)
        return false;
    EachPixel([&](Pixel, int x, int y) { return made->Row(y - box.Top)[x - box.Left]; });
    made->Release();
    return true;
}

bool Document::ApplyOutline(const Tuning &tuning)
{
    int width = tuning.Values[0], outer = tuning.Values[1] < 0 ? 0 : tuning.Values[1] > 0 ? width : (width + 1) / 2;
    Mask *shape = Selection() ? NULL : AlphaMask(m_Before), *big, *small;
    const Mask *from = shape ? shape : Selection();
    unsigned opacity = (unsigned)(tuning.Values[2] * 255 + 50) / 100;
    Pixel color = (Pixel)tuning.Values[FirstColor] | 0xFF000000;
    Box box;

    if (!from)
        return false;
    big = GrownMask(from, outer);
    small = GrownMask(from, outer - width);
    if (big && small)
    {
        box = MaskBounds(big);
        for (int y = box.Top; y < box.Bottom; y++)
        {
            for (int x = box.Left; x < box.Right; x++)
            {
                unsigned amount = Mul255(Mul255(big->Row(y)[x], 255 - small->Row(y)[x]), opacity);
                Pixel top = ScalePixel(color, amount), old = m_Before->Row(y)[x];
                m_Work->Row(y)[x] = Locked() ? Atop(top, old) : Over(top, old);
            }
        }
        Edited(box);
    }
    bool good = big && small;
    Drop(shape);
    Drop(big);
    Drop(small);
    return good;
}

bool Document::Apply(const Tuning &tuning)
{
    if (!m_Before)
        return false;
    ResetEdit();
    switch (ClassOf(tuning.Kind))
    {
        case EffectClass::Adjust: return ApplyAdjust(tuning);
        case EffectClass::Filter: return ApplyFilter(tuning);
        case EffectClass::Outline: return ApplyOutline(tuning);
        default: return false;
    }
}

bool Document::Fill(Pixel color, const Mask *area)
{
    Box box = area ? MaskBounds(area) : Bounds();
    const Mask *mask = Selection();

    if (!BeginEdit())
        return false;
    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = m_Work->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            unsigned amount = area ? area->Row(y)[x] : 255;
            if (mask)
                amount = Mul255(amount, mask->Row(y)[x]);
            if (amount)
                row[x] = Locked() ? Atop(ScalePixel(color, amount), row[x]) : Over(ScalePixel(color, amount), row[x]);
        }
    }
    Edited(box);
    return CommitEdit();
}

bool Document::FillPattern(const Image *pattern)
{
    if (!BeginEdit())
        return false;
    EachPixel([&](Pixel p, int x, int y) {
        Pixel q = pattern->Row(y % pattern->Height)[x % pattern->Width];
        return Locked() ? Atop(q, p) : Over(q, p);
    });
    return CommitEdit();
}

bool Document::Erase()
{
    if (!BeginEdit())
        return false;
    EachPixel([](Pixel, int, int) { return (Pixel)0; });
    return CommitEdit();
}

bool Document::InvertColors()
{
    if (!BeginEdit())
        return false;
    EachPixel([](Pixel p, int, int) {
        unsigned a = AlphaOf(p);
        return MakePixel(a, a - RedOf(p), a - GreenOf(p), a - BlueOf(p));
    });
    return CommitEdit();
}

bool Document::Desaturate()
{
    if (!BeginEdit())
        return false;
    EachPixel([](Pixel p, int, int) {
        unsigned gray = LumaOf(p);
        return MakePixel(AlphaOf(p), gray, gray, gray);
    });
    return CommitEdit();
}

bool Document::StretchLevels(bool perChannel)
{
    const Mask *mask = Selection();
    Box box = mask ? MaskBounds(mask) : Bounds();
    uint32_t counts[3][256];
    uint8_t curve[3][256];
    uint64_t total = 0;

    if (!BeginEdit())
        return false;
    memset(counts, 0, sizeof(counts));
    for (int y = box.Top; y < box.Bottom; y++)
    {
        for (int x = box.Left; x < box.Right; x++)
        {
            Pixel p = Unpremultiply(m_Before->Row(y)[x]);
            if (!AlphaOf(p) || (mask && mask->Row(y)[x] < 128))
                continue;
            for (int c = 0; c < 3; c++)
                counts[perChannel ? c : 0][(p >> (c * 8)) & 255]++;
            total += perChannel ? 1 : 3;
        }
    }
    for (int c = 0; c < 3; c++)
    {
        const uint32_t *from = counts[perChannel ? c : 0];
        uint64_t skip = total / 1000, seen = 0;
        int low = 0, high = 255;
        while (low < 255 && (seen += from[low]) <= skip)
            low++;
        for (seen = 0; high > 0 && (seen += from[high]) <= skip;)
            high--;
        for (int i = 0; i < 256; i++)
            curve[c][i] = high <= low ? (uint8_t)i : (uint8_t)Clamp(((i - low) * 255 + (high - low) / 2) / (high - low), 0, 255);
    }
    EachPixel([&](Pixel p, int, int) {
        Pixel q = Unpremultiply(p);
        return Premultiply(MakePixel(AlphaOf(q), curve[2][RedOf(q)], curve[1][GreenOf(q)], curve[0][BlueOf(q)]));
    });
    return CommitEdit();
}

bool Document::FlipLayer(bool horizontal)
{
    const Layer &old = ActiveLayer();
    Image *image = Flipped(old.Pixels, horizontal);
    Mask *cover = old.Cover ? FlippedMask(old.Cover, horizontal) : NULL;
    State *state = image && (cover || !old.Cover) ? CopyState(m_State) : NULL;

    if (!state)
    {
        Drop(image);
        Drop(cover);
        return false;
    }
    FreeLayer(&state->Layers[state->Active]);
    state->Layers[state->Active].Pixels = image;
    state->Layers[state->Active].Cover = cover;
    return Replace(state);
}

static Mask *Negated(const Mask *mask)
{
    Mask *out = mask->Clone();

    for (size_t i = 0; out && i < out->Bytes(); i++)
        out->Data[i] = 255 - out->Data[i];
    return out;
}

template <class F, class M> static bool Reshape(State *state, int width, int height, F image, M mask)
{
    if (!state)
        return false;
    for (int i = 0; i < state->Count; i++)
    {
        Layer &layer = state->Layers[i];
        Image *next = IsPlain(layer) ? image(layer.Pixels) : Image::Create(width, height);
        if (!next)
            return false;
        layer.Pixels->Release();
        layer.Pixels = next;
        Drop(layer.Words);
        if (layer.Cover)
        {
            Mask *hidden = Negated(layer.Cover), *moved = hidden ? mask(hidden) : NULL;
            Drop(hidden);
            hidden = moved ? Negated(moved) : NULL;
            Drop(moved);
            if (!hidden)
                return false;
            layer.Cover->Release();
            layer.Cover = hidden;
        }
    }
    if (state->Selection)
    {
        Mask *next = mask(state->Selection);
        if (!next)
            return false;
        state->Selection->Release();
        state->Selection = next;
        if (!state->Quick && MaskBounds(next).Empty())
            Drop(state->Selection);
    }
    state->Width = width;
    state->Height = height;
    return true;
}

Mask *ResizedMask(const Mask *mask, int width, int height, Sampling how)
{
    Image *image = Image::Create(mask->Width, mask->Height), *sized = NULL;
    Mask *out = NULL;

    for (size_t i = 0; image && i < mask->Bytes(); i++)
        image->Data[i] = mask->Data[i] * 0x01010101u;
    if (image)
        sized = Resized(image, width, height, how);
    if (sized)
        out = AlphaMask(sized);
    Drop(image);
    Drop(sized);
    return out;
}

bool Document::Resize(int width, int height, Sampling how)
{
    State *state;

    if (width == Width() && height == Height())
        return false;
    state = CopyState(m_State);
    if (Reshape(state, width, height, [=](const Image *i) { return Resized(i, width, height, how); },
                [=](const Mask *m) { return ResizedMask(m, width, height, how); }))
        return Replace(state);
    FreeState(state);
    return false;
}

bool Document::ResizeCanvas(const Box &area)
{
    State *state;

    if (area.Empty() || (area.Left == 0 && area.Top == 0 && area.Right == Width() && area.Bottom == Height()))
        return false;
    state = CopyState(m_State);
    if (Reshape(state, area.Width(), area.Height(), [=](const Image *i) { return Cropped(i, area); },
                [=](const Mask *m) { return CroppedMask(m, area); }))
    {
        for (int i = 0; i < state->Count; i++)
        {
            const Wording *words = m_State->Layers[i].Words;
            state->Layers[i].Words = words ? words->Moved(-area.Left, -area.Top) : NULL;
        }
        return Replace(state);
    }
    FreeState(state);
    return false;
}

bool Document::Trim()
{
    Box box = ImageBounds(m_Flat);

    if (box.Empty() || (box.Width() == Width() && box.Height() == Height()))
        return true;
    return ResizeCanvas(box);
}

bool Document::Turn(int quarters)
{
    bool side = quarters & 1;
    State *state = CopyState(m_State);

    if (Reshape(state, side ? Height() : Width(), side ? Width() : Height(),
                [=](const Image *i) { return Turned(i, quarters); },
                [=](const Mask *m) { return TurnedMask(m, quarters); }))
        return Replace(state);
    FreeState(state);
    return false;
}

bool Document::Rotate(float degrees)
{
    float angle = degrees * 0.01745329252f, c = cosf(angle), s = sinf(angle);
    float w = Width() / 2.0f, h = Height() / 2.0f;
    int width = (int)ceilf(2 * (fabsf(w * c) + fabsf(h * s)) - 0.01f);
    int height = (int)ceilf(2 * (fabsf(w * s) + fabsf(h * c)) - 0.01f);
    Point quad[4];
    State *state;

    if (degrees == 0)
        return true;
    if (width > MaxSide || height > MaxSide)
        return false;
    for (int i = 0; i < 4; i++)
    {
        float x = i == 1 || i == 2 ? w : -w, y = i >= 2 ? h : -h;
        quad[i].X = width / 2.0f + x * c - y * s;
        quad[i].Y = height / 2.0f + x * s + y * c;
    }
    state = CopyState(m_State);
    if (Reshape(state, width, height,
                [&](const Image *i) { return Warped(i, quad, MakeBox(0, 0, width, height), false); },
                [&](const Mask *m) { return WarpedMask(m, quad, MakeBox(0, 0, width, height)); }))
        return Replace(state);
    FreeState(state);
    return false;
}

bool Document::Flip(bool horizontal)
{
    State *state = CopyState(m_State);

    if (Reshape(state, Width(), Height(), [=](const Image *i) { return Flipped(i, horizontal); },
                [=](const Mask *m) { return FlippedMask(m, horizontal); }))
        return Replace(state);
    FreeState(state);
    return false;
}

Image *Document::CopySelection(bool merged) const
{
    const Mask *mask = Selection();
    const Image *from = merged ? m_Flat : m_Work ? m_Work : ActiveLayer().Pixels;
    Box box = mask ? MaskBounds(mask) : Bounds();
    Image *out = Cropped(from, box);

    for (int y = 0; out && mask && y < out->Height; y++)
    {
        for (int x = 0; x < out->Width; x++)
            out->Row(y)[x] = ScalePixel(out->Row(y)[x], mask->Row(y + box.Top)[x + box.Left]);
    }
    return out;
}

void Document::PasteBits(const Step &step, const Pixel *bits)
{
    int width = step.Area.Width();

    for (int y = step.Area.Top; y < step.Area.Bottom; y++, bits += width)
    {
        if (step.Pixels)
            memcpy(step.Pixels->Row(y) + step.Area.Left, bits, (size_t)width * sizeof(Pixel));
        for (int x = 0; step.Cover && x < width; x++)
            step.Cover->Row(y)[step.Area.Left + x] = (uint8_t)LumaOf(bits[x]);
    }
}

bool Document::Travel(bool back)
{
    if (m_Before || (back ? !CanUndo() : !CanRedo()))
        return false;
    Step &step = m_Steps[back ? m_Position - 1 : m_Position];
    const State *target = back ? step.Old : step.New;
    State *state = target ? CopyState(target) : NULL;
    Image *flat = NULL, *rows = NULL;

    if (target && (!state || !MakeFlat(state, &flat, &rows)))
    {
        FreeState(state);
        return false;
    }
    if (step.Pixels || step.Cover)
        PasteBits(step, back ? step.OldBits : step.NewBits);
    bool dressed = Undress(step.Pixels ? (const void *)step.Pixels : step.Cover);
    if (state)
        Show(state, flat, rows);
    else
    {
        if (dressed)
            Dress();
        Compose(dressed ? Bounds() : step.Area);
    }
    m_Position += back ? -1 : 1;
    m_Stamp++;
    return true;
}

void Document::JoinSteps()
{
    if (m_Position < 2 || m_Position != m_Steps.Count())
        return;
    Step &first = m_Steps[m_Position - 2], &last = m_Steps[m_Position - 1];
    if (!first.New || !last.New || first.Pixels || first.Cover)
        return;
    FreeState(first.New);
    first.New = last.New;
    first.Name = last.Name;
    last.New = NULL;
    m_HistorySize -= last.Size;
    FreeStep(last);
    m_Steps.Remove(m_Position - 1);
    m_Position--;
}

bool Document::Undo()
{
    return Travel(true);
}

bool Document::Redo()
{
    return Travel(false);
}

bool Document::GoTo(int position)
{
    bool good = position >= 0 && position <= m_Steps.Count();

    while (good && position != m_Position)
        good = Travel(position < m_Position);
    return good;
}

}
