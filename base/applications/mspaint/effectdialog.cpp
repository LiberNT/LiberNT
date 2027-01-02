/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Dialogs of the adjustments, filters and layer styles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "effectdialog.h"
#include "resource.h"

#include <commctrl.h>
#include <commdlg.h>
#include <strsafe.h>
#include <uxtheme.h>
#include <vsstyle.h>

namespace Paint
{

static const UINT_PTR TryTimer = 1;
static const UINT TryDelay = 40;

struct EffectState
{
    Studio *Window;
    Tuning Now;
    const Slider *Sliders;
    const int *Sets;
    int Count, SetCount, Set;
    bool Busy, Graph;
    uint32_t Counts[4][256];
    Pixel Mixed[16];
};

static int ColorCount(Effect kind)
{
    switch (kind)
    {
        case Effect::GradientMap:
        case Effect::Clouds: return 2;
        case Effect::PhotoFilter:
        case Effect::ColorRange:
        case Effect::Outline: return 1;
        default: return 0;
    }
}

static bool HasGraph(Effect kind)
{
    return kind == Effect::Brightness || kind == Effect::Levels || kind == Effect::Curves || kind == Effect::Exposure ||
           kind == Effect::ColorBalance || kind == Effect::Posterize || kind == Effect::Threshold;
}

static void PutValue(const Slider &slider, int value, wchar_t *out, int size)
{
    int unit = slider.Digits == 2 ? 100 : slider.Digits == 1 ? 10 : 1, whole = value < 0 ? -value : value;

    if (unit == 1)
        StringCchPrintfW(out, (size_t)size, L"%d", value);
    else
        StringCchPrintfW(out, (size_t)size, slider.Digits == 2 ? L"%s%d.%02d" : L"%s%d.%d", value < 0 ? L"-" : L"",
                         whole / unit, whole % unit);
}

static bool GetValue(const Slider &slider, const wchar_t *text, int *value)
{
    int64_t number = 0;
    int digits = -1;
    bool minus = false, any = false;

    while (*text == ' ')
        text++;
    if (*text == '-' || *text == '+')
        minus = *text++ == '-';
    for (; *text && *text != ' '; text++)
    {
        if ((*text == '.' || *text == ',') && digits < 0)
        {
            digits = 0;
            continue;
        }
        if (*text < '0' || *text > '9')
            return false;
        any = true;
        if (digits >= slider.Digits)
            continue;
        number = Min(number * 10 + (*text - '0'), (int64_t)1000000);
        digits += digits >= 0;
    }
    for (int i = Max(0, digits); i < slider.Digits; i++)
        number *= 10;
    *value = (int)Clamp(minus ? -number : number, (int64_t)slider.Low, (int64_t)slider.High);
    return any;
}

static int32_t &ValueOf(EffectState *state, int slider)
{
    return state->Now.Values[ValueAt(state->Now.Kind, state->Set, slider)];
}

static void ShowValues(HWND dialog, EffectState *state)
{
    state->Busy = true;
    for (int i = 0; i < state->Count; i++)
    {
        const Slider &slider = state->Sliders[i];
        wchar_t text[32];
        if (slider.Switch)
        {
            CheckDlgButton(dialog, IDC_TRACK_FIRST + i, ValueOf(state, i) ? BST_CHECKED : BST_UNCHECKED);
            continue;
        }
        PutValue(slider, ValueOf(state, i), text, ARRAYSIZE(text));
        SendDlgItemMessageW(dialog, IDC_TRACK_FIRST + i, TBM_SETPOS, TRUE, ValueOf(state, i));
        SetDlgItemTextW(dialog, IDC_VALUE_FIRST + i, text);
    }
    state->Busy = false;
}

static void Retry(HWND dialog, const EffectState *state)
{
    SetTimer(dialog, TryTimer, TryDelay, NULL);
    if (state->Graph)
        InvalidateRect(GetDlgItem(dialog, IDC_GRAPH), NULL, FALSE);
    for (int i = 0; i < ColorCount(state->Now.Kind); i++)
        InvalidateRect(GetDlgItem(dialog, IDC_COLOR_FIRST + i), NULL, FALSE);
}

static HWND Place(HWND dialog, const wchar_t *type, const wchar_t *text, DWORD style, int id, int x, int y, int width,
                  int height, HINSTANCE instance)
{
    RECT box = { x, y, x + width, y + height };
    HWND control;

    MapDialogRect(dialog, &box);
    control = CreateWindowExW(!lstrcmpiW(type, L"EDIT") ? WS_EX_CLIENTEDGE : 0, type, text, WS_CHILD | WS_VISIBLE | style,
                              box.left, box.top, box.right - box.left, box.bottom - box.top, dialog,
                              (HMENU)(INT_PTR)id, instance, NULL);
    SendMessageW(control, WM_SETFONT, (WPARAM)SendMessageW(dialog, WM_GETFONT, 0, 0), FALSE);
    SetWindowPos(control, GetDlgItem(dialog, IDC_PREVIEW), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return control;
}

static HWND PlaceSlider(HWND dialog, const Slider &slider, int index, int x, int y, HINSTANCE instance, HWND *label,
                        HWND *value)
{
    wchar_t text[96];
    HWND track;

    LoadStringW(instance, (UINT)slider.Name, text, ARRAYSIZE(text));
    *label = Place(dialog, L"STATIC", text, SS_LEFT | SS_NOPREFIX, IDC_LABEL_FIRST + index, x, y + 2, 66, 10, instance);
    track = Place(dialog, TRACKBAR_CLASSW, text, TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, IDC_TRACK_FIRST + index, x + 66, y,
                  114, 14, instance);
    SendMessageW(track, TBM_SETRANGE, TRUE, MAKELPARAM(slider.Low, slider.High));
    SendMessageW(track, TBM_SETPAGESIZE, 0, Max(1, (slider.High - slider.Low) / 20));
    *value = Place(dialog, L"EDIT", L"", ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, IDC_VALUE_FIRST + index, x + 184, y, 32, 13,
                   instance);
    SendMessageW(*value, EM_SETLIMITTEXT, 8, 0);
    return track;
}

static void Arrange(HWND dialog, int units, int y)
{
    static const int Bottom[] = { IDC_PREVIEW, IDC_RESET, IDOK, IDCANCEL };
    RECT box = { units - 236, y + 4, units, y + 28 }, frame, client, area, owner;
    MONITORINFO monitor = { sizeof(monitor) };
    int width, height;

    MapDialogRect(dialog, &box);
    for (int i = 0; i < (int)ARRAYSIZE(Bottom); i++)
    {
        HWND control = GetDlgItem(dialog, Bottom[i]);
        GetWindowRect(control, &area);
        MapWindowPoints(NULL, dialog, (POINT *)&area, 2);
        SetWindowPos(control, NULL, area.left + (i ? box.left : 0), box.top + (i ? 0 : (area.top - area.bottom + 25) / 4), 0,
                     0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    GetWindowRect(dialog, &frame);
    GetClientRect(dialog, &client);
    GetWindowRect(GetWindow(dialog, GW_OWNER), &owner);
    width = frame.right - frame.left - client.right + box.right;
    height = frame.bottom - frame.top - client.bottom + box.bottom;
    GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor);
    SetWindowPos(dialog, NULL,
                 (int)Clamp(owner.right - width - 24, monitor.rcWork.left, Max(monitor.rcWork.left,
                                                                              monitor.rcWork.right - width)),
                 (int)Clamp(owner.top + 130, monitor.rcWork.top, Max(monitor.rcWork.top, monitor.rcWork.bottom - height)),
                 width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Build(HWND dialog, EffectState *state)
{
    HINSTANCE instance = (HINSTANCE)GetWindowLongPtrW(dialog, GWLP_HINSTANCE);
    const Settings &settings = state->Window->Options();
    wchar_t text[96];
    int y = 8;

    LoadStringW(instance, (UINT)EffectName(state->Now.Kind), text, ARRAYSIZE(text));
    SetWindowTextW(dialog, text);
    if (state->SetCount > 1)
    {
        HWND sets = Place(dialog, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, IDC_SET, 10, y, 216, 120,
                          instance);
        for (int i = 0; i < state->SetCount; i++)
        {
            LoadStringW(instance, (UINT)state->Sets[i], text, ARRAYSIZE(text));
            SendMessageW(sets, CB_ADDSTRING, 0, (LPARAM)text);
        }
        SendMessageW(sets, CB_SETCURSEL, 0, 0);
        y += 20;
    }
    if (state->Graph)
    {
        Place(dialog, L"STATIC", L"", SS_OWNERDRAW, IDC_GRAPH, 10, y, 216, 72, instance);
        y += 80;
    }
    for (int i = 0; i < state->Count; i++)
    {
        const Slider &slider = state->Sliders[i];
        HWND label, value;
        LoadStringW(instance, (UINT)slider.Name, text, ARRAYSIZE(text));
        if (slider.Switch)
        {
            Place(dialog, L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, IDC_TRACK_FIRST + i, 10, y, 200, 12, instance);
            y += 18;
            continue;
        }
        PlaceSlider(dialog, slider, i, 10, y, instance, &label, &value);
        y += 18;
    }
    for (int i = 0; i < ColorCount(state->Now.Kind); i++)
    {
        LoadStringW(instance, i ? IDS_BACKGROUND : IDS_FOREGROUND, text, ARRAYSIZE(text));
        for (int k = 0; text[k]; k++)
        {
            if (text[k] == ' ' && text[k + 1] == '(')
                text[k] = 0;
        }
        Place(dialog, L"STATIC", text, SS_LEFT | SS_NOPREFIX, IDC_STATIC, 10, y + 2, 66, 10, instance);
        Place(dialog, L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, IDC_COLOR_FIRST + i, 78, y, 40, 13, instance);
        y += 18;
    }
    Arrange(dialog, 236, y);
    for (int i = 0; i < 2; i++)
        state->Mixed[i] = settings.Colors[i];
    CheckDlgButton(dialog, IDC_PREVIEW, BST_CHECKED);
    ShowValues(dialog, state);
}

static void DrawGraph(const DRAWITEMSTRUCT *item, const EffectState *state)
{
    HDC dc = CreateCompatibleDC(item->hDC);
    int width = item->rcItem.right - item->rcItem.left, height = item->rcItem.bottom - item->rcItem.top;
    HBITMAP bitmap = CreateCompatibleBitmap(item->hDC, width, height);
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT all = { 0, 0, width, height };
    const uint32_t *counts = state->Counts[state->SetCount == 4 ? state->Set : 0];
    bool split = state->Now.Kind == Effect::ColorBalance;
    uint32_t most = 1;
    Tuner tuner;

    FillRect(dc, &all, (HBRUSH)GetStockObject(WHITE_BRUSH));
    for (int i = 1; i < 255; i++)
        most = Max(most, counts[i]);
    SetDCBrushColor(dc, RGB(0xB8, 0xB4, 0xAC));
    for (int x = 0; x < width; x++)
    {
        uint32_t level = 0;
        for (int i = x * 256 / width; i <= Min(255, ((x + 1) * 256 - 1) / width); i++)
            level = Max(level, Min(counts[i], most));
        RECT bar = { x, height - (int)((int64_t)level * (height - 2) / most), x + 1, height };
        FillRect(dc, &bar, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    tuner.Prepare(state->Now);
    for (int i = 0; tuner.HasCurve() && i < 256; i++)
        split |= tuner.CurveAt(0, i) != tuner.CurveAt(1, i) || tuner.CurveAt(1, i) != tuner.CurveAt(2, i);
    for (int c = 0; c < 3; c++)
    {
        static const COLORREF Inks[3] = { RGB(0xC4, 0x31, 0x2B), RGB(0x2B, 0x8A, 0x3E), RGB(0x2B, 0x5F, 0xC4) };
        HPEN pen = CreatePen(PS_SOLID, 2, split ? Inks[c] : RGB(0x20, 0x20, 0x20));
        HGDIOBJ before = SelectObject(dc, pen);
        for (int i = 0; i < 256; i++)
        {
            Pixel tuned = tuner.Tune(0xFF000000 | (Pixel)i * 0x010101u);
            int level = (int)((tuned >> (16 - c * 8)) & 255);
            int x = i * (width - 1) / 255, y = (height - 1) - level * (height - 1) / 255;
            if (i)
                LineTo(dc, x, y);
            else
                MoveToEx(dc, x, y, NULL);
        }
        SelectObject(dc, before);
        DeleteObject(pen);
        if (!split)
            break;
    }
    FrameRect(dc, &all, GetSysColorBrush(COLOR_WINDOWFRAME));
    BitBlt(item->hDC, item->rcItem.left, item->rcItem.top, width, height, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

static void DrawColor(const DRAWITEMSTRUCT *item, Pixel color)
{
    RECT box = item->rcItem;

    SetDCBrushColor(item->hDC, RGB(RedOf(color), GreenOf(color), BlueOf(color)));
    FillRect(item->hDC, &box, (HBRUSH)GetStockObject(DC_BRUSH));
    FrameRect(item->hDC, &box, GetSysColorBrush(COLOR_WINDOWFRAME));
    if (item->itemState & ODS_FOCUS)
    {
        InflateRect(&box, -2, -2);
        DrawFocusRect(item->hDC, &box);
    }
}

static bool PickColor(HWND dialog, const Pixel *mixed, int32_t *color)
{
    COLORREF custom[16];
    CHOOSECOLORW choose;

    for (int i = 0; i < 16; i++)
        custom[i] = RGB(RedOf(mixed[i]), GreenOf(mixed[i]), BlueOf(mixed[i]));
    ZeroMemory(&choose, sizeof(choose));
    choose.lStructSize = sizeof(choose);
    choose.hwndOwner = dialog;
    choose.rgbResult = RGB(RedOf((Pixel)*color), GreenOf((Pixel)*color), BlueOf((Pixel)*color));
    choose.lpCustColors = custom;
    choose.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&choose))
        return false;
    *color = (int32_t)MakePixel(255, GetRValue(choose.rgbResult), GetGValue(choose.rgbResult), GetBValue(choose.rgbResult));
    return true;
}

static INT_PTR CALLBACK EffectProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    EffectState *state = (EffectState *)GetWindowLongPtrW(dialog, DWLP_USER);

    switch (message)
    {
        case WM_INITDIALOG:
            state = (EffectState *)lParam;
            SetWindowLongPtrW(dialog, DWLP_USER, lParam);
            Build(dialog, state);
            Retry(dialog, state);
            return TRUE;

        case WM_HSCROLL:
        {
            int index = GetDlgCtrlID((HWND)lParam) - IDC_TRACK_FIRST;
            if (!lParam || index < 0 || index >= state->Count)
                break;
            ValueOf(state, index) = (int32_t)SendMessageW((HWND)lParam, TBM_GETPOS, 0, 0);
            ShowValues(dialog, state);
            Retry(dialog, state);
            return TRUE;
        }

        case WM_TIMER:
            KillTimer(dialog, TryTimer);
            state->Window->TryEffect(state->Now, IsDlgButtonChecked(dialog, IDC_PREVIEW) == BST_CHECKED);
            return TRUE;

        case WM_DRAWITEM:
            if (wParam == IDC_GRAPH)
                DrawGraph((const DRAWITEMSTRUCT *)lParam, state);
            else
                DrawColor((const DRAWITEMSTRUCT *)lParam,
                          (Pixel)state->Now.Values[FirstColor + (wParam == IDC_COLOR_SECOND)]);
            return TRUE;

        case WM_COMMAND:
        {
            int id = LOWORD(wParam), index = id - IDC_VALUE_FIRST;
            wchar_t text[32];
            if (!state)
                break;
            if (HIWORD(wParam) == EN_CHANGE && index >= 0 && index < state->Count && !state->Busy)
            {
                int value;
                GetDlgItemTextW(dialog, id, text, ARRAYSIZE(text));
                if (GetValue(state->Sliders[index], text, &value))
                {
                    ValueOf(state, index) = value;
                    SendDlgItemMessageW(dialog, IDC_TRACK_FIRST + index, TBM_SETPOS, TRUE, value);
                    Retry(dialog, state);
                }
                return TRUE;
            }
            if (HIWORD(wParam) == EN_KILLFOCUS && index >= 0 && index < state->Count)
            {
                ShowValues(dialog, state);
                return TRUE;
            }
            index = id - IDC_TRACK_FIRST;
            if (HIWORD(wParam) == BN_CLICKED && index >= 0 && index < state->Count && state->Sliders[index].Switch)
            {
                ValueOf(state, index) = IsDlgButtonChecked(dialog, id) == BST_CHECKED;
                Retry(dialog, state);
            }
            else if (id == IDC_SET && HIWORD(wParam) == CBN_SELCHANGE)
            {
                state->Set = Clamp((int)SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0), 0, state->SetCount - 1);
                ShowValues(dialog, state);
                if (state->Graph)
                    InvalidateRect(GetDlgItem(dialog, IDC_GRAPH), NULL, FALSE);
            }
            else if (id == IDC_COLOR_FIRST || id == IDC_COLOR_SECOND)
            {
                if (PickColor(dialog, state->Mixed, &state->Now.Values[FirstColor + id - IDC_COLOR_FIRST]))
                    Retry(dialog, state);
            }
            else if (id == IDC_PREVIEW)
                Retry(dialog, state);
            else if (id == IDC_RESET)
            {
                for (int i = 0; i < state->SetCount * state->Count; i++)
                    state->Now.Values[ValueAt(state->Now.Kind, i / state->Count, i % state->Count)] =
                        StartOf(state->Now.Kind, i / state->Count, i % state->Count);
                ShowValues(dialog, state);
                Retry(dialog, state);
            }
            else if (id == IDOK || id == IDCANCEL)
            {
                KillTimer(dialog, TryTimer);
                EndDialog(dialog, id);
            }
            return TRUE;
        }
    }
    return FALSE;
}

bool AskEffect(HINSTANCE instance, HWND owner, Studio *studio, Tuning *tuning)
{
    EffectState state;
    Document *document = studio->Doc();

    ZeroMemory(&state, sizeof(state));
    state.Window = studio;
    state.Now = *tuning;
    state.Count = SlidersOf(tuning->Kind, &state.Sliders);
    state.SetCount = SetsOf(tuning->Kind, &state.Sets);
    state.Graph = HasGraph(tuning->Kind);
    for (int i = 0; i < 16; i++)
        state.Mixed[i] = 0xFFFFFFFF;
    if (state.Graph)
        Histogram(document->Before() ? document->Before() : document->Flat(), document->Selection(), state.Counts);
    if (DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_EFFECT), owner, EffectProc, (LPARAM)&state) != IDOK)
        return false;
    *tuning = state.Now;
    return true;
}

struct StyleState
{
    Studio *Window;
    LayerLook Old;
    int32_t Blending[2];
    Blend Mode;
    Tuning Pages[StyleCount];
    int Page, First;
    bool Plain, Group, Busy;
    Pixel Mixed[16];
    HWND Made[24];
    int Count;
};

static const Slider BlendSliders[] = {
    { IDS_OPACITY, 0, 100, 100, 0, false }, { IDS_FILL, 0, 100, 100, 0, false }
};

static int PageSliders(const StyleState *state, const Slider **sliders)
{
    if (state->Page)
        return SlidersOf(StyleKind(state->Page - 1), sliders);
    *sliders = BlendSliders;
    return (int)ARRAYSIZE(BlendSliders);
}

static int32_t &PageValue(StyleState *state, int slider)
{
    return state->Page ? state->Pages[state->Page - 1].Values[slider] : state->Blending[slider];
}

static bool Chosen(HWND dialog, int slot)
{
    return ListView_GetCheckState(GetDlgItem(dialog, IDC_STYLES), slot + 1) != 0;
}

static int Percent(uint8_t byte)
{
    return (byte * 100 + 127) / 255;
}

static uint8_t Share(int percent, uint8_t old)
{
    return Percent(old) == percent ? old : (uint8_t)((percent * 255 + 50) / 100);
}

static LayerLook PageLook(HWND dialog, const StyleState *state)
{
    LayerLook look = state->Old;

    look.Mode = state->Mode;
    look.Opacity = Share(state->Blending[0], state->Old.Opacity);
    look.Fill = Share(state->Blending[1], state->Old.Fill);
    for (int i = 0; state->Plain && i < StyleCount; i++)
    {
        look.Styles[i] = ToStyle(state->Pages[i]);
        look.Styles[i].On = Chosen(dialog, i);
    }
    return look;
}

static void ShowPage(HWND dialog, StyleState *state)
{
    const Slider *sliders;
    int count = PageSliders(state, &sliders);

    state->Busy = true;
    for (int i = 0; i < count; i++)
    {
        wchar_t text[32];
        PutValue(sliders[i], PageValue(state, i), text, ARRAYSIZE(text));
        SendDlgItemMessageW(dialog, IDC_TRACK_FIRST + i, TBM_SETPOS, TRUE, PageValue(state, i));
        SetDlgItemTextW(dialog, IDC_VALUE_FIRST + i, text);
    }
    state->Busy = false;
}

static void TurnPage(HWND dialog, StyleState *state, int page)
{
    HINSTANCE instance = (HINSTANCE)GetWindowLongPtrW(dialog, GWLP_HINSTANCE);
    const Slider *sliders;
    wchar_t text[96];
    int count, y = 10;

    state->Busy = true;
    for (int i = 0; i < state->Count; i++)
        DestroyWindow(state->Made[i]);
    state->Count = 0;
    state->Page = page;
    count = PageSliders(state, &sliders);
    if (!page)
    {
        HWND modes;
        LoadStringW(instance, IDS_BLEND_MODE, text, ARRAYSIZE(text));
        state->Made[state->Count++] = Place(dialog, L"STATIC", text, SS_LEFT | SS_NOPREFIX, IDC_LABEL_FIRST + count, 112, y + 2,
                                            66, 10, instance);
        modes = Place(dialog, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, IDC_MODE, 180, y, 148, 160,
                      instance);
        for (int i = 0; i < (int)Blend::Count; i++)
        {
            if ((Blend)i == Blend::Through && !state->Group)
                continue;
            LoadStringW(instance, (UINT)BlendName((Blend)i), text, ARRAYSIZE(text));
            SendMessageW(modes, CB_ADDSTRING, 0, (LPARAM)text);
        }
        SendMessageW(modes, CB_SETCURSEL, (WPARAM)state->Mode, 0);
        state->Made[state->Count++] = modes;
        y += 20;
    }
    for (int i = 0; i < count; i++, y += 18)
    {
        HWND label, value;
        state->Made[state->Count++] = PlaceSlider(dialog, sliders[i], i, 112, y, instance, &label, &value);
        state->Made[state->Count++] = label;
        state->Made[state->Count++] = value;
    }
    if (page)
    {
        LoadStringW(instance, IDS_WHEEL, text, ARRAYSIZE(text));
        state->Made[state->Count++] = Place(dialog, L"STATIC", text, SS_LEFT | SS_NOPREFIX, IDC_LABEL_FIRST + count, 112, y + 2,
                                            66, 10, instance);
        state->Made[state->Count++] = Place(dialog, L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, IDC_COLOR_FIRST, 180, y, 40, 13,
                                            instance);
    }
    ShowPage(dialog, state);
}

static HIMAGELIST CheckImages(HWND dialog)
{
    UINT dpi = GetDpiForWindow(dialog);
    HTHEME theme = OpenThemeDataForDpi(dialog, L"Button", dpi);
    HDC window = GetDC(dialog), dc = CreateCompatibleDC(window);
    RECT all = { 0, 0, MulDiv(20, dpi, 96), MulDiv(22, dpi, 96) }, box;
    HIMAGELIST images = ImageList_Create(all.right, all.bottom, ILC_COLOR32, 2, 0);
    SIZE size = { MulDiv(13, dpi, 96), MulDiv(13, dpi, 96) };

    if (theme)
        GetThemePartSize(theme, dc, BP_CHECKBOX, CBS_CHECKEDNORMAL, NULL, TS_DRAW, &size);
    box.left = (all.right - size.cx) / 2;
    box.top = (all.bottom - size.cy) / 2;
    box.right = box.left + size.cx;
    box.bottom = box.top + size.cy;
    for (int i = 0; i < 2; i++)
    {
        HBITMAP bitmap = CreateCompatibleBitmap(window, all.right, all.bottom);
        HGDIOBJ old = SelectObject(dc, bitmap);
        FillRect(dc, &all, GetSysColorBrush(COLOR_WINDOW));
        if (theme)
            DrawThemeBackground(theme, dc, BP_CHECKBOX, i ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL, &box, NULL);
        else
            DrawFrameControl(dc, &box, DFC_BUTTON, DFCS_BUTTONCHECK | (i ? DFCS_CHECKED : 0));
        SelectObject(dc, old);
        ImageList_Add(images, bitmap, NULL);
        DeleteObject(bitmap);
    }
    if (theme)
        CloseThemeData(theme);
    DeleteDC(dc);
    ReleaseDC(dialog, window);
    return images;
}

static void BuildStyle(HWND dialog, StyleState *state)
{
    HINSTANCE instance = (HINSTANCE)GetWindowLongPtrW(dialog, GWLP_HINSTANCE);
    const Settings &settings = state->Window->Options();
    wchar_t text[96];
    LVCOLUMNW column = { LVCF_WIDTH };
    RECT client;
    HWND list;

    LoadStringW(instance, IDS_LAYER_STYLE, text, ARRAYSIZE(text));
    SetWindowTextW(dialog, text);
    state->Busy = true;
    list = Place(dialog, WC_LISTVIEWW, text, LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOCOLUMNHEADER | WS_BORDER |
                                             WS_TABSTOP, IDC_STYLES, 10, 10, 92, 98, instance);
    ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ImageList_Destroy(ListView_SetImageList(list, CheckImages(dialog), LVSIL_STATE));
    ListView_SetImageList(list, ImageList_Create(1, MulDiv(22, GetDpiForWindow(dialog), 96), ILC_COLOR32, 1, 0), LVSIL_SMALL);
    GetClientRect(list, &client);
    column.cx = client.right;
    ListView_InsertColumn(list, 0, &column);
    for (int i = 0; i <= (state->Plain ? StyleCount : 0); i++)
    {
        LVITEMW item = { LVIF_TEXT, i };
        LoadStringW(instance, (UINT)(i ? EffectName(StyleKind(i - 1)) : IDS_BLENDING), text, ARRAYSIZE(text));
        item.pszText = text;
        ListView_InsertItem(list, &item);
        ListView_SetItemState(list, i, INDEXTOSTATEIMAGEMASK(!i ? 0 : state->Old.Styles[i - 1].On || i == state->First + 1 ?
                                                             2 : 1), LVIS_STATEIMAGEMASK);
    }
    Arrange(dialog, 338, 112);
    for (int i = 0; i < 2; i++)
        state->Mixed[i] = settings.Colors[i];
    CheckDlgButton(dialog, IDC_PREVIEW, BST_CHECKED);
    TurnPage(dialog, state, state->First + 1);
    ListView_SetItemState(list, state->Page, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SetTimer(dialog, TryTimer, TryDelay, NULL);
}

static INT_PTR CALLBACK StyleProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    StyleState *state = (StyleState *)GetWindowLongPtrW(dialog, DWLP_USER);
    const Slider *sliders;
    int count;

    if (message == WM_INITDIALOG)
    {
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        BuildStyle(dialog, (StyleState *)lParam);
        SetFocus(GetDlgItem(dialog, IDC_STYLES));
        return FALSE;
    }
    if (!state)
        return FALSE;
    count = PageSliders(state, &sliders);
    switch (message)
    {
        case WM_HSCROLL:
        {
            int index = lParam ? GetDlgCtrlID((HWND)lParam) - IDC_TRACK_FIRST : -1;
            if (index < 0 || index >= count)
                break;
            PageValue(state, index) = (int32_t)SendMessageW((HWND)lParam, TBM_GETPOS, 0, 0);
            ShowPage(dialog, state);
            SetTimer(dialog, TryTimer, TryDelay, NULL);
            return TRUE;
        }

        case WM_TIMER:
            KillTimer(dialog, TryTimer);
            state->Window->TryLook(PageLook(dialog, state), IsDlgButtonChecked(dialog, IDC_PREVIEW) == BST_CHECKED);
            return TRUE;

        case WM_DRAWITEM:
            if (state->Page)
                DrawColor((const DRAWITEMSTRUCT *)lParam, (Pixel)state->Pages[state->Page - 1].Values[FirstColor]);
            return TRUE;

        case WM_NOTIFY:
        {
            const NMLISTVIEW *change = (const NMLISTVIEW *)lParam;
            if (change->hdr.idFrom != IDC_STYLES || change->hdr.code != LVN_ITEMCHANGED || state->Busy ||
                !(change->uChanged & LVIF_STATE))
                break;
            if ((change->uNewState & LVIS_SELECTED) && !(change->uOldState & LVIS_SELECTED) && change->iItem != state->Page)
                TurnPage(dialog, state, change->iItem);
            if ((change->uNewState ^ change->uOldState) & LVIS_STATEIMAGEMASK)
            {
                if (!change->iItem && (change->uNewState & LVIS_STATEIMAGEMASK))
                    ListView_SetItemState(change->hdr.hwndFrom, 0, INDEXTOSTATEIMAGEMASK(0), LVIS_STATEIMAGEMASK);
                SetTimer(dialog, TryTimer, TryDelay, NULL);
            }
            return TRUE;
        }

        case WM_COMMAND:
        {
            int id = LOWORD(wParam), index = id - IDC_VALUE_FIRST;
            wchar_t text[32];
            if (state->Busy)
                break;
            if (HIWORD(wParam) == EN_CHANGE && index >= 0 && index < count)
            {
                int value;
                GetDlgItemTextW(dialog, id, text, ARRAYSIZE(text));
                if (GetValue(sliders[index], text, &value))
                {
                    PageValue(state, index) = value;
                    SendDlgItemMessageW(dialog, IDC_TRACK_FIRST + index, TBM_SETPOS, TRUE, value);
                    SetTimer(dialog, TryTimer, TryDelay, NULL);
                }
                return TRUE;
            }
            if (HIWORD(wParam) == EN_KILLFOCUS && index >= 0 && index < count)
                ShowPage(dialog, state);
            else if (id == IDC_MODE && HIWORD(wParam) == CBN_SELCHANGE)
            {
                state->Mode = (Blend)Clamp((int)SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0), 0, (int)Blend::Count - 1);
                SetTimer(dialog, TryTimer, TryDelay, NULL);
            }
            else if (id == IDC_COLOR_FIRST)
            {
                if (state->Page && PickColor(dialog, state->Mixed, &state->Pages[state->Page - 1].Values[FirstColor]))
                    SetTimer(dialog, TryTimer, TryDelay, NULL);
                InvalidateRect(GetDlgItem(dialog, IDC_COLOR_FIRST), NULL, FALSE);
            }
            else if (id == IDC_PREVIEW)
                SetTimer(dialog, TryTimer, TryDelay, NULL);
            else if (id == IDC_RESET)
            {
                for (int i = 0; i < count; i++)
                    PageValue(state, i) = sliders[i].Start;
                if (!state->Page)
                    SendDlgItemMessageW(dialog, IDC_MODE, CB_SETCURSEL,
                                        (WPARAM)(state->Mode = state->Group ? Blend::Through : Blend::Normal), 0);
                ShowPage(dialog, state);
                SetTimer(dialog, TryTimer, TryDelay, NULL);
            }
            else if (id == IDOK || id == IDCANCEL)
            {
                KillTimer(dialog, TryTimer);
                state->Old = PageLook(dialog, state);
                EndDialog(dialog, id);
            }
            return TRUE;
        }
    }
    return FALSE;
}

bool AskStyle(HINSTANCE instance, HWND owner, Studio *studio, int slot, LayerLook *look)
{
    const Settings &settings = studio->Options();
    const Layer &layer = studio->Doc()->ActiveLayer();
    StyleState state;

    ZeroMemory(&state, sizeof(state));
    state.Window = studio;
    state.Old = *look;
    state.Mode = look->Mode;
    state.Blending[0] = Percent(look->Opacity);
    state.Blending[1] = Percent(look->Fill);
    state.Plain = IsPlain(layer);
    state.Group = layer.Group;
    state.First = state.Plain ? slot : -1;
    for (int i = 0; i < StyleCount; i++)
    {
        Effect kind = StyleKind(i);
        Pixel color = kind == Effect::OuterGlow ? 0xFFFFFFFF :
                      kind == Effect::ColorOverlay || kind == Effect::Rim ? settings.Colors[0] : 0xFF000000;
        DefaultTuning(kind, color, 0, &state.Pages[i]);
        if (look->Styles[i].On)
            ToTuning(i, look->Styles[i], &state.Pages[i]);
    }
    for (int i = 0; i < 16; i++)
        state.Mixed[i] = 0xFFFFFFFF;
    if (DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_EFFECT), owner, StyleProc, (LPARAM)&state) != IDOK)
        return false;
    *look = state.Old;
    return true;
}

}
