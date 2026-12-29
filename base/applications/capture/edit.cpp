/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     What was cut, moved and added to a film
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "edit.h"

#include <assert.h>
#include <math.h>
#include <string.h>
#include <windows.h>

namespace Capture
{

int Clip::Length() const
{
    int length = (int)((End - Start) / Speed + 0.5f);
    return length > 0 ? length : 1;
}

Edit::Edit() : m_Frames(0), m_Version(0), m_Rate(30)
{
    Open(1, 30);
}

void Edit::Open(int frames, float rate)
{
    Clip clip = { 0, frames > 0 ? frames : 1, 1, 1, 1, false, false, true, true, true, Join::Cut };

    m_Frames = clip.End;
    m_Rate = rate > 0 ? rate : 30;
    Now.Clips.assign(1, clip);
    Now.Items.clear();
    Now.Crop[0] = Now.Crop[1] = 0;
    Now.Crop[2] = Now.Crop[3] = 1;
    Now.Quiet[0] = Now.Quiet[1] = Now.Fade[0] = Now.Fade[1] = false;
    Now.Saved.Size = 100;
    Now.Saved.Rate = 0;
    Forget();
    Changed();
}

void Edit::Changed()
{
    static volatile LONG last;

    m_Version = InterlockedIncrement(&last);
}

int Edit::Length(bool gaps) const
{
    int length = 0;

    for (const Clip &clip : Now.Clips)
        length += clip.Gap && !gaps ? 0 : clip.Length();
    return length;
}

int Edit::StartOf(int clip) const
{
    int start = 0;

    assert(clip >= 0 && clip <= (int)Now.Clips.size());
    for (int i = 0; i < clip; i++)
        start += Now.Clips[i].Length();
    return start;
}

Place Edit::At(int frame) const
{
    Place place = { 0, 0, 0 };

    if (frame < 0)
        frame = 0;
    for (int i = 0; i < (int)Now.Clips.size(); i++)
    {
        const Clip &clip = Now.Clips[i];
        int length = clip.Length();
        if (frame < length || i == (int)Now.Clips.size() - 1)
        {
            place.Clip = i;
            place.Offset = frame < length ? frame : length - 1;
            place.Source = clip.Start + (int)(place.Offset * clip.Speed);
            if (place.Source >= clip.End)
                place.Source = clip.End - 1;
            break;
        }
        frame -= length;
    }
    return place;
}

int Edit::FrameIn(int clip, int source) const
{
    int start = StartOf(clip), offset, last;

    assert(clip < (int)Now.Clips.size() && source >= Now.Clips[clip].Start && source < Now.Clips[clip].End);
    offset = (int)ceilf((source - Now.Clips[clip].Start) / Now.Clips[clip].Speed);
    last = Now.Clips[clip].Length() - 1;
    return start + (offset < last ? offset : last);
}

int Edit::FrameOf(int source) const
{
    for (int i = 0; i < (int)Now.Clips.size(); i++)
    {
        if (source >= Now.Clips[i].Start && source < Now.Clips[i].End)
            return FrameIn(i, source);
    }
    return -1;
}

float Edit::FadeAt(double frame) const
{
    double length = Length(), over = length / 2 < m_Rate ? length / 2 : m_Rate, part = 1;

    if (Now.Fade[0] && frame < over)
        part = frame / over;
    if (Now.Fade[1] && length - 1 - frame < over)
        part = (length - 1 - frame) / over;
    return part > 0 ? (float)part : 0;
}

bool Edit::VoiceAt(const Item &item, int *from, int *to, int *skipped) const
{
    int source = item.End;

    assert(item.What == Kind::Voice && item.End > item.Start);
    *from = FrameOf(item.Start);
    if (*from >= 0)
        source = item.Start;
    else
    {
        for (const Clip &clip : Now.Clips)
        {
            if (clip.Start > item.Start && clip.Start < source)
                source = clip.Start;
        }
        *from = FrameOf(source);
    }
    *skipped = source - item.Start;
    *to = *from + item.End - source;
    return *from >= 0 && source < item.End;
}

double Edit::SourceTime(double seconds, int *clip) const
{
    double frame = seconds * m_Rate;

    for (int i = 0; i < (int)Now.Clips.size(); i++)
    {
        const Clip &one = Now.Clips[i];
        if (frame < one.Length())
        {
            *clip = i;
            return (one.Start + frame * one.Speed) / m_Rate;
        }
        frame -= one.Length();
    }
    *clip = -1;
    return 0;
}

static bool Same(const Cut &a, const Cut &b)
{
    if (a.Clips.size() != b.Clips.size() || a.Items.size() != b.Items.size() || memcmp(a.Crop, b.Crop, sizeof(a.Crop)) ||
        a.Quiet[0] != b.Quiet[0] || a.Quiet[1] != b.Quiet[1] || a.Fade[0] != b.Fade[0] || a.Fade[1] != b.Fade[1] ||
        a.Saved.Size != b.Saved.Size ||
        a.Saved.Rate != b.Saved.Rate)
        return false;
    for (size_t i = 0; i < a.Clips.size(); i++)
    {
        const Clip &x = a.Clips[i], &y = b.Clips[i];
        if (x.Start != y.Start || x.End != y.End || x.Speed != y.Speed || x.Volume != y.Volume ||
            x.PointerSize != y.PointerSize || x.Gap != y.Gap || x.Muted != y.Muted || x.Pointer != y.Pointer ||
            x.Marks != y.Marks || x.Keys != y.Keys || x.Next != y.Next)
            return false;
    }
    return a.Items.empty() || !memcmp(&a.Items[0], &b.Items[0], a.Items.size() * sizeof(Item));
}

bool Edit::Touched() const
{
    return !m_Undo.empty() && !Same(m_Undo.front(), Now);
}

bool Edit::CanUndo() const
{
    for (const Cut &cut : m_Undo)
    {
        if (!Same(cut, Now))
            return true;
    }
    return false;
}

void Edit::Mark()
{
    if (!m_Undo.empty() && Same(m_Undo.back(), Now))
        return;
    if (m_Undo.size() == 200)
        m_Undo.erase(m_Undo.begin() + 1);
    m_Undo.push_back(Now);
    m_Redo.clear();
}

void Edit::Forget()
{
    m_Undo.clear();
    m_Redo.clear();
}

bool Edit::Undo()
{
    while (!m_Undo.empty() && Same(m_Undo.back(), Now))
        m_Undo.pop_back();
    if (m_Undo.empty())
        return false;
    m_Redo.push_back(Now);
    Now = m_Undo.back();
    m_Undo.pop_back();
    Changed();
    return true;
}

bool Edit::Redo()
{
    if (m_Redo.empty())
        return false;
    m_Undo.push_back(Now);
    Now = m_Redo.back();
    m_Redo.pop_back();
    Changed();
    return true;
}

int Edit::Split(int frame)
{
    Place place = At(frame);
    Clip after = Now.Clips[place.Clip];

    if (frame <= 0)
        return 0;
    if (frame >= Length())
        return (int)Now.Clips.size();
    if (place.Offset == 0 || place.Source <= after.Start)
        return place.Clip;
    after.Start = place.Source;
    Now.Clips[place.Clip].End = place.Source;
    Now.Clips[place.Clip].Next = Join::Cut;
    Now.Clips.insert(Now.Clips.begin() + place.Clip + 1, after);
    Changed();
    return place.Clip + 1;
}

int Edit::Freeze(int frame, float seconds)
{
    int at = Split(frame);

    assert(frame >= 0 && frame < Length() && at < (int)Now.Clips.size() && seconds > 0);
    Clip still = Now.Clips[at];
    if (still.Gap)
        return -1;
    still.End = still.Start + 1;
    still.Speed = 1 / (seconds * m_Rate);
    still.Muted = true;
    still.Next = Join::Cut;
    Now.Clips.insert(Now.Clips.begin() + at, still);
    Changed();
    return at;
}

void Edit::Range(int from, int to, int *first, int *last)
{
    *first = Split(from);
    *last = Split(to);
    assert(*first <= *last && *last <= (int)Now.Clips.size());
}

void Edit::Remove(int clip)
{
    assert(clip >= 0 && clip < (int)Now.Clips.size());
    Now.Clips[clip].Gap = true;
    Changed();
}

void Edit::Restore(int clip)
{
    assert(clip >= 0 && clip < (int)Now.Clips.size());
    Now.Clips[clip].Gap = false;
    Changed();
}

void Edit::DropGap(int clip)
{
    if (clip < 0 || clip >= (int)Now.Clips.size() || !Now.Clips[clip].Gap || Now.Clips.size() < 2)
        return;
    Now.Clips.erase(Now.Clips.begin() + clip);
    Changed();
}

void Edit::CloseGaps()
{
    for (int i = (int)Now.Clips.size() - 1; i >= 0; i--)
        DropGap(i);
}

int Edit::Quiet(const std::vector<uint8_t> &peaks, int perSecond, int threshold, float least)
{
    std::vector<int> runs;
    int need = (int)(least * perSecond), keep = perSecond / 5, found = 0;
    bool heard = false;

    for (int i = 0, from = 0; i <= (int)peaks.size(); i++)
    {
        if (i < (int)peaks.size() && peaks[i] < threshold)
            continue;
        heard = heard || i < (int)peaks.size();
        if (i - from >= need)
        {
            runs.push_back((int)((from + keep) * m_Rate / perSecond));
            runs.push_back((int)((i - keep) * m_Rate / perSecond));
        }
        from = i + 1;
    }
    if (!heard)
        return 0;
    for (size_t i = 0; i + 1 < runs.size(); i += 2)
    {
        for (int c = 0; c < (int)Now.Clips.size(); c++)
        {
            Clip clip = Now.Clips[c], part = clip;
            int from = runs[i] > clip.Start ? runs[i] : clip.Start, to = runs[i + 1] < clip.End ? runs[i + 1] : clip.End;
            if (clip.Gap || to - from < 2 || (from == clip.Start && to == clip.End && Now.Clips.size() == 1))
                continue;
            Now.Clips.erase(Now.Clips.begin() + c);
            if (to < clip.End)
            {
                part.Start = to;
                part.End = clip.End;
                Now.Clips.insert(Now.Clips.begin() + c, part);
            }
            if (from > clip.Start)
            {
                part = clip;
                part.End = from;
                part.Next = Join::Cut;
                Now.Clips.insert(Now.Clips.begin() + c, part);
            }
            else
                c--;
            found++;
        }
    }
    if (found)
        Changed();
    return found;
}

Item MakeItem(Kind what, int start, int end)
{
    Item item;

    memset(&item, 0, sizeof(item));
    item.What = what;
    item.Start = start;
    item.End = end > start ? end : start + 1;
    item.X0 = item.Y0 = 0.35f;
    item.X1 = item.Y1 = 0.65f;
    if (what == Kind::Voice)
        item.X0 = 0;
    item.Amount = what == Kind::Voice ? 1 : what == Kind::Zoom ? 1.5f : what == Kind::Text ? 0.06f : what == Kind::Arrow ? 0.012f : 0.5f;
    item.Color = what == Kind::Arrow ? 0xFFE5342Bu : 0xFFFFFFFFu;
    item.Sound = -1;
    return item;
}

float ZoomAt(const Cut &cut, int source, float *x, float *y)
{
    const float ease = 15;
    float zoom = 1;

    *x = *y = 0.5f;
    for (const Item &item : cut.Items)
    {
        float in, out, part;
        if (item.What != Kind::Zoom || source < item.Start || source >= item.End)
            continue;
        in = (source - item.Start + 1) / ease;
        out = (item.End - source) / ease;
        part = in < out ? in : out;
        part = part > 1 ? 1 : part;
        part = part * part * (3 - 2 * part);
        zoom = 1 + (item.Amount - 1) * part;
        *x = (item.X0 + item.X1) / 2;
        *y = (item.Y0 + item.Y1) / 2;
    }
    return zoom;
}

}
