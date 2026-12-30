/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Themed caption text must keep its ascenders and descenders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <libernt/dwmframe.h>

#define CAPTURE_WIDTH 200
#define TEXT_LEFT 32
/* A glow behind the text lifts the caption by far less than this */
#define TEXT_CONTRAST 64
#define BUTTON_WIDTH 46
#define BUTTON_HEIGHT 32
#define BUTTON_KEY 0x00202020u

typedef BOOL (WINAPI *PFN_THEME_DWM_DRAW_CAPTION_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);

static void
flush_messages(DWORD Timeout)
{
    DWORD Deadline = GetTickCount() + Timeout;
    MSG Message;

    do
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        if ((LONG)(Deadline - GetTickCount()) <= 0)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 25, QS_ALLINPUT);
    } while (TRUE);
}

static BOOL
capture_caption(HWND Window, DWORD *Pixels, int Height)
{
    BITMAPINFO Info;
    HDC WindowDc, MemDc;
    HBITMAP Bitmap, Old;
    DWORD *Bits = NULL;
    BOOL Result = FALSE, Composed = FALSE;
    RECT Rect = { 0 };

    /* DWM draws the caption of a composed window, only the screen shows it. */
    if (SUCCEEDED(DwmIsCompositionEnabled(&Composed)) && Composed)
    {
        GetWindowRect(Window, &Rect);
        DwmFlush();
        DwmFlush();
    }
    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = CAPTURE_WIDTH;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;

    WindowDc = Composed ? GetDC(NULL) : GetWindowDC(Window);
    MemDc = CreateCompatibleDC(WindowDc);
    Bitmap = CreateDIBSection(WindowDc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (WindowDc && MemDc && Bitmap)
    {
        Old = SelectObject(MemDc, Bitmap);
        Result = BitBlt(MemDc, 0, 0, CAPTURE_WIDTH, Height, WindowDc, Rect.left, Rect.top, SRCCOPY);
        GdiFlush();
        CopyMemory(Pixels, Bits, CAPTURE_WIDTH * Height * sizeof(DWORD));
        SelectObject(MemDc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (MemDc)
        DeleteDC(MemDc);
    if (WindowDc)
        ReleaseDC(Composed ? NULL : Window, WindowDc);
    return Result;
}

static BOOL
is_text_pixel(DWORD Background, DWORD Image)
{
    int Shift, Delta;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        Delta = (int)((Background >> Shift) & 0xff) - (int)((Image >> Shift) & 0xff);
        if (abs(Delta) > TEXT_CONTRAST)
            return TRUE;
    }
    return FALSE;
}

static void
text_rows(const DWORD *Background, const DWORD *Image, int Height, int *Top, int *Bottom)
{
    int x, y;

    *Top = -1;
    *Bottom = -1;
    for (y = 0; y < Height; y++)
    {
        for (x = TEXT_LEFT; x < CAPTURE_WIDTH; x++)
        {
            if (is_text_pixel(Background[y * CAPTURE_WIDTH + x], Image[y * CAPTURE_WIDTH + x]))
            {
                if (*Top < 0)
                    *Top = y;
                *Bottom = y;
                break;
            }
        }
    }
}

static BOOL
render_title(HWND Window, const WCHAR *Title, DWORD *Pixels, int Height)
{
    SetWindowTextW(Window, Title);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    flush_messages(150);
    return capture_caption(Window, Pixels, Height);
}

START_TEST(NonClientCaption)
{
    HWND Window;
    RECT WindowRect;
    POINT ClientOrigin = { 0, 0 };
    DWORD *Background, *Round, *Descender, *Ascender;
    int Height, RoundTop, RoundBottom, DescTop, DescBottom, AscTop, AscBottom;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }

    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             60, 60, 360, 160, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    flush_messages(300);

    GetWindowRect(Window, &WindowRect);
    ClientToScreen(Window, &ClientOrigin);
    Height = ClientOrigin.y - WindowRect.top;
    ok(Height > 0 && Height < 100, "unexpected caption band height %d\n", Height);
    if (Height <= 0 || Height >= 100)
    {
        DestroyWindow(Window);
        return;
    }

    Background = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 4 * CAPTURE_WIDTH * Height * sizeof(DWORD));
    Round = Background + CAPTURE_WIDTH * Height;
    Descender = Round + CAPTURE_WIDTH * Height;
    Ascender = Descender + CAPTURE_WIDTH * Height;

    ok(render_title(Window, L"", Background, Height), "cannot capture the empty caption\n");
    ok(render_title(Window, L"oooo", Round, Height), "cannot capture the round caption\n");
    ok(render_title(Window, L"gggg", Descender, Height), "cannot capture the descender caption\n");
    ok(render_title(Window, L"llll", Ascender, Height), "cannot capture the ascender caption\n");

    text_rows(Background, Round, Height, &RoundTop, &RoundBottom);
    text_rows(Background, Descender, Height, &DescTop, &DescBottom);
    text_rows(Background, Ascender, Height, &AscTop, &AscBottom);
    trace("band %d: oooo rows %d-%d, gggg rows %d-%d, llll rows %d-%d\n",
          Height, RoundTop, RoundBottom, DescTop, DescBottom, AscTop, AscBottom);

    ok(RoundTop >= 0, "caption text was not rendered\n");
    if (RoundTop >= 0)
    {
        ok(DescBottom >= RoundBottom + 2, "descenders are clipped: g ends at row %d, o at row %d\n", DescBottom, RoundBottom);
        ok(AscTop <= RoundTop - 2, "ascenders are clipped: l starts at row %d, o at row %d\n", AscTop, RoundTop);
        ok(DescBottom < Height - 1, "descenders touch the client edge: g ends at row %d of %d\n", DescBottom, Height);
        ok(AscTop > 0, "ascenders touch the frame edge\n");
    }

    HeapFree(GetProcessHeap(), 0, Background);
    DestroyWindow(Window);
}

static BOOL
capture_screen_caption(HWND Window, DWORD *Pixels, int Height)
{
    RECT Rect;
    HDC Screen;
    int x, y;

    if (!GetWindowRect(Window, &Rect))
        return FALSE;
    Screen = GetDC(NULL);
    if (!Screen)
        return FALSE;
    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < CAPTURE_WIDTH; x++)
            Pixels[y * CAPTURE_WIDTH + x] = GetPixel(Screen, Rect.left + x, Rect.top + y);
    }
    ReleaseDC(NULL, Screen);
    return TRUE;
}

static void
compose_title(HWND Window, const WCHAR *Title, DWORD *Surface, DWORD *Screen, int Height)
{
    MSG Message;

    SetWindowTextW(Window, Title);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    DwmFlush();
    DwmFlush();
    ok(capture_caption(Window, Surface, Height), "cannot capture the window's caption \"%ls\"\n", Title);
    ok(capture_screen_caption(Window, Screen, Height), "cannot capture the composed caption \"%ls\"\n", Title);
}

START_TEST(ToolWindowCaption)
{
    HWND Window;
    RECT WindowRect;
    POINT ClientOrigin = { 0, 0 };
    DWORD *Pixels;
    int Height, Top, Bottom;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             60, 60, 360, 160, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    SetForegroundWindow(Window);

    GetWindowRect(Window, &WindowRect);
    ClientToScreen(Window, &ClientOrigin);
    Height = ClientOrigin.y - WindowRect.top;
    ok(Height > 0 && Height < 100, "unexpected tool caption band height %d\n", Height);
    if (Height <= 0 || Height >= 100)
    {
        DestroyWindow(Window);
        return;
    }

    Pixels = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 4 * CAPTURE_WIDTH * Height * sizeof(DWORD));
    ok(Pixels != NULL, "HeapAlloc failed\n");
    if (Pixels)
    {
        DWORD *EmptySurface = Pixels, *EmptyScreen = Pixels + CAPTURE_WIDTH * Height;
        DWORD *TextSurface = EmptyScreen + CAPTURE_WIDTH * Height, *TextScreen = TextSurface + CAPTURE_WIDTH * Height;

        compose_title(Window, L"", EmptySurface, EmptyScreen, Height);
        compose_title(Window, L"oooo", TextSurface, TextScreen, Height);
        text_rows(EmptySurface, TextSurface, Height, &Top, &Bottom);
        ok(Top >= 0, "tool window caption text was not painted\n");
        text_rows(EmptyScreen, TextScreen, Height, &Top, &Bottom);
        ok(Top >= 0, "tool window caption text was not composed to the screen\n");
        HeapFree(GetProcessHeap(), 0, Pixels);
    }
    DestroyWindow(Window);
}

START_TEST(ScreenCaption)
{
    HWND Window;
    RECT WindowRect;
    POINT ClientOrigin = { 0, 0 };
    DWORD *Pixels;
    int Height, Top, Bottom;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }

    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             60, 60, 360, 160, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    SetForegroundWindow(Window);

    GetWindowRect(Window, &WindowRect);
    ClientToScreen(Window, &ClientOrigin);
    Height = ClientOrigin.y - WindowRect.top;
    ok(Height > 0 && Height < 100, "unexpected caption band height %d\n", Height);
    if (Height <= 0 || Height >= 100)
    {
        DestroyWindow(Window);
        return;
    }

    Pixels = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 4 * CAPTURE_WIDTH * Height * sizeof(DWORD));
    ok(Pixels != NULL, "HeapAlloc failed\n");
    if (Pixels)
    {
        DWORD *EmptySurface = Pixels, *EmptyScreen = Pixels + CAPTURE_WIDTH * Height;
        DWORD *TextSurface = EmptyScreen + CAPTURE_WIDTH * Height, *TextScreen = TextSurface + CAPTURE_WIDTH * Height;
        BOOL Composited = FALSE;

        DwmIsCompositionEnabled(&Composited);
        compose_title(Window, L"", EmptySurface, EmptyScreen, Height);
        compose_title(Window, L"oooo", TextSurface, TextScreen, Height);
        text_rows(EmptyScreen, TextScreen, Height, &Top, &Bottom);
        ok(Top >= 0, "caption text is not on the screen, composition %d\n", Composited);
        HeapFree(GetProcessHeap(), 0, Pixels);
    }
    DestroyWindow(Window);
}

static COLORREF
paint_and_activate(HWND Window, LPARAM Parameter, COLORREF *Before)
{
    HDC Dc = GetWindowDC(Window);
    COLORREF After;

    PatBlt(Dc, 60, 10, 20, 8, BLACKNESS);
    GdiFlush();
    *Before = GetPixel(Dc, 70, 14);
    DefWindowProcW(Window, WM_NCACTIVATE, FALSE, Parameter);
    GdiFlush();
    After = GetPixel(Dc, 70, 14);
    ReleaseDC(Window, Dc);
    return After;
}

START_TEST(NonClientActivate)
{
    HWND Window;
    COLORREF Before, After, ControlBefore, ControlAfter;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"Activation test",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             60, 60, 360, 160, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    UpdateWindow(Window);
    ControlAfter = paint_and_activate(Window, 0, &ControlBefore);
    After = paint_and_activate(Window, -1, &Before);
    trace("control %08lx -> %08lx, suppressed %08lx -> %08lx\n",
          ControlBefore, ControlAfter, Before, After);
    ok(Before != CLR_INVALID, "unable to read the non-client area\n");
    if (ControlBefore == CLR_INVALID || ControlAfter == CLR_INVALID || ControlBefore == ControlAfter)
        skip("The control activation did not visibly repaint the sampled area\n");
    else
        ok(After == Before, "WM_NCACTIVATE -1 repainted: %08lx -> %08lx\n", Before, After);
    DestroyWindow(Window);
}

static LRESULT CALLBACK
custom_caption_inset_proc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCCALCSIZE)
    {
        RECT *Client = WParam ? &((NCCALCSIZE_PARAMS *)LParam)->rgrc[0] : (RECT *)LParam;
        Client->left += 7;
        Client->top += 7;
        Client->right -= 7;
        Client->bottom -= 7;
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

START_TEST(CustomCaptionInset)
{
    WNDCLASSW Class = {0};
    HWND Window;
    HDC Screen;
    HBRUSH Blue;
    RECT Rect;
    COLORREF Pixel, Example = CLR_INVALID;
    UINT RedPixels = 0, ValidPixels = 0;
    LRESULT Hit, TopHit, ClientHit;
    LONG x, y;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    Blue = CreateSolidBrush(RGB(0, 0, 255));
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = custom_caption_inset_proc;
    Class.hbrBackground = Blue;
    Class.lpszClassName = L"LiberNTCustomCaptionInset";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Custom title",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 400, 240, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "window creation failed %lu\n", GetLastError());
    if (Window)
    {
        SetForegroundWindow(Window);
        UpdateWindow(Window);
        SendMessageW(Window, WM_NCPAINT, 1, 0);
        flush_messages(1000);
        GetWindowRect(Window, &Rect);
        Screen = GetDC(NULL);
        for (y = Rect.top + 1; y < Rect.top + 7; ++y)
        {
            for (x = Rect.right - 48; x < Rect.right - 8; ++x)
            {
                Pixel = GetPixel(Screen, x, y);
                if (Pixel != CLR_INVALID)
                    ++ValidPixels;
                if (Pixel != CLR_INVALID && GetRValue(Pixel) > GetGValue(Pixel) + 40 &&
                    GetRValue(Pixel) > GetBValue(Pixel) + 40)
                {
                    ++RedPixels;
                    Example = Pixel;
                }
            }
        }
        ReleaseDC(NULL, Screen);
        Hit = SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(Rect.right - 25, Rect.top + 4));
        TopHit = SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(Rect.left + 200, Rect.top + 4));
        ClientHit = SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(Rect.left + 200, Rect.top + 20));
        trace("native close button red pixels: %u example %08lx hits %ld,%ld,%ld\n",
              RedPixels, Example, (LONG)Hit, (LONG)TopHit, (LONG)ClientHit);
        ok(Hit == HTTOP || Hit == HTTOPRIGHT, "custom titlebar close-button area hit test: %ld\n", (LONG)Hit);
        ok(TopHit == HTTOP, "custom titlebar top hit test: %ld\n", (LONG)TopHit);
        ok(ClientHit == HTCLIENT, "custom titlebar client hit test: %ld\n", (LONG)ClientHit);
        ok(ValidPixels != 0, "unable to sample the custom titlebar inset\n");
        if (ValidPixels != 0)
            ok(RedPixels == 0, "native close button painted into custom titlebar inset (%u pixels)\n", RedPixels);
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    DeleteObject(Blue);
}

static BOOL
render_caption_button(PFN_THEME_DWM_DRAW_CAPTION_BUTTON Draw, UINT Button, ULONG State, BOOL Dark, DWORD *Pixels)
{
    RECT Rect = { 0, 0, BUTTON_WIDTH, BUTTON_HEIGHT };
    BITMAPINFO Info;
    HBITMAP Bitmap, Old;
    DWORD *Bits = NULL;
    BOOL Drawn;
    HDC Dc;
    int i;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = BUTTON_WIDTH;
    Info.bmiHeader.biHeight = -BUTTON_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = Dc ? CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0) : NULL;
    if (!Bitmap || !Bits)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (Dc)
            DeleteDC(Dc);
        return FALSE;
    }
    for (i = 0; i < BUTTON_WIDTH * BUTTON_HEIGHT; i++)
        Bits[i] = BUTTON_KEY;
    Old = SelectObject(Dc, Bitmap);
    Drawn = Draw(Dc, &Rect, Button, State, TRUE, Dark);
    GdiFlush();
    for (i = 0; i < BUTTON_WIDTH * BUTTON_HEIGHT; i++)
        Pixels[i] = Bits[i] & 0x00FFFFFFu;
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Drawn;
}

START_TEST(DwmCaptionButton)
{
    static const char *Names[DWM_CAPTION_BUTTONS] = { "close", "maximize", "minimize" };
    PFN_THEME_DWM_DRAW_CAPTION_BUTTON Draw;
    DWORD Dwm[BUTTON_WIDTH * BUTTON_HEIGHT], Light[BUTTON_WIDTH * BUTTON_HEIGHT];
    COLORREF Fill;
    HTHEME Window;
    BOOL DarkCaption;
    UINT Button, Hot;

    Draw = (PFN_THEME_DWM_DRAW_CAPTION_BUTTON)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"),
                                                            "ThemeDwmDrawCaptionButton");
    if (!Draw)
    {
        skip("ThemeDwmDrawCaptionButton is not exported\n");
        return;
    }
    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    Window = OpenThemeDataEx(NULL, L"WINDOW", OTD_NONCLIENT);
    ok(Window != NULL, "OpenThemeDataEx(WINDOW) failed\n");
    if (!Window)
        return;
    DarkCaption = SUCCEEDED(GetThemeColor(Window, WP_CAPTION, FS_ACTIVE, TMT_FILLCOLORHINT, &Fill)) &&
                  (GetRValue(Fill) * 299 + GetGValue(Fill) * 587 + GetBValue(Fill) * 114) / 1000 < 128;
    trace("caption fill hint %06lx, dark caption %d\n", Fill, DarkCaption);
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; Button++)
    {
        for (Hot = 0; Hot < 2; Hot++)
        {
            ULONG State = Hot ? DWM_CAPTION_STATE_HOT(Button) : 0;
            BOOL Same, Drawn, Untouched = TRUE;
            int i;

            ok(render_caption_button(Draw, Button, State, TRUE, Dwm),
               "the DWM %s button (hot %u) was not drawn\n", Names[Button], Hot);
            Drawn = render_caption_button(Draw, Button, State, FALSE, Light);
            ok(Drawn || DarkCaption, "the DWM %s button of a light window (hot %u) was not drawn\n", Names[Button], Hot);
            if (!Drawn)
            {
                for (i = 0; i < BUTTON_WIDTH * BUTTON_HEIGHT && Untouched; i++)
                    Untouched = Light[i] == (BUTTON_KEY & 0x00FFFFFFu);
                ok(Untouched, "the DWM %s button of a light window (hot %u) was refused but painted\n", Names[Button], Hot);
                continue;
            }
            Same = !memcmp(Dwm, Light, sizeof(Dwm));
            if (DarkCaption)
                ok(Same, "a dark window's DWM %s button (hot %u) does not follow the dark theme's caption rule\n",
                   Names[Button], Hot);
            else
                ok(!Same, "a dark window's DWM %s button (hot %u) kept the light theme's\n",
                   Names[Button], Hot);
        }
    }
    CloseThemeData(Window);
}

static BOOL is_task_manager(HWND window)
{
    WCHAR image[MAX_PATH];
    DWORD pid = 0, length = ARRAY_SIZE(image);
    const WCHAR *name;
    HANDLE process;
    BOOL queried;

    GetWindowThreadProcessId(window, &pid);
    process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
    {
        trace("Could not open foreground window process %lu, error %lu\n", pid, GetLastError());
        return FALSE;
    }
    queried = QueryFullProcessImageNameW(process, 0, image, &length);
    if (!queried)
        trace("Could not identify foreground window process %lu, error %lu\n", pid, GetLastError());
    CloseHandle(process);
    if (!queried)
        return FALSE;

    name = wcsrchr(image, L'\\');
    name = name ? name + 1 : image;
    return !lstrcmpiW(name, L"taskmgr.exe");
}

static HWND foreground_root(void)
{
    return GetAncestor(GetForegroundWindow(), GA_ROOT);
}

static HWND wait_for_task_manager(void)
{
    ULONGLONG end = GetTickCount64() + 120000;
    HWND previous = NULL;

    while (GetTickCount64() < end)
    {
        HWND window = foreground_root();
        if (window && window != previous && IsWindowVisible(window) && is_task_manager(window))
        {
            Sleep(500);
            if (foreground_root() == window)
                return window;
        }
        previous = window;
        Sleep(50);
    }
    return NULL;
}

static BOOL wait_for_deactivation(HWND window)
{
    ULONGLONG end = GetTickCount64() + 120000;

    while (GetTickCount64() < end)
    {
        HWND foreground = foreground_root();
        if (foreground && foreground != window)
        {
            Sleep(500);
            if (foreground_root() == foreground)
                return TRUE;
        }
        Sleep(50);
    }
    return FALSE;
}

static BOOL sample_frame(HWND window, const RECT *frame, UINT dpi, COLORREF *pixels)
{
    LONG x = (frame->left + frame->right) / 2;
    LONG y = frame->top + (frame->bottom - frame->top) / 2;
    LONG borderSample = max(2, MulDiv(3, dpi, 96));
    LONG clientSample = MulDiv(16, dpi, 96);
    POINT sample[] = {
        { frame->left + borderSample, y }, { frame->right - 1 - borderSample, y }, { x, frame->bottom - 1 - borderSample },
        { frame->left + clientSample, y }, { frame->right - 1 - clientSample, y }, { x, frame->bottom - 1 - clientSample }
    };
    UINT i;
    HDC screen = GetDC(NULL);
    if (!screen)
        return FALSE;

    for (i = 0; i < ARRAY_SIZE(sample); ++i)
    {
        if (GetAncestor(WindowFromPoint(sample[i]), GA_ROOT) != window)
            break;
        pixels[i] = GetPixel(screen, sample[i].x, sample[i].y);
        if (pixels[i] == CLR_INVALID)
            break;
    }
    ReleaseDC(NULL, screen);
    return i == ARRAY_SIZE(sample);
}

static BOOL similar_pixel(COLORREF before, COLORREF after)
{
    return abs((int)GetRValue(before) - GetRValue(after)) <= 5 &&
           abs((int)GetGValue(before) - GetGValue(after)) <= 5 &&
           abs((int)GetBValue(before) - GetBValue(after)) <= 5;
}

START_TEST(NonClientContentBackdrop)
{
    RECT frame, inactiveFrame;
    COLORREF active[6], inactive[6];
    HWND window;
    HRESULT hr;
    BOOL inactiveReady, captured;
    UINT i, dpi, changed = 0, changedContent = 0;

    if (!winetest_interactive)
    {
        skip("Run interactively on a dark 100%% DPI desktop\n");
        return;
    }
    trace("Focus the dark Task Manager Processes window. Keep it in front for five seconds, then open Run over the lower left.\n");
    fflush(stdout);
    window = wait_for_task_manager();
    ok(window != NULL, "Expected a visible foreground Task Manager within two minutes\n");
    if (!window)
        return;
    dpi = GetDpiForWindow(window);
    if (!dpi)
    {
        ok(FALSE, "Could not read the Task Manager DPI\n");
        return;
    }
    hr = DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame));
    ok(hr == S_OK, "Getting the visible frame bounds returned %#lx\n", hr);
    if (hr != S_OK)
        return;
    captured = sample_frame(window, &frame, dpi, active);
    ok(captured, "Could not sample the unobscured active frame\n");
    if (!captured)
        return;

    inactiveReady = wait_for_deactivation(window);
    ok(inactiveReady, "Timed out waiting for the inactive frame\n");
    if (!inactiveReady)
        return;
    hr = DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &inactiveFrame, sizeof(inactiveFrame));
    if (foreground_root() == window || hr != S_OK || !EqualRect(&frame, &inactiveFrame))
    {
        ok(FALSE, "Expected the same visible Task Manager frame without foreground focus\n");
        return;
    }
    captured = sample_frame(window, &frame, dpi, inactive);
    ok(captured, "Could not sample the unobscured inactive frame\n");
    if (!captured)
        return;

    for (i = 0; i < 3; ++i)
    {
        changed += !similar_pixel(active[i], inactive[i]);
        changedContent += !similar_pixel(active[i + 3], inactive[i + 3]);
    }
    ok(changedContent == 0, "%u of three adjacent content samples changed\n", changedContent);
    ok(changed == 0, "%u of three frame bands visibly changed color on deactivation\n", changed);
}
