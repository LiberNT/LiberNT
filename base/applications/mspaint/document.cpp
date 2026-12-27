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

Pixel BlendPixel(Pixel top, Pixel bottom, Blend mode, unsigned opacity)
{
    unsigned a = Mul255(AlphaOf(top), opacity), back = AlphaOf(bottom), out[3];
    float at = a / 255.0f, ab = back / 255.0f;

    if (mode == Blend::Normal || back == 0)
        return Over(ScalePixel(top, opacity), bottom);
    if (a == 0)
        return bottom;
    for (int c = 0; c < 3; c++)
    {
        int shift = c * 8;
        float ct = ((top >> shift) & 255) / (float)AlphaOf(top), cb = ((bottom >> shift) & 255) / (float)back;
        float mixed = BlendChannel(Min(ct, 1.0f), Min(cb, 1.0f), mode);
        out[c] = Clamp(Round(255 * ((1 - ab) * at * ct + (1 - at) * ab * cb + at * ab * mixed)), 0, 255);
    }
    a = a + back - Mul255(a, back);
    return MakePixel(a, Min(a, out[2]), Min(a, out[1]), Min(a, out[0]));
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
    layer->Pixels = pixels;
    layer->Visible = true;
    layer->Opacity = 255;
    layer->Mode = Blend::Normal;
    CopyName(layer->Name, name);
}

Document::Document() :
    m_State(NULL), m_Flat(NULL), m_Before(NULL), m_Dirty(MakeBox(0, 0, 0, 0)), m_Position(0), m_SavedAt(0),
    m_HistorySize(0)
{
}

Document::~Document()
{
    Drop(m_Before);
    for (int i = 0; i < m_Steps.Count(); i++)
        FreeStep(m_Steps[i]);
    FreeState(m_State);
    Drop(m_Flat);
}

State *Document::CopyState(const State *from)
{
    State *state = (State *)malloc(sizeof(State));

    if (!state)
        return NULL;
    memcpy(state, from, sizeof(State));
    for (int i = 0; i < state->Count; i++)
        state->Layers[i].Pixels->AddRef();
    if (state->Selection)
        state->Selection->AddRef();
    return state;
}

void Document::FreeState(State *state)
{
    if (!state)
        return;
    for (int i = 0; i < state->Count; i++)
        state->Layers[i].Pixels->Release();
    Drop(state->Selection);
    free(state);
}

bool Document::Start(State *state)
{
    m_State = state;
    m_Flat = Image::Create(state->Width, state->Height);
    if (!m_Flat)
        return false;
    Compose(Bounds());
    return true;
}

Document *Document::FromLayers(int width, int height, Layer *layers, int count, int active)
{
    State *state = (State *)calloc(1, sizeof(State));
    Document *document;

    if (!state)
    {
        for (int i = 0; i < count; i++)
            layers[i].Pixels->Release();
        return NULL;
    }
    state->Width = width;
    state->Height = height;
    state->Count = count;
    state->Active = active;
    memcpy(state->Layers, layers, (size_t)count * sizeof(Layer));
    document = new Document;
    if (document->Start(state))
        return document;
    delete document;
    return NULL;
}

Document *Document::FromImage(Image *image, const wchar_t *name)
{
    Layer layer;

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

void Document::Compose(const Box &area)
{
    Box box = Intersect(area, Bounds());

    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *out = m_Flat->Row(y) + box.Left;
        memset(out, 0, (size_t)Max(0, box.Width()) * sizeof(Pixel));
        for (int i = 0; i < m_State->Count; i++)
        {
            const Layer &layer = m_State->Layers[i];
            if (layer.Visible && layer.Opacity)
                BlendRow(out, layer.Pixels->Row(y) + box.Left, box.Width(), layer.Mode, layer.Opacity);
        }
    }
}

void Document::FreeStep(Step &step)
{
    FreeState(step.Old);
    FreeState(step.New);
    Drop(step.Pixels);
    free(step.OldBits);
    free(step.NewBits);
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

bool Document::Push(const Step &step)
{
    DropRedo();
    if (!m_Steps.Add(step))
        return false;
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
    return true;
}

bool Document::Apply(State *state)
{
    if (state->Width != m_Flat->Width || state->Height != m_Flat->Height)
    {
        Image *flat = Image::Create(state->Width, state->Height);
        if (!flat)
            return false;
        Drop(m_Flat);
        m_Flat = flat;
    }
    FreeState(m_State);
    m_State = state;
    Compose(Bounds());
    return true;
}

bool Document::Replace(State *state)
{
    Step step = { m_State, state, NULL, MakeBox(0, 0, 0, 0), NULL, NULL, sizeof(State) * 2 };
    State *mine, *old;

    if (!state)
        return false;
    for (int i = 0; i < m_State->Count; i++)
    {
        bool kept = false;
        for (int k = 0; k < state->Count; k++)
            kept |= state->Layers[k].Pixels == m_State->Layers[i].Pixels;
        if (!kept)
            step.Size += m_State->Layers[i].Pixels->Bytes();
    }
    mine = CopyState(state);
    old = CopyState(m_State);
    if (!mine || !old || !Apply(mine))
    {
        FreeState(mine);
        FreeState(old);
        FreeState(state);
        return false;
    }
    step.Old = old;
    if (!Push(step))
    {
        FreeStep(step);
        return false;
    }
    return true;
}

void Document::Activate(int index)
{
    if (index >= 0 && index < m_State->Count && !m_Before)
        m_State->Active = index;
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
    memmove(&state->Layers[at + 1], &state->Layers[at], (size_t)(state->Count - at) * sizeof(Layer));
    InitLayer(&state->Layers[at], pixels, name);
    state->Count++;
    state->Active = at;
    return Replace(state);
}

bool Document::DuplicateLayer(const wchar_t *name)
{
    Layer layer = ActiveLayer();
    Image *copy = layer.Pixels->Clone();
    State *state;

    if (!copy)
        return false;
    if (m_State->Count == MaxLayers || !(state = CopyState(m_State)))
    {
        copy->Release();
        return false;
    }
    int at = state->Active + 1;
    memmove(&state->Layers[at + 1], &state->Layers[at], (size_t)(state->Count - at) * sizeof(Layer));
    layer.Pixels = copy;
    CopyName(layer.Name, name);
    state->Layers[at] = layer;
    state->Count++;
    state->Active = at;
    return Replace(state);
}

bool Document::DeleteLayer()
{
    State *state;

    if (m_State->Count < 2 || !(state = CopyState(m_State)))
        return false;
    state->Layers[state->Active].Pixels->Release();
    memmove(&state->Layers[state->Active], &state->Layers[state->Active + 1],
            (size_t)(state->Count - state->Active - 1) * sizeof(Layer));
    state->Count--;
    state->Active = Max(0, state->Active - 1);
    return Replace(state);
}

bool Document::MoveLayer(int from, int to)
{
    State *state;
    Layer layer;

    if (from == to || from < 0 || to < 0 || from >= m_State->Count || to >= m_State->Count ||
        !(state = CopyState(m_State)))
        return false;
    layer = state->Layers[from];
    memmove(&state->Layers[from], &state->Layers[from + 1], (size_t)(state->Count - from - 1) * sizeof(Layer));
    memmove(&state->Layers[to + 1], &state->Layers[to], (size_t)(state->Count - 1 - to) * sizeof(Layer));
    state->Layers[to] = layer;
    state->Active = to;
    return Replace(state);
}

bool Document::MergeDown()
{
    int at = m_State->Active;
    Image *merged;
    State *state;

    if (at < 1 || !(merged = Image::Create(Width(), Height())))
        return false;
    for (int y = 0; y < Height(); y++)
    {
        const Layer &under = m_State->Layers[at - 1], &over = m_State->Layers[at];
        if (under.Visible)
            BlendRow(merged->Row(y), under.Pixels->Row(y), Width(), Blend::Normal, under.Opacity);
        if (over.Visible)
            BlendRow(merged->Row(y), over.Pixels->Row(y), Width(), over.Mode, over.Opacity);
    }
    if (!(state = CopyState(m_State)))
    {
        merged->Release();
        return false;
    }
    state->Layers[at - 1].Pixels->Release();
    state->Layers[at - 1].Pixels = merged;
    state->Layers[at - 1].Opacity = 255;
    state->Layers[at - 1].Visible = true;
    state->Layers[at].Pixels->Release();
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
        state->Layers[i].Pixels->Release();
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

    if (m_State->Layers[index].Mode == mode || !(state = CopyState(m_State)))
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
    if (MaskBounds(mask).Empty())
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

Image *Document::BeginEdit()
{
    if (m_Before || !(m_Before = ActiveLayer().Pixels->Clone()))
        return NULL;
    m_Dirty = MakeBox(0, 0, 0, 0);
    return ActiveLayer().Pixels;
}

void Document::Edited(const Box &area)
{
    Box box = Intersect(area, Bounds());

    if (box.Empty())
        return;
    m_Dirty = Unite(m_Dirty, box);
    Compose(box);
}

void Document::ResetEdit()
{
    Image *pixels = ActiveLayer().Pixels;

    for (int y = m_Dirty.Top; y < m_Dirty.Bottom; y++)
        memcpy(pixels->Row(y) + m_Dirty.Left, m_Before->Row(y) + m_Dirty.Left,
               (size_t)m_Dirty.Width() * sizeof(Pixel));
    Compose(m_Dirty);
}

void Document::CancelEdit()
{
    if (!m_Before)
        return;
    ResetEdit();
    Drop(m_Before);
}

static Pixel *CopyBits(const Image *image, const Box &area)
{
    Pixel *bits = (Pixel *)malloc((size_t)area.Width() * area.Height() * sizeof(Pixel));

    for (int y = area.Top; bits && y < area.Bottom; y++)
        memcpy(bits + (size_t)(y - area.Top) * area.Width(), image->Row(y) + area.Left,
               (size_t)area.Width() * sizeof(Pixel));
    return bits;
}

bool Document::CommitEdit(Mask *selection)
{
    Step step = { NULL, NULL, NULL, m_Dirty, NULL, NULL, 0 };

    if (!m_Before)
        return false;
    if (!m_Dirty.Empty())
    {
        step.OldBits = CopyBits(m_Before, m_Dirty);
        step.NewBits = CopyBits(ActiveLayer().Pixels, m_Dirty);
        step.Size = (size_t)m_Dirty.Width() * m_Dirty.Height() * sizeof(Pixel) * 2;
        if (selection)
        {
            step.Old = CopyState(m_State);
            step.New = CopyState(m_State);
        }
        if (!step.OldBits || !step.NewBits || (selection && (!step.Old || !step.New)))
        {
            FreeStep(step);
            Drop(selection);
            CancelEdit();
            return false;
        }
        step.Pixels = ActiveLayer().Pixels->AddRef();
        if (selection)
        {
            Drop(step.New->Selection);
            step.New->Selection = selection;
            Drop(m_State->Selection);
            m_State->Selection = selection->AddRef();
        }
        if (!Push(step))
        {
            FreeStep(step);
            CancelEdit();
            return false;
        }
    }
    else
        Drop(selection);
    Drop(m_Before);
    return true;
}

template <class F> bool Document::EachPixel(F change)
{
    Image *pixels = BeginEdit();
    const Mask *mask = Selection();
    Box box = mask ? MaskBounds(mask) : Bounds();

    if (!pixels)
        return false;
    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = pixels->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            unsigned amount = mask ? mask->Row(y)[x] : 255;
            if (amount)
                row[x] = Mix(row[x], change(row[x]), amount);
        }
    }
    Edited(box);
    return CommitEdit();
}

bool Document::Fill(Pixel color, const Mask *area)
{
    Image *pixels = BeginEdit();
    const Mask *mask = Selection();
    Box box = area ? MaskBounds(area) : Bounds();

    if (!pixels)
        return false;
    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = pixels->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            unsigned amount = area ? area->Row(y)[x] : 255;
            if (mask)
                amount = Mul255(amount, mask->Row(y)[x]);
            if (amount)
                row[x] = Over(ScalePixel(color, amount), row[x]);
        }
    }
    Edited(box);
    return CommitEdit();
}

bool Document::Erase()
{
    return EachPixel([](Pixel) { return (Pixel)0; });
}

bool Document::InvertColors()
{
    return EachPixel([](Pixel p) {
        unsigned a = AlphaOf(p);
        return MakePixel(a, a - RedOf(p), a - GreenOf(p), a - BlueOf(p));
    });
}

bool Document::Desaturate()
{
    return EachPixel([](Pixel p) {
        unsigned gray = (RedOf(p) * 54 + GreenOf(p) * 183 + BlueOf(p) * 19 + 128) >> 8;
        return MakePixel(AlphaOf(p), gray, gray, gray);
    });
}

bool Document::FlipLayer(bool horizontal)
{
    State *state;
    Image *image = Flipped(ActiveLayer().Pixels, horizontal);

    if (!image)
        return false;
    if (!(state = CopyState(m_State)))
    {
        image->Release();
        return false;
    }
    state->Layers[state->Active].Pixels->Release();
    state->Layers[state->Active].Pixels = image;
    return Replace(state);
}

template <class F, class M> static State *Reshape(State *state, int width, int height, F image, M mask)
{
    if (!state)
        return NULL;
    for (int i = 0; i < state->Count; i++)
    {
        Image *next = image(state->Layers[i].Pixels);
        if (!next)
        {
            for (int k = 0; k < state->Count; k++)
                state->Layers[k].Pixels->Release();
            Drop(state->Selection);
            free(state);
            return NULL;
        }
        state->Layers[i].Pixels->Release();
        state->Layers[i].Pixels = next;
    }
    if (state->Selection)
    {
        Mask *next = mask(state->Selection);
        Drop(state->Selection);
        state->Selection = next;
        if (next && MaskBounds(next).Empty())
            Drop(state->Selection);
    }
    state->Width = width;
    state->Height = height;
    return state;
}

bool Document::Resize(int width, int height)
{
    if (width == Width() && height == Height())
        return false;
    return Replace(Reshape(CopyState(m_State), width, height,
                           [=](const Image *i) { return Resized(i, width, height); },
                           [](const Mask *) { return (Mask *)NULL; }));
}

bool Document::ResizeCanvas(const Box &area)
{
    if (area.Empty() || (area.Left == 0 && area.Top == 0 && area.Right == Width() && area.Bottom == Height()))
        return false;
    return Replace(Reshape(CopyState(m_State), area.Width(), area.Height(),
                           [=](const Image *i) { return Cropped(i, area); },
                           [=](const Mask *m) { return CroppedMask(m, area); }));
}

bool Document::Turn(int quarters)
{
    bool side = quarters & 1;

    return Replace(Reshape(CopyState(m_State), side ? Height() : Width(), side ? Width() : Height(),
                           [=](const Image *i) { return Turned(i, quarters); },
                           [=](const Mask *m) { return TurnedMask(m, quarters); }));
}

bool Document::Flip(bool horizontal)
{
    return Replace(Reshape(CopyState(m_State), Width(), Height(),
                           [=](const Image *i) { return Flipped(i, horizontal); },
                           [=](const Mask *m) { return FlippedMask(m, horizontal); }));
}

Image *Document::CopySelection(bool merged) const
{
    const Mask *mask = Selection();
    const Image *from = merged ? m_Flat : ActiveLayer().Pixels;
    Box box = mask ? MaskBounds(mask) : Bounds();
    Image *out = Cropped(from, box);

    for (int y = 0; out && mask && y < out->Height; y++)
    {
        for (int x = 0; x < out->Width; x++)
            out->Row(y)[x] = ScalePixel(out->Row(y)[x], mask->Row(y + box.Top)[x + box.Left]);
    }
    return out;
}

void Document::PasteBits(Image *pixels, const Box &area, const Pixel *bits)
{
    for (int y = area.Top; y < area.Bottom; y++)
        memcpy(pixels->Row(y) + area.Left, bits + (size_t)(y - area.Top) * area.Width(),
               (size_t)area.Width() * sizeof(Pixel));
}

bool Document::Undo()
{
    if (!CanUndo() || m_Before)
        return false;
    Step &step = m_Steps[m_Position - 1];
    if (step.Old)
    {
        State *state = CopyState(step.Old);
        if (step.Pixels)
            PasteBits(step.Pixels, step.Area, step.OldBits);
        if (!state || !Apply(state))
        {
            FreeState(state);
            return false;
        }
    }
    else
    {
        PasteBits(step.Pixels, step.Area, step.OldBits);
        Compose(step.Area);
    }
    m_Position--;
    return true;
}

bool Document::Redo()
{
    if (!CanRedo() || m_Before)
        return false;
    Step &step = m_Steps[m_Position];
    if (step.New)
    {
        State *state = CopyState(step.New);
        if (step.Pixels)
            PasteBits(step.Pixels, step.Area, step.NewBits);
        if (!state || !Apply(state))
        {
            FreeState(state);
            return false;
        }
    }
    else
    {
        PasteBits(step.Pixels, step.Area, step.NewBits);
        Compose(step.Area);
    }
    m_Position++;
    return true;
}

}
