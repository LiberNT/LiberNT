/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window DCs: the DC cache, class and private DCs, clip regions and visible regions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/dce.c"
#include <hostrt.h>
#include "unscaled.h"
#include "session.h"
#include <stdlib.h>
#include <string.h>

VOID W32kSetDcFrameDpi(HDC Dc, ULONG Dpi)
{
    (VOID)Dc;
    HOST_CHECK(Dpi == 0);
}

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kDceSessionPart };

#define MAX_OBJECTS 64
#define MAX_WINDOWS 16

typedef struct _FAKE_DC
{
    W32K_DC Dc;
    BOOLEAN Live;
    BOOLEAN Current;
    BOOLEAN Enabled;
    ULONG Resets;
    W32K_RGN Vis;
    RECT Device;
} FAKE_DC, *PFAKE_DC;

typedef struct _FAKE_REGION
{
    W32K_REGION Region;
    BOOLEAN Live;
} FAKE_REGION, *PFAKE_REGION;

static PVOID Objects[MAX_OBJECTS];
static ULONG ObjectCount = 1;
static LONG LockDepth;
static BOOLEAN Exclusive;
static PW32K_WINDOW Windows[MAX_WINDOWS];
static ULONG WindowCount;
static ULONG LastError;

static W32K_DESKTOP DesktopObject;
static W32K_THREAD Thread1;
static int CurrentProcessObject, OtherProcessObject, EThread1, EThread2;
static W32K_THREAD Thread2;
static W32K_CLASS CacheClass, OwnClass, ClassDcClass, ParentDcClass;
static W32K_WINDOW DesktopWindow, Top1, ChildA, ChildB, ChildC, OwnWindow, ClassWindow1, ClassWindow2, OtherOwn;

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    LockDepth++;
    Exclusive = TRUE;
}
VOID NTAPI W32kEnterUserShared(VOID)
{
    LockDepth++;
    Exclusive = FALSE;
}
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0 && Exclusive; }
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
BOOLEAN W32kIsUpdateLocked(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread1; }
PW32K_PDEV W32kGetPrimaryPdev(VOID) { return NULL; }
PEPROCESS PsGetCurrentProcess(VOID) { return (PEPROCESS)&CurrentProcessObject; }
PEPROCESS PsGetThreadProcess(PETHREAD Thread)
{
    return Thread == (PETHREAD)&EThread1 ? (PEPROCESS)&CurrentProcessObject : (PEPROCESS)&OtherProcessObject;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    ULONG Index;

    for (Index = 0; Index < WindowCount; Index++)
        if (W32kWindowHandle(Windows[Index]) == Handle && !(Windows[Index]->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            return Windows[Index];
    return NULL;
}

VOID W32kGetScreenRect(PRECT Rect) { *Rect = (RECT){ 0, 0, 1000, 800 }; }

PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Desktop)
{
    return Desktop == &DesktopObject ? &DesktopWindow : NULL;
}

static PW32K_GDI_OBJECT Lookup(HANDLE Handle, ULONG Type)
{
    ULONG Index = W32K_GDI_HANDLE_INDEX(Handle);

    if (Handle == NULL || Index >= ObjectCount || W32K_GDI_HANDLE_TYPE(Handle) != Type || Objects[Index] == NULL)
        return NULL;
    return Objects[Index];
}

static BOOLEAN *LiveFlag(PW32K_GDI_OBJECT Object)
{
    if (W32K_GDI_HANDLE_TYPE(Object->Handle) == W32kGdiTypeDc)
        return &CONTAINING_RECORD(Object, FAKE_DC, Dc.Header)->Live;
    return &CONTAINING_RECORD(Object, FAKE_REGION, Region.Header)->Live;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    PW32K_GDI_OBJECT Object = Lookup(Handle, Type);

    if (Object == NULL || !*LiveFlag(Object))
        return NULL;
    Object->References++;
    return Object;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;

    HOST_CHECK_MSG(Header->References > 0, "object %p dereferenced below zero", Header->Handle);
    Header->References--;
    if (Header->References == 0)
        HOST_CHECK_MSG(!*LiveFlag(Header), "object %p freed while its handle is live", Header->Handle);
}

BOOLEAN NTAPI W32kDeleteGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    PW32K_GDI_OBJECT Object = Lookup(Handle, Type);

    if (Object == NULL || !*LiveFlag(Object))
        return FALSE;
    *LiveFlag(Object) = FALSE;
    W32kDereferenceGdiObject(Object);
    return TRUE;
}

PW32K_DC W32kReferenceDc(HDC Handle)
{
    return W32kReferenceGdiHandle(Handle, W32kGdiTypeDc);
}

static PFAKE_DC FakeDcOf(HDC Handle)
{
    PW32K_GDI_OBJECT Object = Lookup(Handle, W32kGdiTypeDc);

    return Object != NULL ? CONTAINING_RECORD(Object, FAKE_DC, Dc.Header) : NULL;
}

PW32K_DC W32kCreatePrimaryDc(W32K_DC_KIND Kind, BOOLEAN Public, HDC *Handle)
{
    PFAKE_DC Fake = calloc(1, sizeof(*Fake));
    ULONG Index = ObjectCount++;

    HOST_CHECK(Kind == W32kDcDisplay);
    HOST_CHECK_MSG(Public, "a cached window DC is created owned by a process");
    HOST_CHECK(Index < MAX_OBJECTS);
    Fake->Dc.Header.Handle = (HANDLE)W32K_MAKE_GDI_HANDLE(Index, W32kGdiTypeDc, 1);
    Fake->Dc.Header.References = 2;
    Fake->Live = TRUE;
    Fake->Enabled = TRUE;
    W32kRgnInitialize(&Fake->Vis);
    Objects[Index] = &Fake->Dc.Header;
    *Handle = (HDC)Fake->Dc.Header.Handle;
    return &Fake->Dc;
}

VOID W32kRedirectDc(PW32K_DC Dc, PW32K_SURFACE Surface, const W32K_RGN *Vis, const RECT *Device, POINT ScreenOffset)
{
    PFAKE_DC Fake = CONTAINING_RECORD(Dc, FAKE_DC, Dc);

    HOST_CHECK(Surface == NULL && ScreenOffset.x == 0 && ScreenOffset.y == 0);
    HOST_CHECK(Vis != NULL);
    HOST_CHECK(W32kRgnCopy(&Fake->Vis, Vis));
    Fake->Device = *Device;
}

BOOLEAN W32kHasLayer(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
PW32K_WINDOW W32kRedirectionHolder(PW32K_WINDOW Window) { (VOID)Window; return NULL; }
PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window) { (VOID)Window; return NULL; }
BOOLEAN W32kIsRedirectedTopLevel(PW32K_WINDOW TopLevel) { (VOID)TopLevel; return FALSE; }
PW32K_REDIRECTION W32kCreateOrGetRedirectionBitmap(PW32K_WINDOW TopLevel) { (VOID)TopLevel; return NULL; }
PW32K_SURFACE W32kRedirectionSurface(PW32K_REDIRECTION Redirection) { (VOID)Redirection; return NULL; }
BOOLEAN W32kIsDcRedirectedTo(PW32K_DC Dc, PW32K_SURFACE Surface) { (VOID)Dc; (VOID)Surface; return FALSE; }

BOOLEAN W32kSetDcOwner(PW32K_DC Dc, BOOLEAN Current)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    CONTAINING_RECORD(Dc, FAKE_DC, Dc)->Current = Current;
    return TRUE;
}

VOID W32kResetDc(PW32K_DC Dc)
{
    CONTAINING_RECORD(Dc, FAKE_DC, Dc)->Resets++;
}

VOID W32kEnableDc(PW32K_DC Dc, BOOLEAN Enable)
{
    CONTAINING_RECORD(Dc, FAKE_DC, Dc)->Enabled = Enable;
}

static HRGN MakeRegion(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    PFAKE_REGION Fake = calloc(1, sizeof(*Fake));
    ULONG Index = ObjectCount++;

    HOST_CHECK(Index < MAX_OBJECTS);
    Fake->Region.Header.Handle = (HANDLE)W32K_MAKE_GDI_HANDLE(Index, W32kGdiTypeRegion, 1);
    Fake->Region.Header.References = 1;
    Fake->Live = TRUE;
    W32kRgnInitialize(&Fake->Region.Rgn);
    W32kRgnSetRect(&Fake->Region.Rgn, Left, Top, Right, Bottom);
    Objects[Index] = &Fake->Region.Header;
    return (HRGN)Fake->Region.Header.Handle;
}

static BOOLEAN RegionLive(HRGN Handle)
{
    PW32K_GDI_OBJECT Object = Lookup(Handle, W32kGdiTypeRegion);

    return Object != NULL && *LiveFlag(Object);
}

static VOID SetRectFields(PRECT Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static VOID MakeWindow(PW32K_WINDOW Window, PW32K_WINDOW Parent, PW32K_CLASS Class, PW32K_THREAD Thread, ULONG Style,
                       LONG Left, LONG Top, LONG Right, LONG Bottom, LONG Inset)
{
    memset(Window, 0, sizeof(*Window));
    Window->Header.Handle = (HANDLE)(ULONG_PTR)(0x00020000 + (WindowCount + 1) * 2);
    Window->Parent = Parent;
    Window->Class = Class;
    Window->Thread = Thread;
    Window->Desktop = &DesktopObject;
    Window->Style = Style;
    InitializeListHead(&Window->Children);
    InitializeListHead(&Window->SiblingLink);
    SetRectFields(&Window->WindowRect, Left, Top, Right, Bottom);
    SetRectFields(&Window->ClientRect, Left + Inset, Top + Inset, Right - Inset, Bottom - Inset);
    if (Parent != NULL)
        InsertTailList(&Parent->Children, &Window->SiblingLink);
    Windows[WindowCount++] = Window;
}

static VOID Setup(VOID)
{
    Thread1.Thread = (PETHREAD)&EThread1;
    Thread1.Desktop = &DesktopObject;
    Thread2.Thread = (PETHREAD)&EThread2;
    Thread2.Desktop = &DesktopObject;
    OwnClass.Style = CS_OWNDC;
    ClassDcClass.Style = CS_CLASSDC;
    ParentDcClass.Style = CS_PARENTDC;

    MakeWindow(&DesktopWindow, NULL, &CacheClass, NULL, WS_VISIBLE | WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0,
               0, 1000, 800, 0);
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    MakeWindow(&Top1, &DesktopWindow, &CacheClass, &Thread1, WS_VISIBLE | WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
               100, 100, 500, 400, 10);
    MakeWindow(&ChildA, &Top1, &CacheClass, &Thread1, WS_VISIBLE | WS_CHILD | WS_CLIPSIBLINGS, 120, 140, 220, 240, 0);
    MakeWindow(&ChildB, &Top1, &CacheClass, &Thread1, WS_VISIBLE | WS_CHILD, 200, 200, 300, 300, 0);
    MakeWindow(&ChildC, &Top1, &ParentDcClass, &Thread1, WS_VISIBLE | WS_CHILD, 400, 300, 450, 350, 0);
    MakeWindow(&OwnWindow, &DesktopWindow, &OwnClass, &Thread1, WS_VISIBLE | WS_POPUP | WS_CLIPSIBLINGS, 600, 100,
               800, 300, 0);
    MakeWindow(&ClassWindow1, &DesktopWindow, &ClassDcClass, &Thread1, WS_VISIBLE | WS_POPUP | WS_CLIPSIBLINGS, 600,
               400, 700, 500, 0);
    MakeWindow(&ClassWindow2, &DesktopWindow, &ClassDcClass, &Thread1, WS_VISIBLE | WS_POPUP | WS_CLIPSIBLINGS, 800,
               400, 900, 500, 0);
    MakeWindow(&OtherOwn, &DesktopWindow, &OwnClass, &Thread2, WS_VISIBLE | WS_POPUP | WS_CLIPSIBLINGS, 0, 600, 100,
               700, 0);
    W32kEnterUserExclusive();
    W32kInitializeDces();
    HOST_CHECK(W32kCreateWindowDce(&Top1) && Top1.Dce == NULL);
    HOST_CHECK(W32kCreateWindowDce(&OwnWindow) && OwnWindow.Dce != NULL);
    HOST_CHECK(W32kCreateWindowDce(&ClassWindow1) && ClassWindow1.Dce != NULL);
    HOST_CHECK(W32kCreateWindowDce(&ClassWindow2) && ClassWindow2.Dce == NULL);
    HOST_CHECK(W32kCreateWindowDce(&OtherOwn) && OtherOwn.Dce != NULL);
    W32kLeaveUser();
}

static BOOLEAN VisContains(HDC Dc, LONG X, LONG Y)
{
    PFAKE_DC Fake = FakeDcOf(Dc);

    return Fake != NULL && W32kRgnPtIn(&Fake->Vis, X, Y);
}

static BOOLEAN VisInside(HDC Dc, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    const RECT *Box = &FakeDcOf(Dc)->Vis.Extents;

    return Box->left >= Left && Box->top >= Top && Box->right <= Right && Box->bottom <= Bottom;
}

static VOID TestCacheDc(VOID)
{
    HDC Dc, Dc2, Dc3;
    PFAKE_DC Fake;

    Dc = NtUserGetDC(W32kWindowHandle(&Top1));
    HOST_CHECK(Dc != NULL && LockDepth == 0);
    Fake = FakeDcOf(Dc);
    HOST_CHECK(Fake->Current && Fake->Enabled);
    HOST_CHECK(NtUserWindowFromDC(Dc) == W32kWindowHandle(&Top1));
    HOST_CHECK(NtUserReleaseDC(Dc));
    HOST_CHECK_MSG(NtUserWindowFromDC(Dc) == NULL, "a released cache DC still names its window");
    HOST_CHECK_MSG(Fake->Resets == 1, "a released cache DC keeps its attributes (%lu resets)", (unsigned long)Fake->Resets);
    HOST_CHECK_MSG(!Fake->Enabled, "a released cache DC is still enabled");
    HOST_CHECK_MSG(!Fake->Current, "a released cache DC stays owned by the process");
    HOST_CHECK_MSG(!NtUserReleaseDC(Dc), "a second ReleaseDC of a cache DC succeeds");
    HOST_CHECK_MSG(!NtUserReleaseDC(NULL), "ReleaseDC of a NULL DC succeeds");
    HOST_CHECK(LockDepth == 0);

    Dc = NtUserGetDCEx(W32kWindowHandle(&Top1), NULL, W32K_DCX_USESTYLE | DCX_NORESETATTRS);
    Dc2 = NtUserGetDCEx(W32kWindowHandle(&Top1), NULL, W32K_DCX_USESTYLE | DCX_NORESETATTRS);
    HOST_CHECK_MSG(Dc != NULL && Dc2 != NULL && Dc != Dc2, "two cache DCs in use share a handle");
    Fake = FakeDcOf(Dc);
    Fake->Resets = 0;
    HOST_CHECK(NtUserReleaseDC(Dc));
    HOST_CHECK_MSG(Fake->Resets == 0, "DCX_NORESETATTRS does not keep the attributes");
    HOST_CHECK_MSG(NtUserReleaseDC(Dc2), "the second cache DC is not released");

    Dc3 = NtUserGetDC(NULL);
    HOST_CHECK(Dc3 != NULL);
    HOST_CHECK(NtUserWindowFromDC(Dc3) == W32kWindowHandle(&DesktopWindow));
    HOST_CHECK_MSG(VisContains(Dc3, 150, 150) && VisContains(Dc3, 999, 799) && !VisContains(Dc3, 1000, 800),
                   "the screen DC does not cover the desktop");
    HOST_CHECK(FakeDcOf(Dc3)->Device.left == 0 && FakeDcOf(Dc3)->Device.right == 1000);
    HOST_CHECK(NtUserReleaseDC(Dc3));
    HOST_CHECK(NtUserGetDCEx((HWND)(ULONG_PTR)0x7777, NULL, 0) == NULL && LastError == ERROR_INVALID_WINDOW_HANDLE);
}

/* With a monitor left of the main one the screen DC still counts from the main one, whose surface it draws on */
static VOID TestScreenDcOnTwoMonitors(VOID)
{
    const RECT Saved = DesktopWindow.WindowRect;
    HDC Dc;

    DesktopWindow.WindowRect.left = DesktopWindow.ClientRect.left = -500;
    Dc = NtUserGetDC(NULL);
    HOST_CHECK(Dc != NULL);
    HOST_CHECK_MSG(FakeDcOf(Dc)->Device.left == 0 && FakeDcOf(Dc)->Device.right == 1000, "the screen DC starts at %ld",
                   (long)FakeDcOf(Dc)->Device.left);
    HOST_CHECK_MSG(VisContains(Dc, 0, 750) && !VisContains(Dc, -1, 750), "the screen DC leaves the surface of the screen");
    HOST_CHECK(NtUserReleaseDC(Dc));
    DesktopWindow.WindowRect = DesktopWindow.ClientRect = Saved;
}

static VOID TestOwnAndClassDc(VOID)
{
    HDC Dc, Again, Window, Other;
    PFAKE_DC Fake;

    Dc = NtUserGetDC(W32kWindowHandle(&OwnWindow));
    Again = NtUserGetDC(W32kWindowHandle(&OwnWindow));
    HOST_CHECK_MSG(Dc != NULL && Dc == Again, "a CS_OWNDC window does not keep its DC");
    Fake = FakeDcOf(Dc);
    HOST_CHECK(NtUserReleaseDC(Dc));
    HOST_CHECK_MSG(NtUserReleaseDC(Dc), "a second ReleaseDC of a private DC fails");
    HOST_CHECK(NtUserWindowFromDC(Dc) == W32kWindowHandle(&OwnWindow));
    HOST_CHECK_MSG(Fake->Resets == 0 && Fake->Enabled && Fake->Current, "a private DC is reset or disabled");
    Window = NtUserGetWindowDC(W32kWindowHandle(&OwnWindow));
    HOST_CHECK_MSG(Window != NULL && Window != Dc, "GetWindowDC of a CS_OWNDC window returns its private DC");
    HOST_CHECK(NtUserReleaseDC(Window));

    Other = NtUserGetDC(W32kWindowHandle(&OtherOwn));
    HOST_CHECK_MSG(Other != NULL && Other != OtherOwn.Dce->Handle, "a process gets the private DC of another one");
    HOST_CHECK(NtUserReleaseDC(Other));

    Dc = NtUserGetDC(W32kWindowHandle(&ClassWindow1));
    Again = NtUserGetDC(W32kWindowHandle(&ClassWindow2));
    HOST_CHECK_MSG(Dc != NULL && Dc == Again, "two windows of a CS_CLASSDC class get different DCs");
    HOST_CHECK(NtUserWindowFromDC(Dc) == W32kWindowHandle(&ClassWindow2));
    HOST_CHECK(NtUserReleaseDC(Dc));
    HOST_CHECK(NtUserReleaseDC(Dc));
    HOST_CHECK(NtUserWindowFromDC(Dc) == W32kWindowHandle(&ClassWindow2));
    HOST_CHECK(FakeDcOf(Dc)->Device.left == 800);
}

static VOID TestClipRegions(VOID)
{
    HRGN Region, Region2, Region3;
    HDC Dc;

    Region = MakeRegion(330, 120, 340, 130);
    Dc = NtUserGetDCEx(W32kWindowHandle(&Top1), Region, DCX_INTERSECTRGN | W32K_DCX_USESTYLE);
    HOST_CHECK(VisInside(Dc, 330, 120, 340, 130) && VisContains(Dc, 335, 125));
    HOST_CHECK(RegionLive(Region));
    NtUserReleaseDC(Dc);
    HOST_CHECK_MSG(!RegionLive(Region), "a cache DC keeps its clip region after ReleaseDC");

    Region = MakeRegion(610, 110, 620, 120);
    Dc = NtUserGetDCEx(W32kWindowHandle(&OwnWindow), Region, DCX_INTERSECTRGN | W32K_DCX_USESTYLE);
    HOST_CHECK(VisInside(Dc, 610, 110, 620, 120));
    NtUserReleaseDC(Dc);
    HOST_CHECK_MSG(RegionLive(Region), "ReleaseDC deletes the clip region of a private DC");
    HOST_CHECK(VisInside(Dc, 610, 110, 620, 120));
    HOST_CHECK(NtUserGetDCEx(W32kWindowHandle(&OwnWindow), NULL, W32K_DCX_USESTYLE) == Dc);
    HOST_CHECK_MSG(VisInside(Dc, 610, 110, 620, 120), "GetDCEx without a region drops the clip region of a private DC");
    Region2 = MakeRegion(620, 120, 630, 130);
    NtUserGetDCEx(W32kWindowHandle(&OwnWindow), Region2, DCX_INTERSECTRGN | W32K_DCX_USESTYLE);
    HOST_CHECK_MSG(!RegionLive(Region), "a replaced clip region is not deleted");
    HOST_CHECK(RegionLive(Region2) && VisInside(Dc, 620, 120, 630, 130));
    NtUserGetDCEx(W32kWindowHandle(&OwnWindow), NULL, DCX_EXCLUDERGN | W32K_DCX_USESTYLE);
    HOST_CHECK(!RegionLive(Region2));
    HOST_CHECK_MSG(!VisInside(Dc, 620, 120, 630, 130) && VisContains(Dc, 700, 200), "DCX_EXCLUDERGN with no region clips");

    Region3 = MakeRegion(620, 420, 630, 430);
    Dc = NtUserGetDCEx(W32kWindowHandle(&ClassWindow1), Region3, DCX_INTERSECTRGN | W32K_DCX_USESTYLE);
    HOST_CHECK(VisInside(Dc, 620, 420, 630, 430));
    HOST_CHECK(NtUserGetDCEx(W32kWindowHandle(&ClassWindow2), NULL, W32K_DCX_USESTYLE) == Dc);
    HOST_CHECK_MSG(RegionLive(Region3), "moving a class DC to another window deletes the region");
    HOST_CHECK_MSG(VisContains(Dc, 850, 450), "a class DC keeps the clip region of its previous window");
}

static VOID TestVisibleRegions(VOID)
{
    HDC Dc, Window, Sibling, Parent, ParentClip;
    PFAKE_DC Fake;

    Dc = NtUserGetDC(W32kWindowHandle(&Top1));
    Fake = FakeDcOf(Dc);
    HOST_CHECK(Fake->Device.left == 110 && Fake->Device.top == 110 && Fake->Device.right == 490);
    HOST_CHECK(VisContains(Dc, 115, 115) && !VisContains(Dc, 105, 105));
    HOST_CHECK_MSG(!VisContains(Dc, 150, 150) && !VisContains(Dc, 250, 250), "WS_CLIPCHILDREN does not clip the children");
    Window = NtUserGetWindowDC(W32kWindowHandle(&Top1));
    HOST_CHECK(VisContains(Window, 105, 105) && VisContains(Window, 150, 150));
    HOST_CHECK(FakeDcOf(Window)->Device.left == 100);

    Sibling = NtUserGetDC(W32kWindowHandle(&ChildB));
    HOST_CHECK_MSG(VisContains(Sibling, 210, 210) && VisContains(Sibling, 250, 250), "a child without WS_CLIPSIBLINGS is clipped");
    NtUserReleaseDC(Sibling);
    LastError = 0;
    HOST_CHECK_MSG(NtUserGetDCEx(W32kWindowHandle(&ChildB), NULL, DCX_CLIPSIBLINGS) == NULL &&
                   LastError == ERROR_INVALID_PARAMETER, "GetDCEx makes up the DC of a window that has none");
    Sibling = NtUserGetDCEx(W32kWindowHandle(&ChildB), NULL, DCX_CACHE | DCX_CLIPSIBLINGS);
    HOST_CHECK_MSG(!VisContains(Sibling, 210, 210) && VisContains(Sibling, 250, 250), "DCX_CLIPSIBLINGS keeps the sibling above");
    NtUserReleaseDC(Sibling);
    Sibling = NtUserGetDC(W32kWindowHandle(&ChildA));
    HOST_CHECK_MSG(VisContains(Sibling, 210, 210), "a sibling below clips the window above");
    NtUserReleaseDC(Sibling);

    ParentClip = NtUserGetDC(W32kWindowHandle(&ChildC));
    HOST_CHECK(FakeDcOf(ParentClip)->Device.left == 400);
    HOST_CHECK_MSG(VisContains(ParentClip, 115, 115) && VisContains(ParentClip, 250, 250),
                   "a CS_PARENTDC window does not get its parent's client area");
    Parent = NtUserGetDC(W32kWindowHandle(&Top1));
    HOST_CHECK(memcmp(&FakeDcOf(ParentClip)->Vis.Extents, &FakeDcOf(Parent)->Vis.Extents, sizeof(RECT)) == 0);
    NtUserReleaseDC(Parent);
    NtUserReleaseDC(ParentClip);

    Top1.Style &= ~WS_VISIBLE;
    W32kEnterUserExclusive();
    W32kInvalidateDces();
    W32kLeaveUser();
    HOST_CHECK_MSG(W32kRgnComplexity(&Fake->Vis) == NULLREGION, "a DC in use keeps its region when its window is hidden");
    HOST_CHECK(W32kRgnComplexity(&FakeDcOf(Window)->Vis) == NULLREGION);
    Top1.Style |= WS_VISIBLE;
    W32kEnterUserExclusive();
    W32kInvalidateDces();
    W32kLeaveUser();
    HOST_CHECK(VisContains(Dc, 115, 115));
    NtUserReleaseDC(Dc);
    NtUserReleaseDC(Window);
}

static BOOLEAN ParentDraws(ULONG ExStyle, ULONG Flags, BOOLEAN *Sibling)
{
    BOOLEAN Result;
    HDC Dc;

    ChildA.ExStyle = ExStyle;
    ChildA.Flags = Flags;
    W32kEnterUserExclusive();
    W32kInvalidateDces();
    W32kLeaveUser();
    Dc = NtUserGetDC(W32kWindowHandle(&Top1));
    Result = VisContains(Dc, 150, 150);
    NtUserReleaseDC(Dc);
    Dc = NtUserGetDCEx(W32kWindowHandle(&ChildB), NULL, DCX_CACHE | DCX_CLIPSIBLINGS);
    *Sibling = VisContains(Dc, 210, 210);
    NtUserReleaseDC(Dc);
    return Result;
}

static VOID TestLayeredChildClip(VOID)
{
    const ULONG Layered = WS_EX_LAYERED, Bare = WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP;
    ULONG ExStyle = ChildA.ExStyle, Flags = ChildA.Flags;
    BOOLEAN Sibling;
    HDC Dc;

    HOST_CHECK(!ParentDraws(0, 0, &Sibling) && !Sibling);
    HOST_CHECK(!ParentDraws(WS_EX_NOREDIRECTIONBITMAP, 0, &Sibling) && !Sibling);
    HOST_CHECK(ParentDraws(WS_EX_TRANSPARENT, 0, &Sibling) && Sibling);
    HOST_CHECK_MSG(ParentDraws(Layered, 0, &Sibling) && Sibling, "a layered child without a picture hides what is beneath");
    HOST_CHECK_MSG(ParentDraws(Bare, 0, &Sibling) && Sibling, "a layered child without a bitmap hides what is beneath");
    HOST_CHECK_MSG(ParentDraws(Bare, W32K_WINDOW_LAYERED_INFO, &Sibling) && Sibling,
                   "the attributes of a layered child without a bitmap hide what is beneath");
    Dc = NtUserGetDC(W32kWindowHandle(&ChildA));
    HOST_CHECK_MSG(!VisContains(Dc, 150, 150), "a layered child without a bitmap draws into its parent");
    NtUserReleaseDC(Dc);
    HOST_CHECK(!ParentDraws(ExStyle, Flags, &Sibling) && !Sibling);
}

static VOID TestDeleteAndTeardown(VOID)
{
    HDC Cache, Own, Class, Plain, Held;
    PFAKE_DC Fake;
    HRGN Region;

    Cache = NtUserGetDC(W32kWindowHandle(&Top1));
    HOST_CHECK_MSG(W32kDeleteDce(Cache), "DeleteDC of a cache DC fails");
    HOST_CHECK_MSG(FakeDcOf(Cache)->Live && !FakeDcOf(Cache)->Enabled && NtUserWindowFromDC(Cache) == NULL,
                   "DeleteDC does not give a cache DC back");
    HOST_CHECK(LockDepth == 0);

    Own = NtUserGetDC(W32kWindowHandle(&OwnWindow));
    HOST_CHECK_MSG(W32kDeleteDce(Own), "DeleteDC of a private DC fails");
    HOST_CHECK_MSG(FakeDcOf(Own)->Live, "DeleteDC deletes a private DC");
    Class = NtUserGetDC(W32kWindowHandle(&ClassWindow1));
    HOST_CHECK(W32kDeleteDce(Class) && FakeDcOf(Class)->Live);

    W32kCreatePrimaryDc(W32kDcDisplay, TRUE, &Plain);
    W32kDereferenceGdiObject(&FakeDcOf(Plain)->Dc);
    HOST_CHECK(W32kDeleteDce(Plain) && !FakeDcOf(Plain)->Live);

    Held = NtUserGetDC(W32kWindowHandle(&ChildB));
    Fake = FakeDcOf(Held);
    Region = MakeRegion(0, 0, 1, 1);
    NtUserGetDCEx(W32kWindowHandle(&OwnWindow), Region, DCX_INTERSECTRGN);
    W32kEnterUserExclusive();
    ChildB.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    RemoveEntryList(&ChildB.SiblingLink);
    W32kFreeWindowDces(&ChildB);
    OwnWindow.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    RemoveEntryList(&OwnWindow.SiblingLink);
    W32kFreeWindowDces(&OwnWindow);
    ClassWindow1.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    W32kFreeWindowDces(&ClassWindow1);
    ClassWindow2.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    W32kFreeWindowDces(&ClassWindow2);
    W32kLeaveUser();
    HOST_CHECK_MSG(!Fake->Enabled && NtUserWindowFromDC(Held) == NULL, "a destroyed window keeps its cache DC");
    HOST_CHECK_MSG(!FakeDcOf(Own)->Live && OwnWindow.Dce == NULL, "a destroyed CS_OWNDC window keeps its DC");
    HOST_CHECK_MSG(!RegionLive(Region), "a destroyed private DC keeps its clip region");
    HOST_CHECK_MSG(FakeDcOf(Class)->Live && NtUserWindowFromDC(Class) == NULL, "a class DC follows a destroyed window");
    HOST_CHECK(!NtUserReleaseDC(Class));
    W32kEnterUserExclusive();
    W32kFreeClassDce(&ClassDcClass);
    W32kLeaveUser();
    HOST_CHECK_MSG(!FakeDcOf(Class)->Live && ClassDcClass.Dce == NULL, "a freed class keeps its DC");

    Held = NtUserGetDC(W32kWindowHandle(&Top1));
    W32kEnterUserExclusive();
    W32kReleaseThreadDces(&Thread2);
    HOST_CHECK(FakeDcOf(Held)->Enabled);
    W32kReleaseThreadDces(&Thread1);
    W32kLeaveUser();
    HOST_CHECK_MSG(!FakeDcOf(Held)->Enabled && NtUserWindowFromDC(Held) == NULL, "thread exit keeps its cache DCs");
    HOST_CHECK(LockDepth == 0);
}

VOID W32kSetDcLayout(PW32K_DC Dc, DWORD Layout)
{
    UNREFERENCED_PARAMETER(Dc);
    HOST_CHECK(Layout == 0);
}

PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return NULL; }

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    Setup();
    TestCacheDc();
    TestScreenDcOnTwoMonitors();
    TestOwnAndClassDc();
    TestClipRegions();
    TestVisibleRegions();
    TestLayeredChildClip();
    TestDeleteAndTeardown();
    return HOST_CHECK_DONE();
}
