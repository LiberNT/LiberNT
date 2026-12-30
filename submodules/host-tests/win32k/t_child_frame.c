/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The frames of child windows: their order, how many a window can have, and the part the windows above leave visible
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/childframe.c"
#include <hostrt.h>

enum { Desktop, Top, Low, LowInner, High, HighInner, Plain, Other, OtherChild, WindowCount };

static W32K_WINDOW Windows[WindowCount];
static W32K_REDIRECTION Entries[WindowCount];
static W32K_REDIRECTION Fillers[W32K_MAX_CHILD_FRAMES];
static W32K_COMPOSE_SESSION State;
static RECTL Shapes[DWM_MAX_SHAPE_RECTS];
static ULONG TargetWindows[4];
static ULONG TargetCount;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window)
{
    while (Window->Parent != NULL && Window->Parent != &Windows[Desktop])
        Window = Window->Parent;
    return Window->Parent != NULL ? Window : NULL;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    ULONG Index;

    for (Index = 0; Index < WindowCount; Index++)
        if (W32kWindowHandle(&Windows[Index]) == Handle)
            return &Windows[Index];
    return NULL;
}

BOOLEAN W32kHasDxContent(PW32K_REDIRECTION Redirection)
{
    return Redirection->Dx.GlobalShare != 0 && Redirection->Dx.PublishedUpdateId != 0;
}

VOID W32kFillFrameDx(PW32K_COMPOSE_SESSION Session, PW32K_REDIRECTION Redirection, PDWM_WIN Out)
{
    HOST_CHECK(Session == &State);
    Out->DxGlobalShare = Redirection->Dx.GlobalShare;
    Out->LayerFlags |= DWM_WINDOW_DX_RETAINED;
}

HWND NTAPI W32kDCompositionNextTargetWindow(HWND TopLevel, PULONG BindingId)
{
    HOST_CHECK(TopLevel == W32kWindowHandle(&Windows[Top]));
    return *BindingId < TargetCount ? W32kWindowHandle(&Windows[TargetWindows[(*BindingId)++]]) : NULL;
}

BOOLEAN W32kGetWindowFrameRegion(PW32K_WINDOW Window, PW32K_RGN Region)
{
    PW32K_WINDOW Above;
    PLIST_ENTRY Entry;

    W32kRgnInitialize(Region);
    W32kRgnSetRect(Region, Window->ClientRect.left, Window->ClientRect.top, Window->ClientRect.right,
                   Window->ClientRect.bottom);
    if (Window->Style & WS_CLIPSIBLINGS)
    {
        for (Entry = Window->Parent->Children.Flink; Entry != &Window->SiblingLink; Entry = Entry->Flink)
        {
            Above = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
            HOST_CHECK(W32kRgnCombineRect(Region, Region, &Above->WindowRect, RGN_DIFF));
        }
    }
    return TRUE;
}

static VOID Place(ULONG Index, ULONG Parent, ULONG Style, LONG Left, LONG TopEdge, LONG Right, LONG Bottom)
{
    PW32K_WINDOW Window = &Windows[Index];

    Window->Header.Handle = (HANDLE)(ULONG_PTR)(0x1000 + 2 * Index);
    Window->Style = Style | WS_VISIBLE;
    Window->WindowRect.left = Left;
    Window->WindowRect.top = TopEdge;
    Window->WindowRect.right = Right;
    Window->WindowRect.bottom = Bottom;
    Window->ClientRect = Window->WindowRect;
    InitializeListHead(&Window->Children);
    if (Index != Desktop)
    {
        Window->Parent = &Windows[Parent];
        InsertHeadList(&Windows[Parent].Children, &Window->SiblingLink);
    }
}

static VOID Publish(ULONG Index)
{
    PW32K_REDIRECTION Entry = &Entries[Index];

    Entry->Window = &Windows[Index];
    Entry->SurfaceId = Index;
    Entry->Child = Windows[Index].Parent != &Windows[Desktop];
    Entry->Dx.GlobalShare = 0x40 + Index;
    Entry->Dx.PublishedUpdateId = 1;
    InsertTailList(&State.Redirections, &Entry->Link);
    Windows[Index].Redirection = Entry;
}

static VOID TestOrder(VOID)
{
    static const ULONG Expected[] = { Low, LowInner, High, HighInner };
    PW32K_REDIRECTION Child = NULL;
    ULONG Index;

    HOST_CHECK(W32kNextChildFrame(&Windows[Top], NULL) == NULL);
    Publish(Top);
    HOST_CHECK_MSG(W32kNextChildFrame(&Windows[Top], NULL) == NULL, "the frame of the window itself is listed as a child's");
    Publish(HighInner);
    Publish(High);
    Publish(LowInner);
    Publish(Low);
    Publish(OtherChild);
    for (Index = 0; Index < ARRAYSIZE(Expected); Index++)
    {
        Child = W32kNextChildFrame(&Windows[Top], Child);
        HOST_CHECK_MSG(Child == &Entries[Expected[Index]], "child frame %lu is window %ld instead of %lu", (unsigned long)Index,
                       Child != NULL ? (long)(Child - Entries) : -1L, (unsigned long)Expected[Index]);
        if (Child == NULL)
            return;
    }
    HOST_CHECK_MSG(W32kNextChildFrame(&Windows[Top], Child) == NULL, "a child of another window is listed");
    Entries[Low].Dx.PublishedUpdateId = 0;
    HOST_CHECK_MSG(W32kNextChildFrame(&Windows[Top], NULL) == &Entries[LowInner], "a child without a published frame is listed");
    Entries[Low].Dx.PublishedUpdateId = 1;
    Entries[Low].Child = FALSE;
    HOST_CHECK_MSG(W32kNextChildFrame(&Windows[Top], NULL) == &Entries[LowInner],
                   "a window that was a top-level window until now is listed before its entry changed its kind");
    Entries[Low].Child = TRUE;
}

static VOID TestLimit(VOID)
{
    ULONG Used = 5;
    ULONG Added = 0;

    while (Used + Added < W32K_MAX_CHILD_FRAMES && W32kMayAddChildFrame(&State, &Windows[Top]))
    {
        Fillers[Added].Window = &Windows[Plain];
        Fillers[Added].Child = TRUE;
        InsertTailList(&State.Redirections, &Fillers[Added].Link);
        Added++;
    }
    HOST_CHECK_MSG(Used + Added < W32K_MAX_CHILD_FRAMES, "one window takes every surface");
    HOST_CHECK_MSG(W32kMayAddChildFrame(&State, &Windows[Other]), "the children of another window get no surface");
    while (Added != 0)
        RemoveEntryList(&Fillers[--Added].Link);
}

static BOOLEAN ShapeIs(ULONG Index, LONG Left, LONG TopEdge, LONG Right, LONG Bottom)
{
    return Shapes[Index].left == Left && Shapes[Index].top == TopEdge && Shapes[Index].right == Right &&
           Shapes[Index].bottom == Bottom;
}

static VOID TestShown(VOID)
{
    ULONG Count = 2;
    DWM_WIN TopOut, Out;

    RtlZeroMemory(&TopOut, sizeof(TopOut));
    TopOut.x = 100;
    TopOut.y = 100;
    TopOut.cx = 400;
    TopOut.cy = 300;
    TopOut.Alpha = 90;
    TopOut.WindowHandle = 0x1002;
    TopOut.LayerFlags = DWM_LWA_ALPHA | DWM_WINDOW_ACTIVE | DWM_WINDOW_DX_FLIP;
    TopOut.CornerRadius = 8;
    TopOut.ChromeFlags = DWM_CHROME_KEEP_RESIZE_BORDERS | 1;

    W32kFillChildFrame(&State, &Entries[Low], &TopOut, &Out);
    HOST_CHECK(Out.x == 100 && Out.cy == 300 && Out.Alpha == 90 && Out.CornerRadius == 8 && Out.SurfaceId == Low);
    HOST_CHECK_MSG(Out.LayerFlags == (DWM_LWA_ALPHA | DWM_WINDOW_DX_RETAINED), "a child frame has layer flags %08lx",
                   (unsigned long)Out.LayerFlags);
    HOST_CHECK(Out.Generation == 0 && Out.WindowHandle == 0 && Out.CaptionColor == DWM_COLOR_NONE);
    HOST_CHECK(Out.ChromeFlags == (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_KEEP_RESIZE_BORDERS));

    HOST_CHECK_MSG(!W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count), "a frame nothing covers is reported as changed");
    HOST_CHECK(!(Out.LayerFlags & DWM_WINDOW_DX_CLIPPED) && Count == 2 && Out.DxShownBase == 2);

    Windows[Low].Style |= WS_CLIPSIBLINGS;
    HOST_CHECK(W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count));
    HOST_CHECK_MSG((Out.LayerFlags & DWM_WINDOW_DX_CLIPPED) && Out.DxShownBase == 2 && Out.DxShownCount == 2 && Count == 4,
                   "a half covered frame has %lu visible parts", (unsigned long)Out.DxShownCount);
    HOST_CHECK(ShapeIs(2, 10, 10, 110, 60) && ShapeIs(3, 10, 60, 60, 110));
    HOST_CHECK_MSG(!W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count), "an unchanged visible part is reported as changed");

    Count = DWM_MAX_SHAPE_RECTS - 1;
    HOST_CHECK(W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count));
    HOST_CHECK_MSG(!(Out.LayerFlags & DWM_WINDOW_DX_CLIPPED) && Count == DWM_MAX_SHAPE_RECTS - 1,
                   "parts that do not fit are written");
    Count = 0;
    Windows[High].WindowRect.left += 1000;
    Windows[High].WindowRect.right += 1000;
    HOST_CHECK(!W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count));
    HOST_CHECK_MSG(!(Out.LayerFlags & DWM_WINDOW_DX_CLIPPED) && Count == 0, "a frame visible as a whole is clipped");
    Windows[High].WindowRect = Windows[Low].WindowRect;
    HOST_CHECK(W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count));
    HOST_CHECK_MSG((Out.LayerFlags & DWM_WINDOW_DX_CLIPPED) && Out.DxShownCount == 0, "a covered frame is shown");

    Entries[Low].Dx.Flags = DWM_DX_PUBLISH_LAYER;
    HOST_CHECK(W32kFillFrameShown(&Entries[Low], &Out, Shapes, &Count));
    HOST_CHECK(!(Out.LayerFlags & DWM_WINDOW_DX_CLIPPED));
    Entries[Low].Dx.Flags = 0;

    TargetWindows[0] = Low;
    TargetWindows[1] = Plain;
    TargetCount = 2;
    RtlZeroMemory(&Out, sizeof(Out));
    Out.DCompTargetFlags = DWM_DCOMP_TARGET_NORMAL;
    HOST_CHECK(W32kFillFrameShown(&Entries[Top], &Out, Shapes, &Count));
    HOST_CHECK_MSG(Out.DxShownCount == 1 && ShapeIs(0, 300, 200, 350, 250), "the targets of children show %lu parts",
                   (unsigned long)Out.DxShownCount);
    TargetWindows[0] = Plain;
    TargetCount = 1;
    HOST_CHECK(W32kFillFrameShown(&Entries[Top], &Out, Shapes, &Count));
    HOST_CHECK_MSG(!(Out.LayerFlags & DWM_WINDOW_DX_CLIPPED), "targets nothing covers are clipped");
}

int main(void)
{
    InitializeListHead(&State.Redirections);
    Place(Desktop, Desktop, 0, 0, 0, 1000, 800);
    Place(Other, Desktop, 0, 0, 0, 90, 90);
    Place(OtherChild, Other, WS_CHILD, 0, 0, 50, 50);
    Place(Top, Desktop, 0, 100, 100, 500, 400);
    Place(Plain, Top, WS_CHILD, 400, 300, 450, 350);
    Place(Low, Top, WS_CHILD, 110, 110, 210, 210);
    Place(LowInner, Low, WS_CHILD, 120, 120, 130, 130);
    Place(High, Top, WS_CHILD, 160, 160, 260, 260);
    Place(HighInner, High, WS_CHILD, 170, 170, 180, 180);

    TestOrder();
    TestLimit();
    TestShown();
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
