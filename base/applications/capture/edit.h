/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     What was cut, moved and added to a film
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <vector>

namespace Capture
{

enum class Join
{
    Cut,
    Fade,
    Slide
};

struct Clip
{
    int Start, End;
    float Speed, Volume, PointerSize;
    bool Gap, Muted, Pointer, Marks, Keys;
    Join Next;

    int Length() const;
    bool Still() const { return End == Start + 1 && Speed < 0.2f; }
};

enum class Kind
{
    Zoom,
    Text,
    Arrow,
    Blur,
    Voice
};

enum class Figure
{
    Arrow,
    Line,
    Box,
    Marker
};

struct Item
{
    Kind What;
    Figure Form;
    int Start, End;
    float X0, Y0, X1, Y1, Amount;
    uint32_t Color;
    int Sound;
    wchar_t Text[64];
};

struct SavedAs
{
    int Size, Rate;
};

struct Cut
{
    std::vector<Clip> Clips;
    std::vector<Item> Items;
    float Crop[4];
    bool Quiet[2], Fade[2];
    SavedAs Saved;
};

struct Place
{
    int Clip, Source, Offset;
};

class Edit
{
public:
    static const int JoinFrames = 12;

    Edit();

    void Open(int frames, float rate);
    int Frames() const { return m_Frames; }
    float Rate() const { return m_Rate; }

    int Length(bool gaps = true) const;
    int StartOf(int clip) const;
    Place At(int frame) const;
    int FrameOf(int source) const;
    int FrameIn(int clip, int source) const;
    float FadeAt(double frame) const;
    bool VoiceAt(const Item &item, int *from, int *to, int *skipped) const;
    double SourceTime(double seconds, int *clip) const;

    void Mark();
    void Forget();
    bool Undo();
    bool Redo();
    bool CanUndo() const;
    bool CanRedo() const { return !m_Redo.empty(); }
    bool Touched() const;
    int Version() const { return m_Version; }
    void Changed();

    int Split(int frame);
    void Range(int from, int to, int *first, int *last);
    int Freeze(int frame, float seconds);
    void DropGap(int clip);
    void CloseGaps();
    int Quiet(const std::vector<uint8_t> &peaks, int perSecond, int threshold, float least);
    void Remove(int clip);
    void Restore(int clip);

    Cut Now;

private:
    int m_Frames, m_Version;
    float m_Rate;
    std::vector<Cut> m_Undo, m_Redo;
};

Item MakeItem(Kind what, int start, int end);
float ZoomAt(const Cut &cut, int source, float *x, float *y);

}
