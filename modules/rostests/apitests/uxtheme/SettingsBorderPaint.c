/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check Display Settings border paint during a focus round trip
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <libernt/dwmframe.h>
#include <libernt/colorscheme.h>

#define EDGE_COUNT 3
#define CHANNEL_COUNT 3
#define SAMPLE_COUNT 66

struct Bands
{
    BYTE Median[EDGE_COUNT][CHANNEL_COUNT];
};

static BYTE Median(BYTE values[SAMPLE_COUNT])
{
    for (UINT cursor = 1; cursor < SAMPLE_COUNT; ++cursor)
    {
        BYTE value = values[cursor];
        UINT index = cursor;
        while (index && values[index - 1] > value)
        {
            values[index] = values[index - 1];
            --index;
        }
        values[index] = value;
    }
    return (values[SAMPLE_COUNT / 2 - 1] + values[SAMPLE_COUNT / 2]) / 2;
}

static BOOL ReadBands(RECT rect, struct Bands *bands)
{
    HDC screen = GetDC(NULL);
    if (!screen)
        return FALSE;
    BOOL valid = TRUE;
    for (UINT edge = 0; edge < EDGE_COUNT && valid; ++edge)
    {
        BYTE values[CHANNEL_COUNT][SAMPLE_COUNT];
        for (UINT index = 0; index < SAMPLE_COUNT; ++index)
        {
            LONG offset = 1 + index % 6;
            LONG position = index / 6;
            LONG x = edge == 0 ? rect.left + offset : rect.right - offset - 1;
            LONG y = rect.top + (rect.bottom - rect.top) / 4 + position * 12;
            if (edge == 2)
            {
                x = rect.right - 200 + position * 12;
                y = rect.bottom - offset - 1;
            }
            COLORREF value = GetPixel(screen, x, y);
            if (value == CLR_INVALID)
            {
                valid = FALSE;
                break;
            }
            values[0][index] = GetRValue(value);
            values[1][index] = GetGValue(value);
            values[2][index] = GetBValue(value);
        }
        if (valid)
            for (UINT channel = 0; channel < CHANNEL_COUNT; ++channel)
                bands->Median[edge][channel] = Median(values[channel]);
    }
    ReleaseDC(NULL, screen);
    return valid;
}

static BOOL WaitPhase(HWND window, BOOL active, ULONGLONG deadline)
{
    ULONGLONG stableSince = 0;
    while (GetTickCount64() < deadline)
    {
        if (!IsWindowVisible(window))
            return FALSE;
        if ((GetForegroundWindow() == window) != active)
            stableSince = 0;
        else if (!stableSince)
            stableSince = GetTickCount64();
        else if (GetTickCount64() - stableSince >= 500)
            return TRUE;
        Sleep(25);
    }
    return FALSE;
}

START_TEST(SettingsBorderPaint)
{
    if (!winetest_interactive || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Requires an interactive English (United States) dark Display Settings window at 100%% scale\n");
        return;
    }
    trace("Press F8 in dark Display Settings. Wait seven seconds, open Run, wait eight seconds, then explicitly refocus Settings.\n");
    fflush(stdout);
    ULONGLONG deadline = GetTickCount64() + 180000;
    GetAsyncKeyState(VK_F8);
    while (!(GetAsyncKeyState(VK_F8) & 1))
    {
        if (GetTickCount64() >= deadline)
        {
            ok(FALSE, "Timed out waiting for the Settings reference window\n");
            return;
        }
        Sleep(25);
    }
    HWND window = GetForegroundWindow();
    WCHAR title[64];
    RECT original;
    if (!window || !GetWindowTextW(window, title, ARRAYSIZE(title)) ||
        lstrcmpiW(title, L"Settings") || GetDpiForWindow(window) != 96 || IsZoomed(window) || IsIconic(window) ||
        FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &original, sizeof(original))) ||
        original.left < 0 || original.top < 0 || original.right > GetSystemMetrics(SM_CXSCREEN) ||
        original.bottom > GetSystemMetrics(SM_CYSCREEN) ||
        original.right - original.left < 800 || original.bottom - original.top < 560)
    {
        ok(FALSE, "Expected a visible, unmaximized Settings window at 100%% scale\n");
        return;
    }

    static const BOOL states[] = {TRUE, FALSE, TRUE};
    struct Bands bands[ARRAYSIZE(states)];
    for (UINT phase = 0; phase < ARRAYSIZE(states); ++phase)
    {
        RECT current;
        if (!WaitPhase(window, states[phase], deadline) ||
            FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &current, sizeof(current))) ||
            !EqualRect(&original, &current) || !ReadBands(current, &bands[phase]))
        {
            ok(FALSE, "Could not sample the Settings frame in focus phase %u\n", phase + 1);
            return;
        }
    }

    static const char *edges[EDGE_COUNT] = {"left", "right", "bottom"};
    for (UINT edge = 0; edge < EDGE_COUNT; ++edge)
        for (UINT channel = 0; channel < CHANNEL_COUNT; ++channel)
            if (bands[0].Median[edge][channel] >= 128)
            {
                skip("Use the dark Settings theme in the reference comparison\n");
                return;
            }

    for (UINT edge = 0; edge < EDGE_COUNT; ++edge)
    {
        BOOL stable = TRUE;
        for (UINT channel = 0; channel < CHANNEL_COUNT; ++channel)
        {
            int active = bands[0].Median[edge][channel];
            int inactive = bands[1].Median[edge][channel];
            if (inactive - active > 4 || active - inactive > 4 ||
                bands[2].Median[edge][channel] != active)
                stable = FALSE;
        }
        trace("%s active=%u,%u,%u inactive=%u,%u,%u reactivated=%u,%u,%u stable=%u\n",
            edges[edge], bands[0].Median[edge][0], bands[0].Median[edge][1], bands[0].Median[edge][2],
            bands[1].Median[edge][0], bands[1].Median[edge][1], bands[1].Median[edge][2],
            bands[2].Median[edge][0], bands[2].Median[edge][1], bands[2].Median[edge][2], stable);
        ok(stable, "The %s interior frame band changed color during the focus round trip\n", edges[edge]);
    }
}

static COLORREF SampleFrame(HWND window, BOOL active, POINT point)
{
    DefWindowProcW(window, WM_NCACTIVATE, active, 0);
    HDC dc = GetWindowDC(window);
    GdiFlush();
    COLORREF color = GetPixel(dc, point.x, point.y);
    ReleaseDC(window, dc);
    return color;
}

START_TEST(SettingsFrameSteady)
{
    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    HWND window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                  80, 80, 420, 240, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!window)
        return;
    UpdateWindow(window);
    if (!GetPropW(window, DWM_PROP_BACKDROP_COLOR) || DwmSettingsReadColorScheme() != DWM_COLOR_SCHEME_DARK)
    {
        skip("Requires the dark color scheme and a frame that publishes its backdrop brush\n");
        DestroyWindow(window);
        return;
    }

    RECT rect;
    POINT origin = {0, 0};
    GetWindowRect(window, &rect);
    ClientToScreen(window, &origin);
    LONG left = origin.x - rect.left, top = origin.y - rect.top;
    LONG width = rect.right - rect.left, height = rect.bottom - rect.top;
    ok(left > 1 && top > left, "Unexpected frame widths: left %ld, top %ld\n", left, top);
    static const char *names[] = {"caption", "left", "bottom"};
    POINT points[ARRAYSIZE(names)] = {{left / 2, top / 2}, {left / 2, height / 2}, {width / 2, height - 1 - left / 2}};

    COLORREF plainActive = SampleFrame(window, TRUE, points[0]);
    COLORREF plainInactive = SampleFrame(window, FALSE, points[0]);
    ok(plainActive != CLR_INVALID && plainInactive != CLR_INVALID, "Unable to read the frame\n");
    trace("plain caption active=%06lx inactive=%06lx brush=%p inactive brush=%p\n", plainActive, plainInactive,
          GetPropW(window, DWM_PROP_BACKDROP_COLOR), GetPropW(window, DWM_PROP_BACKDROP_COLORIZATION));
    if (plainActive == plainInactive)
        skip("The theme paints the active and the inactive caption alike\n");

    ok(SetPropW(window, UXTHEME_PROP_STABLE_DARK_FRAME, (HANDLE)1), "SetPropW failed, error %lu\n", GetLastError());
    for (UINT index = 0; index < ARRAYSIZE(names); ++index)
    {
        COLORREF active = SampleFrame(window, TRUE, points[index]);
        COLORREF inactive = SampleFrame(window, FALSE, points[index]);
        COLORREF reactivated = SampleFrame(window, TRUE, points[index]);
        ok(active != CLR_INVALID, "Unable to read the %s band\n", names[index]);
        ok(inactive == active, "The %s band changed when the window lost the focus: %06lx -> %06lx\n",
           names[index], active, inactive);
        ok(reactivated == active, "The %s band changed across the focus round trip: %06lx -> %06lx\n",
           names[index], active, reactivated);
    }
    SampleFrame(window, FALSE, points[0]);
    ok(GetPropW(window, DWM_PROP_BACKDROP_COLORIZATION) == GetPropW(window, DWM_PROP_BACKDROP_COLOR),
       "The inactive backdrop brush %p differs from the base brush %p\n",
       GetPropW(window, DWM_PROP_BACKDROP_COLORIZATION), GetPropW(window, DWM_PROP_BACKDROP_COLOR));

    RemovePropW(window, UXTHEME_PROP_STABLE_DARK_FRAME);
    DestroyWindow(window);
}

static BOOL ReadTaskManagerColors(const RECT *rect, struct Bands *bands)
{
    HDC screen = GetDC(NULL);
    BYTE values[CHANNEL_COUNT][SAMPLE_COUNT];
    BOOL valid = TRUE;

    if (!screen)
        return FALSE;
    for (UINT band = 0; band < 2 && valid; ++band)
    {
        for (UINT index = 0; index < SAMPLE_COUNT; ++index)
        {
            LONG column = index % 6, row = index / 6;
            LONG x = rect->left + (band ? 19 + column : 165 + column * 12);
            LONG y = rect->top + (band ? 57 : 9) + row;
            COLORREF value = GetPixel(screen, x, y);

            if (value == CLR_INVALID)
            {
                valid = FALSE;
                break;
            }
            values[0][index] = GetRValue(value);
            values[1][index] = GetGValue(value);
            values[2][index] = GetBValue(value);
        }
        if (valid)
            for (UINT channel = 0; channel < CHANNEL_COUNT; ++channel)
                bands->Median[band][channel] = Median(values[channel]);
    }
    ReleaseDC(NULL, screen);
    return valid;
}

START_TEST(TaskManagerCaptionPaint)
{
    static const BOOL states[] = {TRUE, FALSE, TRUE};
    struct Bands bands[ARRAYSIZE(states)];
    HWND window = NULL, previous = NULL;
    RECT original = {0};
    ULONGLONG deadline, stableSince = 0;

    if (!winetest_interactive || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Requires interactive English (United States) Task Manager at 100%% scale\n");
        return;
    }
    trace("Bring dark Task Manager to the foreground. Wait seven seconds, switch focus away, wait eight seconds, then refocus Task Manager.\n");
    fflush(stdout);
    deadline = GetTickCount64() + 180000;
    while (GetTickCount64() < deadline)
    {
        HWND current = FindWindowW(NULL, L"Task Manager");
        if (!current || !IsWindowVisible(current) || GetForegroundWindow() != current)
            stableSince = 0;
        else if (!stableSince || current != previous)
            stableSince = GetTickCount64();
        else if (GetTickCount64() - stableSince >= 500 && GetWindowRect(current, &original))
        {
            window = current;
            break;
        }
        previous = current;
        Sleep(50);
    }
    if (!window || GetDpiForWindow(window) != 96 || IsZoomed(window) || IsIconic(window) ||
        original.left < 0 || original.top < 0 || original.right > GetSystemMetrics(SM_CXSCREEN) ||
        original.bottom > GetSystemMetrics(SM_CYSCREEN) || original.right - original.left < 700 ||
        original.bottom - original.top < 450)
    {
        ok(FALSE, "Expected an unobstructed, unmaximized Task Manager window at 100%% scale\n");
        return;
    }

    for (UINT phase = 0; phase < ARRAYSIZE(states); ++phase)
    {
        RECT current = original;

        if (phase && (!WaitPhase(window, states[phase], deadline) || !GetWindowRect(window, &current)))
        {
            ok(FALSE, "Task Manager did not reach focus phase %u\n", phase + 1);
            return;
        }
        if (!EqualRect(&original, &current))
        {
            ok(FALSE, "Task Manager moved during focus phase %u\n", phase + 1);
            return;
        }
        if (!ReadTaskManagerColors(&current, &bands[phase]))
        {
            ok(FALSE, "Could not read Task Manager pixels in focus phase %u\n", phase + 1);
            return;
        }
    }

    for (UINT channel = 0; channel < CHANNEL_COUNT; ++channel)
        if (bands[0].Median[0][channel] >= 128 || bands[0].Median[1][channel] >= 128)
        {
            skip("Use the dark Task Manager theme in the reference comparison\n");
            return;
        }

    for (UINT phase = 0; phase < ARRAYSIZE(states); ++phase)
    {
        BYTE *caption = bands[phase].Median[0];
        BYTE *rail = bands[phase].Median[1];
        BOOL matches = TRUE;

        for (UINT channel = 0; channel < CHANNEL_COUNT; ++channel)
        {
            int delta = caption[channel] - rail[channel];
            if (delta < -4 || delta > 4)
                matches = FALSE;
        }
        ok(matches, "Phase %u caption color %u,%u,%u differs from the rail color %u,%u,%u\n",
           phase + 1, caption[0], caption[1], caption[2], rail[0], rail[1], rail[2]);
    }
}
