/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for writing and reading the films of Capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const int Width = 320, Height = 180, Rate = 30, Frames = 300;

static void Mark(Bitmap &picture, int frame)
{
    picture.Clear(Rgb(40, 80, 120));
    for (int bit = 0; bit < 9; bit++)
    {
        for (int y = 40; y < 140; y++)
        {
            for (int x = 0; x < 32; x++)
                picture.Row(y)[16 + bit * 32 + x] = frame >> bit & 1 ? Rgb(255, 255, 255) : Rgb(0, 0, 0);
        }
    }
}

static int ReadMark(const Bitmap &picture, int part = 1)
{
    int frame = 0;

    if (picture.Width != Width / part || picture.Height != Height / part)
        return -1;
    for (int bit = 0; bit < 9; bit++)
        frame |= (GreenOf(picture.Row(90 / part)[(32 + bit * 32) / part]) > 127) << bit;
    return frame;
}

static bool MakeFilm(const wchar_t *path, bool sound)
{
    short block[1024 * 2];
    FilmWriter writer;
    Bitmap picture;
    LONGLONG sent = 0;
    HRESULT hr = writer.Open(path, Width, Height, Rate, 2000000, sound);

    ok(hr == S_OK, "Open returned 0x%08lx\n", hr);
    ok(picture.Resize(Width, Height), "No picture\n");
    for (int frame = 0; frame < Frames && SUCCEEDED(hr); frame++)
    {
        Mark(picture, frame);
        hr = writer.Picture(picture, frame);
        for (; SUCCEEDED(hr) && sound && sent < (LONGLONG)(frame + 1) * SoundRate / Rate; sent += 1024)
        {
            for (int i = 0; i < 1024; i++)
                block[2 * i] = block[2 * i + 1] = (short)((sent + i) / 24 % 2 ? 8000 : -8000);
            hr = writer.Sound(block, 1024);
        }
    }
    hr = writer.Close(hr, Frames);
    ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
    return SUCCEEDED(hr);
}

static void TestSeeking(const wchar_t *path)
{
    static const int order[] = { 0, 1, 2, 60, 59, 61, 158, 30, 299, 298, 299, 0, 120, 121, 119, 240, 10, 200, 40, 299, 150 };
    Film film;
    Decoder decoder;
    Bitmap picture;
    int got;

    ok(film.Open(path), "The film did not open\n");
    ok(film.Width == Width && film.Height == Height && film.Frames == Frames, "%d x %d, %d frames\n", film.Width,
       film.Height, film.Frames);
    ok(film.Rate == Rate, "Rate %f\n", film.Rate);
    ok(decoder.Open(film), "No decoder\n");
    for (size_t i = 0; i < ARRAYSIZE(order); i++)
    {
        got = decoder.Get(order[i], picture) ? ReadMark(picture) : -1;
        ok(got == order[i], "Get(%d) after %d returned frame %d\n", order[i], i ? order[i - 1] : -1, got);
    }
    for (int frame = 0; frame < Frames; frame += 23)
    {
        got = decoder.Near(frame, picture) ? ReadMark(picture) : -1;
        ok(got >= 0 && got <= frame && frame - got <= 3 * Rate, "Near(%d) returned frame %d\n", frame, got);
    }
    for (int frame = Frames - 1; frame >= 0; frame -= 37)
    {
        got = decoder.Near(frame, picture) ? ReadMark(picture) : -1;
        ok(got >= 0 && got <= frame && frame - got <= 3 * Rate, "Near(%d) backwards returned frame %d\n", frame, got);
    }
    for (int frame = 80; frame < 100; frame++)
    {
        got = decoder.Get(frame, picture) ? ReadMark(picture) : -1;
        ok(got == frame, "Get(%d) in a row returned frame %d\n", frame, got);
    }
}

static void TestSound(const wchar_t *path)
{
    short sound[1024 * 2];
    VoiceList voices;
    LONGLONG energy = 0;
    Film film;
    Edit edit;

    ok(film.Open(path, true), "The film did not open\n");
    ok(film.WaitSound(), "The sound was not read\n");
    ok(llabs(film.Tracks[0].Count() - (LONGLONG)Frames * SoundRate / Rate) < 4096, "%d sound samples\n",
       (int)film.Tracks[0].Count());
    edit.Open(film.Frames, film.Rate);
    MixSound(film, edit, voices, SoundRate * 5, sound, 1024);
    for (int i = 0; i < 1024; i++)
        energy += abs(sound[2 * i]);
    ok(energy / 1024 > 6000 && energy / 1024 < 9000, "The sound has the level %d\n", (int)(energy / 1024));
    edit.Now.Clips[0].Volume = 0.5f;
    MixSound(film, edit, voices, SoundRate * 5, sound, 1024);
    energy = 0;
    for (int i = 0; i < 1024; i++)
        energy += abs(sound[2 * i]);
    ok(energy / 1024 > 3000 && energy / 1024 < 4500, "Half as loud has the level %d\n", (int)(energy / 1024));
    edit.Remove(0);
    MixSound(film, edit, voices, SoundRate * 5, sound, 1024);
    energy = 0;
    for (int i = 0; i < 1024; i++)
        energy += abs(sound[2 * i]);
    ok(energy == 0, "A deleted part has the level %d\n", (int)(energy / 1024));
}

static void TestExport(const wchar_t *path, const wchar_t *out)
{
    Film film;
    Decoder decoder;
    Bitmap picture;
    Exporter exporter;
    VoiceList voices;
    Edit edit;
    int first, last, got, wrong = 0;

    edit.Open(Frames, Rate);
    edit.Range(60, 120, &first, &last);
    edit.Remove(first);
    edit.CloseGaps();
    edit.Split(140);
    edit.Now.Clips.back().Speed = 2;
    for (Clip &clip : edit.Now.Clips)
        clip.Pointer = clip.Marks = false;
    ok(edit.Length() == 190, "The edited film is %d long\n", edit.Length());
    ok(exporter.Start(path, edit, voices, out, 2000000, NULL, 0), "The export did not start\n");
    exporter.Wait();
    ok(exporter.Result() == S_OK, "The export returned 0x%08lx\n", exporter.Result());
    ok(exporter.Progress() == 1, "The export stopped at %f\n", exporter.Progress());
    ok(film.Open(out, false), "The exported film did not open\n");
    ok(film.Frames == edit.Length() && film.Width == Width && film.Height == Height, "It has %d frames, %d x %d\n",
       film.Frames, film.Width, film.Height);
    ok(decoder.Open(film), "No decoder\n");
    for (int frame = 0; frame < film.Frames; frame++)
    {
        got = decoder.Get(frame, picture) ? ReadMark(picture) : -1;
        if (got != edit.At(frame).Source && !wrong++)
            trace("Frame %d shows %d, not %d\n", frame, got, edit.At(frame).Source);
    }
    ok(!wrong, "%d exported frames are wrong\n", wrong);
}

static void TestSmaller(const wchar_t *path, const wchar_t *out)
{
    Film film;
    Decoder decoder;
    Bitmap picture;
    Exporter exporter;
    VoiceList voices;
    Edit edit;
    int got, wrong = 0;

    edit.Open(Frames, Rate);
    ok(OutputRate(film, edit.Now) == film.Rate, "An untouched film changes its rate\n");
    edit.Mark();
    edit.Now.Saved.Size = 50;
    edit.Now.Saved.Rate = 15;
    ok(edit.Touched(), "The saved size does not count as an edit\n");
    ok(exporter.Start(path, edit, voices, out, 2000000, NULL, 0), "The export did not start\n");
    exporter.Wait();
    ok(exporter.Result() == S_OK, "The export returned 0x%08lx\n", exporter.Result());
    ok(exporter.Progress() == 1, "The export stopped at %f\n", exporter.Progress());
    ok(film.Open(out, true) && film.WaitSound() && decoder.Open(film), "The exported film did not open\n");
    ok(film.Width == Width / 2 && film.Height == Height / 2 && film.Rate == 15 && film.Frames == Frames / 2,
       "%d x %d, %d frames, rate %f\n", film.Width, film.Height, film.Frames, film.Rate);
    ok(llabs(film.Tracks[0].Count() - (LONGLONG)Frames * SoundRate / Rate) < 4096, "%d sound samples\n",
       (int)film.Tracks[0].Count());
    for (int frame = 0; frame < film.Frames; frame++)
    {
        got = decoder.Get(frame, picture) ? ReadMark(picture, 2) : -1;
        if (got != 2 * frame && !wrong++)
            trace("Frame %d shows %d, not %d\n", frame, got, 2 * frame);
    }
    ok(!wrong, "%d exported frames are wrong\n", wrong);
}

static void TestMarks(const wchar_t *path, const wchar_t *out)
{
    static const float crops[][4] = { { 0, 0, 1, 1 }, { 0.077f, 0.078f, 1, 1 }, { 0.1f, 0, 0.45f, 0.9f }, { 0.2f, 0.3f, 0.21f, 0.31f } };
    static const int sizes[][2] = { { 320, 180 }, { 294, 166 }, { 112, 162 }, { 114, 64 } };

    for (size_t i = 0; i < ARRAYSIZE(crops); i++)
    {
        Film film;
        Decoder decoder;
        Bitmap picture;
        Exporter exporter;
        VoiceList voices;
        Edit edit;
        int first, last;
        Pixel seen;

        edit.Open(Frames, Rate);
        edit.Range(20, Frames, &first, &last);
        edit.Remove(1);
        edit.CloseGaps();
        CopyMemory(edit.Now.Crop, crops[i], sizeof(crops[i]));
        edit.Now.Items.push_back(MakeItem(Kind::Arrow, 0, 10));
        edit.Now.Items[0].X0 = 0;
        edit.Now.Items[0].X1 = 1;
        edit.Now.Items[0].Y0 = edit.Now.Items[0].Y1 = 0.1f;
        edit.Now.Items.push_back(MakeItem(Kind::Blur, 5, 15));
        edit.Now.Items[1].X0 = edit.Now.Items[1].Y0 = -0.1f;
        edit.Now.Items[1].X1 = edit.Now.Items[1].Y1 = 1.2f;
        ok(exporter.Start(path, edit, voices, out, 2000000, NULL, 0), "The export did not start\n");
        exporter.Wait();
        ok(exporter.Result() == S_OK, "Export %d returned 0x%08lx\n", (int)i, exporter.Result());
        ok(film.Open(out, false) && decoder.Open(film), "Export %d did not open\n", (int)i);
        ok(film.Width == sizes[i][0] && film.Height == sizes[i][1] && film.Frames == 20, "Export %d: %d x %d, %d frames\n",
           (int)i, film.Width, film.Height, film.Frames);
        if (i)
            continue;
        bool got = decoder.Get(0, picture) && picture.Width == Width && picture.Height == Height;
        ok(got, "There is no full-size first frame\n");
        if (!got)
            continue;
        seen = picture.Row(Height / 10)[Width / 2];
        ok(RedOf(seen) > GreenOf(seen) + 50, "The arrow has the color %08lx\n", (ULONG)seen);
        got = decoder.Get(17, picture) && picture.Width == Width && picture.Height == Height;
        ok(got, "There is no full-size frame 17\n");
        if (!got)
            continue;
        seen = picture.Row(Height / 10)[Width / 2];
        ok(RedOf(seen) < 80 && ReadMark(picture) == 17, "The marks stay, color %08lx\n", (ULONG)seen);
    }
}

static void TestShapes(const wchar_t *path)
{
    static const struct { Figure Form; bool Middle, Edge; } shapes[] =
    {
        { Figure::Line, true, false }, { Figure::Box, false, true }, { Figure::Marker, true, true }
    };
    wchar_t out[MAX_PATH];
    Exporter exporter;
    VoiceList voices;
    Bitmap picture;
    Film film;

    GetTempPathW(MAX_PATH, out);
    wcscat(out, L"capture_shape.png");
    for (size_t i = 0; i < ARRAYSIZE(shapes); i++)
    {
        Edit edit;
        Pixel middle, edge;

        edit.Open(Frames, Rate);
        edit.Now.Items.push_back(MakeItem(Kind::Arrow, 50, 60));
        edit.Now.Items[0].Form = shapes[i].Form;
        edit.Now.Items[0].X0 = 0.25f;
        edit.Now.Items[0].X1 = 0.75f;
        edit.Now.Items[0].Y0 = 0.02f;
        edit.Now.Items[0].Y1 = 0.18f;
        ok(exporter.Start(path, edit, voices, out, 0, NULL, 0, 55), "The export did not start\n");
        exporter.Wait();
        ok(exporter.Result() == S_OK && film.Open(out, false) && film.Picture, "Shape %d was not saved, 0x%08lx\n", (int)i,
           exporter.Result());
        ok(LoadPicture(out, picture) && ReadMark(picture) == 55, "Shape %d shows frame %d\n", (int)i, ReadMark(picture));
        if (picture.Height != Height)
            continue;
        middle = picture.Row(18)[Width / 2];
        edge = picture.Row(4)[Width / 2];
        ok((RedOf(middle) > GreenOf(middle) + 20) == shapes[i].Middle, "Shape %d has %08lx in the middle\n", (int)i, (ULONG)middle);
        ok((RedOf(edge) > GreenOf(edge) + 20) == shapes[i].Edge, "Shape %d has %08lx at the edge\n", (int)i, (ULONG)edge);
        film.Close();
    }
    ok(DeleteFileW(out), "The picture is still open\n");
}

static void TestCancel(const wchar_t *path, const wchar_t *out)
{
    Exporter exporter;
    VoiceList voices;
    Edit edit;

    edit.Open(Frames, Rate);
    ok(exporter.Start(path, edit, voices, out, 2000000, NULL, 0), "The export did not start\n");
    exporter.Cancel();
    exporter.Wait();
    ok(exporter.Result() == HRESULT_FROM_WIN32(ERROR_CANCELLED), "The canceled export returned 0x%08lx\n", exporter.Result());
    ok(GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES, "The canceled export left a file\n");
}

static void TempPath(wchar_t *path, const wchar_t *name)
{
    GetTempPathW(MAX_PATH, path);
    wcscat(path, name);
}

START_TEST(Film)
{
    wchar_t path[MAX_PATH], out[MAX_PATH];

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    TempPath(path, L"capture_film.mp4");
    TempPath(out, L"capture_edited.mp4");
    DeleteFileW(out);
    if (MakeFilm(path, true))
    {
        TestSeeking(path);
        TestSound(path);
        TestCancel(path, out);
        TestExport(path, out);
        TestSmaller(path, out);
        TestMarks(path, out);
        TestShapes(path);
    }
    ok(DeleteFileW(path) && DeleteFileW(out), "A film is still open, error %lu\n", GetLastError());
    MFShutdown();
    CoUninitialize();
}
