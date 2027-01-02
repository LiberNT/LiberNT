/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test a title bar without a color
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

static HRESULT
SetColor(HWND Window, DWORD Attribute, DWORD Color)
{
    return DwmSetWindowAttribute(Window, Attribute, &Color, sizeof(Color));
}

START_TEST(caption_none)
{
    static const DWORD Refused[] = { 0x01112233, 0xFF112233, 0x80000000, 0xFFFFFFFD };
    HWND Window;
    ULONG i;

    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 100, 100, 500, 300, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;

    ok_hex(SetColor(Window, DWMWA_BORDER_COLOR, DWMWA_COLOR_NONE), S_OK);
    ok_hex(SetColor(Window, DWMWA_CAPTION_COLOR, DWMWA_COLOR_NONE), S_OK);
    ok_hex(SetColor(Window, DWMWA_TEXT_COLOR, DWMWA_COLOR_NONE), E_INVALIDARG);
    ok_hex(SetColor(Window, DWMWA_CAPTION_COLOR, DWMWA_COLOR_DEFAULT), S_OK);
    for (i = 0; i < ARRAYSIZE(Refused); i++)
        ok_hex(SetColor(Window, DWMWA_CAPTION_COLOR, Refused[i]), E_INVALIDARG);
    DestroyWindow(Window);
}
