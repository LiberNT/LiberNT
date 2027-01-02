/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first shown window takes the display from the boot screen, whose picture stays as the wallpaper
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/bootdisplay.c"
#include "subsystems/win/win32k/win32kfull/wallpaper.c"
#include <hostrt.h>
#include "session.h"

#define BOOT_WIDTH 8
#define BOOT_HEIGHT 4
#define SURFACE_WIDTH 20
#define SURFACE_HEIGHT 10
#define PIXEL_BACKGROUND 1
#define PIXEL_WALLPAPER 2
#define BOOT_BITMAP ((HBITMAP)(ULONG_PTR)0x4004)
#define USER_BITMAP ((HBITMAP)(ULONG_PTR)0x4008)

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kBootDisplaySessionPart, &W32kWallpaperSessionPart };

static int DwmProcessObject, AppProcessObject;
static W32K_COMPOSE_SESSION Compose;
static W32K_PROCESS AppProcess = { .Process = (PEPROCESS)&AppProcessObject };
static W32K_PROCESS DwmProcess = { .Process = (PEPROCESS)&DwmProcessObject };
static W32K_THREAD AppThread = { .Process = &AppProcess };
static W32K_THREAD DwmThread = { .Process = &DwmProcess };
static W32K_DESKTOP InputDesktop, SameStation, OtherStation;
static PW32K_DESKTOP Input = &InputDesktop;
static W32K_WINDOW DesktopWindow, Top;
static W32K_BITMAP BootBitmap;
static ULONG BootPixels[BOOT_WIDTH * BOOT_HEIGHT];
static BOOLEAN BootOwns, BootPicture, BitmapFails, CopyFails;
static ULONG Releases, Discards, Redraws, PointerRefreshes, Deleted, LiveBitmaps, Loads, DesktopChanges;
static LONG BitmapReferences;
static HBITMAP LoadingBitmap;
static BOOLEAN LoadFails, HaveBounds;
static RECT Surface, Drawn;
static ULONG Filled, Drawings;
static UCHAR Pixels[SURFACE_HEIGHT][SURFACE_WIDTH];
static W32K_DC HostDc;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
VOID NTAPI W32kEnterUserExclusive(VOID) { }
VOID NTAPI W32kLeaveUser(VOID) { }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { (VOID)Status; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &Compose; }
PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return Input; }
PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Desktop) { return Desktop == &InputDesktop ? &DesktopWindow : NULL; }

VOID W32kCompositionDesktopChanged(VOID) { DesktopChanges++; }
HANDLE W32kGetPropertyByName(PW32K_WINDOW Window, PCWSTR Name) { HOST_CHECK(Window == &DesktopWindow && Name != NULL); return NULL; }

BOOLEAN NTAPI InbvCheckDisplayOwnership(VOID) { return BootOwns; }

VOID NTAPI InbvNotifyDisplayOwnershipChange(BOOLEAN DisplayOwned)
{
    HOST_CHECK_MSG(!DisplayOwned && BootOwns, "the display is released twice or given back");
    BootOwns = DisplayOwned;
    Releases++;
}

NTSTATUS NTAPI InbvQueryBootScreen(PVOID Bits, LONG Stride, PULONG Width, PULONG Height)
{
    ULONG Row;

    HOST_CHECK_MSG(!BootOwns, "the boot screen is copied while its animation still draws");
    if (!BootPicture)
        return STATUS_NOT_FOUND;
    if (Bits == NULL)
    {
        *Width = BOOT_WIDTH;
        *Height = BOOT_HEIGHT;
        return STATUS_BUFFER_TOO_SMALL;
    }
    HOST_CHECK(*Width == BOOT_WIDTH && *Height == BOOT_HEIGHT && Stride == BOOT_WIDTH * 4);
    if (CopyFails)
        return STATUS_NOT_FOUND;
    for (Row = 0; Row < BOOT_HEIGHT; Row++)
        memset((PUCHAR)Bits + Row * Stride, 0x5A, BOOT_WIDTH * 4);
    BootPicture = FALSE;
    return STATUS_SUCCESS;
}

VOID NTAPI InbvDiscardBootScreen(VOID)
{
    BootPicture = FALSE;
    Discards++;
}

VOID W32kRedrawWindow(PW32K_WINDOW Window, const W32K_RGN *Region, ULONG Flags)
{
    HOST_CHECK(Window == &DesktopWindow && Region == NULL);
    HOST_CHECK((Flags & (RDW_INVALIDATE | RDW_ERASE)) == (RDW_INVALIDATE | RDW_ERASE));
    Redraws++;
}

VOID W32kRefreshScreenPointer(BOOLEAN ShapeChanged)
{
    HOST_CHECK_MSG(ShapeChanged && !BootOwns, "the pointer comes back while the boot screen owns the display");
    PointerRefreshes++;
}

PW32K_BITMAP W32kCreateBitmapObject(LONG Width, LONG Height, ULONG BitsPerPixel, ULONG CreateFlags, HBITMAP *Handle)
{
    HOST_CHECK(Width == BOOT_WIDTH && Height == BOOT_HEIGHT && BitsPerPixel == 32);
    HOST_CHECK_MSG(CreateFlags == W32K_GDI_CREATE_PUBLIC, "the wallpaper dies with the process that showed the first window");
    *Handle = NULL;
    if (BitmapFails)
        return NULL;
    memset(BootPixels, 0, sizeof(BootPixels));
    BootBitmap.Info.bmWidth = Width;
    BootBitmap.Info.bmHeight = Height;
    BootBitmap.Surface.SurfObj.pvScan0 = BootPixels;
    BootBitmap.Surface.SurfObj.lDelta = Width * 4;
    BitmapReferences++;
    LiveBitmaps++;
    *Handle = BOOT_BITMAP;
    return &BootBitmap;
}

PW32K_BITMAP W32kReferenceBitmap(HBITMAP Handle)
{
    static W32K_BITMAP User = { .Info = { .bmWidth = 2, .bmHeight = 2 } };

    BitmapReferences++;
    return Handle == USER_BITMAP ? &User : &BootBitmap;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    (VOID)Object;
    HOST_CHECK(BitmapReferences > 0);
    BitmapReferences--;
}

BOOL APIENTRY NtGdiDeleteObjectApp(HANDLE Object)
{
    HOST_CHECK(Object == (HANDLE)BOOT_BITMAP || Object == (HANDLE)USER_BITMAP);
    HOST_CHECK(LiveBitmaps > 0);
    LiveBitmaps--;
    Deleted++;
    return TRUE;
}

BOOL APIENTRY NtGdiMakeObjectXferable(HANDLE Handle, DWORD ProcessId)
{
    (VOID)ProcessId;
    return Handle == (HANDLE)USER_BITMAP;
}

NTSTATUS W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    static HANDLE Loaded = (HANDLE)USER_BITMAP;

    (VOID)Arguments;
    (VOID)Length;
    HOST_CHECK(Callback == W32kCallbackLoadWallpaper);
    Loads++;
    LoadingBitmap = W32kWallpaperOf()->Bitmap;
    if (LoadFails)
        return STATUS_UNSUCCESSFUL;
    LiveBitmaps++;
    *Result = &Loaded;
    *ResultLength = sizeof(Loaded);
    return STATUS_SUCCESS;
}

static VOID Mark(const RECT *Target, UCHAR Value)
{
    for (LONG Y = max(Target->top, Surface.top); Y < min(Target->bottom, Surface.bottom); Y++)
    {
        for (LONG X = max(Target->left, Surface.left); X < min(Target->right, Surface.right); X++)
        {
            HOST_CHECK_MSG(Pixels[Y][X] == 0, "a pixel is drawn twice, so the desktop flickers");
            Pixels[Y][X] = Value;
            Filled++;
        }
    }
}

BOOL W32kDrawBitmapOnSurface(HDC Handle, PW32K_BITMAP Bitmap, const RECT *Target, const RECT *Source, const RECT *Limit)
{
    (VOID)Handle; (VOID)Bitmap; (VOID)Source; (VOID)Limit;
    Drawn = *Target;
    Drawings++;
    Mark(Target, PIXEL_WALLPAPER);
    return TRUE;
}

PW32K_DC W32kLockDc(HDC Handle) { (VOID)Handle; return &HostDc; }
VOID W32kUnlockDc(PW32K_DC Dc) { HOST_CHECK(Dc == &HostDc); }

BOOL W32kFillDcBackground(HDC Handle, const RECT *Device, ULONG_PTR Background)
{
    RECT Target = Surface;

    (VOID)Handle;
    HOST_CHECK(Background == COLOR_BACKGROUND + 1);
    if (Device != NULL)
    {
        Target = *Device;
        Target.left += HostDc.Origin.x;
        Target.right += HostDc.Origin.x;
        Target.top += HostDc.Origin.y;
        Target.bottom += HostDc.Origin.y;
    }
    HOST_CHECK(Target.left < Target.right && Target.top < Target.bottom);
    Mark(&Target, PIXEL_BACKGROUND);
    return TRUE;
}

BOOLEAN W32kGetDcSurfaceBounds(HDC Handle, PRECT Bounds, PPOINT ScreenOffset)
{
    (VOID)Handle;
    ScreenOffset->x = ScreenOffset->y = 0;
    *Bounds = Surface;
    return HaveBounds;
}
BOOLEAN NTAPI W32kGetMonitorRectsLocked(const RECT *Rect, ULONG Flags, PRECT Monitor, PRECT Work) { (VOID)Rect; (VOID)Flags; *Monitor = (RECT){ 0, 0, SURFACE_WIDTH, SURFACE_HEIGHT }; *Work = *Monitor; return TRUE; }
/* The one monitor covers every surface here, so nothing lies outside it */
VOID NTAPI W32kRgnInitialize(PW32K_RGN Rgn) { RtlZeroMemory(Rgn, sizeof(*Rgn)); }
VOID NTAPI W32kRgnFree(PW32K_RGN Rgn) { HOST_CHECK(Rgn->Count == 0); }
VOID NTAPI W32kRgnSetRect(PW32K_RGN Rgn, INT Left, INT Top, INT Right, INT Bottom) { HOST_CHECK(Left < Right && Top < Bottom); Rgn->Count = 1; }
BOOLEAN NTAPI W32kRgnCombineRect(PW32K_RGN Dst, const W32K_RGN *Src, const RECT *Rect, INT Mode) { HOST_CHECK(Dst == Src && Rect != NULL && Mode == RGN_DIFF); Dst->Count = 0; return TRUE; }
const RECT *NTAPI W32kRgnRects(const W32K_RGN *Rgn) { (VOID)Rgn; return NULL; }
ULONG NTAPI W32kQueryMonitorAreas(PRECT Monitors, PRECT Work, ULONG Max) { HOST_CHECK(Max != 0); *Monitors = *Work = (RECT){ 0, 0, SURFACE_WIDTH, SURFACE_HEIGHT }; return 1; }
VOID NTAPI W32kGetScreenRect(PRECT Rect) { RtlZeroMemory(Rect, sizeof(*Rect)); }
VOID NTAPI W32kGetVirtualScreenLocked(PRECT Rect) { RtlZeroMemory(Rect, sizeof(*Rect)); }
INT W32kKDrawText(HDC Dc, PCWSTR String, INT Count, PRECT Rect, UINT Flags) { (VOID)Dc; (VOID)String; (VOID)Count; (VOID)Rect; (VOID)Flags; return 0; }
INT W32kKSetBkMode(HDC Dc, INT Mode) { (VOID)Dc; return Mode; }
COLORREF W32kKSetTextColor(HDC Dc, COLORREF Color) { (VOID)Dc; return Color; }

static VOID Reset(VOID)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();

    if (Wallpaper->Bitmap != NULL)
        W32kDeleteWallpaper(Wallpaper);
    HOST_CHECK_MSG(LiveBitmaps == 0 && BitmapReferences == 0, "%lu bitmaps and %ld references are left",
                   (unsigned long)LiveBitmaps, (long)BitmapReferences);
    RtlZeroMemory(Wallpaper, sizeof(*Wallpaper));
    W32kBootDisplayOf()->Released = FALSE;
    BootOwns = BootPicture = TRUE;
    BitmapFails = CopyFails = LoadFails = HaveBounds = FALSE;
    Releases = Discards = Redraws = PointerRefreshes = Deleted = Loads = 0;
    Input = &InputDesktop;
    Top.Style = WS_VISIBLE;
    Top.Desktop = &InputDesktop;
    Top.Parent = &DesktopWindow;
    Top.Thread = &AppThread;
}

static VOID SetWallpaper(PCWSTR Path, BOOLEAN Load)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    ULONG Sequence = Wallpaper->Sequence;
    W32K_WALLPAPER_SETTINGS Settings;

    RtlZeroMemory(&Settings, sizeof(Settings));
    for (ULONG Index = 0; Path[Index] != UNICODE_NULL; Index++)
        Settings.Path[Index] = Path[Index];
    DesktopChanges = 0;
    W32kWallpaperChanged(&Settings, Load, 0);
    HOST_CHECK_MSG(DesktopChanges == (Wallpaper->Sequence != Sequence), "the compositor hears %lu times of a changed wallpaper", (unsigned long)DesktopChanges);
}

static VOID TestFirstWindow(VOID)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();

    Reset();
    HOST_CHECK(W32kBootScreenShown());
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(Releases == 1 && !W32kBootScreenShown(), "the boot screen keeps the display after the first window");
    HOST_CHECK_MSG(Redraws == 1 && PointerRefreshes == 1, "the desktop and the pointer are not drawn over the boot screen");
    HOST_CHECK_MSG(Wallpaper->Bitmap == BOOT_BITMAP && Wallpaper->Width == BOOT_WIDTH && Wallpaper->Height == BOOT_HEIGHT &&
                   Wallpaper->Fit == W32kWallpaperFill, "the boot screen is not kept as the wallpaper");
    HOST_CHECK_MSG(BootPixels[0] == 0x5A5A5A5A && BootPixels[BOOT_WIDTH * BOOT_HEIGHT - 1] == 0x5A5A5A5A, "the picture is not copied");
    W32kReleaseBootDisplayToWindow(&Top);
    W32kReleaseBootDisplay();
    HOST_CHECK_MSG(Releases == 1 && Redraws == 1, "the display is taken more than once");
}

static VOID TestOtherWindows(VOID)
{
    Reset();
    Top.Style |= WS_MINIMIZE;
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(BootOwns, "a minimized window ends the boot screen");
    Top.Style = WS_VISIBLE;
    Top.Parent = &Top;
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(BootOwns, "a child window ends the boot screen");
    Top.Parent = &DesktopWindow;
    Top.Desktop = &OtherStation;
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(BootOwns, "a window of another window station ends the boot screen");
    Top.Thread = &DwmThread;
    Top.Desktop = &InputDesktop;
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(BootOwns, "a window of the compositor ends the boot screen");
    Top.Thread = &AppThread;
    Input = NULL;
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(BootOwns, "a window of a session without a screen ends the boot screen");
    Input = &InputDesktop;
    Top.Desktop = &SameStation;
    W32kReleaseBootDisplayToWindow(&Top);
    HOST_CHECK_MSG(!BootOwns, "a window of another desktop of the station leaves the boot screen up");
}

static VOID TestWallpaperOrder(VOID)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();

    Reset();
    W32kReleaseBootDisplay();
    SetWallpaper(L"C:\\old.bmp", FALSE);
    HOST_CHECK_MSG(Wallpaper->Bitmap == BOOT_BITMAP, "reading the user's settings removes the boot screen before the shell drew");
    SetWallpaper(L"C:\\new.bmp", TRUE);
    HOST_CHECK_MSG(Loads == 1 && Wallpaper->Bitmap == USER_BITMAP && Deleted == 1, "the user's wallpaper does not replace the boot screen");
    SetWallpaper(L"", FALSE);
    HOST_CHECK_MSG(Wallpaper->Bitmap == NULL, "a removed wallpaper stays");

    Reset();
    SetWallpaper(L"C:\\new.bmp", TRUE);
    W32kReleaseBootDisplay();
    HOST_CHECK_MSG(Wallpaper->Bitmap == USER_BITMAP && Discards == 1 && !BootPicture, "the boot screen replaces the user's wallpaper");
}

static VOID TestWallpaperReload(VOID)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();

    Reset();
    SetWallpaper(L"C:\\one.bmp", TRUE);
    HOST_CHECK(Wallpaper->Bitmap == USER_BITMAP);
    SetWallpaper(L"C:\\one.bmp", TRUE);
    HOST_CHECK_MSG(LoadingBitmap == USER_BITMAP, "the desktop has no wallpaper while the next one loads");
    HOST_CHECK(Wallpaper->Bitmap == USER_BITMAP && Deleted == 1 && LiveBitmaps == 1);
    SetWallpaper(L"C:\\one.bmp", FALSE);
    HOST_CHECK_MSG(Wallpaper->Bitmap == USER_BITMAP, "a change that loads nothing removes the wallpaper");
    LoadFails = TRUE;
    SetWallpaper(L"C:\\broken.bmp", TRUE);
    HOST_CHECK_MSG(Wallpaper->Bitmap == NULL && LiveBitmaps == 0, "a wallpaper that does not load leaves the old one");
}

static VOID PaintOnce(W32K_WALLPAPER_FIT Fit, LONG Width, LONG Height, ULONG Pictures)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    ULONG Picture = 0;

    memset(Pixels, 0, sizeof(Pixels));
    Filled = Drawings = 0;
    Wallpaper->Fit = Fit;
    Wallpaper->Width = Width;
    Wallpaper->Height = Height;
    HOST_CHECK(W32kPaintWallpaperLocked((HDC)(ULONG_PTR)0x1000));
    HOST_CHECK_MSG(Filled == (ULONG)((Surface.right - Surface.left) * (Surface.bottom - Surface.top)),
                   "%lu pixels of the desktop are painted", (unsigned long)Filled);
    for (LONG Y = 0; Y < SURFACE_HEIGHT; Y++)
    {
        for (LONG X = 0; X < SURFACE_WIDTH; X++)
            Picture += Pixels[Y][X] == PIXEL_WALLPAPER;
    }
    HOST_CHECK_MSG(Picture == Pictures, "%lu pixels show the wallpaper", (unsigned long)Picture);
}

/* The compositor may take the picture between two drawing calls: each pixel is drawn once, in its final colour */
static VOID TestPaintedOnce(VOID)
{
    Reset();
    Surface = (RECT){ 0, 0, SURFACE_WIDTH, SURFACE_HEIGHT };
    HaveBounds = TRUE;
    PaintOnce(W32kWallpaperFill, 2, 2, 0);
    SetWallpaper(L"C:\\one.bmp", TRUE);
    PaintOnce(W32kWallpaperFill, 2, 2, 200);
    PaintOnce(W32kWallpaperStretch, 3, 7, 200);
    PaintOnce(W32kWallpaperFit, 2, 2, 100);
    PaintOnce(W32kWallpaperCenter, 4, 2, 8);
    PaintOnce(W32kWallpaperCenter, 40, 2, 40);
    PaintOnce(W32kWallpaperTile, 3, 3, 200);
    HostDc.Origin.x = 5;
    HostDc.Origin.y = 3;
    Surface = (RECT){ 5, 3, 17, 9 };
    PaintOnce(W32kWallpaperCenter, 4, 2, 8);
    PaintOnce(W32kWallpaperFit, 2, 2, 60);
    HostDc.Origin.x = HostDc.Origin.y = 0;
}

static VOID TestFailures(VOID)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();

    Reset();
    BootPicture = FALSE;
    W32kReleaseBootDisplay();
    HOST_CHECK(!BootOwns && Redraws == 1 && Wallpaper->Bitmap == NULL);
    Reset();
    BitmapFails = TRUE;
    W32kReleaseBootDisplay();
    HOST_CHECK_MSG(!BootOwns && Discards == 1 && Wallpaper->Bitmap == NULL && !Wallpaper->BootScreen, "a picture that cannot be kept is not freed");
    Reset();
    CopyFails = TRUE;
    W32kReleaseBootDisplay();
    HOST_CHECK_MSG(!BootOwns && Deleted == 1 && Wallpaper->Bitmap == NULL && !Wallpaper->BootScreen, "a wallpaper without a picture is kept");
    Reset();
    BootOwns = FALSE;
    W32kReleaseBootDisplay();
    HOST_CHECK_MSG(Releases == 0 && Wallpaper->Bitmap == BOOT_BITMAP, "a display that was released already loses its picture");
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    Compose.Compositor = (PEPROCESS)&DwmProcessObject;
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    InputDesktop.WindowStation = SameStation.WindowStation = (PW32K_WINSTA)&InputDesktop;
    OtherStation.WindowStation = (PW32K_WINSTA)&OtherStation;

    TestFirstWindow();
    TestOtherWindows();
    TestWallpaperOrder();
    TestWallpaperReload();
    TestPaintedOnce();
    TestFailures();
    Reset();
    return HOST_CHECK_DONE();
}
