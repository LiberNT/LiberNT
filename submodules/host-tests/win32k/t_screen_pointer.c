/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The screen pointer given to the display driver, the engine or the compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/screenptr.c"
#include <hostrt.h>
#include <string.h>
#include "session.h"
#include "flipcalls.h"

#define MASK_ONE ((HBITMAP)(ULONG_PTR)0x4004)
#define COLOR_ONE ((HBITMAP)(ULONG_PTR)0x4008)
#define MASK_TWO ((HBITMAP)(ULONG_PTR)0x400C)
#define ALPHA_TWO ((HBITMAP)(ULONG_PTR)0x4010)
#define COLOR_PALETTE ((HPALETTE)(ULONG_PTR)0x4014)
#define DEVICE_PALETTE ((HPALETTE)(ULONG_PTR)0x4018)
#define BUSY_DELAY 6
#define BUSY_INTERVAL (BUSY_DELAY * 10000000LL / 60)

typedef struct _CALL
{
    CHAR Kind;
    SURFOBJ *Mask;
    SURFOBJ *Color;
    XLATEOBJ *Xlate;
    LONG HotX;
    LONG HotY;
    LONG X;
    LONG Y;
    FLONG Flags;
} CALL;

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kScreenPointerSessionPart };

static LONG LockDepth;
static LONG ModeLocks;
static LONG PdevLocks;
static LONG PdevReferences;
static LONG DamageLocks;
static ULONG Wakes;
static W32K_COMPOSE_SESSION Compose;
static W32K_USER_OBJECT Arrow = { (HANDLE)(ULONG_PTR)0x10003 };
static W32K_USER_OBJECT Busy = { (HANDLE)(ULONG_PTR)0x10005 };
static W32K_USER_OBJECT Broken = { (HANDLE)(ULONG_PTR)0x10007 };
static PW32K_USER_OBJECT Drawn;
static ULONG Updates;
static POINT Position = { 40, 30 };
static W32K_DRIVER Driver;
static W32K_PDEV Pdev;
static W32K_SURFACE Primary;
static W32K_BITMAP MaskOne, ColorOne, MaskTwo, AlphaTwo;
static LONG BitmapRefs;
static BOOLEAN ColorFails;
static W32K_PALETTE ColorPalette, DevicePalette;
static LONG PaletteRefs;
static PW32K_PALETTE XlateSource, XlateTarget;
static ULONG DriverResult = SPS_ACCEPT_NOEXCLUDE;
static CALL Calls[16];
static ULONG CallCount;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &Compose; }

VOID W32kLockDamage(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == &Compose && DamageLocks == 0);
    HOST_CHECK_MSG(LockDepth > 0, "the compositor is woken without the user lock");
    DamageLocks++;
}

VOID W32kUnlockDamage(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == &Compose && DamageLocks == 1);
    DamageLocks--;
}

VOID W32kAddDamageLocked(PW32K_COMPOSE_SESSION State, const RECTL *Rect, BOOLEAN Full)
{
    HOST_CHECK(State == &Compose && DamageLocks == 1);
    HOST_CHECK_MSG(Rect == NULL && !Full, "a pointer change damages the windows");
    Wakes++;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object) { ((PW32K_USER_OBJECT)Object)->References++; }

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(((PW32K_USER_OBJECT)Object)->References > 0);
    ((PW32K_USER_OBJECT)Object)->References--;
}

static BOOLEAN BootScreen;

BOOLEAN W32kBootScreenShown(VOID) { return BootScreen; }

BOOLEAN NTAPI W32kUpdateScreenCursor(VOID)
{
    HOST_CHECK(LockDepth > 0);
    Updates++;
    return FALSE;
}

PVOID NTAPI W32kGetDrawnCursor(VOID) { return Drawn; }

BOOLEAN W32kGetCursorImage(PVOID Cursor, UINT Step, PW32K_CURSOR_FRAME Image, PULONG Delay, PUINT Steps)
{
    HOST_CHECK(LockDepth > 0);
    RtlZeroMemory(Image, sizeof(*Image));
    *Delay = 0;
    *Steps = 1;
    if (Cursor == &Arrow)
    {
        HOST_CHECK(Step == 0);
        Image->Mask = MASK_ONE;
        Image->Color = COLOR_ONE;
        Image->Hotspot.x = 1;
        Image->Hotspot.y = 2;
        return TRUE;
    }
    if (Cursor == &Busy)
    {
        *Steps = 3;
        if (Step >= 3)
            return FALSE;
        *Delay = BUSY_DELAY;
        Image->Mask = MASK_TWO;
        Image->Alpha = ALPHA_TWO;
        Image->Hotspot.x = 8 + (LONG)Step;
        Image->Hotspot.y = 8;
        return TRUE;
    }
    return FALSE;
}

VOID NTAPI W32kGetCursorPosition(PPOINT Point) { *Point = Position; }
PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID) { return &Pdev; }

VOID NTAPI W32kReferencePdev(PW32K_PDEV Used)
{
    HOST_CHECK(Used == &Pdev);
    PdevReferences++;
}

VOID NTAPI W32kDereferencePdev(PW32K_PDEV Used)
{
    HOST_CHECK(Used == &Pdev && PdevReferences > 0);
    PdevReferences--;
}

VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0 && PdevLocks == 0, "the mode lock is taken out of order");
    ModeLocks++;
}

VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID)
{
    HOST_CHECK(ModeLocks == 1 && PdevLocks == 0);
    ModeLocks--;
}

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore)
{
    HOST_CHECK(Semaphore == Pdev.Lock);
    HOST_CHECK_MSG(ModeLocks == 1 && PdevLocks == 0, "the device lock is taken without the mode lock");
    PdevLocks++;
}

VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore)
{
    HOST_CHECK(Semaphore == Pdev.Lock && PdevLocks == 1);
    PdevLocks--;
}

PW32K_BITMAP W32kReferenceBitmap(HBITMAP Handle)
{
    PW32K_BITMAP Bitmap = NULL;

    if (Handle == MASK_ONE)
        Bitmap = &MaskOne;
    else if (Handle == COLOR_ONE && !ColorFails)
        Bitmap = &ColorOne;
    else if (Handle == MASK_TWO)
        Bitmap = &MaskTwo;
    else if (Handle == ALPHA_TWO)
        Bitmap = &AlphaTwo;
    if (Bitmap != NULL)
        BitmapRefs++;
    return Bitmap;
}

PW32K_PALETTE NTAPI W32kEngReferencePalette(HPALETTE Handle)
{
    HOST_CHECK_MSG(PdevLocks == 1, "the device palette is read without the device lock");
    if (Handle == COLOR_PALETTE)
    {
        PaletteRefs++;
        return &ColorPalette;
    }
    if (Handle == DEVICE_PALETTE)
    {
        PaletteRefs++;
        return &DevicePalette;
    }
    return NULL;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    if (Object == &ColorPalette || Object == &DevicePalette)
    {
        HOST_CHECK(PaletteRefs > 0);
        PaletteRefs--;
        return;
    }
    HOST_CHECK(Object == &MaskOne || Object == &ColorOne || Object == &MaskTwo || Object == &AlphaTwo);
    HOST_CHECK(BitmapRefs > 0);
    BitmapRefs--;
}

VOID NTAPI W32kEngInitXlate(PW32K_XLATE Xlate, PW32K_PALETTE Source, PW32K_PALETTE Destination)
{
    RtlZeroMemory(Xlate, sizeof(*Xlate));
    XlateSource = Source;
    XlateTarget = Destination;
}

static VOID Record(CHAR Kind, SURFOBJ *Screen, SURFOBJ *Mask, SURFOBJ *Color, XLATEOBJ *Xlate, LONG HotX, LONG HotY,
                   LONG X, LONG Y, FLONG Flags)
{
    CALL *Call;

    HOST_CHECK_MSG(LockDepth > 0 && ModeLocks == 1 && PdevLocks == 1, "the pointer is driven without its locks");
    HOST_CHECK(Screen == &Primary.SurfObj);
    HOST_CHECK(CallCount < RTL_NUMBER_OF(Calls));
    Call = &Calls[CallCount++];
    Call->Kind = Kind;
    Call->Mask = Mask;
    Call->Color = Color;
    Call->Xlate = Xlate;
    Call->HotX = HotX;
    Call->HotY = HotY;
    Call->X = X;
    Call->Y = Y;
    Call->Flags = Flags;
}

static ULONG APIENTRY DrvSetPointerShapeFake(SURFOBJ *Screen, SURFOBJ *Mask, SURFOBJ *Color, XLATEOBJ *Xlate, LONG HotX,
                                             LONG HotY, LONG X, LONG Y, RECTL *Bounds, FLONG Flags)
{
    HOST_CHECK(Bounds != NULL);
    Record('S', Screen, Mask, Color, Xlate, HotX, HotY, X, Y, Flags);
    return DriverResult;
}

static VOID APIENTRY DrvMovePointerFake(SURFOBJ *Screen, LONG X, LONG Y, RECTL *Bounds)
{
    Record('M', Screen, NULL, NULL, NULL, 0, 0, X, Y, 0);
    (void)Bounds;
}

ULONG APIENTRY EngSetPointerShape(SURFOBJ *Screen, SURFOBJ *Mask, SURFOBJ *Color, XLATEOBJ *Xlate, LONG HotX,
                                  LONG HotY, LONG X, LONG Y, RECTL *Bounds, FLONG Flags)
{
    HOST_CHECK(Bounds != NULL);
    Record('s', Screen, Mask, Color, Xlate, HotX, HotY, X, Y, Flags);
    return SPS_ACCEPT_NOEXCLUDE;
}

VOID APIENTRY EngMovePointer(SURFOBJ *Screen, LONG X, LONG Y, RECTL *Bounds)
{
    Record('m', Screen, NULL, NULL, NULL, 0, 0, X, Y, 0);
    (void)Bounds;
}

static PW32K_SCREEN_POINTER_SESSION Session(VOID) { return W32kScreenPointerState(); }

static BOOLEAN IsCall(ULONG Index, CHAR Kind, LONG X, LONG Y)
{
    return Index < CallCount && Calls[Index].Kind == Kind && Calls[Index].X == X && Calls[Index].Y == Y;
}

static VOID Show(PW32K_USER_OBJECT Cursor, BOOLEAN ShapeChanged)
{
    Drawn = Cursor;
    LockDepth++;
    W32kRefreshScreenPointer(ShapeChanged);
    LockDepth--;
}

static VOID Move(LONG X, LONG Y, BOOLEAN DisplayChanged)
{
    Position.x = X;
    Position.y = Y;
    LockDepth++;
    W32kScreenPointerMoved(DisplayChanged);
    LockDepth--;
}

static VOID Step(VOID)
{
    LockDepth++;
    W32kStepScreenPointer();
    LockDepth--;
}

static VOID SetComposed(BOOLEAN Composed)
{
    LockDepth++;
    W32kSetPointerComposed(Composed);
    LockDepth--;
}

static VOID Reset(VOID)
{
    Show(NULL, FALSE);
    CallCount = 0;
    Wakes = 0;
    DriverResult = SPS_ACCEPT_NOEXCLUDE;
    HOST_CHECK(!Session()->DeviceShape && Session()->Cursor == NULL);
    HOST_CHECK_MSG(Arrow.References == 0 && Busy.References == 0 && Broken.References == 0,
                   "the screen keeps a cursor it no longer shows");
    HOST_CHECK_MSG(BitmapRefs == 0 && PaletteRefs == 0, "the pointer keeps %ld bitmaps and %ld palettes",
                   (long)BitmapRefs, (long)PaletteRefs);
    HOST_CHECK(!Session()->StepTimer.Header.Inserted);
}

static VOID TestDriverDraws(VOID)
{
    Show(&Arrow, FALSE);
    HOST_CHECK_MSG(Updates != 0, "the screen cursor is not taken from the queue that owns the pointer");
    HOST_CHECK_MSG(CallCount == 1 && IsCall(0, 'S', 40, 30), "the driver is not given the shape at the pointer");
    HOST_CHECK(Calls[0].Mask == &MaskOne.Surface.SurfObj && Calls[0].Color == &ColorOne.Surface.SurfObj);
    HOST_CHECK_MSG(Calls[0].HotX == 1 && Calls[0].HotY == 2, "the shape loses its hot spot");
    HOST_CHECK_MSG(Calls[0].Flags == SPS_CHANGE, "a still colour cursor is given with flags %lx",
                   (unsigned long)Calls[0].Flags);
    HOST_CHECK_MSG(XlateSource == &ColorPalette && XlateTarget == &DevicePalette,
                   "the colour bitmap is not translated to the device");
    HOST_CHECK(Arrow.References == 1 && BitmapRefs == 0 && PaletteRefs == 0);
    HOST_CHECK_MSG(!Session()->StepTimer.Header.Inserted, "a still cursor times its steps");

    Show(&Arrow, FALSE);
    HOST_CHECK_MSG(CallCount == 1, "an unchanged cursor is given again");
    Show(&Arrow, TRUE);
    HOST_CHECK_MSG(CallCount == 2 && IsCall(1, 'S', 40, 30), "a changed system cursor is not given again");

    Move(41, 32, FALSE);
    HOST_CHECK_MSG(CallCount == 3 && IsCall(2, 'M', 41, 32), "the driver does not move its pointer");

    Show(NULL, FALSE);
    HOST_CHECK_MSG(CallCount == 4 && IsCall(3, 'M', -1, -1), "the driver keeps showing a hidden pointer");
    HOST_CHECK(Arrow.References == 0);
    Move(50, 50, FALSE);
    HOST_CHECK_MSG(CallCount == 4, "a hidden pointer is moved");
    Reset();
}

static VOID TestEngineDraws(VOID)
{
    DriverResult = SPS_DECLINE;
    Show(&Arrow, FALSE);
    HOST_CHECK_MSG(CallCount == 2 && IsCall(0, 'S', 50, 50) && IsCall(1, 's', 50, 50),
                   "a declined shape is not drawn by the engine");
    HOST_CHECK(Calls[1].Mask == Calls[0].Mask && Calls[1].Color == Calls[0].Color && Calls[1].Xlate == Calls[0].Xlate);
    Move(52, 51, FALSE);
    HOST_CHECK_MSG(CallCount == 3 && IsCall(2, 'm', 52, 51), "the engine does not move the pointer it draws");

    DriverResult = SPS_ACCEPT_NOEXCLUDE;
    Show(&Busy, FALSE);
    HOST_CHECK_MSG(CallCount == 5 && IsCall(3, 'S', 52, 51) && IsCall(4, 'm', -1, -1),
                   "the engine keeps drawing the shape the driver took over");
    DriverResult = SPS_DECLINE;
    Step();
    HOST_CHECK_MSG(CallCount == 5, "a step is taken before its time");
    HostSetInterruptTime(KeQueryInterruptTime() + BUSY_INTERVAL);
    Step();
    HOST_CHECK_MSG(CallCount == 8 && IsCall(5, 'S', 52, 51) && IsCall(6, 'M', -1, -1) && IsCall(7, 's', 52, 51),
                   "the driver keeps drawing the shape the engine took over");
    Show(NULL, FALSE);
    HOST_CHECK_MSG(CallCount == 9 && IsCall(8, 'm', -1, -1), "the engine keeps showing a hidden pointer");
    Reset();
}

static VOID TestAnimation(VOID)
{
    ULONGLONG Start;

    Show(&Busy, FALSE);
    HOST_CHECK(CallCount == 1 && IsCall(0, 'S', 52, 51));
    HOST_CHECK_MSG(Calls[0].Flags == (SPS_CHANGE | SPS_ALPHA | SPS_ANIMATESTART),
                   "the first step of an animated cursor is given with flags %lx", (unsigned long)Calls[0].Flags);
    HOST_CHECK_MSG(Calls[0].Color == &AlphaTwo.Surface.SurfObj && XlateSource == NULL && XlateTarget == NULL,
                   "an alpha cursor is translated");
    HOST_CHECK_MSG(Session()->StepTimer.Header.Inserted && Session()->StepTimer.DueTime.QuadPart == -BUSY_INTERVAL,
                   "the step does not last its rate");

    Start = KeQueryInterruptTime();
    HostSetInterruptTime(Start + BUSY_INTERVAL);
    Step();
    HOST_CHECK_MSG(CallCount == 2 && IsCall(1, 'S', 52, 51) && Calls[1].HotX == 9,
                   "the second step is not given");
    HOST_CHECK(Calls[1].Flags == (SPS_CHANGE | SPS_ALPHA | SPS_ANIMATEUPDATE));
    HOST_CHECK(Session()->StepTimer.Header.Inserted);

    Show(&Arrow, FALSE);
    HOST_CHECK(CallCount == 3 && Calls[2].HotX == 1);
    HOST_CHECK_MSG(!Session()->StepTimer.Header.Inserted, "a still cursor keeps the steps of the animated one");
    HostSetInterruptTime(Start + 3 * BUSY_INTERVAL);
    Step();
    HOST_CHECK_MSG(CallCount == 3, "a stale step changes a still cursor");

    Show(&Busy, FALSE);
    HOST_CHECK_MSG(CallCount == 4 && Calls[3].HotX == 8, "an animated cursor shown again does not start at its first step");
    Step();
    HOST_CHECK_MSG(CallCount == 4, "the timer of the previous cursor steps the new one");
    HostSetInterruptTime(Start + 4 * BUSY_INTERVAL);
    Step();
    HostSetInterruptTime(Start + 5 * BUSY_INTERVAL);
    Step();
    HostSetInterruptTime(Start + 6 * BUSY_INTERVAL);
    Step();
    HOST_CHECK_MSG(CallCount == 7 && Calls[4].HotX == 9 && Calls[5].HotX == 10 && Calls[6].HotX == 8,
                   "the steps do not wrap to the first one");
    Reset();
}

static VOID TestComposed(VOID)
{
    HANDLE Handle;
    ULONG Index;

    Show(&Busy, FALSE);
    HOST_CHECK(CallCount == 1);
    SetComposed(TRUE);
    HOST_CHECK_MSG(CallCount == 2 && IsCall(1, 'M', -1, -1), "the driver keeps drawing the pointer the compositor draws");
    HOST_CHECK_MSG(Wakes == 1, "the compositor is not woken to draw the pointer");
    LockDepth++;
    W32kGetComposedPointer(&Handle, &Index);
    LockDepth--;
    HOST_CHECK_MSG(Handle == Busy.Handle && Index == 0, "the compositor is not told the cursor and its step");

    Move(60, 61, FALSE);
    HOST_CHECK_MSG(CallCount == 2 && Wakes == 2, "a move of the composed pointer reaches the driver or not the compositor");
    HostSetInterruptTime(KeQueryInterruptTime() + BUSY_INTERVAL);
    Step();
    LockDepth++;
    W32kGetComposedPointer(&Handle, &Index);
    LockDepth--;
    HOST_CHECK_MSG(CallCount == 2 && Wakes == 3 && Index == 1, "the composed cursor does not step");
    HOST_CHECK(Session()->StepTimer.Header.Inserted);

    Show(NULL, FALSE);
    LockDepth++;
    W32kGetComposedPointer(&Handle, &Index);
    LockDepth--;
    HOST_CHECK_MSG(Handle == NULL && Index == 0 && Wakes == 4, "the compositor keeps drawing a hidden pointer");
    Move(62, 61, FALSE);
    HOST_CHECK_MSG(Wakes == 4, "a hidden pointer wakes the compositor");

    Show(&Arrow, FALSE);
    HOST_CHECK(CallCount == 2 && Wakes == 5);
    SetComposed(FALSE);
    HOST_CHECK_MSG(CallCount == 3 && IsCall(2, 'S', 62, 61), "the driver does not take the pointer back");
    HOST_CHECK(Wakes == 5);
    SetComposed(FALSE);
    HOST_CHECK(CallCount == 3);
    Reset();
}

static VOID TestModeChange(VOID)
{
    Show(&Arrow, FALSE);
    HOST_CHECK(CallCount == 1);
    Pdev.ModeGeneration++;
    Move(10, 12, FALSE);
    HOST_CHECK_MSG(CallCount == 2 && IsCall(1, 'S', 10, 12), "the new mode does not get the shape again");
    Move(10, 12, TRUE);
    HOST_CHECK_MSG(CallCount == 3 && IsCall(2, 'S', 10, 12), "a display change does not give the shape again");
    Pdev.ModeGeneration++;
    Show(NULL, FALSE);
    HOST_CHECK_MSG(CallCount == 3, "the pointer of the old mode is hidden on the new one");
    Reset();
}

static VOID TestFailures(VOID)
{
    Show(&Broken, FALSE);
    HOST_CHECK_MSG(CallCount == 0 && Broken.References == 1, "a cursor without an image is given to the driver");
    Show(&Arrow, FALSE);
    HOST_CHECK(CallCount == 1);
    Show(&Broken, FALSE);
    HOST_CHECK_MSG(CallCount == 2 && IsCall(1, 'M', -1, -1), "the old shape stays when the new one has no image");

    Show(&Arrow, FALSE);
    HOST_CHECK(CallCount == 3);
    ColorFails = TRUE;
    Show(&Arrow, TRUE);
    ColorFails = FALSE;
    HOST_CHECK_MSG(CallCount == 4 && IsCall(3, 'M', -1, -1), "the old shape stays when the new one cannot be read");

    Show(&Arrow, FALSE);
    HOST_CHECK(CallCount == 4);
    Show(&Arrow, TRUE);
    HOST_CHECK(CallCount == 5);
    DriverResult = SPS_ERROR;
    Show(&Arrow, TRUE);
    HOST_CHECK_MSG(CallCount == 6 && IsCall(5, 'S', 10, 12) && !Session()->DeviceShape,
                   "a shape the driver failed is taken as shown");
    Move(11, 12, FALSE);
    HOST_CHECK_MSG(CallCount == 6, "a pointer the driver failed is moved");
    Reset();
}

ULONG NTAPI W32kGetMonitorDpiLocked(HMONITOR Monitor)
{
    HOST_CHECK(Monitor == NULL);
    return 96;
}

PVOID W32kCursorForDpi(PVOID Cursor, UINT Dpi)
{
    HOST_CHECK(Dpi == 96);
    return Cursor;
}

static VOID TestBootScreen(VOID)
{
    BootScreen = TRUE;
    Show(&Arrow, FALSE);
    Move(41, 32, FALSE);
    HOST_CHECK_MSG(CallCount == 0 && !Session()->DeviceShape, "the pointer is drawn over the boot screen");
    BootScreen = FALSE;
    Show(&Arrow, TRUE);
    HOST_CHECK_MSG(CallCount == 1 && IsCall(0, 'S', 41, 32), "the pointer does not come with the desktop");
    Position.x = 40;
    Position.y = 30;
    Reset();
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    Driver.Functions[INDEX_DrvSetPointerShape] = (PFN)DrvSetPointerShapeFake;
    Driver.Functions[INDEX_DrvMovePointer] = (PFN)DrvMovePointerFake;
    Pdev.Driver = &Driver;
    Pdev.Lock = (HSEMAPHORE)(ULONG_PTR)0x4020;
    Pdev.PrimarySurface = &Primary;
    Pdev.Palette = DEVICE_PALETTE;
    Pdev.Enabled = TRUE;
    Primary.Pdev = &Pdev;
    ColorOne.Palette = COLOR_PALETTE;
    HostSetInterruptTime(1000000);

    TestDriverDraws();
    TestEngineDraws();
    TestAnimation();
    TestComposed();
    TestModeChange();
    TestFailures();
    TestBootScreen();
    return HOST_CHECK_DONE();
}
