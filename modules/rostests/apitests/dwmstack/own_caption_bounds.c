/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A window that draws its own caption shows no resize borders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <stdlib.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *PFN_GET_ATTRIBUTE)(HWND, DWORD, PVOID, DWORD);

static LONG g_ClientInset;

static LRESULT CALLBACK
OwnCaptionProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_NCCALCSIZE && wparam)
    {
        NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lparam;
        LONG top = params->rgrc[0].top;
        LRESULT result = DefWindowProcW(hwnd, msg, wparam, lparam);

        params->rgrc[0].top = top + g_ClientInset;
        return result;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static void
CheckBounds(PFN_GET_ATTRIBUTE get_attribute, PCWSTR class_name, LONG inset)
{
    RECT window, client, bounds;
    POINT origin = {0, 0};
    HRESULT hr;
    HWND hwnd;

    g_ClientInset = inset;
    hwnd = CreateWindowExW(0, class_name, L"own caption", WS_OVERLAPPEDWINDOW, 100, 100, 400, 300,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hwnd != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (!hwnd)
        return;
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    GetWindowRect(hwnd, &window);
    GetClientRect(hwnd, &client);
    ClientToScreen(hwnd, &origin);
    OffsetRect(&client, origin.x, origin.y);
    ok(client.top == window.top + inset, "inset %ld: client starts at %ld, window at %ld\n", inset, client.top, window.top);
    ok(client.left > window.left && client.right < window.right && client.bottom < window.bottom,
       "inset %ld: client (%ld,%ld)-(%ld,%ld) has no frame inside window (%ld,%ld)-(%ld,%ld)\n", inset,
       client.left, client.top, client.right, client.bottom, window.left, window.top, window.right, window.bottom);

    hr = get_attribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds));
    ok(hr == S_OK, "inset %ld: DWMWA_EXTENDED_FRAME_BOUNDS returned %#lx\n", inset, hr);
    if (SUCCEEDED(hr))
    {
        ok(bounds.top == window.top, "inset %ld: bounds top %ld, window top %ld\n", inset, bounds.top, window.top);
        ok(bounds.left == client.left - GetSystemMetrics(SM_CXBORDER), "inset %ld: bounds left %ld, client left %ld\n",
           inset, bounds.left, client.left);
        ok(bounds.right == client.right + GetSystemMetrics(SM_CXBORDER), "inset %ld: bounds right %ld, client right %ld\n",
           inset, bounds.right, client.right);
        ok(bounds.bottom == client.bottom + GetSystemMetrics(SM_CYBORDER),
           "inset %ld: bounds bottom %ld, client bottom %ld\n", inset, bounds.bottom, client.bottom);
    }
    DestroyWindow(hwnd);
}

START_TEST(own_caption_bounds)
{
    WNDCLASSW wc = {0};
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    PFN_GET_ATTRIBUTE get_attribute;

    ok(dwmapi != NULL, "LoadLibrary(dwmapi.dll) failed: %lu\n", GetLastError());
    if (!dwmapi)
        return;
    get_attribute = (PFN_GET_ATTRIBUTE)GetProcAddress(dwmapi, "DwmGetWindowAttribute");
    ok(get_attribute != NULL, "DwmGetWindowAttribute is not exported\n");
    if (!get_attribute)
        return;

    wc.lpfnWndProc = OwnCaptionProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"OwnCaptionBounds";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    ok(RegisterClassW(&wc) != 0, "RegisterClass failed: %lu\n", GetLastError());
    CheckBounds(get_attribute, wc.lpszClassName, 0);
    CheckBounds(get_attribute, wc.lpszClassName, 1);
    CheckBounds(get_attribute, wc.lpszClassName, GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER));
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
}

#define EDGE_SAMPLES 12
#define MAX_INSET 32

struct shadow_profile
{
    BYTE level[3][MAX_INSET + EDGE_SAMPLES + 2];
    LONG inset[3];
    BOOL foreground;
};

static BOOL
CaptureShadow(HWND back, BOOL custom, struct shadow_profile *profile)
{
    const WCHAR *name = custom ? L"ShadowCustom" : L"ShadowNative";
    RECT frame, client, bounds, area;
    HWND hwnd, content;
    HDC screen, dc;
    HBITMAP bitmap, old;
    DWORD start;
    MSG msg;
    BOOL captured = FALSE;
    LONG i, x, y;

    GetWindowRect(back, &area);
    hwnd = CreateWindowExW(custom ? WS_EX_NOREDIRECTIONBITMAP : 0, name, L"Shadow edges",
                           WS_OVERLAPPEDWINDOW, area.left + 96, area.top + 72, 320, 220,
                           back, NULL, GetModuleHandleW(NULL), NULL);
    if (!hwnd)
        return FALSE;
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    if (!GetWindowRect(hwnd, &frame) || !GetClientRect(hwnd, &client))
        goto done;
    MapWindowPoints(hwnd, NULL, (POINT *)&client, 2);
    if (custom)
    {
        content = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", NULL,
                                  WS_POPUP | WS_VISIBLE | SS_BLACKRECT, client.left, client.top,
                                  client.right - client.left, client.bottom - client.top,
                                  hwnd, NULL, GetModuleHandleW(NULL), NULL);
        if (!content)
            goto done;
        UpdateWindow(content);
    }
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);
    start = GetTickCount();
    do
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    } while (GetTickCount() - start < 700);
    if (FAILED(DwmFlush()))
        goto done;

    profile->foreground = GetForegroundWindow() == hwnd;
    trace("%ls active %d, foreground %d\n", name, GetActiveWindow() == hwnd, profile->foreground);
    if (GetActiveWindow() != hwnd)
        goto done;

    if (custom)
    {
        profile->inset[0] = client.left - frame.left;
        profile->inset[1] = frame.right - client.right;
        profile->inset[2] = frame.bottom - client.bottom;
        if (client.top != frame.top || profile->inset[0] <= 0 || profile->inset[0] > MAX_INSET ||
            profile->inset[1] != profile->inset[0] || profile->inset[2] != profile->inset[0])
            goto done;
        bounds = frame;
    }
    else if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))))
        goto done;

    OffsetRect(&bounds, -area.left, -area.top);
    x = (bounds.left + bounds.right) / 2;
    y = (bounds.top + bounds.bottom) / 2;
    screen = GetDC(NULL);
    if (!screen)
        goto done;
    dc = CreateCompatibleDC(screen);
    bitmap = CreateCompatibleBitmap(screen, 512, 384);
    if (dc && bitmap)
    {
        old = SelectObject(dc, bitmap);
        if (old && BitBlt(dc, 0, 0, 512, 384, screen, area.left, area.top, SRCCOPY | CAPTUREBLT))
        {
            trace("%ls at %d dpi, frame %ld x %ld, client %ld x %ld\n", name, GetDeviceCaps(screen, LOGPIXELSX),
                  frame.right - frame.left, frame.bottom - frame.top, client.right - client.left,
                  client.bottom - client.top);
            captured = GetActiveWindow() == hwnd && (GetForegroundWindow() == hwnd) == profile->foreground &&
                       GetPixel(dc, 8, 8) == RGB(255, 255, 255) && GetGValue(GetPixel(dc, x, y)) < 160;
            for (i = 0; i < (LONG)ARRAYSIZE(profile->level[0]); ++i)
            {
                profile->level[0][i] = GetGValue(GetPixel(dc, bounds.left - 1 - i, y));
                profile->level[1][i] = GetGValue(GetPixel(dc, bounds.right + i, y));
                profile->level[2][i] = GetGValue(GetPixel(dc, x, bounds.bottom + i));
            }
        }
        if (old)
            SelectObject(dc, old);
    }
    if (bitmap)
        DeleteObject(bitmap);
    if (dc)
        DeleteDC(dc);
    ReleaseDC(NULL, screen);
done:
    DestroyWindow(hwnd);
    return captured;
}

/* Compare the shapes after scaling each reference segment to the observed
 * darkness. A weaker shadow can otherwise resemble the tail of a stronger one. */
static LONG
ShadowShift(const BYTE *reference, const BYTE *sample, LONG *difference)
{
    LONG shift, i, best = -1, minimum = 0, denominator = 1, total = 0;

    *difference = MAXLONG;
    for (i = 0; i < EDGE_SAMPLES; ++i)
        total += 255 - sample[i];
    if (!total)
        return -1;

    for (shift = 0; shift <= MAX_INSET + 2; ++shift)
    {
        LONG sum = 0, error = 0, raw = 0;

        for (i = 0; i < EDGE_SAMPLES; ++i)
            sum += 255 - reference[shift + i];
        if (!sum)
            continue;
        for (i = 0; i < EDGE_SAMPLES; ++i)
        {
            error += abs((255 - sample[i]) * sum - (255 - reference[shift + i]) * total);
            raw += abs(sample[i] - reference[shift + i]);
        }
        if (best < 0 || (LONGLONG)error * denominator < (LONGLONG)minimum * sum)
        {
            minimum = error;
            denominator = sum;
            best = shift;
            *difference = raw;
        }
    }
    return best;
}

static void
CheckShadowShift(void)
{
    BYTE ramp[MAX_INSET + EDGE_SAMPLES + 2], weaker[EDGE_SAMPLES];
    LONG difference, shift, i;

    for (i = 0; i < (LONG)ARRAYSIZE(ramp); ++i)
        ramp[i] = 255 - 4 * ((LONG)ARRAYSIZE(ramp) - i);
    for (i = 0; i < EDGE_SAMPLES; ++i)
        weaker[i] = 255 - (255 - ramp[i]) / 2;

    shift = ShadowShift(ramp, weaker, &difference);
    ok(shift == 0 && difference > 0, "Half strength alone gave shift %ld, difference %ld\n", shift, difference);
    shift = ShadowShift(ramp, ramp + 8, &difference);
    ok(shift == 8 && !difference, "Eight-pixel translation gave shift %ld, difference %ld\n", shift, difference);
}

START_TEST(shadow_edges)
{
    static const char *sides[] = { "left", "right", "bottom" };
    struct shadow_profile native, custom;
    WNDCLASSW wc = {0};
    HWND back;
    UINT edge;
    BOOL valid;

    CheckShadowShift();
    if (GetSystemMetrics(SM_CXSCREEN) < 512 || GetSystemMetrics(SM_CYSCREEN) < 384)
    {
        skip("The shadow test needs a 512 by 384 desktop\n");
        return;
    }
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"ShadowNative";
    if (!RegisterClassW(&wc))
    {
        ok(FALSE, "Cannot register the native control\n");
        return;
    }
    wc.lpfnWndProc = OwnCaptionProc;
    wc.lpszClassName = L"ShadowCustom";
    if (!RegisterClassW(&wc))
    {
        ok(FALSE, "Cannot register the custom frame\n");
        goto done;
    }
    back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL,
                           WS_POPUP | WS_VISIBLE | SS_WHITERECT, (GetSystemMetrics(SM_CXSCREEN) - 512) / 2,
                           (GetSystemMetrics(SM_CYSCREEN) - 384) / 2, 512, 384, NULL, NULL, wc.hInstance, NULL);
    if (!back)
    {
        ok(FALSE, "Cannot create the shadow background\n");
        goto done;
    }
    UpdateWindow(back);
    valid = CaptureShadow(back, FALSE, &native) && CaptureShadow(back, TRUE, &custom);
    DestroyWindow(back);
    ok(valid, "Cannot capture the restored windows on a white background\n");
    if (!valid)
        goto done;

    if (native.foreground != custom.foreground)
    {
        skip("Foreground changed between shadow captures\n");
        goto done;
    }

    for (edge = 0; edge < ARRAYSIZE(sides); ++edge)
    {
        LONG inset = custom.inset[edge], best, difference;
        const BYTE *reference = native.level[edge];
        const BYTE *sample = custom.level[edge];

        if (reference[0] == 255 && reference[EDGE_SAMPLES - 1] == 255)
        {
            skip("No visible native %s shadow\n", sides[edge]);
            continue;
        }
        ok(reference[0] < reference[EDGE_SAMPLES - 1], "Native %s shadow does not fade out\n", sides[edge]);

        best = ShadowShift(reference, sample, &difference);
        trace("%s inset %ld, best fit %ld, total difference %ld\n", sides[edge], inset, best, difference);
        ok(abs(best - inset) <= 1 && difference <= EDGE_SAMPLES * 2,
           "Custom %s shadow fit %ld for inset %ld, difference %ld\n",
           sides[edge], best, inset, difference);
    }
done:
    UnregisterClassW(L"ShadowCustom", wc.hInstance);
    UnregisterClassW(L"ShadowNative", wc.hInstance);
}
