/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Checks that themed caption button glyphs follow the DPI and the caption colors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>

typedef DPI_AWARENESS_CONTEXT (WINAPI *PSETTHREADDPIAWARENESSCONTEXT)(DPI_AWARENESS_CONTEXT);
typedef UINT (WINAPI *PGETDPIFORSYSTEM)(void);

#define GLYPH_CONTRAST 64

typedef struct _GLYPH_SCAN
{
    COLORREF Background;
    RECT Box;
    int Count;
    COLORREF Strongest;
} GLYPH_SCAN;

static void Pump(DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    while (GetTickCount() - Start < Milliseconds)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
}

static int Win11GlyphSize(UINT Dpi)
{
    if (Dpi >= 192)
        return 20;
    if (Dpi >= 144)
        return 15;
    if (Dpi >= 120)
        return 12;
    return 10;
}

static int Luma(COLORREF Color)
{
    return (GetRValue(Color) * 299 + GetGValue(Color) * 587 + GetBValue(Color) * 114) / 1000;
}

static COLORREF PixelColor(DWORD Pixel)
{
    return RGB((Pixel >> 16) & 0xFF, (Pixel >> 8) & 0xFF, Pixel & 0xFF);
}

static BOOL ScanButton(const RECT *Button, int Reach, GLYPH_SCAN *Scan)
{
    int Width = Button->right - Button->left, Height = Button->bottom - Button->top;
    int Left = max(0, Width / 2 - Reach), Right = min(Width, Width / 2 + Reach);
    int Top = max(0, Height / 2 - Reach), Bottom = min(Height, Height / 2 + Reach);
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER)}};
    int Histogram[256] = {0};
    DWORD *Bits;
    HBITMAP Bitmap;
    HDC Screen, Memory;
    HGDIOBJ Old;
    int x, y, i, Median, Seen = 0, Strength = -1;
    BOOL Result;

    if (Width <= 0 || Height <= 0)
        return FALSE;
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (!Memory || !Bitmap)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (Memory)
            DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
        return FALSE;
    }
    Old = SelectObject(Memory, Bitmap);
    Result = BitBlt(Memory, 0, 0, Width, Height, Screen, Button->left, Button->top, SRCCOPY);
    GdiFlush();
    if (Result)
    {
        for (i = 0; i < Width * Height; i++)
            Histogram[Luma(PixelColor(Bits[i]))]++;
        for (Median = 0; Median < 255; Median++)
        {
            Seen += Histogram[Median];
            if (Seen * 2 >= Width * Height)
                break;
        }
        Scan->Background = PixelColor(Bits[0]);
        for (i = 0; i < Width * Height; i++)
        {
            if (Luma(PixelColor(Bits[i])) == Median)
            {
                Scan->Background = PixelColor(Bits[i]);
                break;
            }
        }
        SetRect(&Scan->Box, Width, Height, -1, -1);
        Scan->Count = 0;
        Scan->Strongest = Scan->Background;
        for (y = Top; y < Bottom; y++)
        {
            for (x = Left; x < Right; x++)
            {
                COLORREF Color = PixelColor(Bits[y * Width + x]);
                int Difference = abs(Luma(Color) - Luma(Scan->Background));

                if (Difference < GLYPH_CONTRAST)
                    continue;
                Scan->Count++;
                Scan->Box.left = min(Scan->Box.left, x);
                Scan->Box.top = min(Scan->Box.top, y);
                Scan->Box.right = max(Scan->Box.right, x + 1);
                Scan->Box.bottom = max(Scan->Box.bottom, y + 1);
                if (Difference > Strength)
                {
                    Strength = Difference;
                    Scan->Strongest = Color;
                }
            }
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Result;
}

static void CheckGlyph(const char *Name, const RECT *Button, UINT Dpi, BOOL Line)
{
    int Expected = Win11GlyphSize(Dpi);
    int Width, Height, Center;
    GLYPH_SCAN Scan;

    if (!ScanButton(Button, Expected, &Scan))
    {
        ok(0, "%s: cannot read the button pixels\n", Name);
        return;
    }
    ok(Scan.Count > 0, "%s: no glyph pixel on background %06lx\n", Name, Scan.Background);
    if (!Scan.Count)
        return;
    Width = Scan.Box.right - Scan.Box.left;
    Height = Scan.Box.bottom - Scan.Box.top;
    trace("%s at %u DPI: button %ldx%ld, glyph %dx%d at %ld,%ld, background %06lx, glyph color %06lx\n", Name, Dpi,
          Button->right - Button->left, Button->bottom - Button->top, Width, Height, Scan.Box.left, Scan.Box.top,
          Scan.Background, Scan.Strongest);
    ok(abs(Width - Expected) <= Expected / 4, "%s: glyph width %d, expected about %d at %u DPI\n", Name, Width,
       Expected, Dpi);
    if (Line)
        ok(Height <= MulDiv(2, Dpi, 96) + 1, "%s: glyph height %d at %u DPI\n", Name, Height, Dpi);
    else
        ok(abs(Height - Expected) <= Expected / 4, "%s: glyph height %d, expected about %d at %u DPI\n", Name,
           Height, Expected, Dpi);
    Center = Scan.Box.left + Scan.Box.right - (Button->right - Button->left);
    ok(abs(Center) <= 6, "%s: glyph off center horizontally by %d half pixels\n", Name, Center);
    Center = Scan.Box.top + Scan.Box.bottom - (Button->bottom - Button->top);
    ok(abs(Center) <= 6, "%s: glyph off center vertically by %d half pixels\n", Name, Center);
    if (Luma(Scan.Background) >= 128)
        ok(Luma(Scan.Strongest) < Luma(Scan.Background), "%s: glyph %06lx is not darker than the light caption %06lx\n",
           Name, Scan.Strongest, Scan.Background);
    else
        ok(Luma(Scan.Strongest) > Luma(Scan.Background), "%s: glyph %06lx is not lighter than the dark caption %06lx\n",
           Name, Scan.Strongest, Scan.Background);
}

static void CheckThemeButton(const char *Name, HTHEME Theme, int Part, const RECT *Button)
{
    int Width = Button->right - Button->left, Height = Button->bottom - Button->top;
    SIZE Size;

    ok(SUCCEEDED(GetThemePartSize(Theme, NULL, Part, 1, NULL, TS_MIN, &Size)), "%s: no part size\n", Name);
    ok(Width == Size.cx && Height == Size.cy, "%s: button %dx%d, expected the %ldx%ld part at 96 DPI\n", Name,
       Width, Height, Size.cx, Size.cy);
}

static void CheckRedClose(const RECT *Close)
{
    GLYPH_SCAN Scan;

    if (!ScanButton(Close, 1, &Scan))
    {
        ok(0, "close button: cannot read the button pixels\n");
        return;
    }
    ok(GetRValue(Scan.Background) > GetGValue(Scan.Background) + 64 &&
       GetRValue(Scan.Background) > GetBValue(Scan.Background) + 64,
       "close button: normal background %06lx is not the red theme part\n", Scan.Background);
}

static void CheckHover(const RECT *Max, const RECT *Close, UINT Dpi)
{
    int Reach = Win11GlyphSize(Dpi);
    GLYPH_SCAN Normal, Hot;
    POINT Old;

    GetCursorPos(&Old);
    if (!ScanButton(Max, Reach, &Normal))
        return;
    SetCursorPos((Max->left + Max->right) / 2, (Max->top + Max->bottom) / 2);
    Pump(600);
    if (ScanButton(Max, Reach, &Hot))
    {
        if (Luma(Normal.Background) >= 128)
            ok(Luma(Hot.Background) < Luma(Normal.Background),
               "max button: hot background %06lx is not darker than %06lx on a light caption\n", Hot.Background,
               Normal.Background);
        else
            ok(Luma(Hot.Background) > Luma(Normal.Background),
               "max button: hot background %06lx is not lighter than %06lx on a dark caption\n", Hot.Background,
               Normal.Background);
    }
    SetCursorPos((Close->left + Close->right) / 2, (Close->top + Close->bottom) / 2);
    Pump(600);
    if (ScanButton(Close, Reach, &Hot))
    {
        ok(GetRValue(Hot.Background) > GetGValue(Hot.Background) + 64 &&
           GetRValue(Hot.Background) > GetBValue(Hot.Background) + 64,
           "close button: hot background %06lx is not red\n", Hot.Background);
        ok(Luma(Hot.Strongest) > Luma(Hot.Background), "close button: hot glyph %06lx is not lighter than %06lx\n",
           Hot.Strongest, Hot.Background);
    }
    SetCursorPos(Old.x, Old.y);
    Pump(200);
}

static BOOL WriteProbe(PCWSTR Path, const char *Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Done;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = WriteFile(File, Text, lstrlenA(Text), &Written, NULL) && Written == (DWORD)lstrlenA(Text);
    CloseHandle(File);
    return Done;
}

static void ProbeDirectory(PCWSTR Name, PWSTR Root, DWORD Length)
{
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, Length);
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\aurorae");
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\themes");
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\");
    lstrcatW(Root, Name);
    CreateDirectoryW(Root, NULL);
}

static BOOL ReapplyTheme(void)
{
    typedef HRESULT(WINAPI *PFN_SET_STYLE)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD);
    PFN_SET_STYLE pSetStyle =
        (PFN_SET_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    WCHAR Theme[MAX_PATH], Color[MAX_PATH], Size[MAX_PATH];

    return pSetStyle && SUCCEEDED(GetCurrentThemeName(Theme, ARRAYSIZE(Theme), Color, ARRAYSIZE(Color), Size,
                                                      ARRAYSIZE(Size))) &&
           pSetStyle(Theme, Color, Size, 0) == S_OK;
}

/* The program's own drawing is read back only where the compositor does not draw the frame */
static void DrawOwnFrame(HWND Wnd)
{
    enum DWMNCRENDERINGPOLICY Policy = DWMNCRP_DISABLED;

    ok(DwmSetWindowAttribute(Wnd, DWMWA_NCRENDERING_POLICY, &Policy, sizeof(Policy)) == S_OK,
       "The frame could not be left to the program\n");
}

static void TestCaptionDecoration(void)
{
    static const char Close[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\">\n"
        "<rect id=\"active-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#ff00ff\"/>\n"
        "<rect id=\"inactive-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#ff00ff\"/>\n"
        "</svg>\n";
    static const char Decoration[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"30\" height=\"30\">\n"
        "<rect id=\"decoration-center\" x=\"10\" y=\"10\" width=\"10\" height=\"10\" fill=\"#202020\"/>\n</svg>\n";
    static const char Config[] = "[General]\nActiveTextColor=255,255,255\nInactiveTextColor=160,160,160\n";
    static const PCWSTR Files[] = { L"close.svg", L"decoration.svg", L"aero-captionrc" };
    const char *Texts[] = { Close, Decoration, Config };
    WCHAR Theme[MAX_PATH] = L"", Root[MAX_PATH], Path[MAX_PATH];
    TITLEBARINFOEX Info = {sizeof(Info)};
    WNDCLASSW Class = {0};
    RECT Window;
    COLORREF Pixel;
    HWND Wnd;
    HDC Dc;
    UINT i;

    if (FAILED(GetCurrentThemeName(Theme, ARRAYSIZE(Theme), NULL, 0, NULL, 0)) || lstrlenW(Theme) < 13 ||
        lstrcmpiW(Theme + lstrlenW(Theme) - 13, L"aero.msstyles"))
    {
        skip("The default visual style is not active: %ls\n", Theme);
        return;
    }
    ProbeDirectory(L"aero-caption", Root, ARRAYSIZE(Root));
    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        wsprintfW(Path, L"%s\\%s", Root, Files[i]);
        ok(WriteProbe(Path, Texts[i]), "The probe decoration file %ls could not be written\n", Files[i]);
    }
    ok(ReapplyTheme(), "The visual style could not be applied again\n");

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    Class.lpszClassName = L"CaptionDecorationFixture";
    RegisterClassW(&Class);
    Wnd = CreateWindowExW(WS_EX_CONTEXTHELP | WS_EX_DLGMODALFRAME, Class.lpszClassName, L"Caption decoration",
                          WS_POPUP | WS_CAPTION | WS_SYSMENU, 120, 120, 420, 260, NULL, NULL, Class.hInstance, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Wnd)
    {
        DrawOwnFrame(Wnd);
        ShowWindow(Wnd, SW_SHOWNORMAL);
        RedrawWindow(Wnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        GetWindowRect(Wnd, &Window);
        ok(SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info) != 0 || Info.rgrect[5].right > Info.rgrect[5].left,
           "WM_GETTITLEBARINFOEX failed\n");
        ok(!IsRectEmpty(&Info.rgrect[5]), "The window has no close button\n");
        Dc = GetWindowDC(Wnd);
        Pixel = GetPixel(Dc, Info.rgrect[5].left - Window.left + 2, Info.rgrect[5].top - Window.top + 2);
        ReleaseDC(Wnd, Dc);
        ok(Pixel == RGB(255, 0, 255),
           "The close button next to the help button shows 0x%06lx instead of the plate of the theme's caption "
           "decoration\n", Pixel);
        DestroyWindow(Wnd);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        wsprintfW(Path, L"%s\\%s", Root, Files[i]);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Root);
    ReapplyTheme();
}

static void TestStandaloneClose(void)
{
    WCHAR Theme[MAX_PATH] = L"";
    TITLEBARINFOEX Info = {sizeof(Info)};
    WNDCLASSW Class = {0};
    COLORREF Opaque = RGB(0x40, 0x80, 0xC0);
    RECT Window, Close;
    BOOL Mirror = TRUE;
    HWND Wnd;
    HDC Dc;
    LONG x, y;

    if (FAILED(GetCurrentThemeName(Theme, ARRAYSIZE(Theme), NULL, 0, NULL, 0)) || lstrlenW(Theme) < 13 ||
        lstrcmpiW(Theme + lstrlenW(Theme) - 13, L"aero.msstyles"))
    {
        skip("The default visual style is not active: %ls\n", Theme);
        return;
    }
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    Class.lpszClassName = L"StandaloneCloseFixture";
    RegisterClassW(&Class);
    Wnd = CreateWindowExW(0, Class.lpszClassName, L"Standalone close", WS_POPUP | WS_CAPTION | WS_SYSMENU, 140, 140,
                          420, 260, NULL, NULL, Class.hInstance, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Wnd)
    {
        /* The desktop behind a translucent caption is not symmetric */
        ok(DwmSetWindowAttribute(Wnd, DWMWA_CAPTION_COLOR, &Opaque, sizeof(Opaque)) == S_OK,
           "The caption color was refused\n");
        ShowWindow(Wnd, SW_SHOWNORMAL);
        RedrawWindow(Wnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        GetWindowRect(Wnd, &Window);
        SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        Close = Info.rgrect[5];
        OffsetRect(&Close, -Window.left, -Window.top);
        ok(Close.right - Close.left > 8, "The close button is %ld pixels wide\n", Close.right - Close.left);
        Dc = GetWindowDC(Wnd);
        for (y = Close.top; y < Close.bottom; y++)
        {
            for (x = 0; x < 4 && Close.right - Close.left > 8; x++)
                Mirror &= GetPixel(Dc, Close.left + x, y) == GetPixel(Dc, Close.right - 1 - x, y);
        }
        ReleaseDC(Wnd, Dc);
        ok(Mirror, "The close button of a window without minimize and maximize buttons is not drawn standalone\n");
        DestroyWindow(Wnd);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

static void TestDarkCaptionFill(void)
{
    static const char Decoration[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"30\" height=\"30\">\n"
        "<rect id=\"decoration-center\" x=\"10\" y=\"10\" width=\"10\" height=\"10\" fill=\"#ff00ff\"/>\n</svg>\n";
    static const char Config[] = "[General]\nActiveTextColor=255,255,255\nInactiveTextColor=160,160,160\n";
    static const PCWSTR Names[] = { L"dark-caption", L"dark-caption-inactive" };
    WCHAR Theme[MAX_PATH] = L"", Root[MAX_PATH], Path[MAX_PATH];
    TITLEBARINFOEX Info = {sizeof(Info)};
    WNDCLASSW Class = {0};
    DWORD Light = 1, Saved = 0, Size = sizeof(Saved), Type = 0;
    BOOL HadSaved, Dark = TRUE;
    RECT Window;
    COLORREF Pixel;
    HKEY Key;
    HWND Wnd;
    HDC Dc;
    UINT i;

    if (FAILED(GetCurrentThemeName(Theme, ARRAYSIZE(Theme), NULL, 0, NULL, 0)) || lstrlenW(Theme) < 13 ||
        lstrcmpiW(Theme + lstrlenW(Theme) - 13, L"aero.msstyles"))
    {
        skip("The default visual style is not active: %ls\n", Theme);
        return;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                        NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The Personalize key could not be opened\n");
        return;
    }
    HadSaved = RegQueryValueExW(Key, L"SystemUsesLightTheme", NULL, &Type, (LPBYTE)&Saved, &Size) == ERROR_SUCCESS;
    RegSetValueExW(Key, L"SystemUsesLightTheme", 0, REG_DWORD, (const BYTE *)&Light, sizeof(Light));
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        ProbeDirectory(Names[i], Root, ARRAYSIZE(Root));
        wsprintfW(Path, L"%s\\decoration.svg", Root);
        ok(WriteProbe(Path, Decoration), "The probe decoration of %ls could not be written\n", Names[i]);
        wsprintfW(Path, L"%s\\%src", Root, Names[i]);
        ok(WriteProbe(Path, Config), "The probe decoration settings of %ls could not be written\n", Names[i]);
    }

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    Class.lpszClassName = L"DarkCaptionFixture";
    RegisterClassW(&Class);
    Wnd = CreateWindowExW(0, Class.lpszClassName, L"D", WS_OVERLAPPEDWINDOW, 160, 160, 420, 260, NULL, NULL,
                          Class.hInstance, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Wnd)
    {
        ok(DwmSetWindowAttribute(Wnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark)) == S_OK,
           "The dark title bar request failed\n");
        ShowWindow(Wnd, SW_SHOWNORMAL);
        DwmFlush();
        GetWindowRect(Wnd, &Window);
        Dc = GetWindowDC(Wnd);
        Pixel = GetPixel(Dc, (Window.right - Window.left) / 2, 3);
        ReleaseDC(Wnd, Dc);
        ok(Luma(Pixel) < 128, "The compositor draws the dark title bar of a light theme with 0x%06lx\n", Pixel);
        DrawOwnFrame(Wnd);
        RedrawWindow(Wnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        GetWindowRect(Wnd, &Window);
        SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        Dc = GetWindowDC(Wnd);
        Pixel = GetPixel(Dc, Info.rgrect[2].left - Window.left - 40, Info.rgrect[5].top - Window.top + 3);
        ReleaseDC(Wnd, Dc);
        ok(Pixel == RGB(255, 0, 255),
           "The dark title bar of a light theme shows 0x%06lx instead of the dark caption decoration\n", Pixel);
        DestroyWindow(Wnd);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE\\aurorae\\themes\\", Root, ARRAYSIZE(Root));
        lstrcatW(Root, Names[i]);
        wsprintfW(Path, L"%s\\decoration.svg", Root);
        DeleteFileW(Path);
        wsprintfW(Path, L"%s\\%src", Root, Names[i]);
        DeleteFileW(Path);
        RemoveDirectoryW(Root);
    }
    if (HadSaved)
        RegSetValueExW(Key, L"SystemUsesLightTheme", 0, Type, (const BYTE *)&Saved, Size);
    else
        RegDeleteValueW(Key, L"SystemUsesLightTheme");
    RegCloseKey(Key);
}

static void TestNoRedirectionGeometry(void)
{
    WNDCLASSW Class = {0};
    TITLEBARINFOEX Info = {sizeof(Info)};
    RECT Window;
    ULONG_PTR State, Row, Close;
    HWND Wnd;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"NoRedirectionGeometryFixture";
    RegisterClassW(&Class);
    Wnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, Class.lpszClassName, L"No redirection", WS_OVERLAPPEDWINDOW, 180,
                          180, 420, 260, NULL, NULL, Class.hInstance, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Wnd)
    {
        ShowWindow(Wnd, SW_SHOWNORMAL);
        UpdateWindow(Wnd);
        GetWindowRect(Wnd, &Window);
        SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        State = (ULONG_PTR)GetPropW(Wnd, DWM_PROP_CAPTION_STATE);
        Row = (ULONG_PTR)GetPropW(Wnd, DWM_PROP_CAPTION_ROW);
        Close = (ULONG_PTR)GetPropW(Wnd, DWM_PROP_CAPTION_CLOSE);
        ok((State & DWM_CAPTION_STATE_VALID) != 0, "A window without redirection published no caption state (0x%Ix)\n",
           (size_t)State);
        ok(Row != 0 && LOWORD(Row) == Info.rgrect[5].top - Window.top &&
               HIWORD(Row) == Info.rgrect[5].bottom - Window.top,
           "The published caption row 0x%Ix is not the close button's %ld..%ld\n", (size_t)Row,
           Info.rgrect[5].top - Window.top, Info.rgrect[5].bottom - Window.top);
        ok(Close != 0 && LOWORD(Close) == Window.right - Info.rgrect[5].right &&
               HIWORD(Close) == Window.right - Info.rgrect[5].left,
           "The published close span 0x%Ix is not the close button's %ld..%ld from the right\n", (size_t)Close,
           Window.right - Info.rgrect[5].right, Window.right - Info.rgrect[5].left);
        DestroyWindow(Wnd);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

static void TestDecorationRefresh(void)
{
    typedef HRESULT(WINAPI *PFN_SET_STYLE)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD);
    static const char Decoration[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"30\" height=\"30\">\n"
        "<rect id=\"decoration-center\" x=\"10\" y=\"10\" width=\"10\" height=\"10\" fill=\"#202020\"/>\n</svg>\n";
    static const char Config[] = "[General]\nActiveTextColor=255,255,255\nInactiveTextColor=160,160,160\n";
    static const char *const Plates[] = { "#ff00ff", "#00ffff" };
    static const COLORREF Colors[] = { RGB(255, 0, 255), RGB(0, 255, 255) };
    PFN_SET_STYLE pSetStyle =
        (PFN_SET_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    WCHAR Theme[MAX_PATH] = L"", Color[MAX_PATH] = L"", Size[MAX_PATH] = L"", Root[MAX_PATH], Path[MAX_PATH];
    char Close[512];
    WNDCLASSW Class = {0};
    UINT i;

    if (FAILED(GetCurrentThemeName(Theme, ARRAYSIZE(Theme), Color, ARRAYSIZE(Color), Size, ARRAYSIZE(Size))) ||
        lstrlenW(Theme) < 13 || lstrcmpiW(Theme + lstrlenW(Theme) - 13, L"aero.msstyles") || !pSetStyle)
    {
        skip("The default visual style is not active: %ls\n", Theme);
        return;
    }
    ProbeDirectory(L"aero-caption", Root, ARRAYSIZE(Root));
    wsprintfW(Path, L"%s\\decoration.svg", Root);
    WriteProbe(Path, Decoration);
    wsprintfW(Path, L"%s\\aero-captionrc", Root);
    WriteProbe(Path, Config);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    Class.lpszClassName = L"DecorationRefreshFixture";
    RegisterClassW(&Class);
    for (i = 0; i < ARRAYSIZE(Plates); i++)
    {
        TITLEBARINFOEX Info = {sizeof(Info)};
        RECT Window;
        COLORREF Pixel;
        HWND Wnd;
        HDC Dc;

        wsprintfA(Close, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\">\n"
                         "<rect id=\"active-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"%s\"/>\n"
                         "<rect id=\"inactive-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"%s\"/>\n"
                         "</svg>\n", Plates[i], Plates[i]);
        wsprintfW(Path, L"%s\\close.svg", Root);
        ok(WriteProbe(Path, Close), "The probe close button could not be written\n");
        if (i)
            ok(ReapplyTheme(), "The visual style could not be applied again\n");
        else
            ReapplyTheme();
        Wnd = CreateWindowExW(WS_EX_CONTEXTHELP | WS_EX_DLGMODALFRAME, Class.lpszClassName, L"Refresh",
                              WS_POPUP | WS_CAPTION | WS_SYSMENU, 120, 120, 420, 260, NULL, NULL, Class.hInstance, NULL);
        if (!Wnd)
            continue;
        DrawOwnFrame(Wnd);
        ShowWindow(Wnd, SW_SHOWNORMAL);
        RedrawWindow(Wnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        GetWindowRect(Wnd, &Window);
        SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        Dc = GetWindowDC(Wnd);
        Pixel = GetPixel(Dc, Info.rgrect[5].left - Window.left + 2, Info.rgrect[5].top - Window.top + 2);
        ReleaseDC(Wnd, Dc);
        ok(Pixel == Colors[i], "After %s the close button shows 0x%06lx instead of the decoration's 0x%06lx\n",
           i ? "the visual style was applied again" : "the decoration was written", Pixel, Colors[i]);
        DestroyWindow(Wnd);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    wsprintfW(Path, L"%s\\close.svg", Root);
    DeleteFileW(Path);
    wsprintfW(Path, L"%s\\decoration.svg", Root);
    DeleteFileW(Path);
    wsprintfW(Path, L"%s\\aero-captionrc", Root);
    DeleteFileW(Path);
    RemoveDirectoryW(Root);
    pSetStyle(Theme, Color, Size, 0);
}

static void TestCaptionButtons(void)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    PSETTHREADDPIAWARENESSCONTEXT pSetThreadDpiAwarenessContext =
        (PSETTHREADDPIAWARENESSCONTEXT)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    PGETDPIFORSYSTEM pGetDpiForSystem = (PGETDPIFORSYSTEM)GetProcAddress(User32, "GetDpiForSystem");
    TITLEBARINFOEX Info = {sizeof(Info)};
    DPI_AWARENESS_CONTEXT OldContext;
    WNDCLASSW Class = {0};
    BOOL NoTransition = TRUE, Composed = FALSE;
    HRESULT Hr;
    HWND Wnd;
    MSG Msg;
    UINT Dpi;

    if (!pSetThreadDpiAwarenessContext || !pGetDpiForSystem)
    {
        skip("No per-thread DPI awareness\n");
        return;
    }
    OldContext = pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    Dpi = pGetDpiForSystem();
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CaptionGlyphs";
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&Class);
    Wnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Caption glyphs", WS_OVERLAPPEDWINDOW,
                          MulDiv(40, Dpi, 96), MulDiv(40, Dpi, 96), MulDiv(360, Dpi, 96), MulDiv(200, Dpi, 96), NULL,
                          NULL, Class.hInstance, NULL);
    ok(Wnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Wnd)
    {
        pSetThreadDpiAwarenessContext(OldContext);
        return;
    }
    Hr = DwmSetWindowAttribute(Wnd, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ok(Hr == S_OK, "The opening animation could not be turned off: %#lx\n", Hr);
    ShowWindow(Wnd, SW_SHOWNORMAL);
    SetForegroundWindow(Wnd);
    SetCursorPos(MulDiv(220, Dpi, 96), MulDiv(180, Dpi, 96));
    UpdateWindow(Wnd);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    /* Without a compositor the window already drew on the screen */
    Hr = DwmIsCompositionEnabled(&Composed);
    ok(Hr == S_OK, "DwmIsCompositionEnabled failed: %#lx\n", Hr);
    if (Composed)
    {
        Hr = DwmFlush();
        ok(Hr == S_OK, "DwmFlush failed: %#lx\n", Hr);
    }
    SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
    if (Hr != S_OK)
        skip("The window is not on the screen\n");
    else if (Dpi <= 96)
    {
        HTHEME Theme = OpenThemeData(Wnd, L"WINDOW");

        ok(Theme != NULL, "OpenThemeData failed\n");
        if (Theme)
        {
            CheckThemeButton("min button", Theme, WP_MINBUTTON, &Info.rgrect[2]);
            CheckThemeButton("max button", Theme, WP_MAXBUTTON, &Info.rgrect[3]);
            CheckThemeButton("close button", Theme, WP_CLOSEBUTTON, &Info.rgrect[5]);
            CheckRedClose(&Info.rgrect[5]);
            CloseThemeData(Theme);
        }
    }
    else
    {
        CheckGlyph("min button", &Info.rgrect[2], Dpi, TRUE);
        CheckGlyph("max button", &Info.rgrect[3], Dpi, FALSE);
        CheckGlyph("close button", &Info.rgrect[5], Dpi, FALSE);
        CheckHover(&Info.rgrect[3], &Info.rgrect[5], Dpi);
    }
    DestroyWindow(Wnd);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    pSetThreadDpiAwarenessContext(OldContext);
}

START_TEST(CaptionGlyphs)
{
    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }
    TestCaptionButtons();
    TestStandaloneClose();
    TestNoRedirectionGeometry();
    TestDarkCaptionFill();
    TestDecorationRefresh();
    TestCaptionDecoration();
}
