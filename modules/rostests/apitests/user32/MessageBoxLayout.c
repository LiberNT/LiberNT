/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the size, the place and the controls of a message box, and where a dialog stays in the work area
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define BOX_FRAME 6
#define ID_BOX_ICON 20
#define ID_BOX_TEXT 0xFFFF

typedef struct _BOX_CASE
{
    PCSTR Name;
    PCWSTR Title;
    PCWSTR Text;
    UINT Style;
    UINT Count;
    WORD Ids[4];
} BOX_CASE;

static const BOX_CASE *s_Case;
static UINT s_UnitX, s_UnitY;
static HFONT s_Font;
static INT s_TitleWidth;
static BOOL s_DefaultFont;
static BOOL s_Seen;
static HHOOK s_Hook;

static INT PixelsX(INT Units) { return MulDiv(Units, s_UnitX, 4); }
static INT PixelsY(INT Units) { return MulDiv(Units, s_UnitY, 8); }
static INT RoundX(INT Pixels) { return PixelsX(MulDiv(Pixels, 4, s_UnitX)); }
static INT RoundY(INT Pixels) { return PixelsY(MulDiv(Pixels, 8, s_UnitY)); }

static VOID
GetUnits(HFONT Font)
{
    static const WCHAR Letters[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    HDC Dc = GetDC(NULL);
    HFONT Old = SelectObject(Dc, Font);
    TEXTMETRICW Metrics;
    SIZE Size;

    GetTextMetricsW(Dc, &Metrics);
    GetTextExtentPoint32W(Dc, Letters, 52, &Size);
    s_UnitX = (Size.cx / 26 + 1) / 2;
    s_UnitY = Metrics.tmHeight;
    SelectObject(Dc, Old);
    ReleaseDC(NULL, Dc);
}

static VOID
CheckChild(HWND Box, HWND Child, UINT Id, PCWSTR Class, DWORD Style, DWORD ExStyle, INT Left, INT Top, INT Right, INT Bottom)
{
    WCHAR Name[32] = L"";
    RECT Rect;

    ok(Child != NULL, "%s: control %u is missing\n", s_Case->Name, Id);
    if (!Child)
        return;
    GetClassNameW(Child, Name, RTL_NUMBER_OF(Name));
    ok(!_wcsicmp(Name, Class), "%s: control %u is a %ls\n", s_Case->Name, Id, Name);
    ok((GetWindowLongW(Child, GWLP_ID) & 0xFFFF) == Id, "%s: control %ld where %u belongs\n", s_Case->Name,
       GetWindowLongW(Child, GWLP_ID), Id);
    ok(GetWindowLongW(Child, GWL_STYLE) == (LONG)(WS_CHILD | WS_VISIBLE | Style), "%s: control %u has the style %#lx, not %#lx\n",
       s_Case->Name, Id, GetWindowLongW(Child, GWL_STYLE), WS_CHILD | WS_VISIBLE | Style);
    ok(GetWindowLongW(Child, GWL_EXSTYLE) == (LONG)(WS_EX_NOPARENTNOTIFY | ExStyle),
       "%s: control %u has the extended style %#lx, not %#lx\n", s_Case->Name, Id, GetWindowLongW(Child, GWL_EXSTYLE),
       WS_EX_NOPARENTNOTIFY | ExStyle);
    GetWindowRect(Child, &Rect);
    MapWindowPoints(NULL, Box, (POINT *)&Rect, 2);
    ok(Rect.left == Left && Rect.top == Top && Rect.right == Right && Rect.bottom == Bottom,
       "%s: control %u is at %ld,%ld-%ld,%ld, not %d,%d-%d,%d\n", s_Case->Name, Id, Rect.left, Rect.top, Rect.right, Rect.bottom,
       Left, Top, Right, Bottom);
}

static VOID
CheckBox(HWND Box)
{
    const UINT Style = s_Case->Style;
    const BOOL Icon = (Style & MB_ICONMASK) != 0, Rtl = (Style & MB_RTLREADING) != 0, RightText = (Style & MB_RIGHT) != 0;
    const BOOL System = (Style & MB_SYSTEMMODAL) != 0;
    const INT IconX = Icon ? GetSystemMetrics(SM_CXICON) : 0, IconY = Icon ? GetSystemMetrics(SM_CYICON) : 0;
    const INT Caption = GetSystemMetrics(SM_CYCAPTION);
    const DWORD ExStyle = Rtl ? WS_EX_LAYOUTRTL : 0;
    INT Space, Buttons, Pitch, Limit, Step, Width = 0, Height = 0, Block = 0, Left, Top, X, Y;
    UINT Default = (Style & MB_DEFMASK) >> 8, i;
    DWORD Expected;
    LOGFONTW Used = { 0 }, Wanted = { 0 };
    RECT Rect, Work;
    HFONT Old;
    HWND Child;
    HDC Dc;

    if (Default >= s_Case->Count)
        Default = 0;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    Space = 2 * PixelsX(14) + (Icon ? IconX + PixelsX(12) : 0);
    Pitch = PixelsX(50) + PixelsX(5);
    Buttons = s_Case->Count * Pitch - PixelsX(5);
    Limit = PixelsX(278) > Work.right - Work.left ? (Work.right - Work.left) * 5 / 8 : PixelsX(278);
    s_TitleWidth = min(s_TitleWidth, Limit - BOX_FRAME);
    Dc = GetDC(NULL);
    Old = SelectObject(Dc, s_Font);
    for (Step = 4; Step <= 7; Step++)
    {
        Limit = Step > 4 ? (Work.right - Work.left) * Step / 8 : min(PixelsX(278), Work.right - Work.left);
        SetRect(&Rect, 0, 0, Limit - BOX_FRAME - Space, 0);
        DrawTextW(Dc, s_Case->Text, -1, &Rect,
                  DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_EXPANDTABS | DT_NOPREFIX | (Rtl ? DT_RTLREADING : 0));
        Block = max(Rect.bottom, 1);
        Width = max(Rect.right + Space, Buttons + 2 * PixelsX(14));
        Width = max(Width, s_TitleWidth);
        Height = PixelsY(14) + PixelsY(24) + 2 * PixelsY(8) + max(Block, IconY);
        if (Step == 4 && PixelsX(278) > Work.right - Work.left)
        {
            SetRectEmpty(&Rect);
            DrawTextW(Dc, s_Case->Text, -1, &Rect, DT_CALCRECT | DT_EDITCONTROL | DT_EXPANDTABS | DT_NOPREFIX);
            if (Rect.right > Limit - BOX_FRAME - Space)
                continue;
        }
        if (Height + Caption <= Work.bottom - Work.top)
            break;
    }
    SelectObject(Dc, Old);
    ReleaseDC(NULL, Dc);

    GetObjectW((HFONT)SendMessageW(Box, WM_GETFONT, 0, 0), sizeof(Used), &Used);
    GetObjectW(s_Font, sizeof(Wanted), &Wanted);
    ok(Used.lfHeight == Wanted.lfHeight && Used.lfWeight == Wanted.lfWeight && !wcscmp(Used.lfFaceName, Wanted.lfFaceName),
       "%s: the box has the font %ld %ls, not %ld %ls\n", s_Case->Name, Used.lfHeight, Used.lfFaceName, Wanted.lfHeight,
       Wanted.lfFaceName);
    GetClientRect(Box, &Rect);
    ok(Rect.right == RoundX(Width) && Rect.bottom == RoundY(Height), "%s: the client area is %ldx%ld, not %dx%d\n", s_Case->Name,
       Rect.right, Rect.bottom, RoundX(Width), RoundY(Height));

    Expected = WS_POPUP | WS_CLIPSIBLINGS | WS_CAPTION | WS_SYSMENU | DS_ABSALIGN | DS_3DLOOK | DS_SETFONT | DS_NOIDLEMSG |
               (System ? DS_SYSMODAL | DS_SETFOREGROUND : DS_MODALFRAME);
    ok((GetWindowLongW(Box, GWL_STYLE) & ~WS_VISIBLE) == (LONG)Expected, "%s: the box has the style %#lx, not %#lx\n", s_Case->Name,
       GetWindowLongW(Box, GWL_STYLE), Expected);
    Expected = WS_EX_CONTROLPARENT | WS_EX_WINDOWEDGE | (System ? WS_EX_TOPMOST : WS_EX_DLGMODALFRAME) |
               ((Style & MB_TOPMOST) ? WS_EX_TOPMOST : 0) | ExStyle | (RightText && !Rtl ? WS_EX_RIGHT : 0);
    ok(GetWindowLongW(Box, GWL_EXSTYLE) == (LONG)Expected, "%s: the box has the extended style %#lx, not %#lx\n", s_Case->Name,
       GetWindowLongW(Box, GWL_EXSTYLE), Expected);

    GetWindowRect(Box, &Rect);
    X = Work.left + RoundX((Work.right - Work.left - Width) / 2);
    Y = Work.top + RoundY((Work.bottom - Work.top - Height + Caption) / 2);
    X = max(min(X, Work.right - (Rect.right - Rect.left)), Work.left);
    Y = max(min(Y, Work.bottom - 4 - (Rect.bottom - Rect.top)), Work.top);
    if (Work.left == 0 && Work.top == 0)
        ok(Rect.left == X && Rect.top == Y, "%s: the box is at %ld,%ld, not %d,%d\n", s_Case->Name, Rect.left, Rect.top, X, Y);

    Child = GetWindow(Box, GW_CHILD);
    Top = RoundY(Height - PixelsY(14) - PixelsY(9) + BOX_FRAME);
    for (i = 0; i < s_Case->Count; i++)
    {
        INT Units = MulDiv(Width - Buttons - PixelsX(14) + BOX_FRAME + i * Pitch, 4, s_UnitX);

        CheckChild(Box, Child, (Style & MB_TYPEMASK) == MB_OK && s_Case->Ids[i] == IDOK ? IDCANCEL : s_Case->Ids[i], L"Button",
                   (i ? 0 : WS_GROUP) | WS_TABSTOP | (i == Default ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON), ExStyle, PixelsX(Units),
                   Top, PixelsX(Units) + PixelsX(50), Top + PixelsY(14));
        if (i == Default)
            ok(GetFocus() == Child, "%s: the focus is on %p, not on button %u\n", s_Case->Name, GetFocus(), i);
        Child = GetWindow(Child, GW_HWNDNEXT);
    }
    if (Icon)
    {
        CheckChild(Box, Child, ID_BOX_ICON, L"Static", WS_GROUP | SS_ICON, ExStyle, PixelsX(14), PixelsY(14), PixelsX(14) + IconX,
                   PixelsY(14) + IconY);
        Child = GetWindow(Child, GW_HWNDNEXT);
    }
    if (!Rtl && (!RightText || s_DefaultFont))
    {
        Left = RightText ? PixelsX(28) - GetSystemMetrics(SM_CXSMSIZE) + BOX_FRAME : PixelsX(7);
        Left = RoundX(Left + Space - 2 * PixelsX(14));
        Top = RoundY(PixelsY(14) + max((IconY - Block) / 2, 0));
        CheckChild(Box, Child, ID_BOX_TEXT, L"Static", WS_GROUP | SS_NOPREFIX | SS_EDITCONTROL | (RightText ? SS_RIGHT : SS_LEFT),
                   RightText ? WS_EX_RIGHT : 0, Left, Top,
                   Left + PixelsX(MulDiv(Width - Space, 4, s_UnitX) + 1), Top + PixelsY(MulDiv(Block, 8, s_UnitY) + 1));
    }
    ok(GetWindow(Child, GW_HWNDNEXT) == NULL, "%s: there is another control behind the text\n", s_Case->Name);
}

static LRESULT CALLBACK
BoxHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    WCHAR Name[16] = L"";

    if (Code == HCBT_ACTIVATE && !s_Seen && GetClassNameW((HWND)wParam, Name, RTL_NUMBER_OF(Name)) && !wcscmp(Name, L"#32770"))
        s_Seen = TRUE;
    return CallNextHookEx(s_Hook, Code, wParam, lParam);
}

static UINT s_Command;

static VOID CALLBACK
AnswerTimer(HWND hWnd, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Box = GetActiveWindow();

    if (!s_Seen || !Box)
        return;
    KillTimer(NULL, Id);
    if (s_Command == SC_CLOSE)
        SendMessageW(Box, WM_SYSCOMMAND, SC_CLOSE, 0);
    else if (s_Command == VK_ESCAPE)
        PostMessageW(GetFocus(), WM_KEYDOWN, VK_ESCAPE, 0);
    else if (s_Command)
        SendMessageW(Box, WM_COMMAND, s_Command, 0);
    else
        SendMessageW(GetFocus(), BM_CLICK, 0, 0);
}

static VOID
TestAnswers(VOID)
{
    static const struct { UINT Style; UINT Command; INT Result; } Answers[] =
    {
        { MB_OK, 0, IDOK }, { MB_OK, IDCANCEL, IDOK }, { MB_OK, SC_CLOSE, IDOK }, { MB_OK, VK_ESCAPE, IDOK },
        { MB_OK | MB_DEFBUTTON4, 0, IDOK },
        { MB_OKCANCEL, 0, IDOK }, { MB_OKCANCEL, SC_CLOSE, IDCANCEL }, { MB_OKCANCEL, VK_ESCAPE, IDCANCEL },
        { MB_YESNO, 0, IDYES }, { MB_YESNO | MB_DEFBUTTON2, 0, IDNO }, { MB_YESNOCANCEL | MB_DEFBUTTON3, 0, IDCANCEL },
        { MB_CANCELTRYCONTINUE, 0, IDCANCEL }, { MB_CANCELTRYCONTINUE | MB_DEFBUTTON2, 0, IDTRYAGAIN },
        { MB_ABORTRETRYIGNORE | MB_DEFBUTTON4, 0, IDABORT },
    };
    INT Result;
    UINT i;

    for (i = 0; i < RTL_NUMBER_OF(Answers); i++)
    {
        s_Seen = FALSE;
        s_Command = Answers[i].Command;
        SetTimer(NULL, 0, 10, AnswerTimer);
        Result = MessageBoxW(NULL, L"Hi", L"Answer", Answers[i].Style);
        ok(Result == Answers[i].Result, "Style %#x, command %#x: %d, not %d\n", Answers[i].Style, Answers[i].Command, Result,
           Answers[i].Result);
    }
}

static VOID CALLBACK
BoxTimer(HWND hWnd, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Box = GetActiveWindow();

    if (!s_Seen || !Box)
        return;
    KillTimer(NULL, Id);
    CheckBox(Box);
    EndDialog(Box, IDOK);
}

static VOID
TestFont(PCSTR FontName, const BOX_CASE *Cases, UINT Count)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    HFONT TitleFont, Old;
    LOGFONTW Font;
    SIZE Size;
    UINT i;
    HDC Dc;

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    TitleFont = CreateFontIndirectW(&Metrics.lfCaptionFont);
    Font = Metrics.lfMessageFont;
    if (Font.lfHeight < 0)
        Font.lfHeight++;
    s_Font = CreateFontIndirectW(&Font);
    GetUnits(s_Font);
    trace("%s: message font %ld %ls, units %ux%u\n", FontName, Metrics.lfMessageFont.lfHeight, Metrics.lfMessageFont.lfFaceName,
          s_UnitX, s_UnitY);
    for (i = 0; i < Count; i++)
    {
        /* The width of the caption buttons changes behind GetSystemMetrics once the metrics have been set */
        if (!s_DefaultFont && Cases[i].Title[0] && wcslen(Cases[i].Title) < 100)
            continue;
        s_Case = &Cases[i];
        s_Seen = FALSE;
        Dc = GetDC(NULL);
        Old = SelectObject(Dc, TitleFont);
        GetTextExtentPoint32W(Dc, s_Case->Title, wcslen(s_Case->Title), &Size);
        SelectObject(Dc, Old);
        ReleaseDC(NULL, Dc);
        s_TitleWidth = Size.cx + 2 * GetSystemMetrics(SM_CXSMSIZE);
        SetTimer(NULL, 0, 10, BoxTimer);
        ok(MessageBoxW(NULL, Cases[i].Text, Cases[i].Title, Cases[i].Style) == IDOK, "%s: the message box failed\n", Cases[i].Name);
        ok(s_Seen, "%s: no message box was activated\n", Cases[i].Name);
    }
    DeleteObject(TitleFont);
    DeleteObject(s_Font);
}

static INT_PTR CALLBACK
EmptyDialogProc(HWND hDlg, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static VOID
TestDialogs(VOID)
{
    static const DWORD Styles[] = { WS_POPUP | WS_CAPTION, WS_POPUP | WS_CAPTION | DS_MODALFRAME, WS_POPUP, WS_POPUP | WS_BORDER };
    struct
    {
        DLGTEMPLATE Template;
        WORD Menu, Class, Title, PointSize;
    } Dialog;
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    LOGFONTW Font = { 0 };
    RECT Rect, Work;
    HWND hDlg;
    UINT i;

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    for (i = 0; i < RTL_NUMBER_OF(Styles); i++)
    {
        ZeroMemory(&Dialog, sizeof(Dialog));
        Dialog.Template.style = Styles[i] | DS_ABSALIGN;
        Dialog.Template.x = Dialog.Template.y = 5000;
        Dialog.Template.cx = Dialog.Template.cy = 60;
        hDlg = CreateDialogIndirectParamW(GetModuleHandleW(NULL), &Dialog.Template, NULL, EmptyDialogProc, 0);
        ok(hDlg != NULL, "%#lx: no dialog, error %lu\n", Styles[i], GetLastError());
        GetWindowRect(hDlg, &Rect);
        ok(Rect.right == Work.right && Rect.bottom == Work.bottom - 4, "%#lx: the dialog ends at %ld,%ld, not %ld,%ld\n",
           Styles[i], Rect.right, Rect.bottom, Work.right, Work.bottom - 4);
        DestroyWindow(hDlg);
    }

    ZeroMemory(&Dialog, sizeof(Dialog));
    Dialog.Template.style = WS_POPUP | WS_CAPTION | DS_SETFONT;
    Dialog.Template.cx = Dialog.Template.cy = 60;
    Dialog.PointSize = 0x7FFF;
    hDlg = CreateDialogIndirectParamW(GetModuleHandleW(NULL), &Dialog.Template, NULL, EmptyDialogProc, 0);
    ok(hDlg != NULL, "No dialog with the message font, error %lu\n", GetLastError());
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    GetObjectW((HFONT)SendMessageW(hDlg, WM_GETFONT, 0, 0), sizeof(Font), &Font);
    ok(Font.lfHeight == Metrics.lfMessageFont.lfHeight + (Metrics.lfMessageFont.lfHeight < 0), "The dialog has a font of %ld, the message font %ld\n",
       Font.lfHeight, Metrics.lfMessageFont.lfHeight);
    ok(!wcscmp(Font.lfFaceName, Metrics.lfMessageFont.lfFaceName), "The dialog has the font %ls\n", Font.lfFaceName);
    DestroyWindow(hDlg);
}

START_TEST(MessageBoxLayout)
{
    static WCHAR Words[2000], Tall[600], TallWide[1000];
    static const BOX_CASE Cases[] =
    {
        { "short", L"", L"Hi", MB_OK, 1, { IDOK } },
        { "empty", L"", L"", MB_OK, 1, { IDOK } },
        { "OK, Cancel", L"", L"Hi", MB_OKCANCEL, 2, { IDOK, IDCANCEL } },
        { "Yes, No", L"", L"Do you want to save changes to Untitled?", MB_YESNO | MB_ICONQUESTION, 2, { IDYES, IDNO } },
        { "Yes, No, Cancel", L"", L"Hi", MB_YESNOCANCEL | MB_ICONINFORMATION, 3, { IDYES, IDNO, IDCANCEL } },
        { "Abort, Help", L"", L"Two\nlines", MB_ABORTRETRYIGNORE | MB_HELP | MB_ICONSTOP, 4, { IDABORT, IDRETRY, IDIGNORE, IDHELP } },
        { "Try Again", L"", L"Hi", MB_CANCELTRYCONTINUE | MB_DEFBUTTON2, 3, { IDCANCEL, IDTRYAGAIN, IDCONTINUE } },
        { "Retry", L"", L"One\nTwo\nThree\nFour\n", MB_RETRYCANCEL | MB_DEFBUTTON2, 2, { IDRETRY, IDCANCEL } },
        { "default button 3 of 1", L"", L"Hi", MB_OK | MB_DEFBUTTON3, 1, { IDOK } },
        { "ampersand and tab", L"", L"a\tb && &c", MB_OK, 1, { IDOK } },
        { "topmost", L"", L"Hi", MB_OK | MB_TOPMOST, 1, { IDOK } },
        { "system modal", L"", L"Hi", MB_OK | MB_SYSTEMMODAL, 1, { IDOK } },
        { "right", L"", L"Hi", MB_OK | MB_RIGHT, 1, { IDOK } },
        { "right, icon", L"", L"Some text to the right", MB_OK | MB_RIGHT | MB_ICONSTOP, 1, { IDOK } },
        { "right to left", L"", L"Hi", MB_YESNO | MB_RTLREADING | MB_ICONSTOP, 2, { IDYES, IDNO } },
        { "title", L"A title", L"", MB_OK, 1, { IDOK } },
        { "long title", L"A title that is longer than the text", L"Hi", MB_OK | MB_ICONSTOP, 1, { IDOK } },
        { "endless title", Words, L"Hi", MB_YESNO, 2, { IDYES, IDNO } },
        { "words", L"", Words, MB_OK, 1, { IDOK } },
        { "words, icon", L"", Words, MB_YESNO | MB_ICONWARNING, 2, { IDYES, IDNO } },
        { "tall", L"", Tall, MB_OK, 1, { IDOK } },
        { "tall, icon", L"", Tall, MB_OK | MB_ICONSTOP, 1, { IDOK } },
        { "tall and wide", L"", TallWide, MB_OK, 1, { IDOK } },
        { "tall and wide, icon", L"", TallWide, MB_OK | MB_ICONSTOP, 1, { IDOK } },
    };
    static const struct { LONG Height; LONG Weight; PCWSTR Face; } Fonts[] =
    {
        { -20, FW_BOLD, L"Segoe UI" }, { -16, FW_NORMAL, L"Tahoma" }, { -28, FW_NORMAL, L"Tahoma" }, { 14, FW_NORMAL, L"Tahoma" },
    };
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) }, Changed;
    UINT i;

    for (i = 0; i < 60; i++)
        wcscat(Words, L"some more words ");
    for (i = 0; i < 40; i++)
        wcscat(Tall, L"line\n");
    for (i = 0; i < 30; i++)
        wcscat(TallWide, i % 6 ? L"line\n" : L"A longer line of text that needs more than one line in a narrow message box\n");

    s_Hook = SetWindowsHookExW(WH_CBT, BoxHook, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "No hook, error %lu\n", GetLastError());
    TestAnswers();
    TestDialogs();
    s_DefaultFont = TRUE;
    TestFont("default", Cases, RTL_NUMBER_OF(Cases));
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0), "No metrics, error %lu\n", GetLastError());
    s_DefaultFont = FALSE;
    for (i = 0; i < RTL_NUMBER_OF(Fonts); i++)
    {
        Changed = Metrics;
        Changed.lfMessageFont.lfHeight = Fonts[i].Height;
        Changed.lfMessageFont.lfWeight = Fonts[i].Weight;
        wcscpy(Changed.lfMessageFont.lfFaceName, Fonts[i].Face);
        ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Changed), &Changed, 0), "Font %u was refused, error %lu\n", i,
           GetLastError());
        TestDialogs();
        TestFont("changed", Cases, RTL_NUMBER_OF(Cases));
    }
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    UnhookWindowsHookEx(s_Hook);
}
