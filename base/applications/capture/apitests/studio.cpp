/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for editing a film with the mouse in the Studio of Capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "studio.h"

static const int Frames = 60, Rate = 30;

struct Desk : public Studio
{
    using Studio::m_Back;
    using Studio::m_Document;
    using Studio::m_Lane;
    using Studio::m_Stage;
    using Studio::m_Ui;
    using Studio::XOf;

    void Drag(int x0, int y0, int x1, int y1)
    {
        SendMessageW(Handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x0, y0));
        for (int i = 1; i <= 8; i++)
        {
            SendMessageW(Handle(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8));
            UpdateWindow(Handle());
        }
        SendMessageW(Handle(), WM_LBUTTONUP, 0, MAKELPARAM(x1, y1));
        UpdateWindow(Handle());
    }
};

static bool MakeFilm(const wchar_t *path)
{
    FilmWriter writer;
    Bitmap picture;
    HRESULT hr = writer.Open(path, 320, 180, Rate, 2000000, false);

    ok(picture.Resize(320, 180), "No picture\n");
    picture.Clear(Rgb(40, 80, 120));
    for (int frame = 0; frame < Frames && SUCCEEDED(hr); frame++)
        hr = writer.Picture(picture, frame);
    hr = writer.Close(hr, Frames);
    ok(hr == S_OK, "The film was not written, 0x%08lx\n", hr);
    return SUCCEEDED(hr);
}

static void TestSpeedSlider(Desk &desk)
{
    std::vector<Clip> &clips = desk.m_Document.Edit.Now.Clips;
    RECT client;
    int row = 76;

    desk.m_Document.Go(19);
    UpdateWindow(desk.Handle());
    GetClientRect(desk.Handle(), &client);
    desk.Drag(client.right - 105, row, client.right - 70, row);
    ok(clips.size() == 3 && clips[0].Speed > 2, "The first clip has the speed %f\n", clips[0].Speed);
    ok(clips[1].Speed == 1 && clips[2].Speed == 1, "The other clips have the speeds %f and %f\n", clips[1].Speed, clips[2].Speed);
    ok(desk.m_Document.CurrentClip() == 0, "Clip %d is selected\n", desk.m_Document.CurrentClip());
    ok(desk.m_Document.Edit.Undo() && clips[0].Speed == 1, "One undo leaves the speed %f\n", clips[0].Speed);
}

static void TestCrop(Desk &desk)
{
    const float *crop = desk.m_Document.Edit.Now.Crop;
    RECT client;
    int middle;

    desk.m_Stage.Tool = Tool::Crop;
    UpdateWindow(desk.Handle());
    GetClientRect(desk.Handle(), &client);
    middle = (client.right - 224 + 36) / 2;
    desk.Drag(middle - 50, 150, middle + 50, 220);
    ok(crop[0] > 0.2f && crop[2] < 0.8f && crop[0] < crop[2], "The crop goes from %f to %f across\n", crop[0], crop[2]);
    ok(crop[1] > 0 && crop[3] < 1 && crop[1] < crop[3], "The crop goes from %f to %f down\n", crop[1], crop[3]);
    ok(desk.m_Document.Edit.Undo() && crop[0] == 0 && crop[2] == 1, "The undo leaves %f to %f\n", crop[0], crop[2]);
    desk.Drag(middle + 50, 220, middle - 50, 150);
    ok(crop[0] > 0.2f && crop[2] < 0.8f && crop[0] < crop[2], "Backwards it goes from %f to %f across\n", crop[0], crop[2]);
    ok(desk.m_Document.Edit.Undo(), "Nothing to undo\n");
    desk.m_Stage.Tool = Tool::Select;
}

static int Waves(Desk &desk, int from, int to, int row)
{
    int found = 0;

    for (int x = desk.XOf(from) + 60; x < desk.XOf(to) - 4; x++)
        found += desk.m_Back.Row(row - 6)[x] == Green;
    return found;
}

static void TestVoiceBlock(Desk &desk)
{
    Edit &edit = desk.m_Document.Edit;
    std::vector<Item> &items = edit.Now.Items;
    int from, to, skipped, row;
    RECT client;

    desk.m_Document.Voices.assign(1, std::vector<short>(SoundRate, 1000));
    items.push_back(MakeItem(Kind::Voice, 25, 35));
    items[0].Sound = 0;
    edit.Remove(1);
    desk.m_Document.Go(0);
    GetClientRect(desk.Handle(), &client);
    row = client.bottom - 17;
    InvalidateRect(desk.Handle(), NULL, FALSE);
    UpdateWindow(desk.Handle());
    desk.Drag(desk.XOf(30), row, desk.XOf(30) + 1, row);
    ok(desk.m_Stage.Selected == 0, "The voice over a gap can not be selected\n");
    desk.Drag(desk.XOf(30), row, desk.XOf(45), row);
    ok(edit.VoiceAt(items[0], &from, &to, &skipped) && from == 40 && to == 50, "The voice was moved to %d, %d\n", from, to);
    desk.Drag(desk.XOf(40) + 2, row, desk.XOf(43) + 2, row);
    ok(edit.VoiceAt(items[0], &from, &to, &skipped) && from == 43 && to == 50, "Its start was cut to %d, %d\n", from, to);
    ok(fabsf(items[0].X0 - 3.0f / Rate) < 0.001f, "The voice starts at %f\n", items[0].X0);
    desk.Drag(desk.XOf(43) + 2, row, desk.XOf(10), row);
    ok(edit.VoiceAt(items[0], &from, &to, &skipped) && from == 40 && to == 50 && items[0].X0 == 0,
       "Its start came back to %d, %d at %f\n", from, to, items[0].X0);
    desk.Drag(desk.XOf(50) - 2, row, client.right - 10, row);
    ok(edit.VoiceAt(items[0], &from, &to, &skipped) && from == 40 && to == 55, "Its end was moved to %d, %d\n", from, to);
    ok(Waves(desk, from, to, row) == 0, "A quiet voice has a tall wave\n");
    desk.m_Document.Voices[0].assign(SoundRate, 20000);
    desk.m_Document.Go(0);
    InvalidateRect(desk.Handle(), NULL, FALSE);
    UpdateWindow(desk.Handle());
    ok(Waves(desk, from, to, row) > 10, "A loud voice has no wave\n");
    desk.m_Document.Voices[0].resize(SoundRate * 4);
    desk.Drag(desk.XOf(55) - 2, row, client.right - 10, row);
    ok(edit.VoiceAt(items[0], &from, &to, &skipped) && from == 40 && to == 60, "It goes past the film, %d, %d\n", from, to);
}

static void TestDuplicate(Desk &desk)
{
    Edit &edit = desk.m_Document.Edit;
    int clips = (int)edit.Now.Clips.size(), length = edit.Length();
    BYTE before[256], keys[256];

    GetKeyboardState(before);
    CopyMemory(keys, before, sizeof(keys));
    keys[VK_CONTROL] = 0x80;
    SetKeyboardState(keys);
    desk.m_Stage.Selected = 0;
    SendMessageW(desk.Handle(), WM_KEYDOWN, 'D', 0);
    ok(edit.Now.Items.size() == 2 && desk.m_Stage.Selected == 1, "%d items after the copy, %d is selected\n",
       (int)edit.Now.Items.size(), desk.m_Stage.Selected);
    desk.m_Stage.Selected = -1;
    desk.m_Document.Go(0);
    SendMessageW(desk.Handle(), WM_KEYDOWN, 'D', 0);
    ok((int)edit.Now.Clips.size() == clips + 1 && desk.m_Document.CurrentClip() == 1, "%d clips after the copy, %d is selected\n",
       (int)edit.Now.Clips.size(), desk.m_Document.CurrentClip());
    ok(edit.Now.Clips[1].Start == edit.Now.Clips[0].Start && edit.Length() == length + edit.Now.Clips[0].Length(),
       "The film is %d long\n", edit.Length());
    SetKeyboardState(before);
    ok(edit.Undo() && edit.Undo() && (int)edit.Now.Clips.size() == clips && edit.Now.Items.size() == 1, "The copies stay\n");
}

static void TestKeys(Desk &desk)
{
    Edit &edit = desk.m_Document.Edit;
    int clips = (int)edit.Now.Clips.size();

    desk.m_Stage.Selected = -1;
    desk.m_Document.Go(5);
    SendMessageW(desk.Handle(), WM_KEYDOWN, VK_DOWN, 0);
    ok(desk.m_Document.Position == 20, "Down goes to %d\n", desk.m_Document.Position);
    SendMessageW(desk.Handle(), WM_KEYDOWN, VK_RIGHT, 0);
    SendMessageW(desk.Handle(), WM_KEYDOWN, VK_UP, 0);
    ok(desk.m_Document.Position == 20, "Up goes to %d\n", desk.m_Document.Position);
    SendMessageW(desk.Handle(), WM_KEYDOWN, VK_UP, 0);
    ok(desk.m_Document.Position == 0, "The second up goes to %d\n", desk.m_Document.Position);
    SendMessageW(desk.Handle(), WM_KEYDOWN, 'M', 0);
    ok(edit.Now.Clips[0].Muted, "M does not mute\n");
    SendMessageW(desk.Handle(), WM_KEYDOWN, 'M', 0);
    ok(!edit.Now.Clips[0].Muted, "The second M does not bring the sound back\n");
    desk.m_Document.Go(10);
    SendMessageW(desk.Handle(), WM_KEYDOWN, 'F', 0);
    ok((int)edit.Now.Clips.size() == clips + 2 && desk.m_Document.CurrentClip() == 1 && edit.Now.Clips[1].Still(),
       "%d clips after the freeze, %d is selected\n", (int)edit.Now.Clips.size(), desk.m_Document.CurrentClip());
    SendMessageW(desk.Handle(), WM_KEYDOWN, 'M', 0);
    ok(edit.Now.Clips[1].Muted, "The still part has sound\n");
    ok(edit.Undo() && (int)edit.Now.Clips.size() == clips, "The still part stays\n");
}

START_TEST(Studio)
{
    wchar_t path[MAX_PATH];
    App app;
    Desk desk;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    LoadTheme();
    Program = &app;
    GetTempPathW(MAX_PATH, path);
    wcscat(path, L"capture_studio.mp4");
    if (MakeFilm(path))
    {
        ok(desk.Open() && desk.OpenFile(path), "The Studio did not open\n");
        ok(desk.m_Ui.Scale == 1, "The test needs a scale of 1, not %f\n", desk.m_Ui.Scale);
        ok(desk.m_Document.Film.Frames == Frames, "The film has %d frames\n", desk.m_Document.Film.Frames);
        desk.m_Document.Edit.Split(20);
        desk.m_Document.Edit.Split(40);
        TestSpeedSlider(desk);
        TestCrop(desk);
        TestVoiceBlock(desk);
        TestDuplicate(desk);
        TestKeys(desk);
        desk.m_Document.Edit.Forget();
        desk.m_Document.Close();
        DestroyWindow(desk.Handle());
    }
    ok(DeleteFileW(path), "The film is still open, error %lu\n", GetLastError());
    Program = NULL;
    MFShutdown();
    CoUninitialize();
}
