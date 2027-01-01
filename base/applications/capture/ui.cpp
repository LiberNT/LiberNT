/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Colors, controls and the window they live in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ui.h"
#include "resource.h"

#include <assert.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <strsafe.h>
#include <libernt/dwmsettings.h>

namespace Capture
{

Theme Colors;

static Pixel FromColor(COLORREF color)
{
    return Rgb(GetRValue(color), GetGValue(color), GetBValue(color));
}

void LoadTheme()
{
    COLORREF base = RGB(28, 32, 40);
    Pixel white = Rgb(255, 255, 255), black = Rgb(0, 0, 0), tint = white;
    INT opacity;
    int most;

    if (!DwmSettingsLoadShellMaterial(DWM_COLOR_SCHEME_DARK, &base, &opacity))
        base = RGB(28, 32, 40);
    Colors.Base = FromColor(base);
    Colors.Accent = Mix(FromColor(GetSysColor(COLOR_HIGHLIGHT)), white, 0.42f);
    most = Max(RedOf(Colors.Base), Max(GreenOf(Colors.Base), BlueOf(Colors.Base)));
    if (most)
        tint = Rgb(RedOf(Colors.Base) * 255 / most, GreenOf(Colors.Base) * 255 / most, BlueOf(Colors.Base) * 255 / most);
    Colors.Deep = Mix(Colors.Base, black, 0.3f);
    Colors.Field = Mix(Colors.Base, tint, 0.07f);
    Colors.Hover = Mix(Colors.Base, tint, 0.14f);
    Colors.Line = Mix(Colors.Base, tint, 0.17f);
    Colors.Selected = Mix(Colors.Base, FromColor(GetSysColor(COLOR_HIGHLIGHT)), 0.45f);
    Colors.Text = Mix(Colors.Base, white, 0.95f);
    Colors.Faint = Mix(Colors.Base, white, 0.66f);
    Colors.OnAccent = Mix(Colors.Base, black, 0.4f);
    Colors.Red = Rgb(196, 43, 28);
    Colors.RedHover = Rgb(214, 62, 46);
}

const wchar_t *Str(int id)
{
    static const wchar_t *texts[STR_LAST - STR_FIRST];
    static const wchar_t none[] = L"";
    const wchar_t *held;
    wchar_t *copy;
    int length;

    if (id < STR_FIRST || id >= STR_LAST)
        return none;
    if (!texts[id - STR_FIRST])
    {
        length = LoadStringW(GetModuleHandleW(NULL), (UINT)id, (wchar_t *)&held, 0);
        copy = length > 0 ? (wchar_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (length + 1) * sizeof(*copy)) : NULL;
        if (!copy)
            return none;
        CopyMemory(copy, held, length * sizeof(*copy));
        texts[id - STR_FIRST] = copy;
    }
    return texts[id - STR_FIRST];
}

UI::UI() : Scale(1), Hot(0), Active(0), Focus(0), Again(false), ShowFocus(false), Tip(NULL), m_Count(0)
{
    ZeroMemory(&In, sizeof(In));
    ZeroMemory(&TipBox, sizeof(TipBox));
}

void UI::Start(Bitmap &target, const Input &input, float scale)
{
    In = input;
    Scale = scale;
    Hot = 0;
    Tip = NULL;
    Again = false;
    m_Count = 0;
    if (!In.Down && !In.Released)
        Active = 0;
    if (In.Pressed)
        ShowFocus = false;
    Begin(target);
    Canvas::Fill(target.Bounds(), Colors.Base);
}

void UI::Finish()
{
    if (In.Key == VK_TAB && m_Count)
    {
        int at = -1;
        for (int i = 0; i < m_Count; i++)
        {
            if (m_Order[i] == Focus)
                at = i;
        }
        at = In.Shift ? (at <= 0 ? m_Count - 1 : at - 1) : (at + 1) % m_Count;
        Focus = m_Order[at];
        ShowFocus = Again = true;
    }
    if (In.Released)
        Active = 0;
    End();
}

bool UI::Over(const Box &box) const
{
    return box.Holds(In.X, In.Y) && Clip().Holds(In.X, In.Y);
}

bool UI::Click(int id, const Box &box, bool focus)
{
    bool clicked = false;

    if (focus && m_Count < (int)ARRAYSIZE(m_Order))
        m_Order[m_Count++] = id;
    if (Over(box) && (!Active || Active == id))
    {
        Hot = id;
        if (In.Pressed)
            Active = Focus = id;
        clicked = In.Released && Active == id;
    }
    if (focus && ShowFocus && Focus == id)
    {
        Box ring = Inset(box, -S(2));
        Frame(ring, (float)S(6), (float)Max(1, S(2)), Colors.Text);
        if (In.Key == VK_SPACE || In.Key == VK_RETURN)
        {
            In.Key = 0;
            clicked = true;
        }
    }
    Again = Again || clicked;
    return clicked;
}

bool UI::Drag(int id, const Box &box)
{
    if (Over(box) && !Active)
    {
        Hot = id;
        if (In.Pressed)
            Active = Focus = id;
    }
    return Active == id;
}

void UI::Label(const Box &box, const wchar_t *text, Align align, bool faint, bool bold, float size)
{
    Text(text, box, size * Scale, bold, align, faint ? Colors.Faint : Colors.Text);
}

int UI::ButtonWidth(Icon icon, const wchar_t *text)
{
    int width = S(text && *text ? 20 : 10) + (icon != Icon::None ? S(18) : 0);

    if (text && *text)
        width += Wide(text) + (icon != Icon::None ? S(8) : 0);
    return width;
}

bool UI::Button(int id, const Box &box, Icon icon, const wchar_t *text, Look look, bool enabled, const wchar_t *tip)
{
    bool clicked = enabled && Click(id, box), hot = enabled && Hot == id, bold = look == Look::Danger;
    Pixel back = look == Look::Primary ? Colors.Accent : look == Look::Danger ? Colors.Red :
                 look == Look::Chosen ? Colors.Selected : look == Look::Panel ? Colors.Field : Colors.Base;
    Pixel front = !enabled ? Mix(Colors.Base, Colors.Faint, 0.45f) : look == Look::Primary ? Colors.OnAccent :
                  look == Look::Danger ? Rgb(255, 255, 255) : Colors.Text;
    float radius = (float)S(3), glyph = 18 * Scale;
    int width = 0, left;

    if (hot)
        back = look == Look::Danger ? Colors.RedHover : look == Look::Primary || look == Look::Chosen ?
               Mix(back, Rgb(255, 255, 255), 0.12f) : Colors.Hover;
    if (hot && Active == id)
        back = Mix(back, Rgb(0, 0, 0), 0.15f);
    if ((look != Look::Plain && look != Look::Clear) || hot)
        Round(box, radius, back);
    if (text && *text)
        width = Wide(text, bold);
    left = box.Left + Max(0, (box.Width() - width - (icon != Icon::None ? (int)glyph + (width ? S(8) : 0) : 0)) / 2);
    if (icon != Icon::None)
    {
        Glyph(icon, MakeBox(left, box.Top, (int)glyph, box.Height()), glyph, front);
        left += (int)glyph + S(8);
    }
    if (width)
    {
        Box place = { left, box.Top, box.Right - S(2), box.Bottom };
        Text(text, place, TextSize * Scale, bold, Align::Left, front);
    }
    if (tip && Over(box))
    {
        Tip = tip;
        TipBox = box;
    }
    return clicked;
}

bool UI::Tabs(int id, const Box &row, const int *names, int count, int &chosen)
{
    int left = row.Left;
    bool changed = false;

    for (int i = 0; i < count; i++)
    {
        Box tab = MakeBox(left, row.Top, Wide(Str(names[i]), true), row.Height());
        if (Click(id + i, tab))
        {
            changed = chosen != i;
            chosen = i;
        }
        Label(tab, Str(names[i]), Align::Left, chosen != i && Hot != id + i, chosen == i);
        if (chosen == i)
            Fill(MakeBox(tab.Left, tab.Bottom - S(2), tab.Width(), S(2)), Colors.Accent);
        left = tab.Right + S(14);
    }
    return changed;
}

bool UI::Toggle(int id, const Box &row, const wchar_t *text, bool &value)
{
    Box mark = MakeBox(row.Left, row.Top + (row.Height() - S(14)) / 2, S(14), S(14));
    bool clicked = Click(id, row);

    if (clicked)
        value = !value;
    Round(mark, (float)S(2), value ? Hot == id ? Mix(Colors.Accent, Colors.Text, 0.2f) : Colors.Accent : Colors.Field);
    if (value)
        Glyph(Icon::Check, mark, 12 * Scale, Colors.OnAccent);
    else
        Frame(mark, (float)S(2), 1, Hot == id ? Colors.Text : Colors.Faint);
    Label(MakeBox(mark.Right + S(8), row.Top, row.Right - mark.Right - S(8), row.Height()), text);
    return clicked;
}

bool UI::Track(int id, const Box &box, float &value)
{
    float radius = 5 * Scale, middle = (box.Top + box.Bottom) / 2.0f, from = box.Left + radius, to = box.Right - radius;
    int thick = S(2);
    bool held = Drag(id, box), changed = false;
    float old = value;

    if (m_Count < (int)ARRAYSIZE(m_Order))
        m_Order[m_Count++] = id;
    if (held)
        value = Clamp((In.X - from) / Max(1.0f, to - from), 0.0f, 1.0f);
    if (ShowFocus && Focus == id)
    {
        Frame(Inset(box, -S(2)), (float)S(6), (float)Max(1, S(2)), Colors.Text);
        if (In.Key == VK_LEFT || In.Key == VK_RIGHT)
        {
            value = Clamp(value + (In.Key == VK_LEFT ? -0.05f : 0.05f), 0.0f, 1.0f);
            In.Key = 0;
        }
    }
    changed = value != old;
    int at = (int)(from + (to - from) * value);
    Fill(MakeBox((int)from, (int)middle - thick / 2, (int)(to - from), thick), Colors.Line);
    Fill(MakeBox((int)from, (int)middle - thick / 2, at - (int)from, thick), Colors.Accent);
    Circle((float)at, middle, Hot == id || held ? radius + 1 : radius, Rgb(255, 255, 255));
    Again = Again || changed;
    return changed;
}

bool UI::Slider(int id, const Box &row, const wchar_t *text, const wchar_t *shown, float &value)
{
    Label(row, text, Align::Left, true);
    Label(row, shown, Align::Right);
    return Track(id, MakeBox(row.Left + S(74), row.Top, row.Width() - S(74 + 44), row.Height()), value);
}

void UI::Meter(const Box &box, float level)
{
    Fill(box, Colors.Line);
    Fill(MakeBox(box.Left, box.Top, (int)(box.Width() * Clamp(level, 0.0f, 1.0f)), box.Height()), Green);
}

bool UI::Pick(int id, const Box &row, const wchar_t *text, const wchar_t *shown)
{
    Box box = { row.Left + S(78), row.Top + S(1), row.Right, row.Bottom - S(1) };
    bool clicked = Click(id, box);

    Label(row, text, Align::Left, true);
    Round(box, (float)S(3), Hot == id ? Colors.Hover : Colors.Field);
    Label(MakeBox(box.Left + S(7), box.Top, box.Width() - S(26), box.Height()), shown);
    Glyph(Icon::Down, MakeBox(box.Right - S(18), box.Top, S(12), box.Height()), 12 * Scale, Colors.Faint);
    if (clicked)
        PickBox = box;
    return clicked;
}

RECT WorkArea(HWND window)
{
    MONITORINFO info = { sizeof(info) };
    POINT at;

    GetCursorPos(&at);
    if (!GetMonitorInfoW(window ? MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) :
                                  MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &info))
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &info.rcWork, 0);
    return info.rcWork;
}

void FitDesktop(RECT *place)
{
    MONITORINFO info = { sizeof(info) };
    LONG width, height;

    if (!GetMonitorInfoW(MonitorFromRect(place, MONITOR_DEFAULTTONEAREST), &info))
        return;
    width = Min(place->right - place->left, info.rcWork.right - info.rcWork.left);
    height = Min(place->bottom - place->top, info.rcWork.bottom - info.rcWork.top);
    place->left = Clamp(place->left, info.rcWork.left, info.rcWork.right - width);
    place->top = Clamp(place->top, info.rcWork.top, info.rcWork.bottom - height);
    place->right = place->left + width;
    place->bottom = place->top + height;
}

int Window::Working;
HWND Window::Reaper;

Window::Window() : m_Window(NULL), m_Dpi(96), m_Tip(NULL), m_Tracking(false), m_Drawing(false), m_Action(0), m_Index(0)
{
    ZeroMemory(&m_Input, sizeof(m_Input));
    m_Input.X = m_Input.Y = -1;
    m_TipText[0] = 0;
}

Window::~Window()
{
    if (m_Window)
        DestroyWindow(m_Window);
}

bool Window::Create(const wchar_t *title, DWORD style, DWORD extended, const RECT &place, HWND owner)
{
    static ATOM popup, frame;
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSEXW info;
    BOOL dark = TRUE;

    if (!frame)
    {
        ZeroMemory(&info, sizeof(info));
        info.cbSize = sizeof(info);
        info.style = CS_DBLCLKS;
        info.lpfnWndProc = Proc;
        info.hInstance = instance;
        info.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_CAPTURE));
        info.hIconSm = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(IDI_CAPTURE), IMAGE_ICON,
                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        info.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        info.lpszClassName = L"LiberNTCapture";
        frame = RegisterClassExW(&info);
        info.style |= CS_DROPSHADOW;
        info.lpszClassName = L"LiberNTCapturePopup";
        popup = RegisterClassExW(&info);
    }
    if (!CreateWindowExW(extended, (LPCWSTR)(ULONG_PTR)((style & WS_POPUP) && !(style & WS_CAPTION) ? popup : frame), title,
                         style, place.left, place.top, place.right - place.left, place.bottom - place.top, owner, NULL,
                         instance, this))
        return false;
    DwmSetWindowAttribute(m_Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    return true;
}

void Window::SetHidden()
{
    SetWindowDisplayAffinity(m_Window, WDA_EXCLUDEFROMCAPTURE);
}

int Window::Choose(const wchar_t (*names)[32], int count, int now)
{
    POINT at = { m_Ui.PickBox.Left, m_Ui.PickBox.Bottom };
    HMENU menu = CreatePopupMenu();
    int chosen;

    for (int i = 0; i < count; i++)
        AppendMenuW(menu, i == now ? MF_CHECKED : 0, (UINT_PTR)(i + 1), names[i]);
    ClientToScreen(m_Window, &at);
    chosen = (int)TrackPopupMenu(menu, TPM_RETURNCMD, at.x, at.y, 0, m_Window, NULL);
    DestroyMenu(menu);
    return chosen - 1;
}

void Window::Refresh()
{
    if (m_Window)
        InvalidateRect(m_Window, NULL, FALSE);
}

void Window::ShowTip()
{
    TTTOOLINFOW tool;
    RECT client;

    ZeroMemory(&tool, sizeof(tool));
    tool.cbSize = sizeof(tool);
    tool.hwnd = m_Window;
    tool.uId = 1;
    if (!m_Ui.Tip)
    {
        if (m_Tip && m_TipText[0])
        {
            m_TipText[0] = 0;
            SendMessageW(m_Tip, TTM_DELTOOLW, 0, (LPARAM)&tool);
        }
        return;
    }
    if (!lstrcmpW(m_TipText, m_Ui.Tip))
        return;
    if (!m_Tip)
    {
        m_Tip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TRANSPARENT, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX,
                                0, 0, 0, 0, m_Window, NULL, GetModuleHandleW(NULL), NULL);
        if (!m_Tip)
            return;
        SetWindowDisplayAffinity(m_Tip, WDA_EXCLUDEFROMCAPTURE);
    }
    SendMessageW(m_Tip, TTM_DELTOOLW, 0, (LPARAM)&tool);
    StringCchCopyW(m_TipText, ARRAYSIZE(m_TipText), m_Ui.Tip);
    GetClientRect(m_Window, &client);
    tool.uFlags = TTF_SUBCLASS;
    tool.rect.left = m_Ui.TipBox.Left;
    tool.rect.top = m_Ui.TipBox.Top;
    tool.rect.right = m_Ui.TipBox.Right;
    tool.rect.bottom = m_Ui.TipBox.Bottom;
    tool.lpszText = m_TipText;
    SendMessageW(m_Tip, TTM_ADDTOOLW, 0, (LPARAM)&tool);
}

void Window::Frame()
{
    RECT client;

    if (m_Drawing)
        return;
    GetClientRect(m_Window, &client);
    if (!m_Back.Resize(client.right, client.bottom))
        return;
    m_Drawing = true;
    m_Ui.Start(m_Back, m_Input, Scale());
    Draw(m_Ui);
    m_Ui.Finish();
    m_Drawing = false;
    if (m_Ui.Again)
        Refresh();
}

void Window::Later(int action, int index)
{
    assert(m_Drawing && action);
    m_Action = action;
    m_Index = index;
}

void Window::Edge(bool *flag)
{
    int action;

    Working++;
    *flag = true;
    m_Input.Control = GetKeyState(VK_CONTROL) < 0;
    m_Input.Shift = GetKeyState(VK_SHIFT) < 0;
    Frame();
    *flag = false;
    m_Input.Double = false;
    m_Input.Wheel = m_Input.Key = 0;
    m_Input.Char = 0;
    action = m_Action;
    m_Action = 0;
    if (action)
        Act(action, m_Index);
    if (m_Window)
        Refresh();
    if (!--Working && Reaper)
        PostMessageW(Reaper, WM_APP, 0, 0);
}

bool Window::Message(UINT, WPARAM, LPARAM, LRESULT *)
{
    return false;
}

LRESULT Window::Handle(UINT message, WPARAM wParam, LPARAM lParam)
{
    LRESULT result = 0;
    bool other = false;

    if (Message(message, wParam, lParam, &result))
        return result;
    switch (message)
    {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
        {
            PAINTSTRUCT paint;
            HDC dc = BeginPaint(m_Window, &paint);
            Frame();
            GdiFlush();
            if (m_Back.Dc)
                BitBlt(dc, 0, 0, m_Back.Width, m_Back.Height, m_Back.Dc, 0, 0, SRCCOPY);
            EndPaint(m_Window, &paint);
            ShowTip();
            return 0;
        }

        case WM_SIZE:
            Refresh();
            return 0;

        case WM_DPICHANGED:
        {
            const RECT *rect = (const RECT *)lParam;
            m_Dpi = HIWORD(wParam);
            SetWindowPos(m_Window, NULL, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            Refresh();
            return 0;
        }

        case WM_MOUSEMOVE:
            if (!m_Tracking)
            {
                TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, m_Window, 0 };
                m_Tracking = TrackMouseEvent(&track) != FALSE;
            }
            m_Input.X = GET_X_LPARAM(lParam);
            m_Input.Y = GET_Y_LPARAM(lParam);
            Refresh();
            return 0;

        case WM_MOUSELEAVE:
            m_Tracking = false;
            if (!m_Input.Down)
                m_Input.X = m_Input.Y = -1;
            Refresh();
            return 0;

        case WM_LBUTTONDBLCLK:
            m_Input.Double = true;
        case WM_LBUTTONDOWN:
            m_Input.X = GET_X_LPARAM(lParam);
            m_Input.Y = GET_Y_LPARAM(lParam);
            m_Input.Down = true;
            SetCapture(m_Window);
            Edge(&m_Input.Pressed);
            return 0;

        case WM_LBUTTONUP:
            m_Input.X = GET_X_LPARAM(lParam);
            m_Input.Y = GET_Y_LPARAM(lParam);
            if (!m_Input.Down)
                return 0;
            m_Input.Down = false;
            ReleaseCapture();
            Edge(&m_Input.Released);
            return 0;

        case WM_CAPTURECHANGED:
            if (m_Input.Down)
            {
                m_Input.Down = false;
                Refresh();
            }
            return 0;

        case WM_MOUSEWHEEL:
        {
            POINT at = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(m_Window, &at);
            m_Input.X = at.x;
            m_Input.Y = at.y;
            m_Input.Wheel = GET_WHEEL_DELTA_WPARAM(wParam);
            Edge(&other);
            return 0;
        }

        case WM_KEYDOWN:
            m_Input.Key = (int)wParam;
            Edge(&other);
            return 0;

        case WM_CHAR:
            m_Input.Char = (wchar_t)wParam;
            Edge(&other);
            return 0;

        case WM_THEMECHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            LoadTheme();
            Refresh();
            break;
    }
    return DefWindowProcW(m_Window, message, wParam, lParam);
}

LRESULT CALLBACK Window::Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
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
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        self->m_Window = NULL;
        self->m_Tip = NULL;
        return DefWindowProcW(window, message, wParam, lParam);
    }
    return self->Handle(message, wParam, lParam);
}

}
