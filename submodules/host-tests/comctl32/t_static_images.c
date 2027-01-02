/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A Static control frees its state and its own copy of an alpha bitmap, and nothing that the caller owns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/comctl32_v6/static.c"
#include <hostcheck.h>

typedef struct
{
    DWORD Type;
    BITMAP Bitmap;
    DWORD Pixels[4];
} OBJECT;

typedef struct
{
    DWORD Style, ExStyle;
    LONG_PTR Extra;
} WINDOW;

#define PARENT ((HWND)&Parent)
#define CHILD ((HWND)&Child)
#define SCREEN_DC ((HDC)&ScreenDc)
#define BRUSH ((HBRUSH)&Brush)
#define FONT ((HFONT)&Font)
#define INSTANCE ((HINSTANCE)0x1000000)
#define ICON_SIZE 2

COMCTL32_SysColor comctl32_color;
HMODULE COMCTL32_hModule;
static WNDCLASSW Class;
static WINDOW Parent, Child;
static OBJECT ScreenDc = { OBJ_DC }, Brush = { OBJ_BRUSH }, Font = { OBJ_FONT }, Icon = { OBJ_PAL };
static int Blocks, Objects, Blends, Stretches, IconsDrawn, MetafilesPlayed;

LPVOID WINAPI Alloc(DWORD Size) { ++Blocks; return calloc(1, Size); }
LPVOID WINAPI ReAlloc(LPVOID Block, DWORD Size) { return realloc(Block, Size); }
BOOL WINAPI Free(LPVOID Block) { Blocks -= Block != NULL; free(Block); return TRUE; }
VOID COMCTL32_RefreshSysColors(void) { }
LRESULT COMCTL32_ThemeChanged(HWND Window, const WCHAR *Name, BOOL Invalidate, BOOL Erase) { return 0; }
HRGN set_control_clipping(HDC Dc, const RECT *Rect) { return NULL; }
int ros_dbg_log(enum __wine_debug_class Kind, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...) { return 0; }

static HANDLE NewObject(DWORD Type, int Width, int Height, int Bits)
{
    OBJECT *Object = calloc(1, sizeof(*Object));

    HOST_CHECK(Width * Height <= (int)ARRAYSIZE(Object->Pixels));
    Object->Type = Type;
    Object->Bitmap.bmWidth = Width;
    Object->Bitmap.bmHeight = Height;
    Object->Bitmap.bmBitsPixel = Bits;
    ++Objects;
    return Object;
}

BOOL WINAPI DeleteObject(HGDIOBJ Handle)
{
    HOST_CHECK(Handle != &Icon && Handle != &Font && Handle != &Brush && Handle != &ScreenDc);
    Objects -= Handle != NULL;
    free(Handle);
    return Handle != NULL;
}

DWORD WINAPI GetObjectType(HGDIOBJ Handle) { return ((OBJECT *)Handle)->Type; }
HDC WINAPI CreateCompatibleDC(HDC Dc) { return NewObject(OBJ_MEMDC, 0, 0, 0); }
BOOL WINAPI DeleteDC(HDC Dc) { return DeleteObject(Dc); }
HBRUSH WINAPI CreateSolidBrush(COLORREF Color) { return NewObject(OBJ_BRUSH, 0, 0, 0); }

INT WINAPI GetObjectW(HANDLE Handle, INT Size, LPVOID Data)
{
    OBJECT *Object = Handle;

    if (Object->Type == OBJ_BRUSH)
    {
        HOST_CHECK(Size == sizeof(LOGBRUSH));
        memset(Data, 0, Size);
        return Size;
    }
    HOST_CHECK(Object->Type == OBJ_BITMAP && Size == sizeof(BITMAP));
    *(BITMAP *)Data = Object->Bitmap;
    return Size;
}

HBITMAP WINAPI CreateDIBSection(HDC Dc, const BITMAPINFO *Info, UINT Usage, void **Bits, HANDLE Section, DWORD Offset)
{
    OBJECT *Object = NewObject(OBJ_BITMAP, Info->bmiHeader.biWidth, abs(Info->bmiHeader.biHeight), Info->bmiHeader.biBitCount);

    *Bits = Object->Pixels;
    return (HBITMAP)Object;
}

INT WINAPI GetDIBits(HDC Dc, HBITMAP Bitmap, UINT First, UINT Lines, LPVOID Bits, LPBITMAPINFO Info, UINT Usage)
{
    OBJECT *Object = (OBJECT *)Bitmap;

    memcpy(Bits, Object->Pixels, Object->Bitmap.bmWidth * Lines * sizeof(DWORD));
    return Lines;
}

BOOL WINAPI GetIconInfo(HICON Handle, PICONINFO Info)
{
    if (((OBJECT *)Handle)->Type != Icon.Type)
        return FALSE;
    memset(Info, 0, sizeof(*Info));
    Info->hbmMask = NewObject(OBJ_BITMAP, ICON_SIZE, ICON_SIZE, 1);
    Info->hbmColor = NewObject(OBJ_BITMAP, ICON_SIZE, ICON_SIZE, 32);
    return TRUE;
}

HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { return Object; }
int WINAPI SelectClipRgn(HDC Dc, HRGN Region) { return SIMPLEREGION; }
COLORREF WINAPI SetBkColor(HDC Dc, COLORREF Color) { return 0; }
COLORREF WINAPI SetTextColor(HDC Dc, COLORREF Color) { return 0; }
DWORD WINAPI GetSysColor(INT Index) { return 0; }
int WINAPI SetStretchBltMode(HDC Dc, int Mode) { return 0; }
BOOL WINAPI ExtTextOutW(HDC Dc, int X, int Y, UINT Options, const RECT *Rect, LPCWSTR Text, UINT Count, const INT *Dx) { return TRUE; }
BOOL WINAPI DrawStateW(HDC Dc, HBRUSH Fore, DRAWSTATEPROC Draw, LPARAM Data, WPARAM Extra, int X, int Y, int Cx, int Cy, UINT Flags) { return TRUE; }
INT WINAPI DrawTextW(HDC Dc, LPCWSTR Text, INT Count, LPRECT Rect, UINT Format) { return 1; }
BOOL WINAPI DrawEdge(HDC Dc, LPRECT Rect, UINT Edge, UINT Flags) { return TRUE; }
INT WINAPI FillRect(HDC Dc, const RECT *Rect, HBRUSH Fill) { return 1; }
INT WINAPI FrameRect(HDC Dc, const RECT *Rect, HBRUSH Fill) { return 1; }

BOOL WINAPI GdiAlphaBlend(HDC To, int X, int Y, int Cx, int Cy, HDC From, int FromX, int FromY, int FromCx, int FromCy, BLENDFUNCTION Blend)
{
    ++Blends;
    return TRUE;
}

BOOL WINAPI StretchBlt(HDC To, int X, int Y, int Cx, int Cy, HDC From, int FromX, int FromY, int FromCx, int FromCy, DWORD Rop)
{
    ++Stretches;
    return TRUE;
}

BOOL WINAPI DrawIconEx(HDC Dc, INT X, INT Y, HICON Handle, INT Cx, INT Cy, UINT Step, HBRUSH Fill, UINT Flags)
{
    IconsDrawn += Handle == (HICON)&Icon;
    return TRUE;
}

BOOL WINAPI PlayEnhMetaFile(HDC Dc, HENHMETAFILE Metafile, const RECT *Rect)
{
    ++MetafilesPlayed;
    return TRUE;
}

ATOM WINAPI (RegisterClassW)(const WNDCLASSW *New) { Class = *New; return 1; }
HCURSOR WINAPI LoadCursorW(HINSTANCE Instance, LPCWSTR Name) { return NULL; }
HICON WINAPI LoadIconW(HINSTANCE Instance, LPCWSTR Name) { return NULL; }
HBITMAP WINAPI LoadBitmapW(HINSTANCE Instance, LPCWSTR Name) { return NULL; }
HANDLE WINAPI LoadImageW(HINSTANCE Instance, LPCWSTR Name, UINT Type, INT Cx, INT Cy, UINT Flags) { return NULL; }
BOOL WINAPI IsWindow(HWND Window) { return Window == CHILD; }
BOOL WINAPI IsWindowVisible(HWND Window) { return TRUE; }
BOOL WINAPI IsWindowEnabled(HWND Window) { return TRUE; }
HWND WINAPI GetParent(HWND Window) { return PARENT; }
HDC WINAPI GetDC(HWND Window) { return SCREEN_DC; }
INT WINAPI ReleaseDC(HWND Window, HDC Dc) { return 1; }
HDC WINAPI BeginPaint(HWND Window, LPPAINTSTRUCT Paint) { return SCREEN_DC; }
BOOL WINAPI EndPaint(HWND Window, const PAINTSTRUCT *Paint) { return TRUE; }
BOOL WINAPI RedrawWindow(HWND Window, const RECT *Rect, HRGN Region, UINT Flags) { return TRUE; }
BOOL WINAPI AdjustWindowRectEx(LPRECT Rect, DWORD Style, BOOL Menu, DWORD ExStyle) { return TRUE; }
BOOL WINAPI SetWindowPos(HWND Window, HWND After, INT X, INT Y, INT Cx, INT Cy, UINT Flags) { return TRUE; }
HRESULT WINAPI EnableThemeDialogTexture(HWND Window, DWORD Flags) { return S_OK; }
INT WINAPI InternalGetWindowText(HWND Window, LPWSTR Text, INT Size) { Text[0] = L'S'; Text[1] = 0; return 1; }
LRESULT WINAPI DefWindowProcW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) { return Message == WM_CTLCOLORSTATIC ? (LRESULT)BRUSH : 1; }

BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    *Rect = (RECT){ Left, Top, Right, Bottom };
    return TRUE;
}

BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect) { return SetRect(Rect, 0, 0, 100, 24); }

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index) { return Index == 0 ? ((WINDOW *)Window)->Extra : 0; }

LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    LONG_PTR Previous = ((WINDOW *)Window)->Extra;

    HOST_CHECK(Index == 0);
    ((WINDOW *)Window)->Extra = Value;
    return Previous;
}

LONG WINAPI GetWindowLongW(HWND Window, INT Index)
{
    return Index == GWL_STYLE ? ((WINDOW *)Window)->Style : ((WINDOW *)Window)->ExStyle;
}

LONG WINAPI SetWindowLongW(HWND Window, INT Index, LONG Value)
{
    HOST_CHECK(Index == GWL_EXSTYLE);
    ((WINDOW *)Window)->ExStyle = Value;
    return 0;
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return Window == CHILD ? Class.lpfnWndProc(Window, Message, WParam, LParam) : 0;
}

static void Create(DWORD Style)
{
    CREATESTRUCTW Parameters = { .hInstance = INSTANCE, .style = WS_CHILD | Style };

    Child = (WINDOW){ .Style = WS_CHILD | Style };
    HOST_CHECK(SendMessageW(CHILD, WM_NCCREATE, 0, (LPARAM)&Parameters));
    HOST_CHECK(SendMessageW(CHILD, WM_CREATE, 0, (LPARAM)&Parameters) != -1);
}

static void Destroy(void)
{
    SendMessageW(CHILD, WM_NCDESTROY, 0, 0);
    HOST_CHECK_MSG(Blocks == 0, "style %#x: %d blocks left", (unsigned)Child.Style, Blocks);
    HOST_CHECK(Child.Extra == 0);
}

static HBITMAP Bitmap(DWORD Pixel)
{
    OBJECT *Object = NewObject(OBJ_BITMAP, 1, 1, 32);

    Object->Pixels[0] = Pixel;
    return (HBITMAP)Object;
}

static void CycleText(DWORD Style)
{
    Create(Style);
    SendMessageW(CHILD, WM_SETFONT, (WPARAM)FONT, FALSE);
    HOST_CHECK((HFONT)SendMessageW(CHILD, WM_GETFONT, 0, 0) == FONT);
    HOST_CHECK(Blocks == 1);
    SendMessageW(CHILD, WM_PAINT, 0, 0);
    HOST_CHECK(Blocks == 1);
    Destroy();
    HOST_CHECK(Objects == 0);
}

static void CycleImage(DWORD Style, UINT Kind, HANDLE Image, BOOL Alpha, int *Drawn)
{
    int Before = Objects, Count = *Drawn;
    OBJECT *Stored;

    Create(Style);
    HOST_CHECK(!SendMessageW(CHILD, STM_SETIMAGE, Kind, (LPARAM)Image));
    HOST_CHECK(*Drawn == Count + 1);
    Stored = (OBJECT *)SendMessageW(CHILD, STM_GETIMAGE, Kind, 0);
    HOST_CHECK((Stored != Image) == Alpha);
    HOST_CHECK(!Alpha || Stored->Pixels[0] == 0x80201008);
    HOST_CHECK(Blocks == 1 && Objects == Before + Alpha);
    Destroy();
    HOST_CHECK_MSG(Objects == Before, "style %#x: %d objects instead of %d", (unsigned)Style, Objects, Before);
}

/* STM_SETIMAGE returns the copy that the control made, and the caller frees it */
static void Replace(DWORD Style, UINT Kind, HANDLE Image)
{
    HBITMAP Original = Bitmap(0x80402010), Copy;
    int Before = Objects;

    Create(SS_BITMAP);
    HOST_CHECK(!SendMessageW(CHILD, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)Original));
    Copy = (HBITMAP)SendMessageW(CHILD, STM_GETIMAGE, IMAGE_BITMAP, 0);
    HOST_CHECK(Copy != Original && Objects == Before + 1);
    Child.Style = WS_CHILD | Style;
    HOST_CHECK((HBITMAP)SendMessageW(CHILD, STM_SETIMAGE, Kind, (LPARAM)Image) == Copy);
    HOST_CHECK((HANDLE)SendMessageW(CHILD, STM_GETIMAGE, Kind, 0) == Image);
    Destroy();
    HOST_CHECK_MSG(Objects == Before + 1, "style %#x: %d objects instead of %d", (unsigned)Style, Objects, Before + 1);
    DeleteObject(Copy);
    DeleteObject(Original);
}

int main(void)
{
    static const DWORD Text[] = { SS_LEFT, SS_CENTER, SS_RIGHT, SS_SIMPLE, SS_LEFTNOWORDWRAP, SS_OWNERDRAW };
    HBITMAP Opaque = Bitmap(0x00402010), Alpha = Bitmap(0x80402010), Second = Bitmap(0x00102040);
    HENHMETAFILE Metafile = NewObject(OBJ_ENHMETAFILE, 0, 0, 0);
    UINT i;

    STATIC_Register();
    HOST_CHECK(Class.lpfnWndProc && Class.cbWndExtra == sizeof(void *));
    CycleImage(SS_ICON, IMAGE_ICON, &Icon, FALSE, &IconsDrawn);
    CycleImage(SS_BITMAP, IMAGE_BITMAP, Opaque, FALSE, &Stretches);
    CycleImage(SS_BITMAP, IMAGE_BITMAP, Alpha, TRUE, &Blends);
    CycleImage(SS_ENHMETAFILE, IMAGE_ENHMETAFILE, Metafile, FALSE, &MetafilesPlayed);
    Replace(SS_BITMAP, IMAGE_BITMAP, Second);
    Replace(SS_ICON, IMAGE_ICON, &Icon);
    Replace(SS_ENHMETAFILE, IMAGE_ENHMETAFILE, Metafile);
    DeleteObject(Opaque);
    DeleteObject(Alpha);
    DeleteObject(Second);
    DeleteObject(Metafile);
    HOST_CHECK(Objects == 0);
    for (i = 0; i < ARRAYSIZE(Text); i++)
        CycleText(Text[i]);
    return HOST_CHECK_DONE();
}
