/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Layered document with history
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "image.h"

namespace Paint
{

const int MaxLayers = 64;
const int MaxName = 64;

enum class Blend : uint8_t
{
    Normal,
    Multiply,
    Screen,
    Overlay,
    SoftLight,
    HardLight,
    Darken,
    Lighten,
    Dodge,
    Burn,
    Difference,
    Add,
    Count
};

struct Layer
{
    Image *Pixels;
    wchar_t Name[MaxName];
    bool Visible;
    uint8_t Opacity;
    Blend Mode;
};

struct State
{
    int Width, Height;
    int Count, Active;
    Layer Layers[MaxLayers];
    Mask *Selection;
};

enum class Combine
{
    Replace,
    Add,
    Subtract
};

Pixel BlendPixel(Pixel top, Pixel bottom, Blend mode, unsigned opacity);
void BlendRow(Pixel *bottom, const Pixel *top, int count, Blend mode, unsigned opacity);

class Document
{
public:
    static Document *Create(int width, int height, const wchar_t *background, bool filled);
    static Document *FromImage(Image *image, const wchar_t *name);
    static Document *FromLayers(int width, int height, Layer *layers, int count, int active);
    ~Document();

    int Width() const { return m_State->Width; }
    int Height() const { return m_State->Height; }
    Box Bounds() const { return MakeBox(0, 0, Width(), Height()); }
    int LayerCount() const { return m_State->Count; }
    int ActiveIndex() const { return m_State->Active; }
    const Layer &LayerAt(int i) const { return m_State->Layers[i]; }
    const Layer &ActiveLayer() const { return m_State->Layers[m_State->Active]; }
    const Mask *Selection() const { return m_State->Selection; }
    const Image *Flat() const { return m_Flat; }
    bool Modified() const { return m_Position != m_SavedAt; }
    void MarkSaved() { m_SavedAt = m_Position; }
    void MarkUnsaved() { m_SavedAt = -1; }
    void Compose(const Box &area);

    void Activate(int index);
    bool AddLayer(const wchar_t *name, Image *pixels);
    bool DuplicateLayer(const wchar_t *name);
    bool DeleteLayer();
    bool MoveLayer(int from, int to);
    bool MergeDown();
    bool Flatten(const wchar_t *name);
    bool RenameLayer(int index, const wchar_t *name);
    bool ShowLayer(int index, bool visible);
    bool SetLayerBlend(int index, Blend mode);
    bool SetLayerOpacity(int index, uint8_t opacity);

    bool Select(Mask *mask, Combine how);
    bool SelectAll();
    bool Deselect();
    bool InvertSelection();

    Image *BeginEdit();
    const Image *Before() const { return m_Before; }
    bool Editing() const { return m_Before != NULL; }
    void Edited(const Box &area);
    void ResetEdit();
    bool CommitEdit(Mask *selection = NULL);
    void CancelEdit();

    bool Fill(Pixel color, const Mask *area);
    bool Erase();
    bool InvertColors();
    bool Desaturate();
    bool FlipLayer(bool horizontal);

    bool Resize(int width, int height);
    bool ResizeCanvas(const Box &area);
    bool Turn(int quarters);
    bool Flip(bool horizontal);

    Image *CopySelection(bool merged) const;

    bool CanUndo() const { return m_Position > 0; }
    bool CanRedo() const { return m_Position < m_Steps.Count(); }
    bool Undo();
    bool Redo();

private:
    struct Step
    {
        State *Old, *New;
        Image *Pixels;
        Box Area;
        Pixel *OldBits, *NewBits;
        size_t Size;
    };

    Document();
    bool Start(State *state);
    static State *CopyState(const State *from);
    static void FreeState(State *state);
    bool Apply(State *state);
    bool Replace(State *state);
    bool Push(const Step &step);
    static void FreeStep(Step &step);
    void DropRedo();
    void PasteBits(Image *pixels, const Box &area, const Pixel *bits);
    template <class F> bool EachPixel(F change);

    State *m_State;
    Image *m_Flat;
    Image *m_Before;
    Box m_Dirty;
    List<Step> m_Steps;
    int m_Position;
    int m_SavedAt;
    size_t m_HistorySize;
};

}
