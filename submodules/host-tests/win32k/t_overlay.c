/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Layered child windows: which get a bitmap, who repaints, their opacity, place and visible part in a frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/overlay.c"
#include <hostrt.h>
#include <string.h>

static W32K_COMPOSE_SESSION State;
static W32K_WINDOW Desktop, Top, Layer, Inner, Plain;
static W32K_REDIRECTION Entries[2], TopEntry;
static W32K_THREAD Thread;
static BOOLEAN Attached = TRUE, EntryFails, BitmapFails, Composed = TRUE, DxContent;
static ULONG VirtualDpi, Invalidations, Repaints, LayerRepaints, ParentUpdates, Deletes;
static RECT ParentRepaint, PlainRepaint;
static int SurfaceObject;
static RECT LayerRects[DWM_MAX_SHAPE_RECTS];
static ULONG LayerRectCount;
static RECTL ShapeRects[DWM_MAX_SHAPE_RECTS + 1];

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }
BOOLEAN W32kIsCompositorAttached(VOID) { return Attached; }
BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW Window) { HOST_CHECK(Window == &Top); return Composed; }
ULONG W32kWindowVirtualDpi(PW32K_WINDOW Window) { HOST_CHECK(Window == &Top); return VirtualDpi; }
BOOLEAN W32kSurfaceHoldsSize(LONG Width, LONG Height) { return Width > 0 && Height > 0 && Width <= 16384 && Height <= 16384; }
BOOLEAN W32kIsWindowShown(PW32K_WINDOW Window) { return (Window->Style & WS_VISIBLE) != 0; }
BOOLEAN W32kHasDxContent(PW32K_REDIRECTION Redirection) { (VOID)Redirection; return DxContent; }
VOID W32kInvalidateDces(VOID) { Invalidations++; }
VOID W32kUpdateRedirectionParent(PW32K_COMPOSE_SESSION Session, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(Session == &State && Redirection->Surface != NULL);
    ParentUpdates++;
}

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window)
{
    while (Window->Parent != NULL && Window->Parent != &Desktop)
        Window = Window->Parent;
    return Window->Parent != NULL ? Window : NULL;
}

PW32K_REDIRECTION W32kGetChildFrameEntry(PW32K_WINDOW Window, PW32K_WINDOW TopLevel)
{
    PW32K_REDIRECTION Entry = &Entries[Window == &Layer ? 0 : 1];

    HOST_CHECK(Window != TopLevel && TopLevel == &Top);
    if (Window->Redirection != NULL)
        return Window->Redirection;
    if (EntryFails)
        return NULL;
    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->Window = Window;
    Entry->Child = TRUE;
    Window->Redirection = Entry;
    return Entry;
}

VOID W32kDeleteRedirection(PW32K_COMPOSE_SESSION Session, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(Session == &State && Redirection->Surface == NULL);
    Redirection->Window->Redirection = NULL;
    Deletes++;
}

VOID W32kFitLayerBitmap(PW32K_COMPOSE_SESSION Session, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(Session == &State);
    if (BitmapFails)
        return;
    Redirection->Surface = (PVOID)&SurfaceObject;
    Redirection->Width = Redirection->Window->WindowRect.right - Redirection->Window->WindowRect.left;
    Redirection->Height = Redirection->Window->WindowRect.bottom - Redirection->Window->WindowRect.top;
}

VOID W32kDropLayerBitmap(PW32K_COMPOSE_SESSION Session, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(Redirection->Surface != NULL);
    Redirection->Surface = NULL;
    if (!DxContent)
        W32kDeleteRedirection(Session, Redirection);
}

VOID W32kRedrawWindow(PW32K_WINDOW Window, const W32K_RGN *Region, ULONG Flags)
{
    HOST_CHECK(Flags & RDW_INVALIDATE);
    Repaints++;
    if (Window == &Top)
    {
        HOST_CHECK_MSG(Flags & RDW_NOCHILDREN, "the layered child itself is painted again with its parent");
        ParentRepaint = Region->Extents;
    }
    else if (Window == &Plain)
    {
        PlainRepaint = Region->Extents;
    }
    else
    {
        HOST_CHECK(Window == &Layer);
        HOST_CHECK(Region == NULL || ((Flags & RDW_NOCHILDREN) && W32kHasLayer(&Inner)));
        if (Region == NULL)
            LayerRepaints++;
    }
}

BOOLEAN W32kGetLayerRegion(PW32K_WINDOW Window, PW32K_RGN Region)
{
    W32K_RGN Part;
    ULONG Index;

    HOST_CHECK(Window == &Layer || Window == &Inner);
    W32kRgnInitialize(Region);
    for (Index = 0; Index < LayerRectCount; Index++)
    {
        W32kRgnInitialize(&Part);
        W32kRgnSetRect(&Part, LayerRects[Index].left, LayerRects[Index].top, LayerRects[Index].right, LayerRects[Index].bottom);
        HOST_CHECK(W32kRgnCombine(Region, Region, &Part, RGN_OR));
        W32kRgnFree(&Part);
    }
    return TRUE;
}

static VOID AddWindow(PW32K_WINDOW Window, PW32K_WINDOW Parent, LONG Left, LONG Upper, LONG Right, LONG Lower)
{
    Window->Parent = Parent;
    Window->Thread = &Thread;
    Window->Style = WS_VISIBLE | (Parent == &Desktop ? WS_POPUP : WS_CHILD);
    Window->WindowRect.left = Left;
    Window->WindowRect.top = Upper;
    Window->WindowRect.right = Right;
    Window->WindowRect.bottom = Lower;
    Window->ClientRect = Window->WindowRect;
    InitializeListHead(&Window->Children);
    InsertTailList(&Parent->Children, &Window->SiblingLink);
}

static BOOLEAN RectIs(const RECT *Rect, LONG Left, LONG Upper, LONG Right, LONG Lower)
{
    return Rect->left == Left && Rect->top == Upper && Rect->right == Right && Rect->bottom == Lower;
}

static VOID TestBitmap(VOID)
{
    HOST_CHECK_MSG(!W32kUpdateLayer(&Layer) && Layer.Redirection == NULL, "a plain child gets a bitmap");
    Layer.ExStyle = WS_EX_LAYERED;
    HOST_CHECK_MSG(!W32kUpdateLayer(&Layer) && Layer.Redirection == NULL, "a layered child without attributes gets a bitmap");
    HOST_CHECK(Repaints == 0 && Invalidations == 0);
    Layer.Flags |= W32K_WINDOW_LAYERED_INFO;
    Layer.ExStyle |= WS_EX_NOREDIRECTIONBITMAP;
    HOST_CHECK_MSG(!W32kUpdateLayer(&Layer), "WS_EX_NOREDIRECTIONBITMAP gets a bitmap");
    Layer.ExStyle = WS_EX_LAYERED;
    Composed = FALSE;
    HOST_CHECK(!W32kUpdateLayer(&Layer));
    Composed = TRUE;
    EntryFails = TRUE;
    HOST_CHECK(!W32kUpdateLayer(&Layer));
    EntryFails = FALSE;
    BitmapFails = TRUE;
    HOST_CHECK_MSG(!W32kUpdateLayer(&Layer) && Layer.Redirection == NULL && Deletes == 1, "an entry without a bitmap stays");
    BitmapFails = FALSE;
    HOST_CHECK(Repaints == 0 && Invalidations == 0);

    HOST_CHECK(W32kRedirectionHolder(&Layer) == &Top && W32kRedirectionHolder(&Inner) == &Top);
    HOST_CHECK(W32kUpdateLayer(&Layer) && W32kHasLayer(&Layer));
    HOST_CHECK(W32kRedirectionHolder(&Layer) == &Layer && W32kRedirectionHolder(&Plain) == &Top);
    HOST_CHECK_MSG(W32kRedirectionHolder(&Inner) == &Layer, "a child of a layered child does not draw into its bitmap");
    HOST_CHECK(W32kRedirectionHolder(&Desktop) == NULL);
    HOST_CHECK_MSG(Invalidations == 1 && Repaints == 2 && LayerRepaints == 0, "%lu repaints", (unsigned long)Repaints);
    HOST_CHECK_MSG(RectIs(&ParentRepaint, 10, 20, 110, 120), "the parent does not paint where the child was cut out");
    HOST_CHECK_MSG(RectIs(&PlainRepaint, -50, -60, 50, 40), "the other child does not paint where it was covered");
    HOST_CHECK(W32kUpdateLayer(&Layer) && Invalidations == 1 && Repaints == 2);

    Attached = FALSE;
    HOST_CHECK_MSG(W32kRedirectionHolder(&Layer) == &Top && !W32kHasLayer(&Layer), "a layer without a compositor");
    Attached = TRUE;

    Layer.ExStyle = 0;
    HOST_CHECK(!W32kUpdateLayer(&Layer) && Layer.Redirection == NULL);
    HOST_CHECK_MSG(Invalidations == 2 && LayerRepaints == 1, "a child that lost its bitmap is not painted into its parent");
    Layer.ExStyle = WS_EX_LAYERED;

    Inner.ExStyle = WS_EX_LAYERED;
    Inner.Flags |= W32K_WINDOW_LAYERED_INFO;
    W32kUpdateLayersBelow(&Top);
    HOST_CHECK_MSG(W32kHasLayer(&Layer) && W32kHasLayer(&Inner) && !W32kHasLayer(&Plain), "nested layered children are missed");
    W32kLayerParentChanged(&Layer);
    HOST_CHECK(ParentUpdates == 1);
}

static VOID Finish(PW32K_WINDOW Window, const DWM_WIN *TopFrame, PDWM_WIN Out, ULONG Flags, ULONG Alpha)
{
    RtlZeroMemory(Out, sizeof(*Out));
    Out->cx = Window->WindowRect.right - Window->WindowRect.left;
    Out->cy = Window->WindowRect.bottom - Window->WindowRect.top;
    Out->LayerFlags = Flags;
    Out->Alpha = Alpha;
    Out->ColorKey = 0x010203;
    W32kFinishLayerFrame(Window->Redirection, TopFrame, Out);
}

static VOID TestFrame(VOID)
{
    DWM_WIN TopFrame, Out;

    RtlZeroMemory(&TopFrame, sizeof(TopFrame));
    TopFrame.x = 500;
    TopFrame.y = 600;
    TopFrame.cx = 400;
    TopFrame.cy = 300;
    TopFrame.Alpha = 255;
    Finish(&Layer, &TopFrame, &Out, DWM_LWA_ALPHA, 128);
    HOST_CHECK_MSG(Out.x == 510 && Out.y == 620, "placed at %ld,%ld", (long)Out.x, (long)Out.y);
    HOST_CHECK(Out.Alpha == 128 && (Out.LayerFlags & DWM_LWA_ALPHA) && Out.AnimFlags == 0);
    Finish(&Layer, &TopFrame, &Out, DWM_LWA_COLORKEY, 7);
    HOST_CHECK_MSG(Out.Alpha == 255 && Out.LayerFlags == DWM_LWA_COLORKEY && Out.ColorKey == 0x010203,
                   "a color key alone uses the opacity");

    Layer.LayeredFlags = LWA_ALPHA;
    Layer.LayeredAlpha = 128;
    TopFrame.LayerFlags = DWM_LWA_ALPHA | DWM_WINDOW_CAPTURE_EXCLUDED;
    TopFrame.Alpha = 51;
    Finish(&Inner, &TopFrame, &Out, DWM_LWA_ALPHA, 255);
    HOST_CHECK_MSG(Out.Alpha == 26, "an opacity of %lu below 128 and 51", (unsigned long)Out.Alpha);
    HOST_CHECK_MSG(Out.LayerFlags & DWM_WINDOW_CAPTURE_EXCLUDED, "a child of a window excluded from capture is captured");
    Layer.LayeredAlpha = 0;
    Finish(&Inner, &TopFrame, &Out, 0, 0);
    HOST_CHECK(Out.Alpha == 0 && (Out.LayerFlags & DWM_LWA_ALPHA));

    TopFrame.LayerFlags = 0;
    TopFrame.Alpha = 255;
    TopFrame.AnimFlags = DWM_ANIM_MINIMIZE;
    TopFrame.AnimX = 1000;
    TopFrame.AnimY = 2000;
    TopFrame.AnimCx = 200;
    TopFrame.AnimCy = 150;
    Finish(&Layer, &TopFrame, &Out, 0, 255);
    HOST_CHECK_MSG(Out.AnimX == 1005 && Out.AnimY == 2010 && Out.AnimCx == 50 && Out.AnimCy == 50 &&
                   Out.AnimFlags == TopFrame.AnimFlags, "%ld,%ld %ldx%ld in a scaled window", (long)Out.AnimX,
                   (long)Out.AnimY, (long)Out.AnimCx, (long)Out.AnimCy);
    TopFrame.AnimFlags = DWM_ANIM_MAXIMIZE;
    TopFrame.AnimCx = 60;
    TopFrame.AnimCy = 10;
    Finish(&Layer, &TopFrame, &Out, 0, 255);
    HOST_CHECK_MSG(Out.AnimX == 1010 && Out.AnimY == 2020 && Out.AnimCx == 50 && Out.AnimCy == 0,
                   "%ld,%ld %ldx%ld in a window that is revealed", (long)Out.AnimX, (long)Out.AnimY, (long)Out.AnimCx,
                   (long)Out.AnimCy);
}

static VOID TestShape(VOID)
{
    PW32K_REDIRECTION Entry = Layer.Redirection;
    ULONG Count = 0, Index;
    DWM_WIN Out;

    RtlZeroMemory(&Out, sizeof(Out));
    LayerRects[0] = Layer.WindowRect;
    LayerRects[0].right -= 30;
    LayerRectCount = 1;
    HOST_CHECK(W32kFillLayerShape(Entry, &Out, ShapeRects, &Count));
    HOST_CHECK(Count == 1 && Out.ShapeRectBase == 0 && Out.ShapeRectCount == 1 && (Out.LayerFlags & DWM_WINDOW_SHAPED));
    HOST_CHECK_MSG(ShapeRects[0].left == 0 && ShapeRects[0].top == 0 && ShapeRects[0].right == 70 && ShapeRects[0].bottom == 100,
                   "the visible part is not relative to the window");
    HOST_CHECK_MSG(!W32kFillLayerShape(Entry, &Out, ShapeRects, &Count) && Count == 2 && Out.ShapeRectBase == 1,
                   "an unchanged visible part is drawn again");
    LayerRectCount = 0;
    HOST_CHECK_MSG(W32kFillLayerShape(Entry, &Out, ShapeRects, &Count) && Out.ShapeRectCount == 0 && Count == 2 &&
                   (Out.LayerFlags & DWM_WINDOW_SHAPED), "a hidden child is drawn whole");

    for (Index = 0; Index < 3; Index++)
    {
        LayerRects[Index].left = Layer.WindowRect.left + Index * 20;
        LayerRects[Index].right = LayerRects[Index].left + 10;
        LayerRects[Index].top = Layer.WindowRect.top;
        LayerRects[Index].bottom = Layer.WindowRect.bottom;
    }
    LayerRectCount = 3;
    Count = DWM_MAX_SHAPE_RECTS - 2;
    ShapeRects[DWM_MAX_SHAPE_RECTS].left = 0x55;
    HOST_CHECK(W32kFillLayerShape(Entry, &Out, ShapeRects, &Count));
    HOST_CHECK_MSG(Out.ShapeRectCount == 1 && Count == DWM_MAX_SHAPE_RECTS - 1 &&
                   ShapeRects[DWM_MAX_SHAPE_RECTS - 2].right == 50, "a visible part without room is not its bounding box");
    Count = DWM_MAX_SHAPE_RECTS;
    (VOID)W32kFillLayerShape(Entry, &Out, ShapeRects, &Count);
    HOST_CHECK(Out.ShapeRectCount == 0 && Count == DWM_MAX_SHAPE_RECTS && ShapeRects[DWM_MAX_SHAPE_RECTS].left == 0x55);
}

int main(void)
{
    Desktop.Flags = W32K_WINDOW_DESKTOP;
    InitializeListHead(&Desktop.Children);
    AddWindow(&Top, &Desktop, 100, 100, 500, 400);
    AddWindow(&Layer, &Top, 110, 120, 210, 220);
    AddWindow(&Plain, &Top, 160, 180, 260, 280);
    AddWindow(&Inner, &Layer, 120, 130, 150, 150);
    TopEntry.Window = &Top;
    TopEntry.Surface = (PVOID)&SurfaceObject;
    Top.Redirection = &TopEntry;

    TestBitmap();
    TestFrame();
    TestShape();
    return HOST_CHECK_DONE();
}
