/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for recording a part of the screen with Capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dwmapi.h>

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
    DestroyWindow(window);
    ok(DeleteFileW(paths[0]) && DeleteFileW(paths[1]) && DeleteFileW(paths[2]), "A recording is still open, error %lu\n", GetLastError());
unregister:
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
done:
    MFShutdown();
    CoUninitialize();
}
