/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Glass Explorer frame for themes that name the aerostart launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define CABINET_AERO_BORDER 8
#define CABINET_AERO_HEAD 65
#define CABINET_AERO_COMMANDS 31
#define CABINET_AERO_DETAILS 53
#define CABINET_AERO_FIELD 24
#define CABINET_AERO_HEAD_PROP L"LiberNTCabinetHead"
#define CABINET_AERO_INACTIVE_PROP L"LiberNTCabinetInactive"
#define CABINET_AERO_BACK RGB(0xFC, 0xFC, 0xFC)
#define CABINET_AERO_NIGHT_INK RGB(0xEA, 0xF2, 0xFF)
#define CABINET_AERO_NIGHT_LABEL RGB(0xA9, 0xB9, 0xD2)
#define CABINET_AERO_LINE RGB(0xD6, 0xE5, 0xF5)

BOOL CabinetAeroActive();
BOOL CabinetIsComputer(PCIDLIST_ABSOLUTE pidl);
BOOL CabinetAeroWindowActive(HWND hwnd);

class CabinetAeroSurface
{
public:
    CabinetAeroSurface(HWND hwnd, const RECT &rc);
    ~CabinetAeroSurface();

    BOOL Valid() const { return m_Bits != NULL; }
    HDC Dc() const { return m_Dc; }
    void Glass();
    void White();
    void Field(int top, BOOL focus, int separator);
    void Travel(BOOL back, BOOL forward, BOOL recent, UINT hot, UINT pressed);
    void Triangle(int x, int y, int size, BOOL down, COLORREF color);
    void Refresh(int x, int y);
    void Magnifier(int x, int y);
    void Drop(int x, int y);
    void Night(const RECT &rc, BOOL details);
    void Button(const RECT &rc, BOOL pressed);
    void Arrow(int x, int y, COLORREF color);
    void Text(HFONT font, const RECT &rc, UINT format, PCWSTR text, COLORREF color);
    void Icon(HICON icon, int x, int y, int size);
    void KeyInto(CabinetAeroSurface &target);
    void Present(HWND target);
    void Present(HDC dc);

private:
    struct PIXEL
    {
        float R, G, B, A;
    };

    PIXEL Read(int x, int y) const;
    void Write(int x, int y, const PIXEL &pixel);
    static void Over(PIXEL &pixel, float r, float g, float b, float a);
    static void Over(PIXEL &pixel, COLORREF color, float a);
    void Disc(float cx, float cy, BOOL enabled, BOOL left, int light);

    HWND m_hwnd, m_Root;
    HDC m_Dc;
    HBITMAP m_Bitmap;
    HGDIOBJ m_Old;
    DWORD *m_Bits;
    RECT m_Rect;
    POINT m_Origin;
    int m_Width, m_Height, m_Dpi;
};

void CabinetAeroSelection(HDC dc, const RECT &rc, BOOL hot, COLORREF back);
