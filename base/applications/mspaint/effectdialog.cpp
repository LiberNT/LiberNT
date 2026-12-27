/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Dialog of the adjustments and filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "effectdialog.h"
#include "resource.h"

#include <commctrl.h>
#include <commdlg.h>
#include <strsafe.h>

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
        case Effect::Outline:
        case Effect::Shadow:
        case Effect::InnerShadow:
        case Effect::OuterGlow:
        case Effect::ColorOverlay: return 1;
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

static void Build(HWND dialog, EffectState *state)
{
    static const int Bottom[] = { IDC_PREVIEW, IDC_RESET, IDOK, IDCANCEL };
    HINSTANCE instance = (HINSTANCE)GetWindowLongPtrW(dialog, GWLP_HINSTANCE);
    const Settings &settings = state->Window->Options();
    wchar_t text[96];
    RECT box = { 0, 0, 236, 0 }, frame, client, area, owner;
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
        HWND track;
        LoadStringW(instance, (UINT)slider.Name, text, ARRAYSIZE(text));
        if (slider.Switch)
        {
            Place(dialog, L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, IDC_TRACK_FIRST + i, 10, y, 200, 12, instance);
            y += 18;
            continue;
        }
        Place(dialog, L"STATIC", text, SS_LEFT | SS_NOPREFIX, IDC_LABEL_FIRST + i, 10, y + 2, 66, 10, instance);
        track = Place(dialog, TRACKBAR_CLASSW, text, TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, IDC_TRACK_FIRST + i, 76, y, 114,
                      14, instance);
        SendMessageW(track, TBM_SETRANGEMIN, FALSE, slider.Low);
        SendMessageW(track, TBM_SETRANGEMAX, FALSE, slider.High);
        SendMessageW(track, TBM_SETPAGESIZE, 0, Max(1, (slider.High - slider.Low) / 20));
        Place(dialog, L"EDIT", L"", ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, IDC_VALUE_FIRST + i, 194, y, 32, 13, instance);
        SendDlgItemMessageW(dialog, IDC_VALUE_FIRST + i, EM_SETLIMITTEXT, 8, 0);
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
    y += 4;
    box.top = y;
    box.bottom = y + 24;
    MapDialogRect(dialog, &box);
    for (int i = 0; i < (int)ARRAYSIZE(Bottom); i++)
    {
        HWND control = GetDlgItem(dialog, Bottom[i]);
        GetWindowRect(control, &area);
        MapWindowPoints(NULL, dialog, (POINT *)&area, 2);
        SetWindowPos(control, NULL, area.left, box.top + (i ? 0 : (area.top - area.bottom + 25) / 4), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    GetWindowRect(dialog, &frame);
    GetClientRect(dialog, &client);
    GetWindowRect(GetWindow(dialog, GW_OWNER), &owner);
    int width = frame.right - frame.left - client.right + box.right;
    int height = frame.bottom - frame.top - client.bottom + box.bottom;
    MONITORINFO monitor = { sizeof(monitor) };
    GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor);
    SetWindowPos(dialog, NULL,
                 (int)Clamp(owner.right - width - 24, monitor.rcWork.left, Max(monitor.rcWork.left,
                                                                              monitor.rcWork.right - width)),
                 (int)Clamp(owner.top + 130, monitor.rcWork.top, Max(monitor.rcWork.top, monitor.rcWork.bottom - height)),
                 width, height, SWP_NOZORDER | SWP_NOACTIVATE);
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

static void PickColor(HWND dialog, EffectState *state, int which)
{
    Pixel color = (Pixel)state->Now.Values[FirstColor + which];
    COLORREF custom[16];
    CHOOSECOLORW choose;

    for (int i = 0; i < 16; i++)
        custom[i] = RGB(RedOf(state->Mixed[i]), GreenOf(state->Mixed[i]), BlueOf(state->Mixed[i]));
    ZeroMemory(&choose, sizeof(choose));
    choose.lStructSize = sizeof(choose);
    choose.hwndOwner = dialog;
    choose.rgbResult = RGB(RedOf(color), GreenOf(color), BlueOf(color));
    choose.lpCustColors = custom;
    choose.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&choose))
        return;
    state->Now.Values[FirstColor + which] = (int32_t)MakePixel(255, GetRValue(choose.rgbResult),
                                                              GetGValue(choose.rgbResult), GetBValue(choose.rgbResult));
    Retry(dialog, state);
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
                PickColor(dialog, state, id - IDC_COLOR_FIRST);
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

}
