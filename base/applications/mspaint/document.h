/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Layered document with history
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "effects.h"

namespace Paint
{

const int MaxLayers = 128;
const int MaxDepth = 10;
const int MaxTyped = 1024;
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
    LinearBurn,
    VividLight,
    LinearLight,
    PinLight,
    HardMix,
    DarkerColor,
    LighterColor,
    Exclusion,
    Subtract,
    Divide,
    Hue,
    Saturation,
    Color,
    Luminosity,
    Through,
    Count
};

struct Wording
{
    wchar_t Font[32];
    float Size;
    int Weight;
    bool Italic, Underline;
    Pixel Color;
    int Opacity;
    float X, Y;
    int Count;
    wchar_t Text[MaxTyped];
    int Refs;

    static Wording *Create();
    Wording *AddRef()
    {
        Refs++;
        return this;
    }
    void Release()
    {
        if (!--Refs)
            Free(this);
    }
    Wording *Moved(int dx, int dy) const;
    bool Same(const Wording *other) const;
};

const int StyleCount = 5;
const int StylesBelow = 2;
const int RimSlot = 4;

struct Style
{
    bool On;
    uint8_t Opacity;
    int16_t Angle, Distance, Size;
    Pixel Color;

    bool Same(const Style &other) const
    {
        return On == other.On && (!On || (Opacity == other.Opacity && Angle == other.Angle &&
                                          Distance == other.Distance && Size == other.Size && Color == other.Color));
    }
};

int StyleSlot(Effect kind);
Effect StyleKind(int slot);
bool ValidStyle(int slot, const Style &style);
Style ToStyle(const Tuning &tuning);
void ToTuning(int slot, const Style &style, Tuning *tuning);

struct Layer
{
    Image *Pixels;
    Mask *Cover;
    Wording *Words;
    wchar_t Name[MaxName];
    bool Visible;
    bool Clipped;
    bool Locked;
    bool CoverOff;
    bool Group;
    bool Closed;
    uint8_t Depth;
    uint8_t Opacity, Fill;
    Blend Mode;
    Tuning Adjust;
    Style Styles[StyleCount];
};

bool HasStyles(const Layer &layer);

inline unsigned Strength(const Layer &layer) { return Mul255(layer.Opacity, layer.Fill); }

struct LayerLook
{
    Blend Mode;
    uint8_t Opacity, Fill;
    Style Styles[StyleCount];

    bool Same(const LayerLook &other) const;
};

LayerLook LookOf(const Layer &layer);

inline bool IsPlain(const Layer &layer) { return layer.Adjust.Kind == Effect::None && !layer.Group; }

struct State
{
    int Width, Height;
    int Count, Active;
    Layer Layers[MaxLayers];
    Mask *Selection;
    bool Quick;
};

enum class Combine
{
    Replace,
    Add,
    Subtract,
    Intersect
};

Pixel BlendPixel(Pixel top, Pixel bottom, Blend mode, unsigned opacity);
Pixel ClipPixel(Pixel top, Pixel bottom, Blend mode, unsigned opacity);
void BlendRow(Pixel *bottom, const Pixel *top, int count, Blend mode, unsigned opacity);

Mask *ResizedMask(const Mask *mask, int width, int height, Sampling how);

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
    const Mask *Selection() const { return m_State->Quick ? NULL : m_State->Selection; }
    const Mask *QuickMask() const { return m_State->Quick ? m_State->Selection : NULL; }
    const Image *Flat() const { return m_Flat; }
    bool Modified() const { return m_Position != m_SavedAt; }
    void MarkSaved() { m_SavedAt = m_Position; }
    void MarkChanged() { m_SavedAt = -1; }
    unsigned Stamp() const { return m_Stamp; }
    void MarkUnsaved() { m_SavedAt = -1; }
    void Compose(const Box &area);

    void Activate(int index);
    bool AddLayer(const wchar_t *name, Image *pixels);
    bool AddAdjustment(const wchar_t *name, const Tuning &tuning);
    bool SetAdjustment(int index, const Tuning &tuning);
    void TryAdjustment(const Tuning &tuning);
    bool SetStyle(int slot, const Style &style);
    bool ClearStyles();
    bool Bare() const { return m_Bare; }
    bool StylesToLayers(const wchar_t *const *names);
    Document *WithoutStyles() const;
    bool DuplicateLayer(const wchar_t *name);
    bool LayerFromSelection(const wchar_t *name, bool cut);
    bool DeleteLayer();
    bool MoveLayer(int from, int to);
    bool PlaceLayer(int from, int at, int depth);
    bool CanShiftLayer(bool up) const;
    bool ShiftLayer(bool up);
    int FirstOf(int index) const;
    int ParentOf(int index) const;
    bool Shown(int index) const;
    Box GroupBox() const;
    bool MoveGroup(int dx, int dy);
    bool CanGroup() const;
    bool GroupLayer(const wchar_t *name);
    bool Ungroup();
    void CloseGroup(int index, bool closed);
    bool CanDelete() const { return ActiveIndex() - FirstOf(ActiveIndex()) + 1 < LayerCount(); }
    bool CanMergeDown() const;
    bool MergeDown();
    bool Flatten(const wchar_t *name);
    bool RenameLayer(int index, const wchar_t *name);
    bool ShowLayer(int index, bool visible);
    bool ShowOnly(int index);
    bool SetLayerBlend(int index, Blend mode);
    bool SetLayerOpacity(int index, uint8_t opacity);
    bool SetLayerFill(int index, uint8_t fill);
    bool SetLook(const LayerLook &look);
    void TryLook(const LayerLook &look);
    bool ClipLayer(int index, bool clipped);
    bool LockLayer(int index, bool locked);

    bool AddCover(bool hide);
    bool CoverWith(Mask *cover);
    bool RemoveCover(bool apply);
    bool UseCover(bool use);
    bool InvertCover();
    void TargetCover(bool cover) { m_CoverTarget = cover && ActiveLayer().Cover && !m_Before; }
    bool OnCover() const { return !m_State->Quick && ActiveLayer().Cover && (m_CoverTarget || !IsPlain(ActiveLayer())); }

    bool Select(Mask *mask, Combine how);
    bool SelectAll();
    bool Deselect();
    bool Reselect();
    bool CanReselect() const { return m_LastSelection && !Selection(); }
    bool InvertSelection();
    bool UseQuickMask(bool use);

    bool CanEdit() const { return m_State->Quick || IsPlain(ActiveLayer()) || ActiveLayer().Cover; }
    Image *BeginEdit();
    const Image *Before() const { return m_Before; }
    Image *Work() { return m_Work; }
    bool Locked() const { return ActiveLayer().Locked && !Target(); }
    bool Editing() const { return m_Before != NULL; }
    void Edited(const Box &area, bool moved = false);
    void ResetEdit();
    bool CommitEdit();
    bool CommitMove(Mask *selection, Wording *words = NULL);
    bool CommitText(Wording *words, const wchar_t *name);
    void JoinSteps();
    void CancelEdit();

    bool Apply(const Tuning &tuning);
    bool Fill(Pixel color, const Mask *area);
    bool Erase();
    bool InvertColors();
    bool Desaturate();
    bool StretchLevels(bool perChannel);
    bool FlipLayer(bool horizontal);

    bool Resize(int width, int height, Sampling how);
    bool ResizeCanvas(const Box &area);
    bool Trim();
    bool Turn(int quarters);
    bool Rotate(float degrees);
    bool Flip(bool horizontal);

    Image *CopySelection(bool merged) const;
    bool FillPattern(const Image *pattern);

    bool CanUndo() const { return m_Position > 0; }
    bool CanRedo() const { return m_Position < m_Steps.Count(); }
    bool Undo();
    bool Redo();
    void DropRedo();
    size_t HistoryBytes() const { return m_HistorySize; }

    static void *operator new(size_t size) noexcept { return Allocate(1, size); }
    static void operator delete(void *memory) { Free(memory); }

    void Name(int id) { m_Label = id; }
    int Steps() const { return m_Steps.Count(); }
    int Position() const { return m_Position; }
    int StepName(int index) const { return m_Steps[index].Name; }
    bool GoTo(int position);

private:
    struct Step
    {
        int Name;
        State *Old, *New;
        Image *Pixels;
        Mask *Cover;
        Box Area;
        Pixel *OldBits, *NewBits;
        size_t Size;
    };

    Document();
    bool Start(State *state);
    static State *CopyState(const State *from);
    static void FreeState(State *state);
    struct Look
    {
        Image *Pixels;
        Mask *Cover;
        Style Styles[StyleCount];
        Image *Images[StyleCount];
    };

    static void FreeLook(Look *look);
    void Dress();
    bool Undress(const void *changed);
    void Underlay(int index, int y, int left, int width, Pixel *out, Pixel *room, bool clip) const;
    const Pixel *Overlay(int index, int y, int left, int width, Pixel *room, bool open) const;
    void Close(int index, int y, int left, int width, Pixel *row) const;
    void Edge(int index, int y, int left, int width, Pixel *out, bool clip) const;
    static bool Unfold(State *state, int index, const wchar_t *const *names);
    bool MakeFlat(const State *state, Image **flat, Image **rows) const;
    void Show(State *state, Image *flat, Image *rows);
    bool Replace(State *state);
    void Push(const Step &step);
    static size_t Dropped(const State *from, const State *to);
    static void FreeStep(Step &step);
    bool Travel(bool back);
    bool Commit(bool move, Mask *selection, Wording *words, const wchar_t *name);
    static void PasteBits(const Step &step, const Pixel *bits);
    Mask *Target() const { return m_State->Quick ? m_State->Selection : OnCover() ? ActiveLayer().Cover : NULL; }
    void PutCover(const Box &area);
    void ComposeRow(int y, int left, int width, Pixel *out, int from, int end, int level);
    bool MergeGroup();
    void ComposeGroup(int y, int left, int width, Pixel *out, int from, int header);
    bool ApplyAdjust(const Tuning &tuning);
    bool ApplyFilter(const Tuning &tuning);
    bool ApplyOutline(const Tuning &tuning);
    template <class F> bool EachPixel(F change);

    State *m_State;
    Image *m_Flat;
    Image *m_Rows;
    Tuner *m_Tuners;
    Look *m_Looks, *m_OldLooks;
    Image *m_Before;
    Image *m_Work;
    bool m_CoverTarget;
    bool m_Bare;
    Mask *m_LastSelection;
    Box m_Dirty;
    List<Step> m_Steps;
    int m_Position;
    int m_SavedAt;
    size_t m_HistorySize;
    unsigned m_Stamp;
    int m_Label;
};

}
