/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Static control ownership after DestroyWindow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _WIN32_WINNT 0x0a00
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct
{
    int Blocks, Deletes;
} ACCOUNTING;

#ifdef PROVIDER

#define __LIBERNT__
#define __WINE_COMCTL32_VERSION 6
#define ERR(...) ((void)0)
#define WARN(...) ((void)0)
#define FIXME(...) ((void)0)
#define JOIN_INNER(Name, Suffix) Name##Suffix
#define JOIN(Name, Suffix) JOIN_INNER(Name, Suffix)

ACCOUNTING PROVIDER;

static HLOCAL
Allocate(UINT Flags, SIZE_T Size)
{
    HLOCAL Result = LocalAlloc(Flags, Size);
    if (Result)
        ++PROVIDER.Blocks;
    return Result;
}

static HLOCAL
Release(HLOCAL Block)
{
    HLOCAL Result = LocalFree(Block);
    if (Block && !Result)
        --PROVIDER.Blocks;
    return Result;
}

static BOOL
ReleaseObject(HGDIOBJ Object)
{
    ++PROVIDER.Deletes;
    return DeleteObject(Object);
}

#define LocalAlloc Allocate
#define LocalFree Release
#define DeleteObject ReleaseObject
#include "helpers.inc"
#include "static.inc"

BOOL JOIN(PROVIDER, Register)(LPCWSTR Name)
{
    WNDCLASSW Class = {0};
    Class.style = CS_DBLCLKS | CS_PARENTDC;
    Class.lpfnWndProc = STATIC_WindowProc;
    Class.cbWndExtra = sizeof(struct static_extra_info *);
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    return RegisterClassW(&Class) != 0;
}

#else

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

extern ACCOUNTING Before, After;
extern BOOL BeforeRegister(LPCWSTR), AfterRegister(LPCWSTR);

static int Checks, Failures;

static void
Require(BOOL Ready, LPCSTR What)
{
    if (!Ready)
    {
        fprintf(stderr, "%s failed (error %lu)\n", What, GetLastError());
        exit(2);
    }
}

static void
Check(BOOL Passed, DWORD Style, LPCSTR What)
{
    ++Checks;
    if (!Passed)
    {
        ++Failures;
        printf("  style %#lx failed %s\n", Style, What);
    }
}

static HBITMAP
Bitmap(BOOL Alpha)
{
    BITMAPINFO Info = {0};
    DWORD *Pixels;
    HBITMAP Image;
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Info.bmiHeader.biHeight = 1;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Image = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    if (Image)
        *Pixels = Alpha ? 0x80402010 : 0x00402010;
    return Image;
}

static void
Destroy(HWND Child, ACCOUNTING *Stats, int Initial, DWORD Style, int Owned)
{
    int Deletes = Stats ? Stats->Deletes : 0;
    if (Stats)
        Check(Stats->Blocks == Initial + 1, Style, "live state");
    Check(DestroyWindow(Child), Style, "DestroyWindow");
    if (Stats)
    {
        Check(Stats->Blocks == Initial, Style, "released state");
        Check(Stats->Deletes == Deletes + Owned, Style, "owned GDI objects");
    }
}

static void
Cycle(HWND Parent, LPCWSTR Name, ACCOUNTING *Stats, DWORD Style, BOOL Alpha)
{
    const DWORD Type = Style & SS_TYPEMASK;
    const int Initial = Stats ? Stats->Blocks : 0;
    const HFONT Font = GetStockObject(DEFAULT_GUI_FONT);
    HANDLE Image = NULL, Stored;
    UINT Kind = 0;
    HWND Child;
    DWORD Objects;

    switch (Type)
    {
        case SS_ICON:
            Kind = IMAGE_ICON;
            Image = LoadIconW(NULL, IDI_INFORMATION);
            break;
        case SS_BITMAP:
            Kind = IMAGE_BITMAP;
            Image = Bitmap(Alpha);
            break;
        case SS_ENHMETAFILE:
            Kind = IMAGE_ENHMETAFILE;
            Image = CloseEnhMetaFile(CreateEnhMetaFileW(NULL, NULL, NULL, NULL));
            break;
    }
    if (Type == SS_ICON || Type == SS_BITMAP || Type == SS_ENHMETAFILE)
        Require(Image != NULL, "Create image");
    Objects = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    Child = CreateWindowW(Name, NULL, WS_CHILD | Style, 0, 0, 100, 24,
                          Parent, NULL, GetModuleHandleW(NULL), NULL);
    Require(Child != NULL, "Create static control");
    if (Image)
    {
        Check(!SendMessageW(Child, STM_SETIMAGE, Kind, (LPARAM)Image), Style, "previous image");
        Stored = (HANDLE)SendMessageW(Child, STM_GETIMAGE, Kind, 0);
        Check(Stored && (Alpha ? Stored != Image : Stored == Image), Style, "image ownership");
    }
    else
    {
        SendMessageW(Child, WM_SETFONT, (WPARAM)Font, FALSE);
        Check((HFONT)SendMessageW(Child, WM_GETFONT, 0, 0) == Font, Style, "font");
        Check(SetWindowTextW(Child, L"Static"), Style, "caption");
    }
    Destroy(Child, Stats, Initial, Style, Alpha);
    Check(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) == Objects, Style, "GDI balance");
    if (Type == SS_BITMAP)
        Check(DeleteObject(Image), Style, "caller bitmap");
    else if (Type == SS_ENHMETAFILE)
        Check(DeleteEnhMetaFile(Image), Style, "caller metafile");
    else if (Type == SS_ICON)
        Check(LoadIconW(NULL, IDI_INFORMATION) == Image, Style, "shared icon");
    else
        Check(GetObjectType(Font) == OBJ_FONT, Style, "borrowed font");
}

static void
Replace(HWND Parent, LPCWSTR Name, ACCOUNTING *Stats, DWORD Style, UINT Kind, HANDLE Image)
{
    int Initial = Stats ? Stats->Blocks : 0;
    HBITMAP Original = Bitmap(TRUE), Copy, Previous;
    HWND Child = CreateWindowW(Name, NULL, WS_CHILD | SS_BITMAP, 0, 0, 100, 24,
                               Parent, NULL, GetModuleHandleW(NULL), NULL);
    Require(Child && Original && Image, "Prepare image replacement");
    Check(!SendMessageW(Child, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)Original), Style, "first bitmap");
    Copy = (HBITMAP)SendMessageW(Child, STM_GETIMAGE, IMAGE_BITMAP, 0);
    Check(Copy && Copy != Original, Style, "alpha copy");
    if (Style != SS_BITMAP)
        SetWindowLongPtrW(Child, GWL_STYLE, WS_CHILD | Style);
    Previous = (HBITMAP)SendMessageW(Child, STM_SETIMAGE, Kind, (LPARAM)Image);
    Check(Previous == Copy, Style, "returned alpha copy");
    Check((HANDLE)SendMessageW(Child, STM_GETIMAGE, Kind, 0) == Image, Style, "replacement");
    Destroy(Child, Stats, Initial, Style, 0);
    Check(DeleteObject(Previous), Style, "caller owns returned copy");
    Check(DeleteObject(Original), Style, "caller owns original");
    if (Kind == IMAGE_BITMAP)
        Check(DeleteObject(Image), Style, "caller owns replacement bitmap");
    else if (Kind == IMAGE_ENHMETAFILE)
        Check(DeleteEnhMetaFile(Image), Style, "caller owns replacement metafile");
    else
        Check(LoadIconW(NULL, IDI_INFORMATION) == Image, Style, "replacement shared icon");
}

static int
Run(HWND Parent, LPCWSTR Name, ACCOUNTING *Stats)
{
    const DWORD Styles[] = {SS_LEFT, SS_CENTER, SS_RIGHT, SS_SIMPLE, SS_LEFTNOWORDWRAP,
                            SS_OWNERDRAW, SS_ICON, SS_BITMAP, SS_ENHMETAFILE};
    UINT i;
    Checks = Failures = 0;
    printf("%ls\n", Name);
    for (i = 0; i < ARRAYSIZE(Styles); ++i)
        Cycle(Parent, Name, Stats, Styles[i], FALSE);
    Cycle(Parent, Name, Stats, SS_BITMAP, TRUE);
    Replace(Parent, Name, Stats, SS_BITMAP, IMAGE_BITMAP, CreateBitmap(2, 2, 1, 1, NULL));
    Replace(Parent, Name, Stats, SS_ICON, IMAGE_ICON, LoadIconW(NULL, IDI_INFORMATION));
    Replace(Parent, Name, Stats, SS_ENHMETAFILE, IMAGE_ENHMETAFILE,
            CloseEnhMetaFile(CreateEnhMetaFileW(NULL, NULL, NULL, NULL)));
    printf("%d checks, %d failures\n", Checks, Failures);
    if (Checks != (Stats ? 113 : 74))
        exit(2);
    return Failures;
}

int main(void)
{
    INITCOMMONCONTROLSEX Init = {sizeof(Init), ICC_STANDARD_CLASSES};
    HWND Parent;
    int Windows, Candidate;
    if (!InitCommonControlsEx(&Init) || !BeforeRegister(L"StaticBefore") || !AfterRegister(L"StaticAfter"))
        return 2;
    Parent = CreateWindowW(WC_STATICW, NULL, WS_POPUP, 0, 0, 300, 180,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!Parent)
        return 2;
    Windows = Run(Parent, WC_STATICW, NULL);
    Run(Parent, L"StaticBefore", &Before);
    Candidate = Run(Parent, L"StaticAfter", &After);
    if (!DestroyWindow(Parent))
        return 2;
    return Windows || Candidate;
}

#endif
