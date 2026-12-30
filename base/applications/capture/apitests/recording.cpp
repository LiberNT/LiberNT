/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for recording a part of the screen with Capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dwmapi.h>

static int Changed(const Bitmap &picture, Pixel color)
{
    int count = 0;

    for (int y = 0; y < picture.Height; y++)
    {
        for (int x = 0; x < picture.Width; x++)
        {
            Pixel seen = picture.Row(y)[x];
            count += abs(RedOf(seen) - RedOf(color)) > 40 || abs(GreenOf(seen) - GreenOf(color)) > 40 ||
                     abs(BlueOf(seen) - BlueOf(color)) > 40;
        }
    }
    return count;
}

static void WaitForFrames(const Recorder &recorder, LONGLONG after)
{
    while (recorder.Elapsed() <= after)
        SwitchToThread();
}

static void PointAt(int x, int y)
{
    INPUT move;

    ZeroMemory(&move, sizeof(move));
    move.type = INPUT_MOUSE;
    move.mi.dx = 1;
    move.mi.dwFlags = MOUSEEVENTF_MOVE;
    ok(SendInput(1, &move, sizeof(move)) == 1, "SendInput failed, error %lu\n", GetLastError());
    SetCursorPos(x, y);
}

static void TestKeys(const Settings &options, Pixel color)
{
    static const struct { bool Keys, Pointer; } shown[] = { { true, false }, { false, true }, { true, true }, { false, false } };
    Settings settings = options;
    Target target = { Source::Region, { 60, 60, 380, 240 }, NULL };
    Recorder recorder;
    int changed[ARRAYSIZE(shown)] = { 0 }, frame;
    LONGLONG pressed;
    POINT old;

    settings.Keys = settings.Pointer = 1;
    GetCursorPos(&old);
    PointAt(60 + 160, 60 + 145);
    ok(recorder.Start(target, settings, NULL, 0), "The recording with keys did not start\n");
    WaitForFrames(recorder, 0);
    pressed = recorder.Elapsed();
    keybd_event(VK_F9, 0x43, 0, 0);
    WaitForFrames(recorder, pressed + 3 * Second / settings.Rate);
    recorder.Stop();
    recorder.Wait();
    keybd_event(VK_F9, 0x43, KEYEVENTF_KEYUP, 0);
    SetCursorPos(old.x, old.y);
    {
        Film film;
        Renderer renderer;
        Bitmap picture;
        Edit edit;
        ok(film.Open(recorder.Path()) && renderer.Open(film) && picture.Resize(film.Width, film.Height), "It does not open\n");
        ok(film.Keys.size() == 1 && !wcscmp(film.Keys[0].Text, L"F9"), "%d keys, %ls\n", (int)film.Keys.size(),
           film.Keys.empty() ? L"" : film.Keys[0].Text);
        frame = film.Keys.empty() ? 0 : film.Keys[0].Frame;
        ok(film.KeysAt(frame) && film.KeysAt(frame + 45) && !film.KeysAt(frame + 46) && !film.KeysAt(frame - 1),
           "The keys show for another time\n");
        for (size_t i = 0; i < ARRAYSIZE(shown); i++)
        {
            edit.Open(film.Frames, film.Rate);
            edit.Now.Clips[0].Keys = shown[i].Keys;
            edit.Now.Clips[0].Pointer = shown[i].Pointer;
            edit.Now.Clips[0].Marks = false;
            ok(renderer.Draw(edit, frame, picture), "No picture %d\n", (int)i);
            changed[i] = Changed(picture, color);
        }
        ok(changed[0] > 500, "The keys changed %d pixels\n", changed[0]);
        ok(changed[1] > 20 && changed[1] < changed[0], "The pointer changed %d pixels\n", changed[1]);
        ok(changed[2] > 500, "The keys and the pointer changed %d pixels\n", changed[2]);
        ok(changed[3] == 0, "%d pixels stay after both are hidden\n", changed[3]);
    }
    ok(DeleteFileW(recorder.Path()), "The recording is still open, error %lu\n", GetLastError());
}

static void TestShortPress(const Settings &options, WORD key, WORD scan, const wchar_t *name)
{
    Settings settings = options;
    Target target = { Source::Region, { 60, 60, 380, 240 }, NULL };
    INPUT press[4];
    Recorder recorder;
    LONGLONG pressed;
    Film film;

    ZeroMemory(press, sizeof(press));
    for (int i = 0; i < 4; i++)
    {
        press[i].type = INPUT_KEYBOARD;
        press[i].ki.wVk = (WORD)(i == 0 || i == 3 ? VK_CONTROL : key);
        press[i].ki.wScan = (WORD)(i == 0 || i == 3 ? 0x1D : scan);
        press[i].ki.dwFlags = i > 1 ? KEYEVENTF_KEYUP : 0;
    }
    settings.Keys = 1;
    ok(SendInput(4, press, sizeof(press[0])) == 4, "SendInput failed, error %lu\n", GetLastError());
    ok(recorder.Start(target, settings, NULL, 0), "The recording did not start\n");
    WaitForFrames(recorder, 0);
    pressed = recorder.Elapsed();
    ok(SendInput(4, press, sizeof(press[0])) == 4, "SendInput failed, error %lu\n", GetLastError());
    GetAsyncKeyState(VK_CONTROL);
    GetAsyncKeyState(key);
    WaitForFrames(recorder, pressed + 3 * Second / settings.Rate);
    recorder.Stop();
    recorder.Wait();
    ok(film.Open(recorder.Path()), "It does not open\n");
    ok(film.Keys.size() == 1 && !wcscmp(film.Keys[0].Text, name), "%ls: %d keys, %ls\n", name, (int)film.Keys.size(),
       film.Keys.empty() ? L"" : film.Keys[0].Text);
    film.Close();
    ok(DeleteFileW(recorder.Path()), "The recording is still open, error %lu\n", GetLastError());
}

static void TestShortClick(const Settings &options)
{
    Target target = { Source::Region, { 60, 60, 380, 240 }, NULL };
    INPUT click[2];
    Recorder recorder;
    LONGLONG pressed;
    int seen = 0;
    POINT old;
    Film film;

    ZeroMemory(click, sizeof(click));
    click[0].type = click[1].type = INPUT_MOUSE;
    click[0].mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN;
    click[1].mi.dwFlags = MOUSEEVENTF_MIDDLEUP;
    GetCursorPos(&old);
    PointAt(60 + 160, 60 + 90);
    ok(recorder.Start(target, options, NULL, 0), "The recording did not start\n");
    WaitForFrames(recorder, 0);
    pressed = recorder.Elapsed();
    ok(SendInput(2, click, sizeof(click[0])) == 2, "SendInput failed, error %lu\n", GetLastError());
    GetAsyncKeyState(VK_MBUTTON);
    WaitForFrames(recorder, pressed + 3 * Second / options.Rate);
    recorder.Stop();
    recorder.Wait();
    SetCursorPos(old.x, old.y);
    ok(film.Open(recorder.Path()), "It does not open\n");
    for (size_t i = 0; i < film.Pointers.size(); i++)
        seen |= film.Pointers[i].Buttons;
    ok(seen == 4, "The click shows as %d\n", seen);
    film.Close();
    ok(DeleteFileW(recorder.Path()), "The recording is still open, error %lu\n", GetLastError());
}

START_TEST(Recording)
{
    static const int sizes[][2] = { { 320, 180 }, { 400, 300 }, { 64, 64 } };
    const Pixel color = Rgb(200, 60, 30);
    Settings settings = Options;
    Target target;
    wchar_t paths[3][MAX_PATH];
    Recorder recorder;
    HWND window;
    WNDCLASSW cls = {};
    Pixel seen;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ZeroMemory(&settings, sizeof(settings));
    settings.Size = sizeof(settings);
    settings.Rate = 30;
    settings.Quality = 66;
    GetTempPathW(ARRAYSIZE(settings.Folder), settings.Folder);
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"CaptureRecordingTarget";
    cls.hbrBackground = CreateSolidBrush(RGB(200, 60, 30));
    if (!cls.hbrBackground || !RegisterClassW(&cls))
    {
        ok(false, "Cannot register recording target, error %lu\n", GetLastError());
        if (cls.hbrBackground)
            DeleteObject(cls.hbrBackground);
        goto done;
    }
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"Recorded window",
                             WS_POPUP | WS_VISIBLE, 40, 40, 400, 300, NULL, NULL, cls.hInstance, NULL);
    ok(window != NULL, "No window\n");
    if (!window)
        goto unregister;

    for (int i = 0; i < 3; i++)
    {
        Film film;
        Decoder decoder;
        Bitmap picture;

        /* Repaint between cases so each recording starts with a fresh target. */
        ok(RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW), "Repaint %d failed\n", i);
        HRESULT hr = DwmFlush();
        ok(SUCCEEDED(hr) || hr == DWM_E_COMPOSITIONDISABLED, "DwmFlush returned 0x%08lx\n", hr);

        target.From = i == 1 ? Source::Window : Source::Region;
        target.Window = i == 1 ? window : NULL;
        SetRect(&target.Area, 60, 60, i ? 80 : 380, i ? 70 : 240);
        ok(recorder.Start(target, settings, NULL, 0), "Recording %d did not start\n", i);
        ok(!recorder.Start(target, settings, NULL, 0), "Recording %d started twice\n", i);
        recorder.Pause(true);
        recorder.Stop();
        recorder.Wait();
        ok(recorder.Now() == State::Idle && recorder.Result() == S_OK, "Recording %d returned 0x%08lx\n", i, recorder.Result());
        wcscpy(paths[i], recorder.Path());
        ok(film.Open(recorder.Path()), "Recording %d does not open\n", i);
        ok(film.Width == sizes[i][0] && film.Height == sizes[i][1], "Recording %d is %d x %d\n", i, film.Width, film.Height);
        ok(film.Frames == recorder.FramesWritten() && film.Frames > 0, "%d frames, %d written\n", film.Frames, recorder.FramesWritten());
        ok(decoder.Open(film) && decoder.Get(0, picture), "Recording %d has no picture\n", i);
        if (picture.Width)
        {
            seen = picture.Row(i == 2 ? 5 : picture.Height / 2)[i == 2 ? 10 : picture.Width / 2];
            ok(abs(RedOf(seen) - RedOf(color)) < 10 && abs(GreenOf(seen) - GreenOf(color)) < 10 &&
               abs(BlueOf(seen) - BlueOf(color)) < 10, "Recording %d shows %08lx\n", i, (ULONG)seen);
        }
    }
    TestKeys(settings, color);
    TestShortClick(settings);
    TestShortPress(settings, VK_F9, 0x43, L"Ctrl + F9");
    TestShortPress(settings, 'Z', 0x2C, L"Ctrl + Z");
    DestroyWindow(window);
    ok(DeleteFileW(paths[0]) && DeleteFileW(paths[1]) && DeleteFileW(paths[2]), "A recording is still open, error %lu\n", GetLastError());
unregister:
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
done:
    MFShutdown();
    CoUninitialize();
}
