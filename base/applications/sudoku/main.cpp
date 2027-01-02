/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Application window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "game.h"
#include "resource.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <strsafe.h>
#include <uxtheme.h>
#include <libernt/dwmsettings.h>

namespace Sudoku
{

static const wchar_t ClassName[] = L"LiberNTSudoku";
static const wchar_t SettingsKey[] = L"Software\\LiberNT\\Sudoku";
static const float MinCell = 40, FirstCell = CellSide;
static const UINT_PTR ClockTimer = 1, MotionTimer = 2;

static inline Pixel FromColor(COLORREF color)
{
    return MakePixel(GetRValue(color), GetGValue(color), GetBValue(color));
}

static inline int LumaOf(COLORREF color)
{
    return (GetRValue(color) * 54 + GetGValue(color) * 183 + GetBValue(color) * 19) >> 8;
}

static wchar_t *Family(bool bold)
{
    return const_cast<wchar_t *>(bold ? L"Segoe UI Semibold" : L"Segoe UI");
}

struct FontEntry
{
    int Height;
    bool Bold;
    HFONT Handle;
};

class Window : public Device
{
public:
    explicit Window(HINSTANCE instance);
    ~Window();

    int Run(int show);

    int TextWidth(const wchar_t *text, const Face &face);
    void PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text, const Face &face,
                   Align align, Pixel color);
    const char *IconData(Icon icon, int *size);
    plutovg_font_face_t *NumberFace(bool bold);
    void Text(int id, wchar_t *out, int size);
    void Invalidate(const Box &area);
    void Animate();
    bool Animations();
    void LevelMenu(const Box &anchor);
    bool Confirm();
    int Today();
    uint64_t Seed();

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
    int Message(int text, int title, UINT flags);
    void Command(int command);
    void Key(int key);
    void Tick();
    void PrepareMenu(HMENU menu);
    void SizeLimits(MINMAXINFO *info);
    void FrameFor(float cell, SIZE *size) const;
    void OnSize();
    void OnPaint();
    void LoadTheme();
    void Load();
    void Save();
    void SavePlace();
    void Place(int show);
    HFONT FontFor(const Face &face);

    HINSTANCE m_Instance;
    HWND m_Window;
    HACCEL m_Keys;
    HDC m_Dc;
    HBITMAP m_Bitmap, m_OldBitmap;
    Surface m_Surface;
    HBRUSH m_BarBrush;
    UINT m_Dpi;
    FontEntry m_Fonts[16];
    int m_FontCount;
    plutovg_font_face_t *m_Faces[2];
    bool m_FaceTried[2];
    bool m_TrackingMouse, m_Releasing, m_Moving, m_Busy;
    DWORD m_LastTick;
    LARGE_INTEGER m_Frequency, m_LastFrame;
    uint32_t m_Saved;
    Game m_Game;
};

Window::Window(HINSTANCE instance) :
    m_Instance(instance), m_Window(NULL), m_Keys(NULL), m_Dc(CreateCompatibleDC(NULL)), m_Bitmap(NULL),
    m_OldBitmap(NULL), m_BarBrush(NULL), m_Dpi(96), m_FontCount(0), m_TrackingMouse(false), m_Releasing(false),
    m_Moving(false), m_Busy(false), m_LastTick(GetTickCount()), m_Saved(0), m_Game(this)
{
    ZeroMemory(&m_Surface, sizeof(m_Surface));
    ZeroMemory(m_Faces, sizeof(m_Faces));
    ZeroMemory(m_FaceTried, sizeof(m_FaceTried));
    ZeroMemory(&m_LastFrame, sizeof(m_LastFrame));
    QueryPerformanceFrequency(&m_Frequency);
}

Window::~Window()
{
    for (int i = 0; i < 2; i++)
    {
        if (m_Faces[i])
            plutovg_font_face_destroy(m_Faces[i]);
    }
    if (m_BarBrush)
        DeleteObject(m_BarBrush);
    if (m_Bitmap)
    {
        SelectObject(m_Dc, m_OldBitmap);
        DeleteObject(m_Bitmap);
    }
    DeleteDC(m_Dc);
    for (int i = 0; i < m_FontCount; i++)
        DeleteObject(m_Fonts[i].Handle);
}

HFONT Window::FontFor(const Face &face)
{
    int height = Max(1, (int)(face.Size + 0.5f));

    for (int i = 0; i < m_FontCount; i++)
    {
        if (m_Fonts[i].Height == height && m_Fonts[i].Bold == face.Bold)
            return m_Fonts[i].Handle;
    }
    if (m_FontCount == (int)ARRAYSIZE(m_Fonts))
    {
        DeleteObject(m_Fonts[0].Handle);
        memmove(&m_Fonts[0], &m_Fonts[1], sizeof(m_Fonts) - sizeof(m_Fonts[0]));
        m_FontCount--;
    }
    m_Fonts[m_FontCount].Height = height;
    m_Fonts[m_FontCount].Bold = face.Bold;
    m_Fonts[m_FontCount].Handle = CreateFontW(-height, 0, 0, 0, face.Bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0,
                                              DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, Family(face.Bold));
    return m_Fonts[m_FontCount++].Handle;
}

int Window::TextWidth(const wchar_t *text, const Face &face)
{
    SIZE size = { 0, 0 };
    HGDIOBJ old = SelectObject(m_Dc, FontFor(face));

    GetTextExtentPoint32W(m_Dc, text, lstrlenW(text), &size);
    SelectObject(m_Dc, old);
    return size.cx;
}

void Window::PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text, const Face &face,
                       Align align, Pixel color)
{
    RECT rect = { box.Left, box.Top, box.Right, box.Bottom };
    HGDIOBJ old;

    if (target.Data != m_Surface.Data)
        return;
    SaveDC(m_Dc);
    old = SelectObject(m_Dc, FontFor(face));
    IntersectClipRect(m_Dc, clip.Left, clip.Top, clip.Right, clip.Bottom);
    SetBkMode(m_Dc, TRANSPARENT);
    SetTextColor(m_Dc, RGB(RedOf(color), GreenOf(color), BlueOf(color)));
    DrawTextW(m_Dc, text, -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP |
              (align == Align::Left ? DT_LEFT : align == Align::Right ? DT_RIGHT : DT_CENTER));
    GdiFlush();
    SelectObject(m_Dc, old);
    RestoreDC(m_Dc, -1);
}

const char *Window::IconData(Icon icon, int *size)
{
    HRSRC resource = FindResourceW(m_Instance, MAKEINTRESOURCEW(IDR_ICON_FIRST + (int)icon), (LPCWSTR)RT_RCDATA);
    HGLOBAL data = resource ? LoadResource(m_Instance, resource) : NULL;

    *size = data ? (int)SizeofResource(m_Instance, resource) : 0;
    return data ? (const char *)LockResource(data) : NULL;
}

plutovg_font_face_t *Window::NumberFace(bool bold)
{
    Face face = { 32, bold };
    HGDIOBJ old;
    DWORD size;
    void *data;

    if (m_FaceTried[bold])
        return m_Faces[bold];
    m_FaceTried[bold] = true;
    old = SelectObject(m_Dc, FontFor(face));
    size = GetFontData(m_Dc, 0, 0, NULL, 0);
    data = size && size != GDI_ERROR ? HeapAlloc(GetProcessHeap(), 0, size) : NULL;
    if (data && GetFontData(m_Dc, 0, 0, data, size) == size)
    {
        m_Faces[bold] = plutovg_font_face_load_from_data(data, size, 0,
            [](void *memory) { HeapFree(GetProcessHeap(), 0, memory); }, data);
    }
    else if (data)
        HeapFree(GetProcessHeap(), 0, data);
    SelectObject(m_Dc, old);
    return m_Faces[bold];
}

void Window::Text(int id, wchar_t *out, int size)
{
    out[0] = 0;
    LoadStringW(m_Instance, (UINT)id, out, size);
}

void Window::Invalidate(const Box &area)
{
    RECT rect = { area.Left, area.Top, area.Right, area.Bottom };

    if (m_Window)
        InvalidateRect(m_Window, &rect, FALSE);
}

void Window::Animate()
{
    if (m_Moving || !m_Window)
        return;
    m_Moving = SetTimer(m_Window, MotionTimer, USER_TIMER_MINIMUM, NULL) != 0;
    QueryPerformanceCounter(&m_LastFrame);
}

bool Window::Animations()
{
    BOOL enabled = TRUE;

    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return m_Window && enabled;
}

int Window::Today()
{
    SYSTEMTIME now;
    FILETIME time;
    ULARGE_INTEGER value;

    GetLocalTime(&now);
    SystemTimeToFileTime(&now, &time);
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return (int)(value.QuadPart / 864000000000ULL) - 134774;
}

uint64_t Window::Seed()
{
    LARGE_INTEGER counter;
    FILETIME time;

    QueryPerformanceCounter(&counter);
    GetSystemTimeAsFileTime(&time);
    return (uint64_t)counter.QuadPart ^ (uint64_t)time.dwLowDateTime << 24 ^ time.dwHighDateTime;
}

int Window::Message(int text, int title, UINT flags)
{
    wchar_t caption[64], body[1024];
    int result;

    Text(title, caption, ARRAYSIZE(caption));
    Text(text, body, ARRAYSIZE(body));
    m_Busy = true;
    result = MessageBoxW(m_Window, body, caption, flags);
    m_Busy = false;
    m_LastTick = GetTickCount();
    return result;
}

bool Window::Confirm()
{
    return Message(IDS_LEAVE_TEXT, IDS_LEAVE, MB_OKCANCEL | MB_ICONQUESTION) == IDOK;
}

void Window::PrepareMenu(HMENU menu)
{
    for (int i = GetMenuItemCount(menu) - 1; i >= 0; i--)
    {
        UINT id = GetMenuItemID(menu, i);
        if (GetSubMenu(menu, i))
            PrepareMenu(GetSubMenu(menu, i));
        if (!id || id == (UINT)-1)
            continue;
        EnableMenuItem(menu, (UINT)i, MF_BYPOSITION | (m_Game.Enabled((int)id) ? MF_ENABLED : MF_GRAYED));
        CheckMenuItem(menu, (UINT)i, MF_BYPOSITION | (m_Game.Checked((int)id) ? MF_CHECKED : MF_UNCHECKED));
    }
}

void Window::LevelMenu(const Box &anchor)
{
    HMENU bar = LoadMenuW(m_Instance, MAKEINTRESOURCEW(IDM_LEVEL));
    POINT at = { anchor.Left, anchor.Bottom };
    UINT command;

    if (!bar)
        return;
    ClientToScreen(m_Window, &at);
    command = (UINT)TrackPopupMenuEx(GetSubMenu(bar, 0), TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, at.x, at.y,
                                     m_Window, NULL);
    DestroyMenu(bar);
    if (command)
        PostMessageW(m_Window, WM_COMMAND, command, 0);
}

void Window::Command(int command)
{
    wchar_t title[64], about[96];

    switch (command)
    {
        case CMD_EXIT:
            PostMessageW(m_Window, WM_CLOSE, 0, 0);
            break;
        case CMD_HOW:
            Message(IDS_HOW_TEXT, IDS_HOW, MB_OK);
            break;
        case CMD_ABOUT:
            Text(IDS_TITLE, title, ARRAYSIZE(title));
            Text(IDS_ABOUT, about, ARRAYSIZE(about));
            m_Busy = true;
            ShellAboutW(m_Window, title, about, LoadIconW(m_Instance, MAKEINTRESOURCEW(IDI_SUDOKU)));
            m_Busy = false;
            m_LastTick = GetTickCount();
            break;
        default:
            m_Game.Command(command);
            break;
    }
}

void Window::Key(int key)
{
    bool control = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    int across = key == VK_RIGHT ? 1 : key == VK_LEFT ? -1 : 0, down = key == VK_DOWN ? 1 : key == VK_UP ? -1 : 0;

    if (across || down)
    {
        if (control)
            m_Game.Rotate(across * -4.0f, down * 4.0f);
        else
            m_Game.Move(across, down);
    }
    else if (key >= '1' && key <= '9')
        m_Game.Number(key - '0', control || (shift && MapVirtualKeyW((UINT)key, MAPVK_VK_TO_CHAR) == (UINT)key));
    else if (key >= VK_NUMPAD1 && key <= VK_NUMPAD9)
        m_Game.Number(key - VK_NUMPAD0, control);
    else if (key == '0' || key == VK_NUMPAD0)
        m_Game.Command(CMD_ERASE);
    else if ((key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN) && m_Game.Paused())
        m_Game.Pause(false);
}

void Window::Tick()
{
    DWORD now = GetTickCount(), passed = now - m_LastTick;

    m_LastTick = now;
    if (!m_Busy && !IsIconic(m_Window))
        m_Game.Clock(Min<DWORD>(passed, 2000));
    if (m_Game.Version() != m_Saved)
        Save();
}

void Window::FrameFor(float cell, SIZE *size) const
{
    RECT frame = { 0, 0, 0, 0 };
    int width, height;

    Game::SizeFor(cell * m_Dpi / 96, m_Dpi / 96.0f, &width, &height);
    frame.right = width;
    frame.bottom = height;
    AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, TRUE, 0, m_Dpi);
    size->cx = frame.right - frame.left;
    size->cy = frame.bottom - frame.top;
}

static RECT WorkArea(HMONITOR monitor)
{
    MONITORINFO info = { sizeof(info) };

    if (!GetMonitorInfoW(monitor, &info))
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &info.rcWork, 0);
    return info.rcWork;
}

static void FitDesktop(RECT *window)
{
    RECT desk = WorkArea(MonitorFromRect(window, MONITOR_DEFAULTTONEAREST));
    LONG width = Min(window->right - window->left, desk.right - desk.left);
    LONG height = Min(window->bottom - window->top, desk.bottom - desk.top);

    window->left = Clamp(window->left, desk.left, desk.right - width);
    window->top = Clamp(window->top, desk.top, desk.bottom - height);
    window->right = window->left + width;
    window->bottom = window->top + height;
}

void Window::SizeLimits(MINMAXINFO *info)
{
    RECT desk = WorkArea(MonitorFromWindow(m_Window, MONITOR_DEFAULTTONEAREST));
    SIZE least;

    FrameFor(MinCell, &least);
    info->ptMinTrackSize.x = Min(least.cx, desk.right - desk.left);
    info->ptMinTrackSize.y = Min(least.cy, desk.bottom - desk.top);
}

void Window::OnSize()
{
    BITMAPINFO info;
    RECT client;
    void *bits = NULL;
    HBITMAP bitmap;

    GetClientRect(m_Window, &client);
    if (client.right < 1 || client.bottom < 1)
        return;
    if (client.right != m_Surface.Width || client.bottom != m_Surface.Height)
    {
        ZeroMemory(&info, sizeof(info));
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = client.right;
        info.bmiHeader.biHeight = -client.bottom;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        bitmap = CreateDIBSection(m_Dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!bitmap)
            return;
        if (m_Bitmap)
        {
            SelectObject(m_Dc, bitmap);
            DeleteObject(m_Bitmap);
        }
        else
            m_OldBitmap = (HBITMAP)SelectObject(m_Dc, bitmap);
        m_Bitmap = bitmap;
        m_Surface.Data = (Pixel *)bits;
        m_Surface.Width = client.right;
        m_Surface.Height = client.bottom;
    }
    m_Game.Resize(client.right, client.bottom, m_Dpi / 96.0f);
}

void Window::OnPaint()
{
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(m_Window, &paint);
    Box area = { paint.rcPaint.left, paint.rcPaint.top, paint.rcPaint.right, paint.rcPaint.bottom };

    if (m_Surface.Data && !area.Empty())
    {
        m_Game.Paint(m_Surface, area);
        GdiFlush();
        BitBlt(dc, area.Left, area.Top, area.Width(), area.Height(), m_Dc, area.Left, area.Top, SRCCOPY);
    }
    EndPaint(m_Window, &paint);
}

void Window::LoadTheme()
{
    COLORREF base;
    HBRUSH bar = m_BarBrush;
    MENUINFO info;
    INT opacity;

    if (!DwmSettingsLoadShellMaterial(DWM_COLOR_SCHEME_DARK, &base, &opacity))
        base = RGB(28, 32, 40);
    m_Game.SetTheme(FromColor(base), FromColor(GetSysColor(COLOR_HIGHLIGHT)));
    m_BarBrush = CreateSolidBrush(base);
    ZeroMemory(&info, sizeof(info));
    info.cbSize = sizeof(info);
    info.fMask = MIM_BACKGROUND;
    info.hbrBack = LumaOf(GetSysColor(COLOR_MENUTEXT)) >= LumaOf(base) + 120 ? m_BarBrush : NULL;
    SetMenuInfo(GetMenu(m_Window), &info);
    DrawMenuBar(m_Window);
    if (bar)
        DeleteObject(bar);
}

void Window::Load()
{
    static const DWORD Defaults[] = { 0, 1, 0, (DWORD)-16, 54, 100, (DWORD)Level::Easy };
    wchar_t wide[Board::TextSize];
    char text[Board::TextSize];
    DWORD values[ARRAYSIZE(Defaults)], size = sizeof(values), length = 0;
    Settings settings;
    Records records;

    if (RegGetValueW(HKEY_CURRENT_USER, SettingsKey, L"Settings", RRF_RT_REG_BINARY, NULL, values, &size) !=
        ERROR_SUCCESS || size != sizeof(values) || values[6] >= (DWORD)Level::Count)
        CopyMemory(values, Defaults, sizeof(values));
    settings.Solid = values[0] != 0;
    settings.Related = values[1] != 0;
    settings.Mistakes = values[2] != 0;
    settings.Yaw = (int)values[3];
    settings.Pitch = (int)values[4];
    settings.Zoom = (int)values[5];
    settings.Last = (Level)values[6];
    size = sizeof(records);
    if (RegGetValueW(HKEY_CURRENT_USER, SettingsKey, L"Records", RRF_RT_REG_BINARY, NULL, &records, &size) !=
        ERROR_SUCCESS || size != sizeof(records))
        ZeroMemory(&records, sizeof(records));
    size = sizeof(wide);
    if (RegGetValueW(HKEY_CURRENT_USER, SettingsKey, L"Game", RRF_RT_REG_SZ, NULL, wide, &size) == ERROR_SUCCESS)
    {
        for (; wide[length]; length++)
            text[length] = wide[length] < 128 ? (char)wide[length] : '?';
    }
    text[length] = 0;
    m_Game.Open(text, settings, records);
    m_Saved = m_Game.Version();
}

void Window::Save()
{
    const Settings &settings = m_Game.Options();
    DWORD values[] = { settings.Solid, settings.Related, settings.Mistakes, (DWORD)settings.Yaw, (DWORD)settings.Pitch,
                       (DWORD)settings.Zoom, (DWORD)settings.Last };
    wchar_t wide[Board::TextSize];
    char text[Board::TextSize];
    DWORD length = 0;
    HKEY key;

    m_Saved = m_Game.Version();
    if (RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKey, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    m_Game.Save(text);
    for (; text[length]; length++)
        wide[length] = (wchar_t)text[length];
    wide[length] = 0;
    RegSetValueExW(key, L"Game", 0, REG_SZ, (const BYTE *)wide, (length + 1) * sizeof(wchar_t));
    RegSetValueExW(key, L"Settings", 0, REG_BINARY, (const BYTE *)values, sizeof(values));
    RegSetValueExW(key, L"Records", 0, REG_BINARY, (const BYTE *)&m_Game.Results(), sizeof(Records));
    RegCloseKey(key);
}

void Window::SavePlace()
{
    WINDOWPLACEMENT placement = { sizeof(placement) };

    if (GetWindowPlacement(m_Window, &placement))
        RegSetKeyValueW(HKEY_CURRENT_USER, SettingsKey, L"Window", REG_BINARY, &placement, sizeof(placement));
}

void Window::Place(int show)
{
    WINDOWPLACEMENT placement;
    DWORD size = sizeof(placement);
    SIZE frame;
    RECT place;

    if (RegGetValueW(HKEY_CURRENT_USER, SettingsKey, L"Window", RRF_RT_REG_BINARY, NULL, &placement, &size) ==
        ERROR_SUCCESS && size == sizeof(placement) && placement.length == sizeof(placement) &&
        MonitorFromRect(&placement.rcNormalPosition, MONITOR_DEFAULTTONULL))
    {
        if (show != SW_SHOWNORMAL && show != SW_SHOWDEFAULT)
            placement.showCmd = (UINT)show;
        else if (placement.showCmd != SW_SHOWMAXIMIZED)
            placement.showCmd = SW_SHOWNORMAL;
        FitDesktop(&placement.rcNormalPosition);
        SetWindowPlacement(m_Window, &placement);
        return;
    }
    GetWindowRect(m_Window, &place);
    RECT desk = WorkArea(MonitorFromWindow(m_Window, MONITOR_DEFAULTTONEAREST));
    FrameFor(FirstCell, &frame);
    for (float cell = FirstCell; cell > MinCell && (frame.cx > desk.right - desk.left ||
                                                    frame.cy > desk.bottom - desk.top);)
        FrameFor(--cell, &frame);
    place.left = desk.left + (desk.right - desk.left - frame.cx) / 2;
    place.top = desk.top + (desk.bottom - desk.top - frame.cy) / 2;
    place.right = place.left + frame.cx;
    place.bottom = place.top + frame.cy;
    FitDesktop(&place);
    SetWindowPos(m_Window, NULL, place.left, place.top, place.right - place.left, place.bottom - place.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(m_Window, show);
}

LRESULT Window::Handle(UINT message, WPARAM wParam, LPARAM lParam)
{
    float x = (float)GET_X_LPARAM(lParam), y = (float)GET_Y_LPARAM(lParam);

    switch (message)
    {
        case WM_CREATE:
        {
            BOOL dark = TRUE;
            m_Dpi = GetDpiForWindow(m_Window);
            DwmSetWindowAttribute(m_Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            LoadTheme();
            Load();
            m_LastTick = GetTickCount();
            SetTimer(m_Window, ClockTimer, 200, NULL);
            return 0;
        }

        case WM_GETMINMAXINFO:
            SizeLimits((MINMAXINFO *)lParam);
            return 0;

        case WM_DPICHANGED:
        {
            const RECT *rect = (const RECT *)lParam;
            m_Dpi = HIWORD(wParam);
            SetWindowPos(m_Window, NULL, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            OnSize();
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
                OnSize();
            else if (m_Game.State().Touched())
                m_Game.Pause(true);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            OnPaint();
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && (HWND)wParam == m_Window)
            {
                POINT at;
                GetCursorPos(&at);
                ScreenToClient(m_Window, &at);
                SetCursor(LoadCursorW(NULL, m_Game.HitTest((float)at.x, (float)at.y).Id == Part::Space ? IDC_SIZEALL :
                                      IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
            SetFocus(m_Window);
            if (message == WM_LBUTTONDBLCLK)
                m_Game.DoubleClick(x, y);
            m_Game.PointerDown(x, y, message == WM_RBUTTONDOWN);
            if (m_Game.Dragging())
                SetCapture(m_Window);
            return 0;

        case WM_MOUSEMOVE:
            if (!m_TrackingMouse)
            {
                TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, m_Window, 0 };
                m_TrackingMouse = TrackMouseEvent(&track) != FALSE;
            }
            m_Game.PointerMove(x, y);
            return 0;

        case WM_MOUSELEAVE:
            m_TrackingMouse = false;
            m_Game.PointerLeave();
            return 0;

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            if (GetCapture() == m_Window)
            {
                m_Releasing = true;
                ReleaseCapture();
                m_Releasing = false;
            }
            m_Game.PointerUp(x, y);
            return 0;

        case WM_CAPTURECHANGED:
            if (!m_Releasing)
                m_Game.PointerCancel();
            return 0;

        case WM_MOUSEWHEEL:
        {
            POINT at = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(m_Window, &at);
            m_Game.Wheel((float)at.x, (float)at.y, GET_WHEEL_DELTA_WPARAM(wParam) / (float)WHEEL_DELTA);
            return 0;
        }

        case WM_KEYDOWN:
            Key((int)wParam);
            return 0;

        case WM_INITMENUPOPUP:
            if (HIWORD(lParam))
                break;
            PrepareMenu((HMENU)wParam);
            return 0;

        case WM_TIMER:
            if (wParam == ClockTimer)
                Tick();
            else if (wParam == MotionTimer)
            {
                LARGE_INTEGER now;
                QueryPerformanceCounter(&now);
                LONGLONG passed = (now.QuadPart - m_LastFrame.QuadPart) * 1000 / m_Frequency.QuadPart;
                if (passed < 1)
                    return 0;
                m_LastFrame = now;
                if (!m_Game.Animate((uint32_t)Min<LONGLONG>(passed, 60)))
                {
                    KillTimer(m_Window, MotionTimer);
                    m_Moving = false;
                }
            }
            return 0;

        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
            LoadTheme();
            break;

        case WM_COMMAND:
            if (!lParam)
                Command((int)LOWORD(wParam));
            return 0;

        case WM_ENDSESSION:
            if (wParam)
                Save();
            return 0;

        case WM_CLOSE:
            if (!IsWindowEnabled(m_Window))
            {
                SetForegroundWindow(GetLastActivePopup(m_Window));
                return 0;
            }
            Save();
            SavePlace();
            DestroyWindow(m_Window);
            return 0;

        case WM_DESTROY:
            KillTimer(m_Window, ClockTimer);
            KillTimer(m_Window, MotionTimer);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(m_Window, message, wParam, lParam);
}

LRESULT CALLBACK Window::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    Window *self = (Window *)GetWindowLongPtrW(window, GWLP_USERDATA);

    if (message == WM_NCCREATE)
    {
        self = (Window *)((CREATESTRUCTW *)lParam)->lpCreateParams;
        self->m_Window = window;
        self->m_Dpi = GetDpiForWindow(window);
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)self);
    }
    if (!self)
        return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_NCDESTROY)
    {
        LRESULT result = DefWindowProcW(window, message, wParam, lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        self->m_Window = NULL;
        return result;
    }
    return self->Handle(message, wParam, lParam);
}

int Window::Run(int show)
{
    typedef int (WINAPI *PreferredAppModeProc)(int);
    PreferredAppModeProc setMode = (PreferredAppModeProc)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"),
                                                                       MAKEINTRESOURCEA(135));
    WNDCLASSEXW info;
    wchar_t title[64];
    MSG message;

    if (setMode)
        setMode(2);
    ZeroMemory(&info, sizeof(info));
    info.cbSize = sizeof(info);
    info.style = CS_DBLCLKS;
    info.lpfnWndProc = WindowProc;
    info.hInstance = m_Instance;
    info.hIcon = LoadIconW(m_Instance, MAKEINTRESOURCEW(IDI_SUDOKU));
    info.hIconSm = (HICON)LoadImageW(m_Instance, MAKEINTRESOURCEW(IDI_SUDOKU), IMAGE_ICON,
                                     GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    info.lpszClassName = ClassName;
    if (!RegisterClassExW(&info))
        return 1;
    Text(IDS_TITLE, title, ARRAYSIZE(title));
    m_Keys = LoadAcceleratorsW(m_Instance, MAKEINTRESOURCEW(IDA_KEYS));
    if (!CreateWindowExW(0, ClassName, title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                         CW_USEDEFAULT, NULL, LoadMenuW(m_Instance, MAKEINTRESOURCEW(IDM_MAIN)), m_Instance, this))
        return 1;
    Place(show);
    UpdateWindow(m_Window);
    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        if (message.hwnd == m_Window && TranslateAcceleratorW(m_Window, m_Keys, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return (int)message.wParam;
}

}

#if DBG
extern "C" int SelfTest();
#endif

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_STANDARD_CLASSES };

#if DBG
    int failed = SelfTest();
    if (failed >= 0)
        return failed;
#endif

    InitCommonControlsEx(&controls);
    Sudoku::Window window(instance);
    return window.Run(show);
}
