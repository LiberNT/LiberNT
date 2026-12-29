/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for cutting and rearranging films in Capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void CheckClips(const Edit &edit, const int *want, int count, const char *what)
{
    ok((int)edit.Now.Clips.size() == count, "%s: %d clips\n", what, (int)edit.Now.Clips.size());
    for (int i = 0; i < count && i < (int)edit.Now.Clips.size(); i++)
    {
        const Clip &clip = edit.Now.Clips[i];
        ok(clip.Start == want[2 * i] && clip.End == want[2 * i + 1], "%s: clip %d is %d to %d\n", what, i, clip.Start, clip.End);
    }
}

static void TestSplit()
{
    static const int two[] = { 0, 100, 100, 300 }, three[] = { 0, 100, 100, 200, 200, 300 }, closed[] = { 0, 100, 200, 300 };
    static const int one[] = { 0, 300 };
    Edit edit;
    int first, last, version;

    edit.Open(300, 30);
    ok(edit.Length() == 300 && !edit.CanUndo() && !edit.Touched(), "A new film is %d long\n", edit.Length());
    ok(edit.Split(0) == 0 && edit.Split(300) == 1 && edit.Now.Clips.size() == 1, "The ends split the film\n");
    edit.Mark();
    version = edit.Version();
    ok(edit.Split(100) == 1, "The clip after the cut is not 1\n");
    ok(edit.Version() != version, "The version did not change\n");
    CheckClips(edit, two, 2, "One cut");
    ok(edit.Split(100) == 1 && edit.Now.Clips.size() == 2, "The same cut was made twice\n");
    edit.Mark();
    edit.Range(100, 200, &first, &last);
    ok(first == 1 && last == 2, "The range is %d to %d\n", first, last);
    CheckClips(edit, three, 3, "A range");
    edit.Mark();
    edit.Remove(1);
    ok(edit.Length() == 300 && edit.Length(false) == 200, "With a gap: %d and %d\n", edit.Length(), edit.Length(false));
    edit.Restore(1);
    ok(edit.Length(false) == 300, "The part did not come back\n");
    edit.Remove(1);
    edit.CloseGaps();
    CheckClips(edit, closed, 2, "Closed");
    ok(edit.Length() == 200 && edit.At(99).Source == 99 && edit.At(100).Source == 200, "The closed gap shows\n");
    ok(edit.FrameOf(150) == -1 && edit.FrameOf(250) == 150, "Frame 250 is at %d\n", edit.FrameOf(250));
    ok(edit.Touched(), "The film counts as untouched\n");
    ok(edit.Undo(), "No undo\n");
    CheckClips(edit, three, 3, "Undone once");
    ok(edit.Undo() && edit.Undo() && !edit.Undo(), "The undo steps are wrong\n");
    CheckClips(edit, one, 1, "Undone");
    ok(!edit.Touched(), "The film still counts as touched\n");
    ok(edit.Redo() && edit.Redo() && edit.Redo() && !edit.Redo(), "The redo steps are wrong\n");
    CheckClips(edit, closed, 2, "Redone");
    edit.Mark();
    ok(edit.Undo(), "No undo after an edit that changed nothing\n");
    CheckClips(edit, three, 3, "Undone past the empty step");
    edit.Remove(0);
    edit.Remove(1);
    edit.CloseGaps();
    ok(edit.Now.Clips.size() == 1, "The last clip can be dropped\n");
}

static void TestSpeed()
{
    static const float speeds[] = { 0.25f, 0.5f, 1, 1.5f, 2, 4 };

    for (size_t i = 0; i < ARRAYSIZE(speeds); i++)
    {
        Edit edit;
        int before = -1, wrong = 0, clip;

        edit.Open(300, 30);
        edit.Split(90);
        edit.Now.Clips[1].Speed = speeds[i];
        ok(edit.Length() == 90 + (int)(210 / speeds[i] + 0.5f), "Speed %f is %d long\n", speeds[i], edit.Length());
        for (int frame = 0; frame < edit.Length(); frame++)
        {
            Place place = edit.At(frame);
            if (place.Source < before || place.Source >= 300 || place.Clip != (frame >= 90) ||
                edit.StartOf(place.Clip) + place.Offset != frame)
                wrong++;
            before = place.Source;
        }
        ok(!wrong, "Speed %f shows %d wrong frames\n", speeds[i], wrong);
        ok(fabs(edit.SourceTime(3 + 1 / speeds[i], &clip) - 4) < 0.05 && clip == 1, "Speed %f has the wrong sound\n", speeds[i]);
        edit.SourceTime(1000, &clip);
        ok(clip == -1, "There is sound after the end\n");
    }
}

static void TestQuiet()
{
    std::vector<uint8_t> peaks(1000, 100);
    Edit edit;
    int parts;

    for (int i = 300; i < 600; i++)
        peaks[i] = 0;
    for (int i = 700; i < 720; i++)
        peaks[i] = 0;
    edit.Open(300, 30);
    parts = edit.Quiet(peaks, 100, 4, 1);
    ok(parts == 1 && edit.Now.Clips.size() == 2, "%d quiet parts were found\n", parts);
    ok(edit.Length() > 200 && edit.Length() < 230, "%d frames are left\n", edit.Length());
    ok(edit.FrameOf(150) == -1 && edit.FrameOf(80) == 80 && edit.FrameOf(212) != -1, "The wrong part was removed\n");
    ok(!edit.Quiet(peaks, 100, 4, 1), "The quiet part was found twice\n");
    edit.Open(300, 30);
    peaks.assign(1000, 0);
    ok(!edit.Quiet(peaks, 100, 4, 1) && edit.Length() == 300, "Only %d frames of a silent film are left\n", edit.Length());
}

static void TestZoom()
{
    float x, y;
    Edit edit;

    edit.Open(300, 30);
    edit.Now.Items.push_back(MakeItem(Kind::Zoom, 100, 200));
    edit.Now.Items[0].Amount = 3;
    edit.Now.Items[0].X0 = 0;
    ok(ZoomAt(edit.Now, 99, &x, &y) == 1 && ZoomAt(edit.Now, 200, &x, &y) == 1, "The zoom shows outside its part\n");
    ok(ZoomAt(edit.Now, 150, &x, &y) == 3 && fabs(x - 0.325f) < 0.001f && fabs(y - 0.5f) < 0.001f, "It aims at %f, %f\n", x, y);
    for (int frame = 100; frame < 114; frame++)
        ok(ZoomAt(edit.Now, frame, &x, &y) < ZoomAt(edit.Now, frame + 1, &x, &y), "The zoom does not grow at %d\n", frame);
}

static int VoiceAt(const Edit &edit, double seconds)
{
    VoiceList voices(1);
    short out[2 * 2];
    Film film;

    for (int i = 0; i < SoundRate; i++)
        voices[0].insert(voices[0].end(), 2, (short)(i / (SoundRate / 100) + 1));
    MixSound(film, edit, voices, (LONGLONG)(seconds * SoundRate + 0.5) + 10, out, 2);
    return out[0];
}

static void TestVoice()
{
    static const struct { float Speed, Volume; bool Muted, Gap; } clips[] =
    {
        { 1, 1, false, false }, { 1, 1, true, false }, { 1, 0, false, false }, { 1, 1, false, true }, { 2, 1, false, false },
        { 0.5f, 1, false, false }
    };

    for (size_t i = 0; i < ARRAYSIZE(clips); i++)
    {
        Edit edit;
        double start;

        edit.Open(300, 30);
        edit.Split(60);
        edit.Now.Clips[1].Speed = clips[i].Speed;
        edit.Now.Clips[1].Volume = clips[i].Volume;
        edit.Now.Clips[1].Muted = clips[i].Muted;
        edit.Now.Clips[1].Gap = clips[i].Gap;
        edit.Now.Items.push_back(MakeItem(Kind::Voice, 90, 120));
        edit.Now.Items[0].Sound = 0;
        start = edit.FrameOf(90) / 30.0;
        ok(VoiceAt(edit, start - 0.1) == 0, "Clip %d: the voice starts too early\n", (int)i);
        ok(VoiceAt(edit, start) == 1, "Clip %d: the voice starts with %d\n", (int)i, VoiceAt(edit, start));
        ok(VoiceAt(edit, start + 0.5) == 51, "Clip %d: after half a second it is at %d\n", (int)i, VoiceAt(edit, start + 0.5));
        ok(VoiceAt(edit, start + 1.1) == 0, "Clip %d: the voice does not end\n", (int)i);
        edit.Now.Items[0].Amount = 2;
        edit.Now.Items[0].X0 = 0.25f;
        ok(VoiceAt(edit, start) == 52, "Clip %d: twice as loud, a quarter in, it is %d\n", (int)i, VoiceAt(edit, start));
        edit.Now.Quiet[1] = true;
        ok(VoiceAt(edit, start) == 0, "Clip %d: the muted voice can be heard\n", (int)i);
    }

    Edit edit;
    int first, last;
    edit.Open(300, 30);
    edit.Range(75, 105, &first, &last);
    edit.Remove(first);
    edit.CloseGaps();
    edit.Now.Items.push_back(MakeItem(Kind::Voice, 90, 120));
    edit.Now.Items[0].Sound = 0;
    ok(VoiceAt(edit, 2.4) == 0 && VoiceAt(edit, 2.5) == 51 && VoiceAt(edit, 3.1) == 0, "With its start cut the voice is %d\n",
       VoiceAt(edit, 2.5));
    edit.Now.Items[0].End = 100;
    ok(VoiceAt(edit, 2.5) == 0, "The voice of a closed gap can be heard\n");
}

static void TestFreeze()
{
    static const int want[] = { 0, 90, 90, 91, 90, 300 };
    Edit edit;
    int wrong = 0;

    edit.Open(300, 30);
    ok(edit.Freeze(90, 2) == 1, "The still part is not 1\n");
    CheckClips(edit, want, 3, "Frozen");
    ok(edit.Now.Clips[1].Still() && !edit.Now.Clips[0].Still() && edit.Now.Clips[1].Muted, "The wrong part is still\n");
    ok(edit.Now.Clips[1].Length() == 60 && edit.Length() == 360, "It lasts %d of %d\n", edit.Now.Clips[1].Length(), edit.Length());
    for (int frame = 90; frame < 150; frame++)
        wrong += edit.At(frame).Source != 90 || edit.At(frame).Clip != 1;
    ok(!wrong && edit.At(150).Source == 90 && edit.At(151).Source == 91, "%d frames of it move\n", wrong);
    ok(edit.Split(120) == 1 && edit.Now.Clips.size() == 3, "The still part was split\n");
    edit.Remove(0);
    ok(edit.Freeze(10, 2) == -1, "A gap was frozen\n");
}

static void TestFade()
{
    Edit edit;

    edit.Open(300, 30);
    ok(edit.FadeAt(0) == 1 && edit.FadeAt(299) == 1, "The film fades without being asked\n");
    edit.Now.Fade[0] = true;
    ok(edit.FadeAt(0) == 0 && edit.FadeAt(15) == 0.5f && edit.FadeAt(30) == 1 && edit.FadeAt(299) == 1, "The start fades wrong\n");
    edit.Now.Fade[1] = true;
    ok(edit.FadeAt(150) == 1 && edit.FadeAt(284) == 0.5f && edit.FadeAt(299) == 0, "The end fades wrong, %f\n", edit.FadeAt(284));
    edit.Now.Items.push_back(MakeItem(Kind::Voice, 0, 300));
    edit.Now.Items[0].Sound = 0;
    ok(VoiceAt(edit, 0.5) == 25, "The sound is %d in the middle of the fade\n", VoiceAt(edit, 0.5));
    edit.Open(20, 30);
    edit.Now.Fade[0] = edit.Now.Fade[1] = true;
    ok(edit.FadeAt(0) == 0 && edit.FadeAt(10) > 0.8f && edit.FadeAt(19) == 0, "A short film reaches %f\n", edit.FadeAt(10));
}

START_TEST(Editing)
{
    TestSplit();
    TestSpeed();
    TestQuiet();
    TestZoom();
    TestVoice();
    TestFreeze();
    TestFade();
}
