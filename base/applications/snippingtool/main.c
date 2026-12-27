/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Main frame, Fluent toolbar, mode/delay menus, capture & shortcuts
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * CREDITS / REFERENCES:
 *   - ksnip:    https://github.com/ksnip/ksnip (annotation & options workflow)
 *   - snip4win: https://github.com/maussoft/snip4win (capture modes & delay UX)
 *   - WSnip:    https://github.com/hjc4869/WSnip (Win32 capture & export flow)
 *   - Keyboard shortcuts:
 *     https://support.microsoft.com/en-us/windows/apps/use-snipping-tool-to-capture-screenshots
 */

#include "app.h"
#include <libernt/colorscheme.h>
#include <libernt/dwmsettings.h>

#define SNIP_FRAME_CLASS        L"SnipTool11Frame"
#define TIMER_CAPTURE_DELAY     1
#define TIMER_STATUS_CLEAR      2

/* Layout measurements at 96 DPI (100% scale); always pass through DpiScale(). */
#define TOOLBAR_HEIGHT_PX       52
#define STATUSBAR_HEIGHT_PX     28
#define TOOLBAR_PADDING_X_PX    12
#define TOOLBAR_GAP_PX          6
#define STATUS_PAD_X_PX         14
#define MIN_WINDOW_WIDTH_PX     680
#define MIN_WINDOW_HEIGHT_PX    440
#define DEFAULT_WINDOW_WIDTH_PX 1040
#define DEFAULT_WINDOW_HEIGHT_PX 660

/* Brief wait (ms) so the main window finishes hiding before capturing screen. */
#define INSTANT_CAPTURE_HIDE_MS 180u
/* How long temporary status bar notifications stay visible (ms). */
#define STATUS_TOAST_MS         3000u

AppState g_app;

static ULONG_PTR s_gdiplusToken;
static BtnStrip  s_leftStrip;
static BtnStrip  s_rightStrip;
static BOOL      s_tracking;

static const WCHAR *SETTINGS_KEY = L"Software\\LiberNT\\SnippingTool";

/* ------------------------------------------------------------------ */
/*  Mode & delay helpers                                               */
/* ------------------------------------------------------------------ */

const WCHAR *Mode_Label(SnipMode mode)
{
    switch (mode)
    {
    case SNIP_MODE_RECT:     return L"Rect";
    case SNIP_MODE_FREEFORM: return L"Free-form";
    case SNIP_MODE_WINDOW:   return L"Window";
    default:                 return L"Rect";
    }
}

const WCHAR *Mode_FullName(SnipMode mode)
{
    switch (mode)
    {
    case SNIP_MODE_RECT:     return L"Rectangular";
    case SNIP_MODE_FREEFORM: return L"Free-form";
    case SNIP_MODE_WINDOW:   return L"Window";
    default:                 return L"Rectangular";
    }
}

IconId Mode_Icon(SnipMode mode)
{
    switch (mode)
    {
    case SNIP_MODE_RECT:     return IC_MODE_RECT;
    case SNIP_MODE_FREEFORM: return IC_MODE_FREEFORM;
    case SNIP_MODE_WINDOW:   return IC_MODE_WINDOW;
    default:                 return IC_MODE_RECT;
    }
}

static void FormatDelayLabel(DWORD sec, WCHAR *buf, int cch)
{
    if (sec == 0)
        StringCchCopyW(buf, (SIZE_T)cch, L"No delay");
    else
        StringCchPrintfW(buf, (SIZE_T)cch, L"%lu s", (unsigned long)sec);
}

/* ------------------------------------------------------------------ */
/*  Settings persistence                                               */
/* ------------------------------------------------------------------ */

static DWORD RegReadDw(HKEY hk, const WCHAR *name, DWORD def)
{
    DWORD v = def, cb = sizeof(v), type = 0;
    if (RegQueryValueExW(hk, name, NULL, &type, (LPBYTE)&v, &cb) != ERROR_SUCCESS ||
        type != REG_DWORD || cb != sizeof(v))
        return def;
    return v;
}

void Settings_Load(void)
{
    HKEY hk;
    Settings *st = &g_app.st;

    ZeroMemory(st, sizeof(*st));
    st->mode = SNIP_MODE_RECT;
    st->delaySec = 0;
    st->customDelaySec = 3;
    st->penColor = RGB(0xE8, 0x11, 0x23);
    st->penThickness = 3;
    st->hlColor = RGB(0xFF, 0xEA, 0x00);
    st->hlThickness = 18;
    st->eraserSize = 24;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY, 0, KEY_QUERY_VALUE, &hk) == ERROR_SUCCESS)
    {
        DWORD cb = sizeof(st->wp);
        st->mode = RegReadDw(hk, L"Mode", st->mode);
        st->delaySec = RegReadDw(hk, L"DelaySec", st->delaySec);
        st->customDelaySec = RegReadDw(hk, L"CustomDelaySec", st->customDelaySec);
        st->penColor = (COLORREF)RegReadDw(hk, L"PenColor", (DWORD)st->penColor);
        st->penThickness = RegReadDw(hk, L"PenThickness", st->penThickness);
        st->hlColor = (COLORREF)RegReadDw(hk, L"HlColor", (DWORD)st->hlColor);
        st->hlThickness = RegReadDw(hk, L"HlThickness", st->hlThickness);
        st->eraserSize = RegReadDw(hk, L"EraserSize", st->eraserSize);
        if (RegQueryValueExW(hk, L"Placement", NULL, NULL, (LPBYTE)&st->wp, &cb) != ERROR_SUCCESS ||
            cb != sizeof(st->wp))
            st->wp.length = 0;
        RegCloseKey(hk);
    }

    if (st->mode >= SNIP_MODE_COUNT) st->mode = SNIP_MODE_RECT;
    if (st->delaySec > 60) st->delaySec = 0;
    if (st->customDelaySec > 60) st->customDelaySec = 3;
    if (st->penThickness < 1) st->penThickness = 1;
    if (st->penThickness > 24) st->penThickness = 24;
    if (st->hlThickness < 6) st->hlThickness = 6;
    if (st->hlThickness > 48) st->hlThickness = 48;
    if (st->eraserSize < 8) st->eraserSize = 8;
    if (st->eraserSize > 64) st->eraserSize = 64;
}

void Settings_Save(void)
{
    HKEY hk;
    Settings *st = &g_app.st;
    DWORD v;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY, 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &hk, NULL) != ERROR_SUCCESS)
        return;

#define WR(name, val) do { v = (DWORD)(val); \
    RegSetValueExW(hk, name, 0, REG_DWORD, (const BYTE *)&v, sizeof(v)); } while (0)

    WR(L"Mode", st->mode);
    WR(L"DelaySec", st->delaySec);
    WR(L"CustomDelaySec", st->customDelaySec);
    WR(L"PenColor", st->penColor);
    WR(L"PenThickness", st->penThickness);
    WR(L"HlColor", st->hlColor);
    WR(L"HlThickness", st->hlThickness);
    WR(L"EraserSize", st->eraserSize);
#undef WR

    if (g_app.hFrame)
    {
        WINDOWPLACEMENT wp;
        wp.length = sizeof(wp);
        if (GetWindowPlacement(g_app.hFrame, &wp))
            RegSetValueExW(hk, L"Placement", 0, REG_BINARY, (const BYTE *)&wp, sizeof(wp));
    }

    RegCloseKey(hk);
}

/* ------------------------------------------------------------------ */
/*  Metrics & layout                                                   */
/* ------------------------------------------------------------------ */

static int ToolbarH(void) { return DpiScale(TOOLBAR_HEIGHT_PX); }
static int StatusH(void)  { return DpiScale(STATUSBAR_HEIGHT_PX); }

static void ApplyBackdrop(HWND hwnd)
{
    if (g_theme.materialOpacity >= 0)
        DwmSettingsSetContentBackdrop(hwnd, g_theme.material, g_theme.materialOpacity);
    else
        DwmSettingsClearContentBackdrop(hwnd);
}

static void LayoutFrame(HWND hwnd)
{
    RECT rc, bar, leftArea, rightArea;
    int th = ToolbarH();
    int sh = StatusH();
    int contentH;

    GetClientRect(hwnd, &rc);
    bar.left = rc.left;
    bar.top = rc.top;
    bar.right = rc.right;
    bar.bottom = rc.top + th;

    BtnStrip_ClipTo(&s_leftStrip, &bar);
    BtnStrip_ClipTo(&s_rightStrip, &bar);

    rightArea = bar;
    rightArea.right -= DpiScale(TOOLBAR_PADDING_X_PX);
    BtnStrip_LayoutRight(&s_rightStrip, &rightArea, DpiScale(TOOLBAR_GAP_PX));

    leftArea = bar;
    leftArea.left += DpiScale(TOOLBAR_PADDING_X_PX);
    leftArea.right = (s_rightStrip.n > 0) ? (s_rightStrip.b[0].r.left - DpiScale(8))
                                          : (rc.right - DpiScale(TOOLBAR_PADDING_X_PX));
    BtnStrip_ClipTo(&s_leftStrip, &leftArea);
    BtnStrip_LayoutLeft(&s_leftStrip, &leftArea, DpiScale(TOOLBAR_GAP_PX));

    contentH = rc.bottom - rc.top - th - sh;
    if (contentH < 0) contentH = 0;

    if (g_app.hCanvas)
        MoveWindow(g_app.hCanvas, rc.left, rc.top + th, rc.right - rc.left, contentH, TRUE);
    if (g_app.hOptions)
        MoveWindow(g_app.hOptions, rc.left, rc.top + th, rc.right - rc.left, contentH, TRUE);
}

/* ------------------------------------------------------------------ */
/*  Toolbar & status bar                                               */
/* ------------------------------------------------------------------ */

static void BuildToolbar(HWND hwnd)
{
    UiBtn *b;
    WCHAR delayLabel[32];

    BtnStrip_Init(&s_leftStrip, hwnd);
    BtnStrip_Init(&s_rightStrip, hwnd);

    BtnStrip_Add(&s_leftStrip, CMD_NEW, L"New", IC_SCISSORS, BS_ACCENT, TRUE);

    b = BtnStrip_Add(&s_leftStrip, CMD_MODE, Mode_Label((SnipMode)g_app.st.mode),
                     Mode_Icon((SnipMode)g_app.st.mode), BS_OUTLINE, TRUE);
    if (b) b->dropdown = TRUE;

    FormatDelayLabel(g_app.st.delaySec, delayLabel, ARRAYSIZE(delayLabel));
    b = BtnStrip_Add(&s_leftStrip, CMD_DELAY, delayLabel, IC_CLOCK, BS_OUTLINE, TRUE);
    if (b) b->dropdown = TRUE;

    BtnStrip_AddSeparator(&s_leftStrip);

    BtnStrip_Add(&s_leftStrip, CMD_PEN, L"Pen", IC_PEN, BS_SUBTLE, TRUE);
    BtnStrip_Add(&s_leftStrip, CMD_HIGHLIGHTER, L"Highlighter", IC_HIGHLIGHTER, BS_SUBTLE, TRUE);
    BtnStrip_Add(&s_leftStrip, CMD_ERASER, L"Eraser", IC_ERASER, BS_SUBTLE, TRUE);
    BtnStrip_Add(&s_leftStrip, CMD_UNDO, L"", IC_UNDO, BS_ICONONLY, FALSE);
    BtnStrip_Add(&s_leftStrip, CMD_CLEAR, L"", IC_TRASH, BS_ICONONLY, FALSE);
    BtnStrip_Add(&s_leftStrip, CMD_OPTIONS, L"Options", IC_OPTIONS, BS_SUBTLE, TRUE);

    BtnStrip_Add(&s_rightStrip, CMD_COPY, L"Copy", IC_COPY, BS_OUTLINE, FALSE);
    BtnStrip_Add(&s_rightStrip, CMD_SAVE, L"Save", IC_SAVE, BS_OUTLINE, FALSE);

    App_UpdateToolbar();
}

static void RefreshDefaultStatus(void)
{
    int w = 0, h = 0;
    const WCHAR *toolName = L"None";
    WCHAR delayTxt[24];
    WCHAR line[160];

    if (g_app.statusTemp)
        return;

    FormatDelayLabel(g_app.st.delaySec, delayTxt, ARRAYSIZE(delayTxt));

    if (g_app.optionsOpen)
    {
        StringCchPrintfW(line, ARRAYSIZE(line),
                         L"Annotation options  \x2022  Pen %lu px  \x2022  Highlighter %lu px  \x2022  Eraser %lu px",
                         (unsigned long)g_app.st.penThickness,
                         (unsigned long)g_app.st.hlThickness,
                         (unsigned long)g_app.st.eraserSize);
    }
    else if (Canvas_GetImageSize(&w, &h))
    {
        switch (g_app.tool)
        {
        case TOOL_PEN:         toolName = L"Pen"; break;
        case TOOL_HIGHLIGHTER: toolName = L"Highlighter"; break;
        case TOOL_ERASER:      toolName = L"Eraser"; break;
        default:               toolName = L"View"; break;
        }
        StringCchPrintfW(line, ARRAYSIZE(line),
                         L"%d x %d px  \x2022  Mode: %s  \x2022  %s  \x2022  Tool: %s",
                         w, h, Mode_FullName((SnipMode)g_app.st.mode), delayTxt, toolName);
    }
    else
    {
        StringCchPrintfW(line, ARRAYSIZE(line),
                         L"Ready  \x2022  Mode: %s  \x2022  %s",
                         Mode_FullName((SnipMode)g_app.st.mode), delayTxt);
    }

    StringCchCopyW(g_app.status, ARRAYSIZE(g_app.status), line);
}

void App_SetStatus(const WCHAR *text, BOOL temporary)
{
    StringCchCopyW(g_app.status, ARRAYSIZE(g_app.status), text ? text : L"");
    g_app.statusTemp = temporary;
    if (g_app.hFrame)
    {
        RECT rc, sr;
        GetClientRect(g_app.hFrame, &rc);
        sr.left = rc.left;
        sr.right = rc.right;
        sr.top = rc.bottom - StatusH();
        sr.bottom = rc.bottom;
        InvalidateRect(g_app.hFrame, &sr, FALSE);

        KillTimer(g_app.hFrame, TIMER_STATUS_CLEAR);
        if (temporary)
            SetTimer(g_app.hFrame, TIMER_STATUS_CLEAR, STATUS_TOAST_MS, NULL);
    }
}

void App_UpdateToolbar(void)
{
    WCHAR delayLabel[32];
    BOOL hasImg = Canvas_HasImage();

    BtnStrip_SetText(&s_leftStrip, CMD_MODE,
                     Mode_Label((SnipMode)g_app.st.mode),
                     Mode_Icon((SnipMode)g_app.st.mode));

    FormatDelayLabel(g_app.st.delaySec, delayLabel, ARRAYSIZE(delayLabel));
    BtnStrip_SetText(&s_leftStrip, CMD_DELAY, delayLabel, IC_COUNT);

    BtnStrip_SetSwatch(&s_leftStrip, CMD_PEN, g_app.st.penColor);
    BtnStrip_SetSwatch(&s_leftStrip, CMD_HIGHLIGHTER, g_app.st.hlColor);

    BtnStrip_SetChecked(&s_leftStrip, CMD_PEN, !g_app.optionsOpen && g_app.tool == TOOL_PEN);
    BtnStrip_SetChecked(&s_leftStrip, CMD_HIGHLIGHTER, !g_app.optionsOpen && g_app.tool == TOOL_HIGHLIGHTER);
    BtnStrip_SetChecked(&s_leftStrip, CMD_ERASER, !g_app.optionsOpen && g_app.tool == TOOL_ERASER);
    BtnStrip_SetChecked(&s_leftStrip, CMD_OPTIONS, g_app.optionsOpen);

    BtnStrip_SetEnabled(&s_leftStrip, CMD_PEN, hasImg);
    BtnStrip_SetEnabled(&s_leftStrip, CMD_HIGHLIGHTER, hasImg);
    BtnStrip_SetEnabled(&s_leftStrip, CMD_ERASER, hasImg);
    BtnStrip_SetEnabled(&s_leftStrip, CMD_UNDO, hasImg && Canvas_CanUndo());
    BtnStrip_SetEnabled(&s_leftStrip, CMD_CLEAR, hasImg);

    BtnStrip_SetEnabled(&s_rightStrip, CMD_COPY, hasImg);
    BtnStrip_SetEnabled(&s_rightStrip, CMD_SAVE, hasImg);

    RefreshDefaultStatus();
    if (g_app.hFrame)
    {
        LayoutFrame(g_app.hFrame);
        InvalidateRect(g_app.hFrame, NULL, FALSE);
    }
}

void App_SetTool(EditTool tool)
{
    if (g_app.optionsOpen)
        App_ToggleOptions(FALSE);
    g_app.tool = tool;
    App_UpdateToolbar();
}

void App_ToggleOptions(BOOL open)
{
    g_app.optionsOpen = open;
    if (g_app.hOptions)
        ShowWindow(g_app.hOptions, open ? SW_SHOW : SW_HIDE);
    if (g_app.hCanvas)
        ShowWindow(g_app.hCanvas, open ? SW_HIDE : SW_SHOW);
    App_UpdateToolbar();
}

void App_ApplyTheme(void)
{
    /* Query AppsUseLightTheme / SystemUsesLightTheme from Personalize registry. */
    BOOL dark = Theme_IsDarkMode();
    Icons_Free();
    Theme_Apply(dark, g_app.dpi);

    if (g_app.hFrame)
    {
        DwmSetWindowAttribute(g_app.hFrame, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        ApplyBackdrop(g_app.hFrame);
        InvalidateRect(g_app.hFrame, NULL, TRUE);
    }
    Canvas_OnThemeChanged();
    Options_OnThemeChanged();
}

/* ------------------------------------------------------------------ */
/*  Capture & menus                                                    */
/* ------------------------------------------------------------------ */

void App_StartCapture(void)
{
    UINT delayMs = (g_app.st.delaySec == 0) ? INSTANT_CAPTURE_HIDE_MS
                                            : g_app.st.delaySec * 1000u;

    if (!g_app.hFrame)
        return;

    /* Hide our own window so it doesn't cover the area the user wants to snip. */
    ShowWindow(g_app.hFrame, SW_HIDE);
    KillTimer(g_app.hFrame, TIMER_CAPTURE_DELAY);
    SetTimer(g_app.hFrame, TIMER_CAPTURE_DELAY, delayMs, NULL);
}

/*
 * Capture the entire virtual screen immediately and put it on the clipboard
 * (also loading it into the editor canvas so the user can mark it up).
 * Triggered by Print Screen (PrtSc).
 */
void App_CaptureFullScreenToClipboard(void)
{
    GpBitmap *bmp;
    BOOL wasVisible;

    if (!g_app.hFrame)
        return;

    /* Temporarily hide our window if it was visible so we capture what's behind it. */
    wasVisible = IsWindowVisible(g_app.hFrame);
    if (wasVisible)
    {
        ShowWindow(g_app.hFrame, SW_HIDE);
        UpdateWindow(g_app.hFrame);
        Sleep(INSTANT_CAPTURE_HIDE_MS);
    }

    bmp = Capture_FullScreen();
    if (bmp)
    {
        Canvas_SetImage(bmp);
        if (g_app.optionsOpen)
            App_ToggleOptions(FALSE);
        if (g_app.tool == TOOL_NONE)
            g_app.tool = TOOL_PEN;
        App_UpdateToolbar();
        if (Canvas_CopyToClipboard(g_app.hFrame))
            App_SetStatus(L"Full screen captured and copied to clipboard", TRUE);
        else
            App_SetStatus(L"Full screen captured (clipboard copy failed)", TRUE);
    }
    else
    {
        App_SetStatus(L"Full screen capture failed", TRUE);
    }

    ShowWindow(g_app.hFrame, SW_SHOW);
    SetForegroundWindow(g_app.hFrame);
}

/*
 * Quick markup (Ctrl + E):
 *   - If a snip is already open, jump straight to edit mode with the Pen tool.
 *   - Otherwise, switch to Rectangular mode and start a new snip right away.
 */
static void StartQuickMarkupRect(void)
{
    if (Canvas_HasImage())
    {
        App_SetTool(TOOL_PEN);
        App_SetStatus(L"Quick markup ready (Pen tool active)", TRUE);
    }
    else
    {
        g_app.st.mode = SNIP_MODE_RECT;
        Settings_Save();
        App_UpdateToolbar();
        App_StartCapture();
    }
}

static void RunCaptureNow(HWND hwnd)
{
    GpBitmap *bmp;

    KillTimer(hwnd, TIMER_CAPTURE_DELAY);
    bmp = Capture_Begin(hwnd, (SnipMode)g_app.st.mode);
    if (bmp)
    {
        Canvas_SetImage(bmp);
        if (g_app.optionsOpen)
            App_ToggleOptions(FALSE);
        if (g_app.tool == TOOL_NONE)
            g_app.tool = TOOL_PEN;
        g_app.statusTemp = FALSE;
        App_UpdateToolbar();
    }
    else
    {
        App_SetStatus(L"Snip canceled", TRUE);
    }

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
}

static void ShowModeMenu(HWND hwnd)
{
    RECT anchor;
    MItem items[3];
    UINT cmd;

    if (!BtnStrip_GetRect(&s_leftStrip, CMD_MODE, &anchor))
        return;

    items[0].id = IDM_MODE_RECT;
    items[0].text = L"Rectangular snip";
    items[0].flags = (g_app.st.mode == SNIP_MODE_RECT) ? MIF_RADIO : 0;
    items[0].icon = IC_MODE_RECT;

    items[1].id = IDM_MODE_FREEFORM;
    items[1].text = L"Free-form snip";
    items[1].flags = (g_app.st.mode == SNIP_MODE_FREEFORM) ? MIF_RADIO : 0;
    items[1].icon = IC_MODE_FREEFORM;

    items[2].id = IDM_MODE_WINDOW;
    items[2].text = L"Window snip";
    items[2].flags = (g_app.st.mode == SNIP_MODE_WINDOW) ? MIF_RADIO : 0;
    items[2].icon = IC_MODE_WINDOW;

    cmd = Menu_ShowBelow(hwnd, &anchor, items, ARRAYSIZE(items));
    if (cmd == IDM_MODE_RECT)
        g_app.st.mode = SNIP_MODE_RECT;
    else if (cmd == IDM_MODE_FREEFORM)
        g_app.st.mode = SNIP_MODE_FREEFORM;
    else if (cmd == IDM_MODE_WINDOW)
        g_app.st.mode = SNIP_MODE_WINDOW;
    else
        return;

    Settings_Save();
    g_app.statusTemp = FALSE;
    App_UpdateToolbar();
    if (g_app.hCanvas)
        InvalidateRect(g_app.hCanvas, NULL, FALSE);
}

static void ShowDelayMenu(HWND hwnd)
{
    RECT anchor;
    MItem items[8];
    WCHAR customLbl[48];
    BOOL isPreset = (g_app.st.delaySec <= 5);
    UINT cmd;

    if (!BtnStrip_GetRect(&s_leftStrip, CMD_DELAY, &anchor))
        return;

    items[0].id = IDM_DELAY_NONE; items[0].text = L"No delay";
    items[0].flags = (g_app.st.delaySec == 0) ? MIF_RADIO : 0; items[0].icon = IC_NONE;

    items[1].id = IDM_DELAY_1S; items[1].text = L"1 second";
    items[1].flags = (g_app.st.delaySec == 1) ? MIF_RADIO : 0; items[1].icon = IC_NONE;

    items[2].id = IDM_DELAY_2S; items[2].text = L"2 seconds";
    items[2].flags = (g_app.st.delaySec == 2) ? MIF_RADIO : 0; items[2].icon = IC_NONE;

    items[3].id = IDM_DELAY_3S; items[3].text = L"3 seconds";
    items[3].flags = (g_app.st.delaySec == 3) ? MIF_RADIO : 0; items[3].icon = IC_NONE;

    items[4].id = IDM_DELAY_4S; items[4].text = L"4 seconds";
    items[4].flags = (g_app.st.delaySec == 4) ? MIF_RADIO : 0; items[4].icon = IC_NONE;

    items[5].id = IDM_DELAY_5S; items[5].text = L"5 seconds";
    items[5].flags = (g_app.st.delaySec == 5) ? MIF_RADIO : 0; items[5].icon = IC_NONE;

    items[6].id = 0; items[6].text = NULL;
    items[6].flags = MIF_SEP; items[6].icon = IC_NONE;

    if (!isPreset)
        StringCchPrintfW(customLbl, ARRAYSIZE(customLbl), L"Custom delay (%lu s)...",
                         (unsigned long)g_app.st.delaySec);
    else
        StringCchCopyW(customLbl, ARRAYSIZE(customLbl), L"Custom delay...");

    items[7].id = IDM_DELAY_CUSTOM; items[7].text = customLbl;
    items[7].flags = (!isPreset) ? MIF_RADIO : 0; items[7].icon = IC_NONE;

    cmd = Menu_ShowBelow(hwnd, &anchor, items, ARRAYSIZE(items));
    if (cmd >= IDM_DELAY_NONE && cmd <= IDM_DELAY_5S)
    {
        g_app.st.delaySec = cmd - IDM_DELAY_NONE;
    }
    else if (cmd == IDM_DELAY_CUSTOM)
    {
        int sec = (int)(!isPreset ? g_app.st.delaySec : g_app.st.customDelaySec);
        if (!Dialog_CustomDelay(hwnd, &sec))
            return;
        g_app.st.delaySec = (DWORD)sec;
        g_app.st.customDelaySec = (DWORD)sec;
    }
    else
    {
        return;
    }

    Settings_Save();
    g_app.statusTemp = FALSE;
    App_UpdateToolbar();
    if (g_app.hCanvas)
        InvalidateRect(g_app.hCanvas, NULL, FALSE);
}

static void HandleCommand(HWND hwnd, int cmd)
{
    switch (cmd)
    {
    case CMD_NEW:
        App_StartCapture();
        break;
    case CMD_MODE:
        ShowModeMenu(hwnd);
        break;
    case CMD_DELAY:
        ShowDelayMenu(hwnd);
        break;
    case CMD_PEN:
        App_SetTool(TOOL_PEN);
        break;
    case CMD_HIGHLIGHTER:
        App_SetTool(TOOL_HIGHLIGHTER);
        break;
    case CMD_ERASER:
        App_SetTool(TOOL_ERASER);
        break;
    case CMD_UNDO:
        Canvas_Undo();
        break;
    case CMD_CLEAR:
        Canvas_ClearAnnotations();
        break;
    case CMD_OPTIONS:
        App_ToggleOptions(!g_app.optionsOpen);
        break;
    case CMD_COPY:
        Canvas_CopyToClipboard(hwnd);
        break;
    case CMD_SAVE:
        Canvas_SaveToFile(hwnd);
        break;
    }
}

/* ------------------------------------------------------------------ */
/*  Frame painting & window procedure                                  */
/* ------------------------------------------------------------------ */

static void PaintFrame(HWND hwnd, HDC dc, const RECT *rcPaint)
{
    RECT rc, tb, sb, stTxt;
    int th = ToolbarH();
    int sh = StatusH();

    GetClientRect(hwnd, &rc);
    FillRect32(dc, rcPaint, g_theme.winBg);

    /* Toolbar surface + bottom divider */
    tb.left = rc.left;
    tb.top = rc.top;
    tb.right = rc.right;
    tb.bottom = rc.top + th;
    FillRect32(dc, &tb, g_theme.winBg);
    DrawHLine(dc, tb.bottom - 1, tb.left, tb.right, g_theme.divider);

    BtnStrip_Paint(&s_leftStrip, dc);
    BtnStrip_Paint(&s_rightStrip, dc);

    /* Status bar + top divider */
    sb.left = rc.left;
    sb.top = rc.bottom - sh;
    sb.right = rc.right;
    sb.bottom = rc.bottom;
    FillRect32(dc, &sb, g_theme.winBg);
    DrawHLine(dc, sb.top, sb.left, sb.right, g_theme.divider);

    stTxt.left = sb.left + DpiScale(STATUS_PAD_X_PX);
    stTxt.top = sb.top;
    stTxt.right = sb.right - DpiScale(STATUS_PAD_X_PX);
    stTxt.bottom = sb.bottom;
    DrawTextClip(dc, g_app.status, &stTxt, g_theme.fSmall, g_theme.textSec,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}

static LRESULT CALLBACK FrameProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        BufPaint bp;
        HDC dc = BufPaint_Begin(&bp, hdc, &ps.rcPaint);
        PaintFrame(hwnd, dc, &ps.rcPaint);
        BufPaint_End(&bp);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE:
        LayoutFrame(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        mmi->ptMinTrackSize.x = DpiScale(MIN_WINDOW_WIDTH_PX);
        mmi->ptMinTrackSize.y = DpiScale(MIN_WINDOW_HEIGHT_PX);
        return 0;
    }

    case WM_ACTIVATE:
        g_app.active = (LOWORD(wp) != WA_INACTIVE);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_MOUSEMOVE:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (!s_tracking)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            s_tracking = TRUE;
        }
        BtnStrip_OnMouse(&s_leftStrip, msg, pt);
        BtnStrip_OnMouse(&s_rightStrip, msg, pt);
        return 0;
    }

    case WM_MOUSELEAVE:
        s_tracking = FALSE;
        BtnStrip_ClearHot(&s_leftStrip);
        BtnStrip_ClearHot(&s_rightStrip);
        return 0;

    case WM_LBUTTONDOWN:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        BtnStrip_OnMouse(&s_leftStrip, msg, pt);
        BtnStrip_OnMouse(&s_rightStrip, msg, pt);
        return 0;
    }

    case WM_LBUTTONUP:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int cmd = BtnStrip_OnMouse(&s_leftStrip, msg, pt);
        if (!cmd)
            cmd = BtnStrip_OnMouse(&s_rightStrip, msg, pt);
        if (cmd)
            HandleCommand(hwnd, cmd);
        return 0;
    }

    case WM_HOTKEY:
        /*
         * Global hotkeys registered with RegisterHotKey() arrive here even
         * when another application has keyboard focus.
         *   HOTKEY_IMAGE_SNIP  (Win + Shift + S) : Capture image snip
         *   HOTKEY_VIDEO_SNIP  (Win + Shift + R) : Video snip (not yet supported)
         *   HOTKEY_PRINTSCREEN (Print Screen)    : Full screen to clipboard
         */
        if (wp == HOTKEY_IMAGE_SNIP)
        {
            App_StartCapture();
        }
        else if (wp == HOTKEY_VIDEO_SNIP)
        {
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            /* Hook point for future screen-recording implementation. */
            App_SetStatus(L"Video snip recording (Win+Shift+R) is not yet supported", TRUE);
        }
        else if (wp == HOTKEY_PRINTSCREEN)
        {
            App_CaptureFullScreenToClipboard();
        }
        return 0;

    case WM_MENUCHAR:
        /*
         * Suppress the default Windows error beep when Alt+M, Alt+N, or Alt+D
         * is pressed and there is no traditional Win32 menu bar on the frame.
         */
        return MAKELRESULT(0, MNC_CLOSE);

    case WM_TIMER:
        if (wp == TIMER_CAPTURE_DELAY)
        {
            RunCaptureNow(hwnd);
        }
        else if (wp == TIMER_STATUS_CLEAR)
        {
            KillTimer(hwnd, TIMER_STATUS_CLEAR);
            g_app.statusTemp = FALSE;
            RefreshDefaultStatus();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        App_ApplyTheme();
        return 0;

    case WM_CLOSE:
        Settings_Save();
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        UnregisterHotKey(hwnd, HOTKEY_IMAGE_SNIP);
        UnregisterHotKey(hwnd, HOTKEY_VIDEO_SNIP);
        UnregisterHotKey(hwnd, HOTKEY_PRINTSCREEN);
        RemovePropW(hwnd, UXTHEME_PROP_STABLE_DARK_FRAME);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/*  Entry point                                                        */
/* ------------------------------------------------------------------ */

typedef BOOL (WINAPI *PFN_SetProcessDPIAware)(void);

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrev, LPWSTR lpCmdLine, int nCmdShow)
{
    struct GdiplusStartupInput gsi;
    INITCOMMONCONTROLSEX icc;
    WNDCLASSEXW wc;
    RECT work;
    int w, h, x, y;
    MSG msg;
    PFN_SetProcessDPIAware pAware;
    HDC dc;

    (void)hPrev;
    (void)lpCmdLine;

    ZeroMemory(&g_app, sizeof(g_app));
    g_app.hInst = hInstance;
    g_app.tool = TOOL_PEN;

    pAware = (PFN_SetProcessDPIAware)GetProcAddress(
        GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
    if (pAware)
        pAware();

    dc = GetDC(NULL);
    g_app.dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc)
        ReleaseDC(NULL, dc);
    if (g_app.dpi < 96)
        g_app.dpi = 96;

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    ZeroMemory(&gsi, sizeof(gsi));
    gsi.GdiplusVersion = 1;
    if (GdiplusStartup(&s_gdiplusToken, &gsi, NULL) != Ok)
        return 1;

    Settings_Load();
    App_ApplyTheme();

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = FrameProc;
    wc.hInstance = hInstance;
    wc.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_SNIPPINGTOOL),
                                 IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                 GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_SNIPPINGTOOL),
                                   IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = SNIP_FRAME_CLASS;
    if (!RegisterClassExW(&wc))
    {
        Icons_Free();
        Theme_Free();
        GdiplusShutdown(s_gdiplusToken);
        return 1;
    }

    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
        SetRect(&work, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));

    w = DpiScale(DEFAULT_WINDOW_WIDTH_PX);
    h = DpiScale(DEFAULT_WINDOW_HEIGHT_PX);
    if (w > work.right - work.left) w = work.right - work.left;
    if (h > work.bottom - work.top) h = work.bottom - work.top;
    x = work.left + (work.right - work.left - w) / 2;
    y = work.top + (work.bottom - work.top - h) / 2;

    g_app.hFrame = CreateWindowExW(0, SNIP_FRAME_CLASS, L"Snipping Tool",
                                   WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                   x, y, w, h, NULL, NULL, hInstance, NULL);
    if (!g_app.hFrame)
    {
        Theme_Free();
        GdiplusShutdown(s_gdiplusToken);
        return 1;
    }

    SetPropW(g_app.hFrame, UXTHEME_PROP_STABLE_DARK_FRAME, (HANDLE)1);
    DwmSetWindowAttribute(g_app.hFrame, DWMWA_USE_IMMERSIVE_DARK_MODE,
                          &g_theme.dark, sizeof(g_theme.dark));
    ApplyBackdrop(g_app.hFrame);

    g_app.hCanvas = Canvas_Create(g_app.hFrame);
    g_app.hOptions = Options_Create(g_app.hFrame);
    BuildToolbar(g_app.hFrame);

    if (g_app.st.wp.length == sizeof(WINDOWPLACEMENT))
    {
        g_app.st.wp.showCmd = SW_HIDE;
        SetWindowPlacement(g_app.hFrame, &g_app.st.wp);
    }

    LayoutFrame(g_app.hFrame);
    ShowWindow(g_app.hFrame, (nCmdShow == SW_SHOWDEFAULT) ? SW_SHOW : nCmdShow);
    UpdateWindow(g_app.hFrame);

    /*
     * Register system-wide hotkeys so capture works even when Snipping Tool
     * is minimized or behind another window. If the OS shell already owns a
     * shortcut (e.g. Win+Shift+S), RegisterHotKey returns FALSE; we ignore
     * that gracefully so the app continues working with in-window shortcuts.
     */
    RegisterHotKey(g_app.hFrame, HOTKEY_IMAGE_SNIP,  MOD_WIN | MOD_SHIFT, 'S');
    RegisterHotKey(g_app.hFrame, HOTKEY_VIDEO_SNIP,  MOD_WIN | MOD_SHIFT, 'R');
    RegisterHotKey(g_app.hFrame, HOTKEY_PRINTSCREEN, 0, VK_SNAPSHOT);

    /*
     * Main message loop with in-window keyboard shortcut dispatch:
     *   - WM_SYSKEYDOWN fires when Alt is held (Windows treats Alt combos as
     *     "system keys"). We check GetKeyState(VK_CONTROL) / VK_MENU high bit
     *     (0x8000 = key is currently held down).
     *   - WM_KEYDOWN fires for normal keys and Ctrl combinations.
     * Returning 'continue' skips TranslateMessage/DispatchMessageW so the key
     * isn't also processed as text input or a menu mnemonic.
     */
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_SYSKEYDOWN)
        {
            BOOL alt  = (GetKeyState(VK_MENU)    & 0x8000) != 0;
            BOOL ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (alt && !ctrl)
            {
                if (msg.wParam == 'M')
                {
                    /* Alt + M: Switch snipping mode (opens Mode menu) */
                    HandleCommand(g_app.hFrame, CMD_MODE);
                    continue;
                }
                if (msg.wParam == 'N')
                {
                    /* Alt + N: New snip using the current mode */
                    HandleCommand(g_app.hFrame, CMD_NEW);
                    continue;
                }
                if (msg.wParam == 'D')
                {
                    /* Alt + D: Open Delay menu (No delay, 1-5s, Custom) */
                    HandleCommand(g_app.hFrame, CMD_DELAY);
                    continue;
                }
            }
        }
        else if (msg.message == WM_KEYDOWN)
        {
            BOOL ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

            if (msg.wParam == VK_SNAPSHOT)
            {
                /* Print Screen fallback when global hotkey wasn't registered */
                App_CaptureFullScreenToClipboard();
                continue;
            }
            if (ctrl && msg.wParam == 'N')
            {
                /* Ctrl + N: New snip (same mode) */
                HandleCommand(g_app.hFrame, CMD_NEW);
                continue;
            }
            if (ctrl && msg.wParam == 'E')
            {
                /* Ctrl + E: Quick markup (Rectangle / activate Pen) */
                StartQuickMarkupRect();
                continue;
            }
            if (ctrl && msg.wParam == 'C' && Canvas_HasImage())
            {
                /* Ctrl + C: Copy annotated snip to clipboard */
                HandleCommand(g_app.hFrame, CMD_COPY);
                continue;
            }
            if (ctrl && msg.wParam == 'S' && Canvas_HasImage())
            {
                /* Ctrl + S: Save annotated snip to PNG/JPEG/BMP */
                HandleCommand(g_app.hFrame, CMD_SAVE);
                continue;
            }
            if (ctrl && msg.wParam == 'Z' && Canvas_CanUndo())
            {
                /* Ctrl + Z: Undo last annotation stroke */
                HandleCommand(g_app.hFrame, CMD_UNDO);
                continue;
            }
            if (msg.wParam == VK_ESCAPE && g_app.optionsOpen)
            {
                /* Esc: Return from Annotation Options back to the snip canvas */
                App_ToggleOptions(FALSE);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Canvas_Shutdown();
    Icons_Free();
    Theme_Free();
    GdiplusShutdown(s_gdiplusToken);
    return (int)msg.wParam;
}
