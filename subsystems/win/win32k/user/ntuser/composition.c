/*
 * PROJECT:     ReactOS Win32k / Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel-side composition engine (DWM).
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 *
 * See composition.h for the model. Redirection keeps the DC a DIRECT window
 * DC and swaps only the surface/origin/clip into the backing; composition is
 * damage-driven and runs under the device lock (mouse safety included), so
 * backing reads and primary writes are serialized against all direct draws.
 */

#include <win32k.h>
#include "composition.h"
#include "dcomposition.h"
#include <libernt/dwmframe.h>
#include <libernt/displayrotate.h>
#include "captioncache.h"
#include "flushwait.h"
#include "screencopy.h"
#include "drivers/wddm/wddm_bridge.h"
#include <libernt/dwmflip.h>
#include <libernt/rddm/rxgkioctl.h>
DBG_DEFAULT_CHANNEL(UserPainting);

/* OFF until dwm.exe attaches (Windows model: no compositor -> direct draw;
 * redirection exists only while a compositor owns the frame). */
BOOL gbCompositionEnabled = FALSE;

/*
 * PWND -> redirection-surface map. A fixed side table keeps the WND structure
 * (shared with user mode) untouched. Sized for a comfortable desktop; windows
 * beyond the cap simply stay on the direct path.
 */
#define COMPOSITION_MAX_WINDOWS DWM_MAX_SURFACES
#define COMPOSITION_MAX_CHILD_LAYERS (DWM_MAX_WINDOWS - DWM_MAX_TOP_LEVEL_WINDOWS)
C_ASSERT(COMPOSITION_MAX_CHILD_LAYERS + 2 * DWM_MAX_TOP_LEVEL_WINDOWS <= COMPOSITION_MAX_WINDOWS);
#define COMPOSITION_COMPOSE_MAX COMPOSITION_MAX_WINDOWS
#define COMPOSITION_CLOAKED_OFFSET (-0x10000)
/* A cache DC has no defined end: an application may hold one and draw
 * through it for as long as it likes. Publish a backing whose DC bracket is
 * older than this; a BeginPaint bracket is never published open. */
#define COMPOSITION_DC_HOLD_100NS (100LL * 10000LL) /* 100 ms */
#define COMPOSITION_FRAME_HOLD_100NS (1000LL * 10000LL)

typedef struct _REDIRECT_ENTRY
{
    PWND         Wnd;
    WND_REDIRECT Redirect;
    DWM_CAPTION_CACHE FrontCaption;
    RECTL        WindowRect;   /* last position submitted to the compositor    */
    BOOL         WindowRectValid;
    LONG         PaintCount;   /* BeginPaint..EndPaint depth on this tree      */
    PTHREADINFO  PaintOwner;   /* thread that opened the outer paint bracket   */
    ULONG        PaintGeneration;
    BOOL         PaintDeferred;
    LONG         DcCount;      /* GetDC..ReleaseDC depth on this tree          */
    PTHREADINFO  DcOwner;      /* thread that opened the outer DC bracket      */
    PTHREADINFO  BatchOwner;
    LONGLONG     BatchStart;
    BOOL         BatchFlushing;
    LONGLONG     TreePendingStart;
    BOOL         Damaged;      /* this window's backing changed since compose  */
    volatile LONG BackingDrawn;/* at least one GDI operation reached backing   */
    volatile LONG BackComplete;/* a complete GL client frame reached BACK      */
    PRECTL       BlurRects;     /* window-relative DwmEnableBlur region         */
    ULONG        BlurRectCount;
    ULONG        BlurFlags;     /* DWM_BLUR_*                                    */
    PVOID        PulledFrontSection; /* FRONT of the generation DWM last pulled */
    ULONG        PulledGeneration;
    BOOL         Minimized;
    BOOL         Maximized;
    BOOL         KeepsPicture;
    BOOL         MinRectValid;
    RECTL        MinRect;
    RECTL        RestoreClient;
    LONG         RestoreCx;
    LONG         RestoreCy;
    ULONG        AnimFlags;
    BOOL         AnimPending;
    BOOL         AnimDxValid;
    ULONG        AnimDxGlobalShare;
    ULONG        AnimDxGeneration;
    LUID         AnimDxAdapterLuid;
    ULONGLONG    AnimDxUpdateId;
    DWM_DX_SHARED_SURFACE_INFO AnimDxInfo;
    ULONG        AnimDxDrawWidth;
    ULONG        AnimDxDrawHeight;
    ULONG        AnimDxSourceWidth;
    ULONG        AnimDxSourceHeight;
    ULONG        AnimDxRotation;
    ULONG        AnimDxColorSpace;
    LONGLONG     AnimStart;
    LONGLONG     AnimDuration;
    RECTL        AnimRect;
    RECTL        AnimTarget;
    POINTL       AnimAnchor;
    RECTL        AnimDamage;
    ULONG        TransSeq;
    BOOL         TransActive;
    BOOL         TransHold;
    LONGLONG     TransStart;
    LONGLONG     TransDuration;
    LONG         TransDx;
    LONG         TransDy;
    ULONG        TransFromAlpha;
    ULONG        TransToAlpha;
    RECTL        TransDamage;
    ULONG        TransCurve;
    ULONG        AnimCurve;
    BOOL         OpenChecked;
    BOOL         PictureComplete;
    BOOL         PictureLost;
    PSURFACE     PictureSource;
    volatile LONG PictureSourceDrawn;
} REDIRECT_ENTRY;

typedef enum _COMPOSITION_DISPLAY_CHANGE
{
    CompositionDisplayStable,
    CompositionDisplaySwitching,
    CompositionDisplayRestoring
} COMPOSITION_DISPLAY_CHANGE;

#define COMPOSITION_ANIM_SCALE          65536
#define COMPOSITION_ANIM_MINIMIZE_100NS (200LL * 10000LL)
#define COMPOSITION_ANIM_RESTORE_100NS  (250LL * 10000LL)
#define COMPOSITION_ANIM_MOVE_100NS     (175LL * 10000LL)

static REDIRECT_ENTRY  g_Redirects[COMPOSITION_MAX_WINDOWS];
static volatile LONG   g_DisplayChange = CompositionDisplayStable;
static BOOL g_LostPicturesOwed;
static ULONG           g_RedirectHighWater = 0;
static volatile LONG   g_DxFrameSeen = FALSE; /* a frame that GDI may draw over was published */
/* g_Redirects[i].Wnd, packed so a lookup does not touch every large entry. */
static PWND            g_RedirectWnds[COMPOSITION_MAX_WINDOWS];
/* The child window whose DX surface g_Redirects[i] holds; its top-level window has another entry. */
static PWND            g_ChildLayerWnds[COMPOSITION_MAX_WINDOWS];
static volatile LONG   g_CompositionDamaged = FALSE;
static volatile LONG   g_CompositionFullDamage = FALSE;
/* Position changes run under the exclusive USER lock, as does GETFRAME.
 * Retain the vacated and destination bounds until the compositor consumes
 * them; repainting only the new bounds leaves historical window copies. */
static RECTL           g_CompositionPositionDamage;
static BOOL            g_CompositionPositionDamageValid = FALSE;
static DWM_WIN         g_DwmFrameWindows[DWM_MAX_WINDOWS];
static RECTL           g_DwmFrameBlurRects[DWM_MAX_BLUR_RECTS];
static RECTL           g_DwmFrameShapeRects[DWM_MAX_SHAPE_RECTS];
/* GETFRAME hands DWM shared FRONT handles that it imports after returning to
 * user mode. Keep those surfaces alive until DWM finishes this frame and
 * asks for the next one; a resize or destroy may otherwise close a handle
 * between the metadata copy and OpenResource. */
static PSURFACE        g_DwmFrameSurfaceRefs[DWM_MAX_WINDOWS];
static ULONG           g_DwmFrameSurfaceRefCount;

static VOID
IntCompositionReleasePulledFront(_Inout_ REDIRECT_ENTRY *Entry)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT((Entry->PulledFrontSection == NULL) == (Entry->PulledGeneration == 0));
    if (Entry->PulledFrontSection != NULL)
        ObDereferenceObject(Entry->PulledFrontSection);
    Entry->PulledFrontSection = NULL;
    Entry->PulledGeneration = 0;
}

/* A window torn down after the pull keeps its pulled FRONT openable too. */
typedef struct _RETIRED_FRONT
{
    ULONG SurfaceId;
    ULONG Generation;
    PVOID Section;
} RETIRED_FRONT;

static RETIRED_FRONT g_DwmRetiredFronts[DWM_MAX_WINDOWS];
static ULONG         g_DwmRetiredFrontCount;

static VOID
IntCompositionRetirePulledFront(_Inout_ REDIRECT_ENTRY *Entry)
{
    RETIRED_FRONT *Retired;

    ASSERT(UserIsEnteredExclusive());
    ASSERT((Entry->PulledFrontSection == NULL) == (Entry->PulledGeneration == 0));
    if (Entry->PulledFrontSection == NULL)
        return;
    ASSERT(g_DwmRetiredFrontCount < ARRAYSIZE(g_DwmRetiredFronts));
    if (g_DwmRetiredFrontCount >= ARRAYSIZE(g_DwmRetiredFronts))
    {
        IntCompositionReleasePulledFront(Entry);
        return;
    }
    Retired = &g_DwmRetiredFronts[g_DwmRetiredFrontCount++];
    Retired->SurfaceId = (ULONG)(Entry - g_Redirects);
    Retired->Generation = Entry->PulledGeneration;
    Retired->Section = Entry->PulledFrontSection;
    Entry->PulledFrontSection = NULL;
    Entry->PulledGeneration = 0;
}

static PVOID
IntCompositionFindRetiredFront(_In_ ULONG SurfaceId, _In_ ULONG Generation)
{
    ULONG i;

    ASSERT(UserIsEnteredExclusive());
    for (i = 0; i < g_DwmRetiredFrontCount; i++)
    {
        if (g_DwmRetiredFronts[i].SurfaceId == SurfaceId && g_DwmRetiredFronts[i].Generation == Generation)
            return g_DwmRetiredFronts[i].Section;
    }
    return NULL;
}

/* The FRONT section of a pulled generation stays openable the same way. */
static VOID
IntCompositionPinPulledFront(_Inout_ REDIRECT_ENTRY *Entry)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(Entry->PulledFrontSection == NULL);
    if (Entry->Redirect.Generation == 0 || Entry->Redirect.FrontSection == NULL)
        return;
    ObReferenceObject(Entry->Redirect.FrontSection);
    Entry->PulledFrontSection = Entry->Redirect.FrontSection;
    Entry->PulledGeneration = Entry->Redirect.Generation;
}

static VOID
IntCompositionReleaseFrameSurfaces(VOID)
{
    ULONG i;

    while (g_DwmFrameSurfaceRefCount != 0)
    {
        ASSERT(UserIsEnteredExclusive());
        PSURFACE Surface = g_DwmFrameSurfaceRefs[--g_DwmFrameSurfaceRefCount];

        g_DwmFrameSurfaceRefs[g_DwmFrameSurfaceRefCount] = NULL;
        SURFACE_ShareUnlockSurface(Surface);
    }
    for (i = 0; i < g_RedirectHighWater; i++)
        IntCompositionReleasePulledFront(&g_Redirects[i]);
    while (g_DwmRetiredFrontCount != 0)
    {
        RETIRED_FRONT *Retired = &g_DwmRetiredFronts[--g_DwmRetiredFrontCount];

        ASSERT(UserIsEnteredExclusive());
        ASSERT(Retired->Section != NULL);
        ObDereferenceObject(Retired->Section);
        RtlZeroMemory(Retired, sizeof(*Retired));
    }
}

static LONG
IntCompositionFrameUnits(_In_ PWND Wnd, _In_ LONG Value)
{
    return UserDpiIsVirtualWindow(Wnd) ? UserDpiToPhysical(Value) : Value;
}

static ULONG
IntCompositionFrameExtent(_In_ PWND Wnd, _In_ ATOM Atom)
{
    ULONG_PTR Encoded;

    if (Atom == 0)
        return 0;
    Encoded = (ULONG_PTR)UserGetProp(Wnd, Atom, FALSE);
    return Encoded != 0 && Encoded <= DWM_MAX_NC_EXTEND + 1 ?
           (ULONG)IntCompositionFrameUnits(Wnd, (LONG)(Encoded - 1)) : 0;
}

static ULONG_PTR
IntCompositionFrameProperty(_In_ PWND Wnd, _In_ ATOM Atom)
{
    return Atom != 0 ? (ULONG_PTR)UserGetProp(Wnd, Atom, FALSE) : 0;
}

static ULONG
IntCompositionDecodeColorProperty(_In_ PWND Wnd, _In_ ATOM Atom)
{
    ULONG_PTR Raw;

    if (Atom == 0)
        return DWM_COLOR_DEFAULT;
    Raw = (ULONG_PTR)UserGetProp(Wnd, Atom, FALSE);
    if (Raw == 0)
        return DWM_COLOR_DEFAULT;
    if (Raw == DWM_COLOR_NONE)
        return DWM_COLOR_NONE;
    if (Raw & DWM_COLOR_PROP_RGB_BIT)
        return (ULONG)(Raw & 0x00FFFFFFu);
    return DWM_COLOR_DEFAULT;
}

static ULONG
IntCompositionTitleStamp(_In_ PWND Wnd)
{
    ULONG Hash = 2166136261u;
    ULONG Index, Count;
    const UCHAR *Bytes;

    if (Wnd->strName.Length == 0 || Wnd->strName.Buffer == NULL)
        return 0;
    Bytes = (const UCHAR *)Wnd->strName.Buffer;
    Count = Wnd->strName.Length;
    for (Index = 0; Index < Count; ++Index)
    {
        Hash ^= Bytes[Index];
        Hash *= 16777619u;
    }
    return Hash | 1u;
}

static ULONG
IntCompositionEffectiveBackdropType(_In_ PWND Wnd)
{
    ULONG PublicType = (ULONG)IntCompositionFrameProperty(Wnd, AtomDwmSystemBackdropType);
    ULONG ThemeType = (ULONG)IntCompositionFrameProperty(Wnd, AtomDwmUxthemeBackdropType);

    if (PublicType == DWM_BACKDROP_NONE)
        return 0;
    if (PublicType >= DWM_BACKDROP_MAIN && PublicType <= DWM_BACKDROP_TABBED)
        return PublicType;
    if (IntCompositionFrameProperty(Wnd, AtomDwmMicaEffect) != 0)
        return DWM_BACKDROP_MAIN;
    if (gspv.bThemeActive && ThemeType >= DWM_BACKDROP_MAIN && ThemeType <= DWM_BACKDROP_TABBED)
        return ThemeType;
    return 0;
}

static BOOLEAN
IntCompositionWindowNcDisabled(_In_ PWND Wnd)
{
    return AtomDwmNcRenderingPolicy != 0 &&
           UserGetProp(Wnd, AtomDwmNcRenderingPolicy, FALSE) ==
               (HANDLE)(ULONG_PTR)DWM_NC_RENDERING_DISABLED;
}

static BOOLEAN
IntCompositionWindowHasFrame(_In_ PWND Wnd)
{
    if ((Wnd->style & WS_MINIMIZE) || IntCompositionWindowNcDisabled(Wnd))
        return FALSE;
    return (Wnd->style & WS_CAPTION) == WS_CAPTION ||
           UserHasWindowEdge(Wnd->style, Wnd->ExStyle) ||
           (Wnd->style & WS_BORDER) != 0;
}

static VOID
IntCompositionReadCaptionButtons(_In_ PWND Wnd, _Inout_ PDWM_WIN Window)
{
    ATOM Buttons[DWM_CAPTION_BUTTONS];
    ULONG_PTR Row, Span, State;
    ULONG Index;

    State = IntCompositionFrameProperty(Wnd, AtomDwmCaptionState);
    Row = IntCompositionFrameProperty(Wnd, AtomDwmCaptionRow);
    if (!(State & DWM_CAPTION_STATE_VALID) || Row == 0)
        return;

    Buttons[DWM_CAPTION_BUTTON_CLOSE] = AtomDwmCaptionClose;
    Buttons[DWM_CAPTION_BUTTON_MAXIMIZE] = AtomDwmCaptionMaximize;
    Buttons[DWM_CAPTION_BUTTON_MINIMIZE] = AtomDwmCaptionMinimize;
    for (Index = 0; Index < DWM_CAPTION_BUTTONS; Index++)
    {
        Span = IntCompositionFrameProperty(Wnd, Buttons[Index]);
        if (Span == 0)
            continue;
        if (State & DWM_CAPTION_STATE_RIGHT(Index))
        {
            Window->CaptionButtons[Index].left = (LONG)Window->cx - IntCompositionFrameUnits(Wnd, (SHORT)HIWORD(Span));
            Window->CaptionButtons[Index].right = (LONG)Window->cx - IntCompositionFrameUnits(Wnd, (SHORT)LOWORD(Span));
        }
        else
        {
            Window->CaptionButtons[Index].left = IntCompositionFrameUnits(Wnd, (SHORT)LOWORD(Span));
            Window->CaptionButtons[Index].right = IntCompositionFrameUnits(Wnd, (SHORT)HIWORD(Span));
        }
        Window->CaptionButtons[Index].top = IntCompositionFrameUnits(Wnd, (SHORT)LOWORD(Row));
        Window->CaptionButtons[Index].bottom = IntCompositionFrameUnits(Wnd, (SHORT)HIWORD(Row));
    }
    Window->CaptionState = (ULONG)State;
}

static VOID
IntCompositionClassicCaptionButtons(_In_ PWND Wnd, _Inout_ PDWM_WIN Window)
{
    RECT Inside;
    LONG BorderY, CapBarH, CapTop, CapBottom, CapH, Margin, BtnSize, Right;
    ULONG State = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(UserIsEnteredExclusive());
    ASSERT(!gspv.bThemeActive);
    ASSERT(Wnd != NULL);
    ASSERT(Window != NULL);
    if (!(Wnd->style & WS_SYSMENU) || Window->CaptionHeight <= 0)
        return;

    NC_GetInsideRect(Wnd, &Inside);
    BorderY = max(1L, UserGetSystemMetrics(SM_CYBORDER));
    CapBarH = (Wnd->ExStyle & WS_EX_TOOLWINDOW) ?
              UserGetSystemMetrics(SM_CYSMCAPTION) :
              UserGetSystemMetrics(SM_CYCAPTION);
    CapTop = max(0L, Inside.top);
    CapBottom = min(Window->CaptionHeight, CapTop + max(1L, CapBarH - BorderY));
    CapH = max(1L, CapBottom - CapTop);
    Margin = max(1L, (CapH + 4) / 9);
    BtnSize = max(4L, CapH - 2 * Margin);
    Right = min((LONG)Window->cx, Inside.right) - Margin;

    if (Right - BtnSize < Inside.left)
        return;

    State |= DWM_CAPTION_STATE_VALID;
    if (Wnd->ExStyle & WS_EX_TOOLWINDOW)
        State |= DWM_CAPTION_STATE_TOOLWINDOW;
    if (Wnd->style & WS_MAXIMIZE)
        State |= DWM_CAPTION_STATE_RESTORE;

    /* Close button: inspect any already-materialized system menu read-only.
     * Never call IntGetSystemMenu here: IntCompositionDwmGetFrame runs on the
     * DWM thread while holding USER + optional PDEV locks, and IntGetSystemMenu
     * lazily invokes co_IntCallLoadMenu (UserLeaveCo + KeUserModeCallback). */
    {
        BOOLEAN CloseDisabled = (Wnd->pcls != NULL) &&
                                ((Wnd->pcls->style & CS_NOCLOSE) != 0);

        if (!CloseDisabled && Wnd->SystemMenu != NULL)
        {
            PMENU SysMenu = UserGetMenuObject(Wnd->SystemMenu);
            if (SysMenu != NULL && !(SysMenu->fFlags & MNF_SYSDESKMN))
            {
                UINT CloseId = SC_CLOSE;
                PITEM Item = MENU_FindItem(&SysMenu, &CloseId, MF_BYCOMMAND);
                if (Item == NULL || (Item->fState & (MFS_GRAYED | MFS_DISABLED)))
                    CloseDisabled = TRUE;
            }
        }

        Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].left = Right - BtnSize;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].right = Right;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].top = CapTop + Margin;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].bottom = CapTop + Margin + BtnSize;
        ASSERT(Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].left <
               Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].right);
        ASSERT(Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].top <
               Window->CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].bottom);
        State |= DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_CLOSE);
        if (CloseDisabled)
            State |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_CLOSE);
    }

    if (!(Wnd->ExStyle & WS_EX_TOOLWINDOW) && (Wnd->style & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX)))
    {
        LONG MaxRight = Right - BtnSize - Margin;
        LONG MinRight = MaxRight - BtnSize;

        Window->CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE].left = MaxRight - BtnSize;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE].right = MaxRight;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE].top = CapTop + Margin;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE].bottom = CapTop + Margin + BtnSize;
        State |= DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_MAXIMIZE);
        if (!(Wnd->style & WS_MAXIMIZEBOX))
            State |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MAXIMIZE);

        Window->CaptionButtons[DWM_CAPTION_BUTTON_MINIMIZE].left = MinRight - BtnSize;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_MINIMIZE].right = MinRight;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_MINIMIZE].top = CapTop + Margin;
        Window->CaptionButtons[DWM_CAPTION_BUTTON_MINIMIZE].bottom = CapTop + Margin + BtnSize;
        State |= DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_MINIMIZE);
        if (!(Wnd->style & WS_MINIMIZEBOX))
            State |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MINIMIZE);
    }

    Window->CaptionState = State;
}

static VOID
IntCompositionReadFrameExtension(_In_ PWND Wnd, _Inout_ PDWM_WIN Window)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(UserIsEnteredExclusive());
    ASSERT(Wnd != NULL);
    ASSERT(Window != NULL);

    if (!gspv.bThemeActive)
    {
        if (!(Window->ChromeFlags & DWM_CHROME_CLASSIC))
            return;
        if ((Window->ChromeFlags & DWM_CHROME_NO_REDIRECTION) ||
            Window->ClientY > Window->FrameBorderY ||
            IntCompositionFrameExtent(Wnd, AtomDwmBackdropNcExtend) == 0 ||
            !IntCompositionFrameProperty(Wnd, AtomDwmFrameAlpha))
        {
            if (Window->ChromeFlags & DWM_CHROME_HAS_CAPTION)
                IntCompositionClassicCaptionButtons(Wnd, Window);
            return;
        }
    }

    if (IntCompositionFrameProperty(Wnd, AtomDwmFrameAlpha) != 0 &&
        (UserHasWindowEdge(Wnd->style, Wnd->ExStyle) ||
         (Wnd->ExStyle & WS_EX_NOREDIRECTIONBITMAP) != 0))
    {
        Window->LayerFlags |= DWM_WINDOW_FRAME_ALPHA;
        if (Window->ChromeFlags & DWM_CHROME_THEMED)
            Window->ChromeFlags |= DWM_CHROME_DWM_FRAME;
        if (IntCompositionFrameProperty(Wnd, AtomDwmOpaqueFramePaint) != 0)
            Window->ChromeFlags |= DWM_CHROME_OPAQUE_PAINT;
        Window->BackdropNcExtend = IntCompositionFrameExtent(Wnd, AtomDwmBackdropNcExtend);
        Window->BackdropNcExtendLeft = IntCompositionFrameExtent(Wnd, AtomDwmBackdropNcExtendLeft);
        Window->BackdropNcExtendRight = IntCompositionFrameExtent(Wnd, AtomDwmBackdropNcExtendRight);
        Window->BackdropNcExtendBottom = IntCompositionFrameExtent(Wnd, AtomDwmBackdropNcExtendBottom);
    }

    if ((Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA) ||
        (Window->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)))
    {
        IntCompositionReadCaptionButtons(Wnd, Window);
    }
}

static ATOM *const g_ComposedAtoms[] =
{
    &AtomDwmFrameAlpha,
    &AtomDwmOpaqueFramePaint,
    &AtomDwmBackdropNcExtend,
    &AtomDwmBackdropNcExtendLeft,
    &AtomDwmBackdropNcExtendRight,
    &AtomDwmBackdropNcExtendBottom,
    &AtomDwmCaptionState,
    &AtomDwmCaptionRow,
    &AtomDwmCaptionClose,
    &AtomDwmCaptionMaximize,
    &AtomDwmCaptionMinimize,
    &AtomDwmCornerRadius,
    &AtomDwmCornerPreference,
    &AtomDwmThemedFrame,
    &AtomDwmTransitionFromLT,
    &AtomDwmTransitionFromRB,
    &AtomDwmBackgroundEffect,
    &AtomDwmResizeOnlyFrame,
    &AtomDwmTransition,
    &AtomDwmTransitionCurve,
    &AtomDwmTransitionProgress,
    &AtomDwmCompositionHold,
    &AtomDwmShellHold,
    &AtomDwmWallpaperDim,
    &AtomDwmGlassClip,
    &AtomDwmCloseTransitionProgress,
    &AtomDwmSheetOfGlass,
    &AtomDwmDarkMode,
    &AtomDwmBackdropGlass,
    &AtomDwmSystemBackdropType,
    &AtomDwmBackdropOpacity,
    &AtomDwmBackdropColor,
    &AtomDwmBackdropColorization,
    &AtomDwmBackdropRegion,
    &AtomDwmContentBackdrop,
    &AtomDwmUxthemeBackdropType,
    &AtomDwmMicaEffect,
    &AtomDwmNcRenderingPolicy,
    &AtomDwmNcRtlLayout,
    &AtomDwmBorderColor,
    &AtomDwmCaptionColor,
    &AtomDwmTextColor,
};

BOOLEAN
IntCompositionIsFrameAtom(_In_ ATOM Atom)
{
    ULONG Index;

    if (Atom == 0)
        return FALSE;
    for (Index = 0; Index < RTL_NUMBER_OF(g_ComposedAtoms); ++Index)
    {
        if (*g_ComposedAtoms[Index] == Atom)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
IntCompositionPublishShown(
    _In_ PWND TopWnd,
    _Inout_ PWND_REDIRECT Redirect,
    _In_ ULONG DCompFlags,
    _Inout_ PDWM_WIN Window,
    _Inout_ PULONG ShapeRectCount);

static VOID
IntCompositionPublishShape(_In_ PWND Wnd, _Inout_ PDWM_WIN Window, _Inout_ PULONG ShapeRectCount)
{
    PREGION Region;
    ULONG Count;

    ASSERT(*ShapeRectCount <= DWM_MAX_SHAPE_RECTS);
    Window->LayerFlags &= ~DWM_WINDOW_SHAPED;
    Window->ShapeRectBase = *ShapeRectCount;
    Window->ShapeRectCount = 0;
    if (Wnd->hrgnClip == NULL || (Wnd->style & WS_MINIMIZE))
        return;
    /* No other monitor shows the part that the monitor region cuts off */
    if ((Wnd->state2 & WNDS2_MAXIMIZEDMONITORREGION) &&
        IntGetMonitorsFromRect(&Wnd->rcWindow, NULL, NULL, 0, MONITOR_DEFAULTTONULL) <= 1)
    {
        return;
    }
    Region = REGION_LockRgn(Wnd->hrgnClip);
    if (Region == NULL)
        return;
    Count = Region->rdh.nCount;
    if (Count <= DWM_MAX_SHAPE_RECTS - *ShapeRectCount)
    {
        if (Count != 0)
            RtlCopyMemory(&g_DwmFrameShapeRects[*ShapeRectCount], Region->Buffer, Count * sizeof(RECTL));
        Window->LayerFlags |= DWM_WINDOW_SHAPED;
    }
    else if (*ShapeRectCount < DWM_MAX_SHAPE_RECTS)
    {
        /* FIXME: a region with more rectangles than the frame has room for shows its bounding box */
        g_DwmFrameShapeRects[*ShapeRectCount] = Region->rdh.rcBound;
        Count = 1;
        Window->LayerFlags |= DWM_WINDOW_SHAPED;
    }
    else
    {
        Count = 0;
    }
    REGION_UnlockRgn(Region);
    Window->ShapeRectCount = Count;
    *ShapeRectCount += Count;
    ASSERT(*ShapeRectCount <= DWM_MAX_SHAPE_RECTS);
    ASSERT(Window->ShapeRectBase + Window->ShapeRectCount == *ShapeRectCount);
}

static ULONG
IntCompositionCornerRadius(_In_ PWND Wnd)
{
    ULONG_PTR Radius = (ULONG_PTR)UserGetProp(Wnd, AtomDwmCornerRadius, FALSE);
    ULONG_PTR Preference = DWM_CORNER_DEFAULT;
    ULONG Dpi = (gpsi && gpsi->dmLogPixels) ? gpsi->dmLogPixels : 96;
    BYTE Alpha;
    COLORREF Key;
    DWORD Flags = 0;
    BOOL ClassicFrame;

    if (Radius != 0 && Radius <= DWM_CORNER_RADIUS_MAX)
        return (ULONG)Radius;
    if ((Wnd->style & (WS_MINIMIZE | WS_MAXIMIZE)) || Wnd->hrgnClip != NULL ||
        IntGetWindowSnapEdge(Wnd) != HTNOWHERE)
        return 0;
    if (IntCompositionGetLayered(Wnd, &Alpha, &Key, &Flags) &&
        (Flags & DWM_WINDOW_PREMULTIPLIED_ALPHA))
        return 0;
    if (AtomDwmCornerPreference != 0)
        Preference = (ULONG_PTR)UserGetProp(Wnd, AtomDwmCornerPreference, FALSE);
    ClassicFrame = !gspv.bThemeActive ||
                   ((Wnd->style & WS_CAPTION) == WS_CAPTION &&
                    (AtomDwmThemedFrame == 0 || UserGetProp(Wnd, AtomDwmThemedFrame, FALSE) == NULL));
    switch (Preference)
    {
        case DWM_CORNER_DONOTROUND:
            return 0;
        case DWM_CORNER_ROUND:
            return ClassicFrame ? 0 : DWM_CORNER_RADIUS_96 * Dpi / 96;
        case DWM_CORNER_ROUNDSMALL:
            return ClassicFrame ? 0 : DWM_CORNER_RADIUS_SMALL_96 * Dpi / 96;
        default:
            if (Wnd->fnid == FNID_MENU)
                return 0;
            return (Wnd->style & WS_CAPTION) == WS_CAPTION && !ClassicFrame ?
                   DWM_CORNER_RADIUS_96 * Dpi / 96 : 0;
    }
}

/* dwm.exe is the ONLY compositor (Windows model — win32k tracks redirection
 * and damage, never composes). Attach enables redirection; detach or a
 * silent dwm (watchdog on g_DwmLastFrameTime, bumped by every GetFrame)
 * disables it and the desktop reverts to classic direct drawing. */
volatile BOOL          g_DwmAttached = FALSE;
volatile LONGLONG      g_DwmLastFrameTime = 0;
static volatile LONGLONG g_DwmWakePendingTime = 0;
static LONGLONG        g_DwmWatchdogLastCheck = 0;
static LONGLONG        g_DwmWatchdogStart = 0;
/* Damage wake event for dwm (referenced from dwm's handle), so dwm blocks
 * instead of polling when the desktop is idle. */
static PKEVENT         g_DwmWakeEvent = NULL;
static BOOL            g_DwmPointerComposed = FALSE;
static BOOL            g_DwmScreenMirror = FALSE;
static volatile LONG   g_ScreenReadRequest = 0;
static volatile LONG   g_ScreenReadServed = 0;
/* The last request from before a display change, which threw away the copies made for it and for older ones. */
static volatile LONG   g_ScreenReadDiscarded = 0;
static DWM_SCREEN_COPY g_ScreenCopy;
static DWM_SCREEN_COPY g_ChromeCopy;
static VOID IntCompositionDropOldChrome(VOID);
static LIST_ENTRY g_ChromeReads = { &g_ChromeReads, &g_ChromeReads };
/* Waited on with a timeout, so its wait list is touched outside the session: nonpaged pool, not session data */
static PKEVENT         g_ScreenReadEvent = NULL;
/* The attached compositor process: every DWM entry point is rejected for
 * anyone else (frame metadata + window surfaces are session-global state). */
static PEPROCESS       g_DwmProcess = NULL;
/* USER lock protects the claim tuple. Keep it separately from the published
 * HWND so forced teardown can disable presents and retry a failed release.
 * The PID is an identity already held by dxgkrnl, not a process to reopen. */
typedef struct _DWM_GPU_OUTPUT_OWNER
{
    LUID AdapterLuid;
    ULONG VidPnSourceId;
    HANDLE ProcessId;
    ULONG_PTR Window;
    ULONGLONG Generation;
} DWM_GPU_OUTPUT_OWNER;

/* One output per monitor; present paths read a slot without the USER lock, the window last. */
typedef struct _DWM_GPU_OUTPUT_SLOT
{
    volatile PVOID Window;
    volatile LONG X;
    volatile LONG Y;
    volatile LONG Width;
    volatile LONG Height;
    volatile LONG VidPnSourceId;
    ULONG Orientation; /* DMDO_ value; Width and Height are those of the scanout */
    DWM_GPU_OUTPUT_OWNER Owner;
} DWM_GPU_OUTPUT_SLOT;

static DWM_GPU_OUTPUT_SLOT g_DwmGpuOutputs[DWM_MAX_GPU_OUTPUTS];
static ULONGLONG g_DwmGpuOutputSequence;

static VOID
IntCompositionClearGpuOutputWindow(_Inout_ DWM_GPU_OUTPUT_SLOT *Slot)
{
    InterlockedExchangePointer(
        (PVOID volatile *)&Slot->Window, NULL);
    InterlockedExchange(&Slot->X, 0);
    InterlockedExchange(&Slot->Y, 0);
    InterlockedExchange(&Slot->Width, 0);
    InterlockedExchange(&Slot->Height, 0);
    InterlockedExchange(&Slot->VidPnSourceId, 0);
    Slot->Orientation = DMDO_DEFAULT;
}

static ULONG
IntCompositionDisplayOrientation(_In_opt_ PPDEVOBJ ppdev)
{
    const DEVMODEW *Mode = ppdev != NULL ? ppdev->pdmwDev : NULL;

    if (Mode == NULL || !(Mode->dmFields & DM_DISPLAYORIENTATION))
        return DMDO_DEFAULT;
    ASSERT(Mode->dmDisplayOrientation <= DISPLAY_TURN_MASK);
    return Mode->dmDisplayOrientation & DISPLAY_TURN_MASK;
}

static NTSTATUS
IntCompositionReleaseGpuOutput(_Inout_ DWM_GPU_OUTPUT_SLOT *Slot, _In_ BOOL Force)
{
    NTSTATUS Status = STATUS_SUCCESS;
    HWND OutputWindow;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Slot >= &g_DwmGpuOutputs[0] && Slot < &g_DwmGpuOutputs[DWM_MAX_GPU_OUTPUTS]);
    OutputWindow = (HWND)InterlockedCompareExchangePointer(
        (PVOID volatile *)&Slot->Window, NULL, NULL);
    if (OutputWindow == NULL && Slot->Owner.Window != 0)
        OutputWindow = (HWND)(ULONG_PTR)Slot->Owner.Window;
    if (Slot->Owner.Generation != 0)
    {
        Status = WddmBridgeSetCompositorSourceOwner(
                     &Slot->Owner.AdapterLuid,
                     Slot->Owner.VidPnSourceId,
                     Slot->Owner.ProcessId,
                     Slot->Owner.Window,
                     Slot->Owner.Generation, 0, 0, FALSE);
        /* Device/process rundown may have retired this exact generation.
         * Ownership release never acknowledges a GPU surface read. */
        if (Status == STATUS_NOT_FOUND)
            Status = STATUS_SUCCESS;
        if (NT_SUCCESS(Status))
            RtlZeroMemory(&Slot->Owner, sizeof(Slot->Owner));
    }

    if (NT_SUCCESS(Status) || Force)
    {
        IntCompositionClearGpuOutputWindow(Slot);
        if (OutputWindow != NULL)
        {
            PWND Wnd = UserGetWindowObject(OutputWindow);

            if (Wnd != NULL &&
                !(Wnd->state & WNDS_DESTROYED) &&
                !(Wnd->state2 & WNDS2_INDESTROY) &&
                (Wnd->style & WS_VISIBLE))
            {
                IntSetStyle(Wnd, 0, WS_VISIBLE);
                ASSERT(!(Wnd->style & WS_VISIBLE));
            }
        }
    }
    return Status;
}

static NTSTATUS
IntCompositionReleaseGpuOutputs(_In_ BOOL Force)
{
    NTSTATUS Status = STATUS_SUCCESS;
    NTSTATUS OutputStatus;
    ULONG Index;

    for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; ++Index)
    {
        OutputStatus = IntCompositionReleaseGpuOutput(&g_DwmGpuOutputs[Index], Force);
        if (NT_SUCCESS(Status))
            Status = OutputStatus;
    }
    return Status;
}

/* An output scans out on the VidPn source of the display holding its window. */
static NTSTATUS
IntCompositionQueryOutputSource(
    _In_ PWND Window,
    _In_ PCWSTR Device,
    _Out_ LUID *AdapterLuid,
    _Out_ ULONG *VidPnSourceId,
    _Out_ ULONG *Orientation)
{
    PMONITOR Monitor;
    PPDEVOBJ ppdev;

    Monitor = UserMonitorFromDevice(Device, &Window->rcWindow);
    if (Monitor == NULL || Monitor->hDev == NULL)
        return STATUS_NOT_FOUND;
    ppdev = (PPDEVOBJ)Monitor->hDev;
    if (ppdev->pGraphicsDevice == NULL || ppdev->pGraphicsDevice->szNtDeviceName[0] == UNICODE_NULL)
        return STATUS_NOT_FOUND;
    *Orientation = IntCompositionDisplayOrientation(ppdev);
    return D3dkmtQueryDisplayDeviceSource(ppdev->pGraphicsDevice->szNtDeviceName, AdapterLuid, VidPnSourceId);
}

static NTSTATUS
IntCompositionClaimGpuOutput(_In_ const DWM_GPU_OUTPUT *Request, _In_ PWND Window)
{
    DWM_GPU_OUTPUT_SLOT *Slot;
    DWM_GPU_OUTPUT_OWNER Owner;
    ULONG Orientation = DMDO_DEFAULT;
    NTSTATUS Status;

    ASSERT(Request->Output < DWM_MAX_GPU_OUTPUTS);
    ASSERT(UserHMGetHandle(Window) == (HWND)(ULONG_PTR)Request->Window);
    Slot = &g_DwmGpuOutputs[Request->Output];
    if (Slot->Window != NULL)
    {
        if ((ULONG_PTR)Slot->Window == (ULONG_PTR)Request->Window &&
            Slot->Width == (LONG)Request->Width &&
            Slot->Height == (LONG)Request->Height)
        {
            return STATUS_SUCCESS;
        }
        return STATUS_DEVICE_BUSY;
    }

    /* Finish an earlier forced teardown before admitting another output.
     * Its adapter/PID must remain the saved values across topology changes. */
    Status = IntCompositionReleaseGpuOutput(Slot, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    if (g_DwmGpuOutputSequence == MAXULONGLONG)
        return STATUS_INTEGER_OVERFLOW;

    RtlZeroMemory(&Owner, sizeof(Owner));
    Status = IntCompositionQueryOutputSource(Window, Request->Device, &Owner.AdapterLuid, &Owner.VidPnSourceId, &Orientation);
    if (!NT_SUCCESS(Status))
        return Status;
    Owner.ProcessId = PsGetProcessId(g_DwmProcess);
    Owner.Window = (ULONG_PTR)Request->Window;
    Owner.Generation = ++g_DwmGpuOutputSequence;
    Status = WddmBridgeSetCompositorSourceOwner(
                 &Owner.AdapterLuid, Owner.VidPnSourceId, Owner.ProcessId,
                 Owner.Window, Owner.Generation,
                 Request->Width, Request->Height, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    Slot->Owner = Owner;
    Slot->Orientation = Orientation;
    InterlockedExchange(&Slot->X, Window->rcWindow.left);
    InterlockedExchange(&Slot->Y, Window->rcWindow.top);
    InterlockedExchange(&Slot->Width, (LONG)Request->Width);
    InterlockedExchange(&Slot->Height, (LONG)Request->Height);
    InterlockedExchange(&Slot->VidPnSourceId, (LONG)Owner.VidPnSourceId);
    KeMemoryBarrier();
    InterlockedExchangePointer((PVOID volatile *)&Slot->Window,
                               (PVOID)Owner.Window);
    return STATUS_SUCCESS;
}

/* Native producers retain their GPU allocations until these events signal.
 * Keep publications independent of WND lifetime: destroying a window does
 * not finish a read from a frame which DWM has already received. */
typedef struct _DWM_DX_PUBLICATION
{
    RXGK_PRIMARY_SET Primaries;
    PKEVENT ReadyEvent;
    PEPROCESS Compositor;
    ULONG SurfaceId;
    ULONG Generation;
    ULONGLONG UpdateId;
    ULONGLONG Published;
    BOOL Retired;
    BOOL Retained;  /* DWM_DX_PUBLISH_RETAINED: released only by RELEASE */
    BOOL Scanout;   /* DWM_DX_PUBLISH_SCANOUT: the display can read it after the compositor's GPU */
    BOOL Delivered; /* reported to the compositor by GETFRAME */
    BOOL Idle;      /* not read since: released as soon as it is superseded */
} DWM_DX_PUBLICATION;

static DWM_DX_PUBLICATION g_DxPublications[2 * COMPOSITION_MAX_WINDOWS];
/* Scanout pacing event (referenced; also registered with the display path,
 * whose present timer signals it every period). */

static BOOL IntCompositionTreeHasPendingPaint(_In_ PWND Root);
static BOOL IntCompositionTreeHasOtherPendingPaint(_In_ PWND Root, _In_opt_ PWND Painted);

static BOOLEAN
IntCompositionFrameHidden(_In_ const WND_REDIRECT *Redirect)
{
    return Redirect->DxPublishedUpdateId != 0 && Redirect->DxHiddenUpdateId == Redirect->DxPublishedUpdateId;
}

static VOID
IntCompositionForgetDxDirty(_Inout_ PWND_REDIRECT Redirect)
{
    ASSERT(UserIsEnteredExclusive());
    Redirect->DxDirtyBaseId = 0;
    Redirect->DxFrameUpdateId = 0;
    Redirect->DxDirty.Count = 0;
    Redirect->DxFrameDirty.Count = 0;
}

static BOOLEAN
IntCompositionValidDxDirty(_In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    ULONG Index;

    if (Request->Dirty.Count > ARRAYSIZE(Request->Dirty.Rects))
        return FALSE;
    for (Index = 0; Index < Request->Dirty.Count; ++Index)
    {
        const RECTL *Rect = &Request->Dirty.Rects[Index];

        if (Rect->left < 0 || Rect->top < 0 || Rect->left >= Rect->right || Rect->top >= Rect->bottom ||
            (ULONG)Rect->right > Request->Info.Width || (ULONG)Rect->bottom > Request->Info.Height)
        {
            return FALSE;
        }
    }
    return TRUE;
}

static BOOLEAN
IntCompositionIsDxDirtyExact(_In_ const WND_REDIRECT *Redirect, _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const BOOLEAN Region = (Request->Flags & DWM_DX_PUBLISH_SOURCE_REGION) != 0;

    return Request->Dirty.Count != 0 && Request->UpdateId != 0 &&
           Request->UpdateId == Redirect->DxPublishedUpdateId &&
           Request->Window == Redirect->DxWindow &&
           !(Request->Flags & DWM_DX_PUBLISH_LAYER) &&
           Request->Flags == Redirect->DxFlags &&
           Request->Rotation == Redirect->DxRotation &&
           Request->ColorSpace == Redirect->DxColorSpace &&
           RtlEqualMemory(&Request->Info, &Redirect->DxInfo, sizeof(Request->Info)) &&
           (Region ? Request->SourceX : 0) == Redirect->DxSourceX &&
           (Region ? Request->SourceY : 0) == Redirect->DxSourceY &&
           (Region ? Request->SourceWidth : Request->Info.Width) == Redirect->DxSourceWidth &&
           (Region ? Request->SourceHeight : Request->Info.Height) == Redirect->DxSourceHeight;
}

static VOID
IntCompositionAddDxDirty(_Inout_ PWND_REDIRECT Redirect, _In_ const DWM_DX_DIRTY *Dirty)
{
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Dirty->Count != 0);
    ASSERT(Dirty->Count <= ARRAYSIZE(Dirty->Rects));
    for (Index = 0; Index < Dirty->Count; ++Index)
    {
        if (Redirect->DxDirtyBaseId != 0)
            DwmDxDirtyAdd(&Redirect->DxDirty, &Dirty->Rects[Index]);
        if (Redirect->DxFrameUpdateId != 0)
            DwmDxDirtyAdd(&Redirect->DxFrameDirty, &Dirty->Rects[Index]);
    }
    ASSERT(Redirect->DxDirty.Count <= ARRAYSIZE(Redirect->DxDirty.Rects));
    ASSERT(Redirect->DxFrameDirty.Count <= ARRAYSIZE(Redirect->DxFrameDirty.Rects));
}

static VOID
IntCompositionAcceptDxDirty(_Inout_ PWND_REDIRECT Redirect, _In_ ULONGLONG UpdateId)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(UpdateId != 0);
    if (Redirect->DxFrameUpdateId != UpdateId)
        return;
    ASSERT(Redirect->DxDirtyBaseId <= UpdateId);
    Redirect->DxDirty = Redirect->DxFrameDirty;
    Redirect->DxDirtyBaseId = UpdateId;
}

static VOID
IntCompositionExportDxDirty(_Inout_ PWND_REDIRECT Redirect, _In_ BOOLEAN Exact, _Inout_ PDWM_WIN Window)
{
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    Window->DxPreviousUpdateId = 0;
    RtlZeroMemory(&Window->DxDirty, sizeof(Window->DxDirty));
    if (Redirect->DxPublishedUpdateId == 0)
        return;
    if (IntCompositionFrameHidden(Redirect))
    {
        ASSERT(Window->DxUpdateId == 0 || !Exact);
        IntCompositionForgetDxDirty(Redirect);
        return;
    }
    if (Redirect->DxFrameUpdateId != Redirect->DxPublishedUpdateId)
    {
        Redirect->DxFrameUpdateId = Redirect->DxPublishedUpdateId;
        Redirect->DxFrameDirty.Count = 0;
    }
    /* TODO: map the rectangles of a rotated or scaled layer; the whole layer is refreshed */
    if (!Exact || Redirect->DxDirtyBaseId == 0 || Redirect->DxRotation > DWM_DX_ROTATION_IDENTITY ||
        Window->DxDrawWidth != Window->DxSourceWidth || Window->DxDrawHeight != Window->DxSourceHeight)
    {
        return;
    }
    ASSERT(Window->DxUpdateId == Redirect->DxPublishedUpdateId);
    ASSERT(Redirect->DxDirtyBaseId <= Window->DxUpdateId);
    ASSERT(Redirect->DxDirty.Count <= ARRAYSIZE(Redirect->DxDirty.Rects));
    for (Index = 0; Index < Redirect->DxDirty.Count; ++Index)
    {
        const RECTL Layer = {0, 0, (LONG)Window->DxDrawWidth, (LONG)Window->DxDrawHeight};
        RECTL Rect = Redirect->DxDirty.Rects[Index];

        RECTL_vOffsetRect(&Rect, -(LONG)Window->DxSourceX, -(LONG)Window->DxSourceY);
        if (RECTL_bIntersectRect(&Rect, &Rect, &Layer))
            Window->DxDirty.Rects[Window->DxDirty.Count++] = Rect;
    }
    Window->DxPreviousUpdateId = Redirect->DxDirtyBaseId;
}

static VOID
IntCompositionCompleteDxPublication(_Inout_ DWM_DX_PUBLICATION *Publication)
{
    if (Publication->SurfaceId < g_RedirectHighWater)
    {
        PWND_REDIRECT Redirect = &g_Redirects[Publication->SurfaceId].Redirect;
        if (Redirect->DxGeneration == Publication->Generation &&
            Redirect->DxPublishedUpdateId == Publication->UpdateId)
        {
            Redirect->DxConsumedUpdateId = Publication->UpdateId;
        }
    }
    KeSetEvent(Publication->ReadyEvent, IO_NO_INCREMENT, FALSE);
    ObDereferenceObject(Publication->ReadyEvent);
    if (Publication->Compositor != NULL)
        ObDereferenceObject(Publication->Compositor);
    RtlZeroMemory(Publication, sizeof(*Publication));
}

static VOID
IntCompositionDrainDxPublications(_In_ PEPROCESS Compositor)
{
    ULONG Index;
    for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
    {
        DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];
        if (Publication->ReadyEvent == NULL || Publication->Compositor != Compositor || !Publication->Retired)
            continue;
        ASSERT(!Publication->Scanout || Publication->Retained);
        if (!Publication->Scanout || Publication->Idle)
            IntCompositionCompleteDxPublication(Publication);
    }
}

/* The publication a window's DX fields currently describe, if still pending. */
static DWM_DX_PUBLICATION *
IntCompositionCurrentDxPublication(_In_ REDIRECT_ENTRY *Entry)
{
    DWM_DX_PUBLICATION *Publication;

    if (Entry->Redirect.DxPublication == 0 ||
        Entry->Redirect.DxPublication > ARRAYSIZE(g_DxPublications))
    {
        return NULL;
    }
    Publication = &g_DxPublications[Entry->Redirect.DxPublication - 1];
    if (Publication->ReadyEvent == NULL ||
        Publication->SurfaceId != (ULONG)(Entry - g_Redirects) ||
        Publication->Generation != Entry->Redirect.DxGeneration ||
        Publication->UpdateId != Entry->Redirect.DxPublishedUpdateId)
    {
        return NULL;
    }
    return Publication;
}

/* The compositor reads no frame any more. The last frame of a flip chain waits for the next compositor */
static VOID
IntCompositionOrphanDxPublications(_In_ PEPROCESS Compositor)
{
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Compositor != NULL);
    for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
    {
        DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];
        REDIRECT_ENTRY *Entry;

        if (Publication->ReadyEvent == NULL || Publication->Compositor != Compositor)
            continue;
        Entry = Publication->SurfaceId < g_RedirectHighWater ? &g_Redirects[Publication->SurfaceId] : NULL;
        if (Entry == NULL || Entry->Wnd == NULL || !(Entry->Redirect.DxFlags & DWM_DX_PUBLISH_FLIP) ||
            Publication->Retired || IntCompositionCurrentDxPublication(Entry) != Publication)
        {
            IntCompositionCompleteDxPublication(Publication);
            continue;
        }
        ASSERT(Publication->Retained);
        Publication->Compositor = NULL;
        Publication->Delivered = FALSE;
        Publication->Idle = FALSE;
        Entry->Redirect.DxConsumedUpdateId = 0;
        IntCompositionForgetDxDirty(&Entry->Redirect);
        ObDereferenceObject(Compositor);
    }
}

static BOOL
IntCompositionIsDxOrphan(_In_ REDIRECT_ENTRY *Entry)
{
    const DWM_DX_PUBLICATION *Publication = IntCompositionCurrentDxPublication(Entry);

    return Publication != NULL && Publication->Compositor == NULL;
}

static VOID
IntCompositionAdoptDxPublications(VOID)
{
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_DwmProcess != NULL);
    for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
    {
        DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];

        if (Publication->ReadyEvent == NULL || Publication->Compositor != NULL)
            continue;
        ASSERT(!Publication->Delivered);
        ASSERT(!Publication->Retired);
        ObReferenceObject(g_DwmProcess);
        Publication->Compositor = g_DwmProcess;
    }
}

/* A minimize animation shows the frame it started with, whatever is published later. */
static BOOL
IntCompositionAnimatesDxPublication(_In_ const REDIRECT_ENTRY *Entry, _In_ const DWM_DX_PUBLICATION *Publication)
{
    return Entry->AnimDxValid && Entry->AnimDxGeneration == Publication->Generation &&
           Entry->AnimDxUpdateId == Publication->UpdateId;
}

/* The publication a frame fetched now shows. */
static DWM_DX_PUBLICATION *
IntCompositionShownDxPublication(_In_ REDIRECT_ENTRY *Entry)
{
    ULONG Index;

    if (!Entry->AnimDxValid)
        return IntCompositionCurrentDxPublication(Entry);
    ASSERT(Entry->AnimFlags == DWM_ANIM_MINIMIZE);
    for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
    {
        DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];

        if (Publication->ReadyEvent != NULL && Publication->SurfaceId == (ULONG)(Entry - g_Redirects) &&
            IntCompositionAnimatesDxPublication(Entry, Publication))
        {
            return Publication;
        }
    }
    return NULL;
}

static VOID
IntCompositionEndDxAnimation(_Inout_ REDIRECT_ENTRY *Entry)
{
    DWM_DX_PUBLICATION *Publication;

    if (!Entry->AnimDxValid)
        return;
    Publication = IntCompositionShownDxPublication(Entry);
    Entry->AnimDxValid = FALSE;
    if (Publication == NULL || !Publication->Retained || Publication->Retired ||
        Publication == IntCompositionCurrentDxPublication(Entry))
    {
        return;
    }
    /* The compositor releases a replaced frame it may still read. */
    if (!Publication->Delivered || Publication->Idle)
        IntCompositionCompleteDxPublication(Publication);
}

static VOID
IntCompositionIdleDxPublication(_Inout_ DWM_DX_PUBLICATION *Publication)
{
    REDIRECT_ENTRY *Entry;

    ASSERT(Publication->Delivered);
    if (Publication->Retired)
    {
        IntCompositionCompleteDxPublication(Publication);
        return;
    }
    if (Publication->SurfaceId >= g_RedirectHighWater)
        return;
    Entry = &g_Redirects[Publication->SurfaceId];
    if (IntCompositionCurrentDxPublication(Entry) == Publication ||
        IntCompositionAnimatesDxPublication(Entry, Publication))
    {
        Publication->Idle = TRUE;
    }
    else
    {
        IntCompositionCompleteDxPublication(Publication);
    }
}

static ULONG g_DwmClosedCount;
#include "independentflip.h"

/* Wake dwm after marking damage (no-op when no dwm is attached). */
static VOID
IntCompositionDwmWake(VOID)
{
    if (g_DwmWakeEvent != NULL)
    {
        InterlockedCompareExchange64(&g_DwmWakePendingTime, (LONGLONG)KeQueryInterruptTime(), 0);
        KeSetEvent(g_DwmWakeEvent, IO_NO_INCREMENT, FALSE);
    }
}

VOID
IntCompositionPointerChanged(VOID)
{
    if (g_DwmPointerComposed)
    {
        PSYSTEM_CURSORINFO Cursor = IntGetSysCursorInfo();
        if (Cursor->CurrentCursorObject && Cursor->ShowingCursor >= 0)
        {
            ASSERT(UserIsEnteredExclusive());
            ++g_Flip.Stats.Pointers;
            if (IntFlipPointerOver(&g_Flip.Monitor))
                IntFlipEvent();
        }
        IntCompositionDwmWake();
    }
}

/* Mark the composition dirty (bFull: the whole frame) and wake dwm. */
static VOID
IntCompositionMarkDamage(_In_ BOOL bFull)
{
    if (bFull)
        InterlockedExchange(&g_CompositionFullDamage, TRUE);
    InterlockedExchange(&g_CompositionDamaged, TRUE);
    IntCompositionDwmWake();
}

static VOID
IntCompositionMarkPending(VOID)
{
    if (!InterlockedExchange(&g_CompositionDamaged, TRUE))
        IntCompositionDwmWake();
}

/* Flush waiters capture only their process's outstanding publications. The
 * USER lock protects this list and the generation/update tuples; it is never
 * held while a caller waits for dwm.exe to finish presenting. */
typedef struct _DWM_FLUSH_WAITER
{
    LIST_ENTRY Entry;
    KEVENT Event;
} DWM_FLUSH_WAITER;

typedef struct _DWM_FLUSH_TARGET
{
    PWND Wnd;
    PDESKTOP Desktop;
    ULONG SurfaceId;
    ULONG DxGeneration;
    ULONG BackGeneration;
    ULONGLONG DxUpdateId;
    ULONGLONG GdiUpdateId;
    ULONGLONG BaseUpdateId;
    BOOLEAN Back;
    BOOLEAN Foreign;
} DWM_FLUSH_TARGET;

static LIST_ENTRY g_DwmFlushWaiters = { &g_DwmFlushWaiters, &g_DwmFlushWaiters };
static DWM_CLOSED_WINDOW g_DwmClosed[DWM_MAX_CLOSED_WINDOWS];
static ULONGLONG g_DwmFrameIssued;
static ULONGLONG g_DwmFramePresented;
static ULONGLONG g_DwmFrameFinished;
/* dwm's last present found its output occluded: it pulls no frames until the output returns. */
static volatile BOOLEAN g_DwmOutputOccluded;

static VOID
IntCompositionWakeFlushWaiters(VOID)
{
    PLIST_ENTRY Entry;
    for (Entry = g_DwmFlushWaiters.Flink;
         Entry != &g_DwmFlushWaiters; Entry = Entry->Flink)
    {
        DWM_FLUSH_WAITER *Waiter = CONTAINING_RECORD(Entry, DWM_FLUSH_WAITER, Entry);
        KeSetEvent(&Waiter->Event, IO_NO_INCREMENT, FALSE);
    }
}

static VOID
IntCompositionFramePresented(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_DwmFramePresented <= g_DwmFrameIssued);
    g_DwmFramePresented = g_DwmFrameIssued;
    IntCompositionWakeFlushWaiters();
}

static VOID
IntCompositionFrameIssued(
    _In_ BOOLEAN Dirty)
{
    BOOLEAN Settled;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_DwmFramePresented <= g_DwmFrameIssued);
    Settled = g_DwmFramePresented == g_DwmFrameIssued;
    ++g_DwmFrameIssued;
    DwmScreenCopyFrameFetched(&g_ScreenCopy, Dirty);
    DwmScreenCopyFrameFetched(&g_ChromeCopy, Dirty);
    IntCompositionDropOldChrome();
    /* A frame with nothing to draw, fetched once every earlier frame was presented, is what the screen already shows */
    if (!Dirty && Settled)
        IntCompositionFramePresented();
}

NTSTATUS
IntCompositionDwmPresented(_In_ DWORD_PTR Param)
{
    if (!g_DwmAttached || PsGetCurrentProcess() != g_DwmProcess)
        return STATUS_ACCESS_DENIED;
    if (Param > DWM_PRESENTED_IDLE)
        return STATUS_INVALID_PARAMETER;
    g_DwmFrameFinished = g_DwmFrameIssued;
    if (Param == DWM_PRESENTED_IDLE)
        return STATUS_SUCCESS;
    if (Param == DWM_PRESENTED_OCCLUDED)
    {
        /* An occluded output presents nothing: the frames dwm fetched are as presented as they will be, and it is alive */
        g_DwmLastFrameTime = (LONGLONG)KeQueryInterruptTime();
        IntFlipEvent();
        g_DwmOutputOccluded = TRUE;
        IntCompositionFramePresented();
        return STATUS_SUCCESS;
    }
    IntFlipPresented(g_DwmFrameIssued);
    g_DwmOutputOccluded = FALSE;
    DwmScreenCopyFramePresented(&g_ScreenCopy);
    DwmScreenCopyFramePresented(&g_ChromeCopy);
    IntCompositionDropOldChrome();
    IntCompositionFramePresented();
    return STATUS_SUCCESS;
}

/* dwm took composition content for the frame it draws now. */
VOID
IntCompositionContentTaken(VOID)
{
    ASSERT(UserIsEnteredExclusive());
    DwmScreenCopyContentTaken(&g_ScreenCopy);
    DwmScreenCopyContentTaken(&g_ChromeCopy);
    IntCompositionDropOldChrome();
}

/* The number comes from dwm, so from user mode: only a request that win32k sent and that is still open counts. */
static BOOLEAN
IntCompositionScreenReadIsOpen(_In_ ULONG Request, _In_ LONG Served)
{
    return Request != 0 && (LONG)(Request - (ULONG)Served) > 0 &&
           (LONG)((ULONG)ReadAcquire(&g_ScreenReadRequest) - Request) >= 0;
}

/* dwm answered the readers up to this request; it reports a request more than once, and also when it has no copy. */
static VOID
IntCompositionScreenReadAnswered(_In_ ULONG Request)
{
    LONG Served, Seen;

    if (g_ScreenReadEvent == NULL)
        return;
    for (Served = ReadAcquire(&g_ScreenReadServed);; Served = Seen)
    {
        if (!IntCompositionScreenReadIsOpen(Request, Served))
            return;
        Seen = InterlockedCompareExchange(&g_ScreenReadServed, (LONG)Request, Served);
        if (Seen == Served)
            break;
    }
    KeSetEvent(g_ScreenReadEvent, IO_NO_INCREMENT, FALSE);
}

/* dwm stored a copy of the composed desktop: the readers up to its request are served. */
VOID
IntCompositionScreenReadServed(_In_ ULONG Request)
{
    if (g_ScreenReadEvent == NULL ||
        !IntCompositionScreenReadIsOpen(Request, ReadAcquire(&g_ScreenReadServed)))
        return;
    DwmScreenCopyStored(&g_ScreenCopy);
    IntCompositionScreenReadAnswered(Request);
}

static BOOLEAN
IntCompositionScreenCopyKept(VOID)
{
    ULONG Discarded = (ULONG)ReadAcquire(&g_ScreenReadDiscarded);

    return (LONG)((ULONG)ReadAcquire(&g_ScreenReadServed) - Discarded) > 0;
}

/* Zero stands for no request. */
static LONG
IntCompositionRequestScreenRead(VOID)
{
    LONG Request;

    do
        Request = InterlockedIncrement(&g_ScreenReadRequest);
    while (Request == 0);
    return Request;
}

static BOOLEAN
IntCompositionScreenCopyIsCurrent(VOID)
{
    return DwmScreenCopyIsCurrent(&g_ScreenCopy) && IntCompositionScreenCopyKept();
}

#define SNAP_SCREEN_READ_WAIT (500 * 10000ULL)

static NTSTATUS IntCompositionDwmFlushWithin(_In_ ULONGLONG MaxWait);

static VOID
IntCompositionPrepareScreenReadUnlocked(_In_ ULONGLONG MaxWait)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    PKEVENT Event;
    LONG Target;
    ULONGLONG End = 0, Now;

    if (!g_DwmScreenMirror)
    {
        UserEnterExclusive();
        (VOID)IntCompositionDwmFlush();
        UserLeave();
        return;
    }
    /* dwm's copy is current as long as it drew no newer frame and no damage waits for one; an occluded
     * output composes for the read. */
    if (g_ScreenReadEvent == NULL ||
        (IntCompositionScreenCopyIsCurrent() &&
         InterlockedCompareExchange(&g_CompositionDamaged, FALSE, FALSE) == FALSE))
        return;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Event = g_ScreenReadEvent;
    ASSERT(Event != NULL);
    Target = IntCompositionRequestScreenRead();
    IntCompositionDwmWake();
    if (MaxWait != 0)
        End = KeQueryInterruptTime() + MaxWait;
    for (;;)
    {
        ASSERT(g_ScreenReadEvent == Event);
        KeClearEvent(Event);
        if (!g_DwmAttached || !g_DwmScreenMirror)
            return;
        if ((LONG)((ULONG)g_ScreenReadServed - (ULONG)Target) >= 0)
        {
            if (IntCompositionScreenCopyKept())
                return;
            Target = IntCompositionRequestScreenRead();
            IntCompositionDwmWake();
        }
        /* The timeout only recovers a wakeup another reader's clear consumed. */
        Timeout.QuadPart = -100 * 10000LL;
        if (End != 0)
        {
            Now = KeQueryInterruptTime();
            if (Now >= End)
                return;
            if (End - Now < 100 * 10000ULL)
                Timeout.QuadPart = -(LONGLONG)(End - Now);
        }
        Status = KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, &Timeout);
        ASSERT(Status == STATUS_SUCCESS || Status == STATUS_TIMEOUT);
        DBG_UNREFERENCED_LOCAL_VARIABLE(Status);
    }
}

/* A screen read sees the drawing before it. A driver that cannot capture the composed desktop reads dwm's copy instead:
 * have dwm refresh it. The others capture the displayed picture: have dwm present what it has not shown yet. */
VOID
IntCompositionPrepareScreenRead(_In_opt_ HDC hDC)
{
    PDC pdc;
    BOOL Screen;

    if (!g_DwmAttached || hDC == NULL || ExGetPreviousMode() != UserMode || UserIsEntered() ||
        IntCompositionIsAttachedProcess())
    {
        return;
    }
    pdc = DC_LockDc(hDC);
    if (pdc == NULL)
        return;
    Screen = DC_bIsScreen(pdc);
    DC_UnlockDc(pdc);
    if (!Screen)
        return;
    UserEnterExclusive();
    IntFlipCapture();
    UserLeave();
    IntCompositionPrepareScreenReadUnlocked(0);
}

/* Kernel-mode PrintScreen (SnapWindow) runs under UserEnterExclusive(); flush or temporarily
 * drop the unnested USER lock so DWM can refresh its composed screen mirror before BitBlt. */
VOID
IntCompositionPrepareScreenReadFromSnap(_In_opt_ HDC hDC)
{
    PDC pdc;
    BOOL Screen;

    ASSERT(UserIsEnteredExclusive());
    if (!g_DwmAttached || hDC == NULL || IntCompositionIsAttachedProcess())
        return;
    pdc = DC_LockDc(hDC);
    if (pdc == NULL)
        return;
    Screen = DC_bIsScreen(pdc);
    DC_UnlockDc(pdc);
    if (!Screen)
        return;
    IntFlipCapture();
    if (!g_DwmScreenMirror)
    {
        (VOID)IntCompositionDwmFlushWithin(SNAP_SCREEN_READ_WAIT);
        return;
    }
    UserLeave();
    if (!UserIsEntered())
        IntCompositionPrepareScreenReadUnlocked(SNAP_SCREEN_READ_WAIT);
    UserEnterExclusive();
}

static BOOL IntCompositionPaintOpen(_In_ REDIRECT_ENTRY *Entry, _In_ LONGLONG Now);

/* A resized window keeps its old front until its tree has painted: no present can complete it before that paint */
static BOOL
IntCompositionFrontAwaitsPaint(_In_ REDIRECT_ENTRY *Entry)
{
    ASSERT(UserIsEnteredExclusive());
    return Entry->Wnd != NULL && Entry->Redirect.FrontHeld && IntCompositionTreeHasPendingPaint(Entry->Wnd);
}

static BOOLEAN
IntCompositionHoldRuns(_In_ PWND Desktop, _In_ ATOM Atom)
{
    ULONG Start = Atom != 0 ? (ULONG)(ULONG_PTR)UserGetProp(Desktop, Atom, FALSE) : 0;

    /* The owner's clock can run a tick ahead of this one: a start up to one hold length ahead counts as held */
    return Start != 0 && EngGetTickCount32() - Start + DWM_COMPOSITION_HOLD_MS < 2 * DWM_COMPOSITION_HOLD_MS;
}

/* A layered window has no picture until its attributes are set or it is updated: no frame presents it */
static BOOL
IntCompositionLayeredWithoutPicture(_In_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd)
{
    BYTE Alpha;
    COLORREF Key;
    DWORD Flags;

    return (Wnd->ExStyle & WS_EX_LAYERED) && !Entry->KeepsPicture &&
           !IntCompositionGetLayered(Wnd, &Alpha, &Key, &Flags);
}

static BOOLEAN
IntCompositionHeld(VOID)
{
    PWND Desktop = UserGetDesktopWindow();

    return Desktop != NULL && (IntCompositionHoldRuns(Desktop, AtomDwmCompositionHold) ||
                               IntCompositionHoldRuns(Desktop, AtomDwmShellHold));
}

static NTSTATUS
IntCompositionDwmFlushWithin(_In_ ULONGLONG MaxWait)
{
    DWM_FLUSH_TARGET *Targets;
    DWM_FLUSH_WAITER Waiter;
    ULONG Index, Count = 0;
    DWM_FLUSH_CLOCK Clock;
    ULONGLONG Frame, End = 0;
    LONGLONG Now = (LONGLONG)KeQueryInterruptTime();
    PEPROCESS Compositor;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!gbCompositionEnabled || !g_DwmAttached)
        return STATUS_DEVICE_NOT_READY;
    if (PsGetCurrentProcess() == g_DwmProcess)
        return STATUS_SUCCESS;
    /* A held composition presents nothing until its owner releases it: the held frame counts as presented */
    if (IntCompositionHeld())
        return STATUS_SUCCESS;

    Targets = ExAllocatePoolWithTag(PagedPool,
                  sizeof(*Targets) * COMPOSITION_MAX_WINDOWS, 'fwDC');
    if (Targets == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Index = 0; Index < g_RedirectHighWater; ++Index)
    {
        REDIRECT_ENTRY *Entry = &g_Redirects[Index];
        PWND_REDIRECT Redirect = &Entry->Redirect;
        PWND SourceWnd = Redirect->DxWindow ?
            UserGetWindowObject((HWND)(ULONG_PTR)Redirect->DxWindow) : Entry->Wnd;
        DWM_FLUSH_TARGET *Target = &Targets[Count];
        BOOLEAN Back;

        if (SourceWnd == NULL || SourceWnd->head.pti == NULL || IntCompositionFrontAwaitsPaint(Entry))
            continue;
        /* A frame holds only the windows of the shown desktop */
        if (SourceWnd->head.rpdesk != IntGetActiveDesktop())
            continue;
        /* GETFRAME leaves out a layered window without a picture: waiting for it would only time out */
        if (Entry->Wnd != NULL && IntCompositionLayeredWithoutPicture(Entry, Entry->Wnd))
            continue;
        /* GETFRAME does not publish a window that never drew */
        Back = Entry->Wnd != NULL && Redirect->BackDirtyValid && Redirect->psurfFront != NULL &&
               (Redirect->FrontValid || InterlockedCompareExchange(&Entry->BackingDrawn, FALSE, FALSE)) &&
               (Entry->Wnd->style & WS_VISIBLE) && !(Entry->Wnd->style & WS_MINIMIZE) &&
               !IntCompositionPaintOpen(Entry, Now);
        if (!Back && Redirect->DxPublishedUpdateId <= Redirect->DxConsumedUpdateId &&
            Redirect->GdiAdmittedUpdateId <= Redirect->GdiConsumedUpdateId)
            continue;
        Target->Wnd = Entry->Wnd;
        Target->Desktop = SourceWnd->head.rpdesk;
        Target->SurfaceId = Index;
        Target->DxGeneration = Redirect->DxGeneration;
        Target->BackGeneration = Redirect->BackGeneration;
        /* ISSUE reserves a producer slot; only UPDATE/PUBLISH queues it for
         * composition. Waiting for an issued but unpublished slot would block
         * the very thread which must publish it after DwmFlush returns. */
        Target->DxUpdateId = Redirect->DxPublishedUpdateId;
        Target->GdiUpdateId = Redirect->GdiAdmittedUpdateId;
        Target->BaseUpdateId = Redirect->BaseUpdateId;
        Target->Back = Back;
        Target->Foreign = SourceWnd->head.pti->ppi->peProcess != PsGetCurrentProcess();
        ++Count;
    }
    ASSERT(g_DwmFramePresented <= g_DwmFrameIssued);
    if (Count == 0)
    {
        BOOLEAN Pending = InterlockedCompareExchange(&g_CompositionDamaged, FALSE, FALSE) != FALSE ||
                          g_CompositionPositionDamageValid;

        /* An idle caller still needs refresh pacing, but must not make DWM
         * redraw an unchanged desktop. dwmapi handles this result without
         * inventing a new compositor publication. */
        if (g_DwmOutputOccluded || (!Pending && g_DwmFramePresented == g_DwmFrameIssued))
        {
            ExFreePoolWithTag(Targets, 'fwDC');
            return STATUS_NOT_FOUND;
        }
        /* Damage already queued, such as a moved window, reaches the screen with the next present. */
        Frame = Pending ? g_DwmFrameIssued + 1 : g_DwmFrameIssued;
    }
    else
    {
        Frame = g_DwmFrameIssued + 1;
    }
    ASSERT(Frame > g_DwmFramePresented);
    Compositor = g_DwmProcess;
    ObReferenceObject(Compositor);
    DwmFlushClockStart(&Clock, Frame, g_DwmFramePresented, KeQueryInterruptTime());
    if (MaxWait != 0)
        End = KeQueryInterruptTime() + MaxWait;
    KeInitializeEvent(&Waiter.Event, NotificationEvent, FALSE);
    InsertTailList(&g_DwmFlushWaiters, &Waiter.Entry);
    if (Count != 0)
        IntCompositionMarkDamage(FALSE);
    for (;;)
    {
        BOOLEAN Complete = g_DwmFramePresented >= Frame;
        LARGE_INTEGER Timeout;
        ULONGLONG Now;

        if (!g_DwmAttached || g_DwmProcess != Compositor)
        {
            Status = STATUS_DEVICE_NOT_READY;
            break;
        }
        /* An occluded output presents nothing: queued damage and updates wait for the output, not for this caller. */
        if (g_DwmOutputOccluded)
            break;
        for (Index = 0; Complete && Index < Count; ++Index)
        {
            DWM_FLUSH_TARGET *Target = &Targets[Index];
            PWND_REDIRECT Redirect = &g_Redirects[Target->SurfaceId].Redirect;

            ASSERT(Target->SurfaceId < g_RedirectHighWater);
            /* A window destroyed since the snapshot has nothing left to present */
            if (g_Redirects[Target->SurfaceId].Wnd != Target->Wnd)
                continue;
            if (Target->Desktop != IntGetActiveDesktop())
                continue;
            /* Another process that starts a new paint has not submitted it: waiting would tie the caller to that thread */
            if (Target->Foreign && IntCompositionPaintOpen(&g_Redirects[Target->SurfaceId], (LONGLONG)KeQueryInterruptTime()))
                continue;
            if (IntCompositionFrontAwaitsPaint(&g_Redirects[Target->SurfaceId]))
                continue;
            /* A minimize animation shows the frame it started with until it ends */
            if ((!g_Redirects[Target->SurfaceId].AnimDxValid && Redirect->DxGeneration == Target->DxGeneration &&
                 Redirect->DxConsumedUpdateId < Target->DxUpdateId) ||
                (Redirect->BackGeneration == Target->BackGeneration &&
                 Redirect->GdiConsumedUpdateId < Target->GdiUpdateId) ||
                (Target->Back && Redirect->BackGeneration == Target->BackGeneration &&
                 (Redirect->BaseUpdateId == Target->BaseUpdateId ||
                  g_DwmFramePresented < Redirect->BasePublishedFrame)))
                Complete = FALSE;
        }
        if (Complete)
            break;
        Now = KeQueryInterruptTime();
        if (DwmFlushClockExpired(&Clock, g_DwmFrameIssued, g_DwmFramePresented, Now) || (End != 0 && Now >= End))
        {
            Status = STATUS_TIMEOUT;
            break;
        }
        ASSERT(Now < Clock.Deadline);
        Timeout.QuadPart = -(LONGLONG)(((End != 0 && End < Clock.Deadline) ? End : Clock.Deadline) - Now);
        KeClearEvent(&Waiter.Event);
        UserLeave();
        Status = KeWaitForSingleObject(&Waiter.Event, WrUserRequest, KernelMode, FALSE, &Timeout);
        UserEnterExclusive();
        if (!NT_SUCCESS(Status))
            break;
        Status = STATUS_SUCCESS;
    }
    RemoveEntryList(&Waiter.Entry);
    ObDereferenceObject(Compositor);
    ExFreePoolWithTag(Targets, 'fwDC');
    return Status;
}

NTSTATUS
IntCompositionDwmFlush(VOID)
{
    return IntCompositionDwmFlushWithin(0);
}

static BOOL
IntCompositionAccumulatePositionDamage(_In_ const RECTL *Rect)
{
    if (Rect == NULL || Rect->left >= Rect->right || Rect->top >= Rect->bottom)
        return FALSE;

    if (g_CompositionPositionDamageValid)
    {
        RECTL_bUnionRect(&g_CompositionPositionDamage,
                         &g_CompositionPositionDamage,
                         (PRECTL)Rect);
    }
    else
    {
        g_CompositionPositionDamage = *Rect;
        g_CompositionPositionDamageValid = TRUE;
    }

    return TRUE;
}

static BOOL
IntCompositionHeldRect(_In_ const WND_REDIRECT *Redirect,
                       _In_ const RECTL *Window, _Out_ PRECTL Held)
{
    if (!Redirect->FrontHeld || Redirect->FrontScaled)
        return FALSE;

    Held->left = Window->left + Redirect->FrontOffset.x;
    Held->top = Window->top + Redirect->FrontOffset.y;
    Held->right = Held->left + Redirect->FrontCx;
    Held->bottom = Held->top + Redirect->FrontCy;
    return TRUE;
}

static BOOL
IntCompositionDamageHeld(_In_ const WND_REDIRECT *Redirect, _In_ const RECTL *Window)
{
    RECTL Held;

    return IntCompositionHeldRect(Redirect, Window, &Held) &&
           IntCompositionAccumulatePositionDamage(&Held);
}

static VOID IntCompositionCancelAnimation(_Inout_ REDIRECT_ENTRY *Entry);

/* A DX publication replaces client content in its own shared allocation.
 * Recompose its bounds without republishing the unchanged GDI BACK surface.
 * Keep pending GDI damage intact and initialize FRONT on the first frame.
 * Called under the same exclusive USER lock as GETFRAME. */
static VOID
IntCompositionDamageDxPublication(_Inout_ REDIRECT_ENTRY *Entry,
                                  _In_ PWND TopWnd)
{
    IntCompositionDamageHeld(&Entry->Redirect, (PRECTL)&TopWnd->rcWindow);
    if (!Entry->Redirect.FrontValid ||
        !IntCompositionAccumulatePositionDamage((PRECTL)&TopWnd->rcWindow))
    {
        Entry->Damaged = TRUE;
    }
    IntCompositionMarkDamage(FALSE);
}

/* Hold the display PDEV across direct surface access. The same lock guards
 * normal GDI draws and pointer exclusion, so BACK snapshots cannot race a
 * writer or a software-cursor update. */
static PPDEVOBJ
IntCompositionReferenceDevice(VOID)
{
    PDC pdcScreen;
    PPDEVOBJ ppdev;

    if (ScreenDeviceContext == NULL)
        return NULL;

    pdcScreen = DC_LockDc(ScreenDeviceContext);
    if (pdcScreen == NULL)
        return NULL;

    ppdev = pdcScreen->ppdev;
    if (ppdev != NULL)
        PDEVOBJ_vReference(ppdev);
    DC_UnlockDc(pdcScreen);

    return ppdev;
}

static PPDEVOBJ
IntCompositionLockDevice(VOID)
{
    PPDEVOBJ ppdev = IntCompositionReferenceDevice();

    if (ppdev != NULL)
        EngAcquireSemaphore(ppdev->hsemDevLock);
    return ppdev;
}

static VOID
IntCompositionUnlockDevice(_In_opt_ PPDEVOBJ ppdev)
{
    if (ppdev == NULL)
        return;
    EngReleaseSemaphore(ppdev->hsemDevLock);
    PDEVOBJ_vRelease(ppdev);
}

static VOID
IntCompositionDereferenceDevice(_In_opt_ PPDEVOBJ ppdev)
{
    if (ppdev != NULL)
        PDEVOBJ_vRelease(ppdev);
}

static VOID
IntCompositionUpdateCursorSuppression(_In_ BOOL Composed)
{
    PPDEVOBJ ppdev;
    HDC hdcScreen;
    PSYSTEM_CURSORINFO CurInfo;
    LONG Suppress = Composed ? 1 : 0;

    ASSERT(UserIsEnteredExclusive());
    if (g_DwmPointerComposed == Composed)
        return;
    g_DwmPointerComposed = Composed;

    ppdev = IntCompositionLockDevice();
    if (ppdev != NULL)
    {
        if (ppdev->DriverFunctions.Escape != NULL && ppdev->pSurface != NULL)
        {
            ppdev->DriverFunctions.Escape(&ppdev->pSurface->SurfObj,
                                          CDD_ESCAPE_SUPPRESS_CURSOR,
                                          sizeof(Suppress),
                                          &Suppress,
                                          0,
                                          NULL);
        }
        IntCompositionUnlockDevice(ppdev);
    }

    hdcScreen = IntGetScreenDC();
    CurInfo = IntGetSysCursorInfo();
    if (hdcScreen != NULL && CurInfo != NULL && CurInfo->CurrentCursorObject != NULL &&
        CurInfo->ShowingCursor >= 0)
        IntSetPointerShape(hdcScreen, CurInfo->CurrentCursorObject);
}

/*
 * OpenGL (pixel-format) top-level windows: the SW OpenGL implementation holds
 * its window DC (fb->Hdc) across frames and presents via SetDIBitsToDevice on
 * it, so that DC must stay redirected across DceReleaseDC. Entries are cleared
 * on window destroy so a recycled PWND is never misclassified.
 */
#define COMPOSITION_MAX_GL 32
static PWND g_GlWindows[COMPOSITION_MAX_GL];

BOOL
IntCompositionIsEnabled(VOID)
{
    return gbCompositionEnabled;
}

BOOLEAN
IntCompositionIsDwmAttached(VOID)
{
    return gbCompositionEnabled && g_DwmAttached;
}

/* co_UserFreeWindow retires redirection before its WM_NCDESTROY callback, so
 * a window in destruction must never be registered again. */
static BOOL
IntCompositionIsDying(_In_ PWND Wnd)
{
    return (Wnd->state & WNDS_DESTROYED) || (Wnd->state2 & WNDS2_INDESTROY);
}

static PWND
IntCompositionTopLevel(_In_ PWND Wnd)
{
    PWND ancestor = Wnd, desktop = (Wnd != NULL) ? co_GetDesktopWindow(Wnd) : NULL;

    if (Wnd == NULL || desktop == NULL || IntCompositionIsDying(Wnd))
        return NULL;

    while (ancestor->spwndParent != NULL && ancestor->spwndParent != desktop)
    {
        ancestor = ancestor->spwndParent;
        if (IntCompositionIsDying(ancestor))
            return NULL;
    }
    return ancestor;
}

BOOL
IntCompositionHasNoRedirectionBitmap(_In_ PWND TopWnd)
{
    ASSERT(TopWnd != NULL);
    return (TopWnd->ExStyle & WS_EX_NOREDIRECTIONBITMAP) != 0;
}

static REDIRECT_ENTRY *
IntCompositionFind(_In_ PWND Wnd)
{
    ULONG i;
    if (Wnd == NULL)
        return NULL;
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_RedirectWnds[i] == Wnd)
            return &g_Redirects[i];
    }
    return NULL;
}

static REDIRECT_ENTRY *
IntCompositionAlloc(_In_ PWND Wnd)
{
    ULONG i;

    /* No later destroy hook would remove a dying window's entry */
    if (Wnd == NULL || Wnd->head.pti == NULL || IntCompositionIsDying(Wnd))
        return NULL;

    for (i = 0; i < COMPOSITION_MAX_WINDOWS; i++)
    {
        if (g_Redirects[i].Wnd == NULL)
        {
            ASSERT(g_Redirects[i].PulledFrontSection == NULL);
            RtlZeroMemory(&g_Redirects[i], sizeof(REDIRECT_ENTRY));
            g_Redirects[i].Wnd = Wnd;
            g_RedirectWnds[i] = Wnd;
            if (i >= g_RedirectHighWater)
                g_RedirectHighWater = i + 1;
            return &g_Redirects[i];
        }
    }
    return NULL;
}

static REDIRECT_ENTRY *
IntCompositionFindChildLayer(_In_ PWND Wnd)
{
    ULONG i;

    ASSERT(Wnd != NULL);
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_ChildLayerWnds[i] == Wnd)
            return &g_Redirects[i];
    }
    return NULL;
}

/* A top-level window never takes the last free surfaces, so the children of another one still get theirs */
static BOOL
IntCompositionMayAddChildLayer(_In_ PWND Wnd)
{
    PWND TopWnd = IntCompositionTopLevel(Wnd);
    ULONG i, Count = 0, Own = 0;

    if (TopWnd == NULL)
        return FALSE;
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_ChildLayerWnds[i] == NULL)
            continue;
        Count++;
        if (IntCompositionTopLevel(g_ChildLayerWnds[i]) == TopWnd)
            Own++;
    }
    ASSERT(Own <= Count);
    ASSERT(Count <= COMPOSITION_MAX_CHILD_LAYERS);
    return Own < COMPOSITION_MAX_CHILD_LAYERS - Count;
}

static REDIRECT_ENTRY *
IntCompositionAllocChildLayer(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *Layer;

    if (!IntCompositionMayAddChildLayer(Wnd))
        return NULL;
    Layer = IntCompositionAlloc(Wnd);
    if (Layer != NULL)
    {
        g_RedirectWnds[Layer - g_Redirects] = NULL;
        g_ChildLayerWnds[Layer - g_Redirects] = Wnd;
    }
    return Layer;
}

static BOOL
IntCompositionHasPublishedChildLayer(_In_ PWND TopWnd)
{
    ULONG i;

    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_ChildLayerWnds[i] != NULL && g_Redirects[i].Redirect.DxGlobalShare != 0 &&
            g_Redirects[i].Redirect.DxPublishedUpdateId != 0 &&
            IntCompositionTopLevel(g_ChildLayerWnds[i]) == TopWnd)
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Whether dwm gets the window with a frame */
static BOOL
IntCompositionHasPicture(_In_opt_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd)
{
    ULONG Targets = IntDCompositionQueryWindowTargets(Wnd);

    if (Entry == NULL)
        return Targets != 0;
    if (IntCompositionLayeredWithoutPicture(Entry, Wnd))
        return FALSE;
    if (!IntCompositionHasNoRedirectionBitmap(Wnd))
        return Entry->Redirect.cx > 0 && Entry->Redirect.cy > 0;
    return Wnd->rcWindow.right > Wnd->rcWindow.left && Wnd->rcWindow.bottom > Wnd->rcWindow.top &&
           (Targets != 0 || IntCompositionWindowHasFrame(Wnd) || (Entry->BlurFlags & DWM_BLUR_ENABLE) != 0 ||
            IntCompositionEffectiveBackdropType(Wnd) != 0 || IntCompositionHasPublishedChildLayer(Wnd) ||
            (Entry->Redirect.DxGlobalShare != 0 && Entry->Redirect.DxPublishedUpdateId != 0));
}

/* The published front holds everything that was merged into the backing */
static VOID
IntCompositionHideMergedFrames(_Inout_ REDIRECT_ENTRY *Top)
{
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Top->Wnd != NULL);
    Top->Redirect.DxHiddenUpdateId = Top->Redirect.DxMergedUpdateId;
    for (Index = 0; Index < g_RedirectHighWater; ++Index)
    {
        if (g_ChildLayerWnds[Index] != NULL && g_Redirects[Index].Redirect.DxTopWnd == Top->Wnd)
            g_Redirects[Index].Redirect.DxHiddenUpdateId = g_Redirects[Index].Redirect.DxMergedUpdateId;
    }
}

static VOID
IntCompositionFreeBlur(_Inout_ REDIRECT_ENTRY *Entry)
{
    if (Entry->BlurRects != NULL)
        ExFreePoolWithTag(Entry->BlurRects, 'rBwD');
    Entry->BlurRects = NULL;
    Entry->BlurRectCount = 0;
    Entry->BlurFlags = 0;
}

static BOOL
IntCompositionIsTopLevel(_In_ PWND Wnd)
{
    if (Wnd == NULL || Wnd->head.pti == NULL || IntCompositionIsDying(Wnd))
        return FALSE;
    /* The registered fullscreen OpenGL window is DWM's final GPU scanout
     * carrier.  Redirecting or returning it in GETFRAME would make DWM
     * compose its own previous output and can also force the ICD back through
     * a CPU/GDI present. */
    if (IntCompositionOwnsWindow(Wnd))
        return FALSE;
    /* Top-level: parent is the desktop. */
    if (Wnd->spwndParent == NULL || Wnd->spwndParent != co_GetDesktopWindow(Wnd))
        return FALSE;
    /* The desktop window itself is the composition backdrop, not a layer. */
    if (Wnd == co_GetDesktopWindow(Wnd))
        return FALSE;
    return TRUE;
}

/* A window is composited only if it is a visible top-level window. */
static BOOL
IntCompositionIsCompositable(_In_ PWND Wnd)
{
    return IntCompositionIsTopLevel(Wnd) && (Wnd->style & WS_VISIBLE) != 0;
}

static BOOL
IntCompositionMayPresent(_In_ PWND Wnd, _In_ PPROCESSINFO Presenter, _In_ ULONG Flags)
{
    PPROCESSINFO Owner = Wnd->head.pti->ppi;

    ASSERT(UserIsEnteredExclusive());
    if (Owner == Presenter)
        return TRUE;
    if (Wnd->head.rpdesk != gptiCurrent->rpdesk)
        return FALSE;
    return !(Flags & DWM_DX_PUBLISH_FLIP) ||
           IntGetProcessIntegrity(Presenter->peProcess) >= IntGetProcessIntegrity(Owner->peProcess);
}

static VOID
IntCompositionFreeDxSurface(_Inout_ PWND_REDIRECT r)
{
    if (r->DxWindow && r->DxWindow == g_Flip.Window)
        IntFlipEvent();
    if (r->DxReadyEvent != NULL && (r->DxFlags & DWM_DX_PUBLISH_RETAINED))
    {
        REDIRECT_ENTRY *Entry = CONTAINING_RECORD(r, REDIRECT_ENTRY, Redirect);
        ULONG SurfaceId = (ULONG)(Entry - g_Redirects);
        ULONG Index;

        /* The compositor may still hold retained frames of this surface.
         * GETFRAME releases them once its earlier reads are complete, and
         * the compositor those that the display may still show. */
        for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
        {
            DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];
            if (Publication->ReadyEvent != NULL && Publication->Retained &&
                Publication->SurfaceId == SurfaceId)
            {
                if (Publication->Delivered)
                {
                    Publication->Retired = TRUE;
                    IntCompositionMarkPending();
                }
                else
                {
                    IntCompositionCompleteDxPublication(Publication);
                }
            }
        }
        ObDereferenceObject(r->DxReadyEvent);
        r->DxReadyEvent = NULL;
    }
    else if (r->DxReadyEvent != NULL)
    {
        if (r->DxInfo.Version == DWM_DX_SURFACE_INFO_VERSION_GPU &&
            r->DxPublishedUpdateId > r->DxConsumedUpdateId)
        {
            ULONG Index;
            for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
            {
                DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];
                if (Publication->ReadyEvent == r->DxReadyEvent &&
                    Publication->Generation == r->DxGeneration &&
                    Publication->UpdateId == r->DxPublishedUpdateId)
                {
                    Publication->Retired = TRUE;
                    IntCompositionMarkPending();
                    break;
                }
            }
        }
        else
            KeSetEvent(r->DxReadyEvent, IO_NO_INCREMENT, FALSE);
        ObDereferenceObject(r->DxReadyEvent);
        r->DxReadyEvent = NULL;
    }
    r->DxGlobalShare = 0;
    r->DxGeneration = 0;
    RtlZeroMemory(&r->DxAdapterLuid, sizeof(r->DxAdapterLuid));
    r->DxWindow = 0;
    r->DxProcess = NULL;
    r->DxFlags = 0;
    r->DxSourceX = 0;
    r->DxSourceY = 0;
    r->DxSourceWidth = 0;
    r->DxSourceHeight = 0;
    r->DxRotation = 0;
    r->DxColorSpace = 0;
    r->DxClientX = 0;
    r->DxClientY = 0;
    r->DxLayerX = 0;
    r->DxLayerY = 0;
    RtlZeroMemory(&r->DxLayerClip, sizeof(r->DxLayerClip));
    r->DxFrameWidth = 0;
    r->DxFrameHeight = 0;
    r->DxShownStamp = 0;
    r->DxPublication = 0;
    r->DxIssuedUpdateId = 0;
    r->DxPublishedUpdateId = 0;
    r->DxConsumedUpdateId = 0;
    r->DxMergedUpdateId = 0;
    r->DxHiddenUpdateId = 0;
    r->DxDirectPresents = 0;
    r->DxDirectLinger = 0;
    r->DxDirectWriter = NULL;
    IntCompositionForgetDxDirty(r);
    RtlZeroMemory(&r->DxInfo, sizeof(r->DxInfo));
}

static VOID
IntCompositionFreeSurface(_Inout_ PWND_REDIRECT r, _In_ BOOL PreserveDx)
{
    if (!PreserveDx)
        IntCompositionFreeDxSurface(r);
    /* Bitmap deletion defers unmapping until the last surface reference is
     * released. A DC may still select the old backing during a resize. */
    if (r->psurf != NULL)
    {
        SURFACE_ShareUnlockSurface(r->psurf);
        r->psurf = NULL;
    }
    if (r->hbmp != NULL)
    {
        /* PUBLIC bitmaps: GreDeleteObject refuses them, EngDeleteSurface not. */
        EngDeleteSurface((HSURF)r->hbmp);
        r->hbmp = NULL;
    }
    r->BackView = NULL;
    if (r->BackSection != NULL)
    {
        ObDereferenceObject(r->BackSection);
        r->BackSection = NULL;
    }
    if (r->psurfFront != NULL)
    {
        SURFACE_ShareUnlockSurface(r->psurfFront);
        r->psurfFront = NULL;
    }
    if (r->hbmpFront != NULL)
    {
        EngDeleteSurface((HSURF)r->hbmpFront);
        r->hbmpFront = NULL;
    }
    /* DWM's independent view remains valid until it notices the Generation
     * change and remaps. The bitmap owns the kernel view. */
    r->FrontView = NULL;
    if (r->FrontSection != NULL)
    {
        ObDereferenceObject(r->FrontSection);
        r->FrontSection = NULL;
    }
    r->BackViewSize = 0;
    r->BackGlobalShare = 0;
    r->FrontViewSize = 0;
    r->FrontGlobalShare = 0;
    r->BaseGeneration = 0;
    r->BaseUpdateId = 0;
    r->BasePreviousUpdateId = 0;
    r->BasePublishedFrame = 0;
    RECTL_vSetEmptyRect(&r->BaseDirtyRect);
    RECTL_vSetEmptyRect(&r->BackDirtyRect);
    r->BackDirtyValid = FALSE;
    r->FrontValid = FALSE;
    r->GdiIssuedUpdateId = 0;
    r->GdiAdmittedUpdateId = 0;
    r->GdiPublishedUpdateId = 0;
    r->GdiConsumedUpdateId = 0;
    r->cx = r->cy = 0;
    r->FrontCx = r->FrontCy = 0;
    r->FrontHeld = FALSE;
    r->FrontScaled = FALSE;
    r->FrontOffset.x = r->FrontOffset.y = 0;
}

/* Without a compositor an entry only holds the last frame of a flip chain */
static BOOL
IntCompositionKeepOrphan(_Inout_ REDIRECT_ENTRY *Entry)
{
    WND_REDIRECT Frame;
    PWND Wnd = Entry->Wnd;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(!gbCompositionEnabled);
    ASSERT(Wnd != NULL);
    if (!IntCompositionIsDxOrphan(Entry))
        return FALSE;
    IntCompositionFreeSurface(&Entry->Redirect, TRUE);
    IntCompositionFreeBlur(Entry);
    IntCompositionReleasePulledFront(Entry);
    Frame = Entry->Redirect;
    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->Wnd = Wnd;
    Entry->Redirect = Frame;
    ASSERT(Entry->Redirect.psurf == NULL);
    ASSERT(IntCompositionIsDxOrphan(Entry));
    return TRUE;
}

static VOID
IntCompositionRetireEntry(_Inout_ REDIRECT_ENTRY *Entry)
{
    if (IntCompositionKeepOrphan(Entry))
        return;
    IntCompositionFreeSurface(&Entry->Redirect, FALSE);
    IntCompositionFreeBlur(Entry);
    IntCompositionReleasePulledFront(Entry);
    Entry->Wnd = NULL;
    g_RedirectWnds[Entry - g_Redirects] = NULL;
}

#if DBG
static BOOL
IntCompositionFrontStateAbsent(_In_ const WND_REDIRECT *r)
{
    return r->psurfFront == NULL && r->hbmpFront == NULL &&
           r->FrontSection == NULL && r->FrontView == NULL &&
           r->FrontGlobalShare == 0 && r->Generation == 0 &&
           r->BaseGeneration == 0 && r->BaseUpdateId == 0 &&
           r->BasePreviousUpdateId == 0 && !r->FrontValid &&
           !r->FrontHeld;
}
#endif

#define DWM_DX_LAYER_COORDINATE_LIMIT 0x1000000
#define DWM_DX_LAYER_DIMENSION_LIMIT 16384

static BOOL
IntCompositionGetBufferSize(
    _In_ LONG cx,
    _In_ LONG cy,
    _Out_ PULONG pStride,
    _Out_ PULONG pBytes)
{
    ULONG Stride;

    if (cx <= 0 || cy <= 0 || cx > DWM_DX_LAYER_DIMENSION_LIMIT || cy > DWM_DX_LAYER_DIMENSION_LIMIT)
        return FALSE;

    Stride = (ULONG)cx * sizeof(ULONG);
    if ((ULONG)cy > MAXULONG / Stride)
        return FALSE;

    *pStride = Stride;
    *pBytes = Stride * (ULONG)cy;
    return TRUE;
}

/* Monotonic FRONT generation: a (slot, generation) pair never repeats, so
 * dwm's mapped-view cache can never alias a recycled surface. */
static ULONG g_FrontGeneration = 0;
static ULONGLONG g_DxUpdateSequence = 0;
static ULONGLONG g_GdiUpdateSequence = 0;
static ULONGLONG g_BaseUpdateSequence = 0;

static BOOL
IntCompositionDeviceBuffers(VOID)
{
    ULONG Index;

    for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; ++Index)
    {
        if (InterlockedCompareExchangePointer(
                (PVOID volatile *)&g_DwmGpuOutputs[Index].Window, NULL, NULL) != NULL)
            return TRUE;
    }
    return FALSE;
}

static VOID
IntCompositionExpandVirtualClientDamage(_In_ const WND_REDIRECT *Redirect,
                                        _In_ const RECTL *Client,
                                        _Inout_ PRECTL Bounds)
{
    LONG ClientW = Client->right - Client->left;
    LONG ClientH = Client->bottom - Client->top;
    RECTL SrcClient, Overlap, Scaled;

    if (!Redirect->Virtual || Redirect->FrontClientLogCx <= 0 || Redirect->FrontClientLogCy <= 0 ||
        ClientW <= 0 || ClientH <= 0)
        return;

    SrcClient.left = Client->left;
    SrcClient.top = Client->top;
    SrcClient.right = Client->left + Redirect->FrontClientLogCx;
    SrcClient.bottom = Client->top + Redirect->FrontClientLogCy;
    if (!RECTL_bIntersectRect(&Overlap, Bounds, &SrcClient))
        return;

    Scaled.left = Client->left +
                  (LONG)(((LONGLONG)(Overlap.left - Client->left) * ClientW) / Redirect->FrontClientLogCx) - 1;
    Scaled.top = Client->top +
                 (LONG)(((LONGLONG)(Overlap.top - Client->top) * ClientH) / Redirect->FrontClientLogCy) - 1;
    Scaled.right = Client->left +
                   (LONG)(((LONGLONG)(Overlap.right - Client->left) * ClientW + Redirect->FrontClientLogCx - 1) /
                          Redirect->FrontClientLogCx) + 1;
    Scaled.bottom = Client->top +
                    (LONG)(((LONGLONG)(Overlap.bottom - Client->top) * ClientH + Redirect->FrontClientLogCy - 1) /
                           Redirect->FrontClientLogCy) + 1;
    Scaled.left = max(Scaled.left, Client->left);
    Scaled.top = max(Scaled.top, Client->top);
    Scaled.right = min(Scaled.right, Client->right);
    Scaled.bottom = min(Scaled.bottom, Client->bottom);
    RECTL_bUnionRect(Bounds, Bounds, &Scaled);
}

static PSURFACE
IntCompositionCreateDisplayBitmap(_In_ PPDEVOBJ ppdev, _In_ LONG cx, _In_ LONG cy,
                                  _In_ ULONG Stride, _In_ ULONG Bytes,
                                  _Out_ HBITMAP *phbmp, _Out_ PULONG pGlobalShare)
{
    SIZEL Size = {cx, cy};
    HANDLE SharedSurface = NULL;
    HBITMAP hbmp;
    PSURFACE psurf;

    if (ppdev->DriverFunctions.CreateDeviceBitmapEx == NULL)
        return NULL;

    hbmp = ppdev->DriverFunctions.CreateDeviceBitmapEx(
        ppdev->dhpdev, Size, BMF_32BPP, CDBEX_REDIRECTION, NULL,
        DWM_DX_FORMAT_B8G8R8A8_UNORM,
#if (NTDDI_VERSION >= NTDDI_WIN8)
        0,
#endif
        &SharedSurface);
    if (hbmp == NULL)
        return NULL;
    if (SharedSurface != NULL)
    {
        psurf = SURFACE_ShareLockSurface(hbmp);
        if (psurf != NULL && psurf->SurfObj.pvScan0 != NULL &&
            psurf->SurfObj.lDelta >= (LONG)Stride &&
            psurf->SurfObj.cjBits >= Bytes)
        {
            *phbmp = hbmp;
            *pGlobalShare = (ULONG)(ULONG_PTR)SharedSurface;
            return psurf;
        }
        if (psurf != NULL)
            SURFACE_ShareUnlockSurface(psurf);
    }
    EngDeleteSurface((HSURF)hbmp);
    return NULL;
}

/* The combined driver of several displays creates no shared bitmaps; the driver of the main display does, or that
 * of another display when the main one has no GPU. */
static PSURFACE
IntCompositionCreateDeviceBitmap(_In_ LONG cx, _In_ LONG cy,
                                 _In_ ULONG Stride, _In_ ULONG Bytes,
                                 _Out_ HBITMAP *phbmp, _Out_ PULONG pGlobalShare)
{
    PPDEVOBJ ppdev = IntCompositionReferenceDevice();
    PPDEVOBJ ppdevMain, ppdevDisplay;
    PSURFACE psurf = NULL;
    ULONG i;

    ASSERT(UserIsEntered());
    if (ppdev == NULL)
        return NULL;
    if (gpmdev == NULL || ppdev != gpmdev->ppdevGlobal ||
        ppdev->DriverFunctions.CreateDeviceBitmapEx != NULL)
    {
        psurf = IntCompositionCreateDisplayBitmap(ppdev, cx, cy, Stride, Bytes, phbmp, pGlobalShare);
    }
    else
    {
        ppdevMain = MultiPrimaryDisplay(gpmdev);
        ASSERT(ppdevMain != NULL);
        for (i = 0; psurf == NULL && i <= gpmdev->cDev; i++)
        {
            ppdevDisplay = i == 0 ? ppdevMain : gpmdev->dev[i - 1].ppdev;
            if ((i != 0 && ppdevDisplay == ppdevMain) || (ppdevDisplay->flFlags & PDEV_DISABLED))
                continue;
            psurf = IntCompositionCreateDisplayBitmap(ppdevDisplay, cx, cy, Stride, Bytes, phbmp, pGlobalShare);
        }
    }
    IntCompositionDereferenceDevice(ppdev);
    return psurf;
}

/* FRONT buffer over a pageable section: win32k keeps a system-space view the
 * GDI surface wraps; dwm maps the same section read-only in user space and
 * composes straight from it — no per-frame pixel copies out of the kernel. */
static PSURFACE
IntCompositionCreateSharedBuffer(_In_ LONG cx, _In_ LONG cy,
                                 _In_ BOOL DeviceBacked,
                                 _Out_ HBITMAP *phbmp,
                                 _Out_ PVOID *ppSection,
                                 _Out_ PVOID *ppView,
                                 _Out_ SIZE_T *pcbView,
                                 _Out_ PULONG pGlobalShare)
{
    LARGE_INTEGER liSize;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE hSection;
    PVOID pSection = NULL, pView = NULL;
    SIZE_T cbView;
    PSURFACE psurf;
    HBITMAP hbmp;
    ULONG Stride, Bytes;
    NTSTATUS Status;

    *phbmp = NULL;
    *ppSection = NULL;
    *ppView = NULL;
    *pcbView = 0;
    *pGlobalShare = 0;

    if (!IntCompositionGetBufferSize(cx, cy, &Stride, &Bytes))
        return NULL;

    if (DeviceBacked)
    {
        psurf = IntCompositionCreateDeviceBitmap(cx, cy, Stride, Bytes, phbmp, pGlobalShare);
        if (psurf != NULL)
            return psurf;
    }

    liSize.QuadPart = Bytes;
    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(&hSection, SECTION_ALL_ACCESS, &ObjectAttributes, &liSize, PAGE_READWRITE, SEC_COMMIT, NULL);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = ObReferenceObjectByHandle(hSection, SECTION_ALL_ACCESS, MmSectionObjectType, KernelMode, &pSection, NULL);
    ZwClose(hSection);
    if (!NT_SUCCESS(Status))
        return NULL;

    cbView = (SIZE_T)liSize.QuadPart;
    Status = MmMapViewInSystemSpace(pSection, &pView, &cbView);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(pSection);
        return NULL;
    }

    RtlZeroMemory(pView, (SIZE_T)liSize.QuadPart);

    hbmp = GreCreateBitmapEx((ULONG)cx, (ULONG)cy, Stride, BMF_32BPP, BMF_TOPDOWN | BMF_NOZEROINIT, Bytes, pView, 0);
    if (hbmp == NULL)
    {
        MmUnmapViewInSystemSpace(pView);
        ObDereferenceObject(pSection);
        return NULL;
    }
    GreSetBitmapOwner(hbmp, GDI_OBJ_HMGR_PUBLIC);

    psurf = SURFACE_ShareLockSurface(hbmp);
    if (psurf == NULL)
    {
        EngDeleteSurface((HSURF)hbmp);
        MmUnmapViewInSystemSpace(pView);
        ObDereferenceObject(pSection);
        return NULL;
    }

    /* Transfer the view to SURFACE_vCleanup only after creation succeeds.
     * DC references must keep the pixels mapped after EngDeleteSurface. */
    psurf->SurfObj.fjBitmap |= BMF_KMSECTION;

    *phbmp = hbmp;
    *ppSection = pSection;
    *ppView = pView;
    *pcbView = cbView;
    return psurf;
}

/* Ensure the window has back+front buffers matching its current window size.
 * On resize the old content is preserved (top-left aligned): a shrink issues
 * no WM_PAINT (everything stayed valid), so discarding the old bits would
 * present a black window. */
static PSURFACE
IntCompositionEnsureSurface(_In_ PWND Wnd, _Inout_ PWND_REDIRECT r)
{
    LONG cx = Wnd->rcWindow.right - Wnd->rcWindow.left;
    LONG cy = Wnd->rcWindow.bottom - Wnd->rcWindow.top;
    BOOL Virtual = UserDpiIsVirtualWindow(Wnd);
    LONG BackCx = cx, BackCy = cy;
    LONG ClientLogCx = 0, ClientLogCy = 0;
    PSURFACE psurfNew, psurfNewFront = NULL;
    HBITMAP hbmpNew, hbmpNewFront = NULL;
    PVOID pBackSectionNew = NULL, pBackViewNew = NULL;
    PVOID pFrontSectionNew = NULL, pFrontViewNew = NULL;
    SIZE_T cbBackViewNew = 0, cbFrontViewNew = 0;
    ULONG BackGlobalShareNew = 0, FrontGlobalShareNew = 0;
    RECTL rcCopy;
    POINTL ptZero = {0, 0};
    PPDEVOBJ ppdev = NULL;
    ULONG Stride, Bytes;
    WND_REDIRECT Old;
    BOOL bHold;
    BOOL NoRedirection = IntCompositionHasNoRedirectionBitmap(Wnd);

    ASSERT(!NoRedirection || IntCompositionFrontStateAbsent(r));

    if ((Wnd->style & WS_MINIMIZE) && r->psurf != NULL)
        return r->psurf;

    r->rcClient.left = max(Wnd->rcClient.left - Wnd->rcWindow.left, 0);
    r->rcClient.top = max(Wnd->rcClient.top - Wnd->rcWindow.top, 0);
    r->rcClient.right = min(Wnd->rcClient.right - Wnd->rcWindow.left, cx);
    r->rcClient.bottom = min(Wnd->rcClient.bottom - Wnd->rcWindow.top, cy);

    if (!IntCompositionGetBufferSize(cx, cy, &Stride, &Bytes))
        return NULL;

    UNREFERENCED_PARAMETER(Stride);
    UNREFERENCED_PARAMETER(Bytes);

    if (Virtual)
    {
        LONG ClientPhysW = r->rcClient.right - r->rcClient.left;
        LONG ClientPhysH = r->rcClient.bottom - r->rcClient.top;
        RECTL LogicalClient;

        if (ClientPhysW > 0 && ClientPhysH > 0)
        {
            UserDpiGetLogicalClientRect(Wnd, &LogicalClient);
            ClientLogCx = max(min(LogicalClient.right - LogicalClient.left, ClientPhysW), 1);
            ClientLogCy = max(min(LogicalClient.bottom - LogicalClient.top, ClientPhysH), 1);
        }
    }

    r->ClientLogCx = ClientLogCx;
    r->ClientLogCy = ClientLogCy;

    if (r->psurf != NULL && r->cx == BackCx && r->cy == BackCy && r->Virtual == Virtual &&
        (!Virtual || (r->PhysCx == cx && r->PhysCy == cy)))
        return r->psurf;

    /* A failed allocation must not retry on every GetDC (multi-MB pool
     * attempts per paint flooded the log and burned CPU when paged pool ran
     * dry) - back off; the window draws direct meanwhile. */
    if (r->AllocFailTime != 0 &&
        ((LONGLONG)KeQueryInterruptTime() - r->AllocFailTime) < (2LL * 10000000LL))
    {
        return r->psurf;
    }

    psurfNew = IntCompositionCreateSharedBuffer(BackCx, BackCy,
                                                IntCompositionDeviceBuffers(),
                                                &hbmpNew,
                                                &pBackSectionNew,
                                                &pBackViewNew,
                                                &cbBackViewNew,
                                                &BackGlobalShareNew);
    if (psurfNew == NULL)
    {
        r->AllocFailTime = (LONGLONG)KeQueryInterruptTime();
        return r->psurf;
    }
    r->AllocFailTime = 0;

    bHold = !NoRedirection && r->FrontValid && r->psurfFront != NULL &&
            IntCompositionIsCompositable(Wnd);
    if (!bHold && !NoRedirection)
    {
        psurfNewFront = IntCompositionCreateSharedBuffer(cx, cy,
                                                         IntCompositionDeviceBuffers(),
                                                         &hbmpNewFront,
                                                         &pFrontSectionNew,
                                                         &pFrontViewNew,
                                                         &cbFrontViewNew,
                                                         &FrontGlobalShareNew);
    }
    if (!bHold && !NoRedirection && psurfNewFront == NULL)
    {
        SURFACE_ShareUnlockSurface(psurfNew);
        EngDeleteSurface((HSURF)hbmpNew);
        if (pBackSectionNew != NULL)
            ObDereferenceObject(pBackSectionNew);
        r->AllocFailTime = (LONGLONG)KeQueryInterruptTime();
        return r->psurf;
    }

    rcCopy.left = 0;
    rcCopy.top = 0;
    rcCopy.right = min(BackCx, r->cx);
    rcCopy.bottom = min(BackCy, r->cy);

    if (rcCopy.right > 0 && rcCopy.bottom > 0)
    {
        ppdev = IntCompositionLockDevice();
        if (ppdev == NULL)
        {
            WND_REDIRECT NewRedirect;
            RtlZeroMemory(&NewRedirect, sizeof(NewRedirect));
            NewRedirect.psurf = psurfNew;
            NewRedirect.hbmp = hbmpNew;
            NewRedirect.BackSection = pBackSectionNew;
            NewRedirect.BackView = pBackViewNew;
            NewRedirect.BackGlobalShare = BackGlobalShareNew;
            NewRedirect.psurfFront = psurfNewFront;
            NewRedirect.hbmpFront = hbmpNewFront;
            NewRedirect.FrontSection = pFrontSectionNew;
            NewRedirect.FrontView = pFrontViewNew;
            NewRedirect.FrontGlobalShare = FrontGlobalShareNew;
            IntCompositionFreeSurface(&NewRedirect, FALSE);
            r->AllocFailTime = (LONGLONG)KeQueryInterruptTime();
            return r->psurf;
        }
    }

    if (ppdev != NULL && r->psurf != NULL)
    {
        IntEngBitBlt(&psurfNew->SurfObj, &r->psurf->SurfObj, NULL, NULL, NULL, &rcCopy, &ptZero, NULL, NULL, NULL, ROP4_SRCCOPY);
    }
    IntCompositionUnlockDevice(ppdev);

    if (!NoRedirection && r->psurf == NULL && psurfNew->ppal != NULL)
    {
        PBRUSH Brush = BRUSH_ShareLockBrush(IntGetSysColorBrush(COLOR_WINDOW));

        if (Brush != NULL)
        {
            PPDEVOBJ Device = IntCompositionLockDevice();

            if (Device != NULL)
            {
                RECTL Bounds = {0, 0, BackCx, BackCy};
                EBRUSHOBJ Fill;

                EBRUSHOBJ_vInit(&Fill, Brush, psurfNew, 0x00FFFFFF, 0, NULL);
                IntEngBitBlt(&psurfNew->SurfObj, NULL, NULL, NULL, NULL, &Bounds, NULL, NULL,
                             &Fill.BrushObject, &Brush->ptOrigin, ROP4_PATCOPY);
                EBRUSHOBJ_vCleanup(&Fill);
                IntCompositionUnlockDevice(Device);
            }
            BRUSH_ShareUnlockBrush(Brush);
        }
    }

    RtlZeroMemory(&Old, sizeof(Old));
    if (bHold)
    {
        Old.psurf = r->psurf;
        Old.hbmp = r->hbmp;
        Old.BackSection = r->BackSection;
        r->GdiIssuedUpdateId = 0;
        r->GdiAdmittedUpdateId = 0;
        r->GdiPublishedUpdateId = 0;
        r->GdiConsumedUpdateId = 0;
        if (!r->FrontHeld)
            r->HeldTime = (LONGLONG)KeQueryInterruptTime();
        r->FrontHeld = TRUE;
    }
    else
    {
        /* A GDI resize does not complete an outstanding GPU client read.
         * Keep that publication and its consumed event until the producer
         * replaces or unregisters it after DWM's fence. */
        IntCompositionFreeSurface(r, TRUE);
        ASSERT(!NoRedirection || (psurfNewFront == NULL && hbmpNewFront == NULL &&
                                  pFrontSectionNew == NULL && FrontGlobalShareNew == 0));
        r->psurfFront = psurfNewFront;
        r->hbmpFront = hbmpNewFront;
        r->FrontSection = pFrontSectionNew;
        r->FrontView = pFrontViewNew;
        r->FrontViewSize = cbFrontViewNew;
        ASSERT(UserIsEnteredExclusive());
        if (!NoRedirection)
        {
            r->Generation = ++g_FrontGeneration;
            r->FrontGlobalShare = FrontGlobalShareNew;
            r->BaseGeneration = FrontGlobalShareNew != 0 ? r->Generation : 0;
            r->BaseUpdateId = 0;
            r->BaseDirtyRect.left = r->BaseDirtyRect.top = 0;
            r->BaseDirtyRect.right = cx;
            r->BaseDirtyRect.bottom = cy;
        }
        else
        {
            r->Generation = 0;
            r->FrontGlobalShare = 0;
            r->BaseGeneration = 0;
            r->BaseUpdateId = 0;
            r->BasePreviousUpdateId = 0;
            r->BasePublishedFrame = 0;
            RECTL_vSetEmptyRect(&r->BaseDirtyRect);
        }
        r->FrontValid = FALSE;
        r->FrontCx = cx;
        r->FrontCy = cy;
    }
    r->psurf = psurfNew;
    r->hbmp = hbmpNew;
    r->BackSection = pBackSectionNew;
    r->BackView = pBackViewNew;
    r->BackViewSize = cbBackViewNew;
    ASSERT(UserIsEnteredExclusive());
    r->BackGeneration = ++g_FrontGeneration;
    r->BackGlobalShare = BackGlobalShareNew;
    r->BackDirtyRect.left = r->BackDirtyRect.top = 0;
    r->BackDirtyRect.right = BackCx;
    r->BackDirtyRect.bottom = BackCy;
    r->BackDirtyValid = TRUE;

    r->cx = BackCx;
    r->cy = BackCy;
    r->Virtual = Virtual;
    r->PhysCx = cx;
    r->PhysCy = cy;
    if (bHold)
        IntCompositionFreeSurface(&Old, TRUE);
    ASSERT(!NoRedirection ||
           (r->psurfFront == NULL && r->hbmpFront == NULL && r->FrontSection == NULL &&
            r->FrontView == NULL && r->FrontGlobalShare == 0 && r->Generation == 0 &&
            r->BaseGeneration == 0 && r->BaseUpdateId == 0 && !r->FrontValid &&
            !r->FrontHeld && r->FrontCx == cx && r->FrontCy == cy));
    return r->psurf;
}

VOID
IntCompositionMarkOpenGL(_In_ PWND Wnd)
{
    PWND ancestor;
    ULONG i;

    /* Deliberately NOT gated on gbCompositionEnabled: a GL context created
     * before dwm attaches must already be marked when redirection turns on. */
    ancestor = IntCompositionTopLevel(Wnd);
    if (ancestor == NULL)
        return;

    for (i = 0; i < COMPOSITION_MAX_GL; i++)
        if (g_GlWindows[i] == ancestor)
            return; /* already marked */

    for (i = 0; i < COMPOSITION_MAX_GL; i++)
    {
        if (g_GlWindows[i] == NULL)
        {
            g_GlWindows[i] = ancestor;
            break;
        }
    }

    /* GL windows hold their cache DC for the window's lifetime, so the DC-hold
     * bracket does not apply to them — release any bracket the pre-mark
     * GetDC opened, or the window would not compose until its thread next
     * asks for a message. */
    {
        REDIRECT_ENTRY *e = IntCompositionFind(ancestor);
        if (e != NULL)
            e->DcCount = 0;
    }
}

BOOL
IntCompositionIsGLWindow(_In_opt_ PWND Wnd)
{
    PWND ancestor = IntCompositionTopLevel(Wnd);
    ULONG i;

    if (ancestor == NULL)
        return FALSE;

    for (i = 0; i < COMPOSITION_MAX_GL; i++)
        if (g_GlWindows[i] == ancestor)
            return TRUE;
    return FALSE;
}

PSURFACE
IntCompositionGetRedirectSurface(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    if (!gbCompositionEnabled)
        return NULL;

    e = IntCompositionFind(Wnd);
    if (e == NULL)
        return NULL;

    return e->Redirect.psurf;
}

BOOL
IntCompositionCanHoldSize(_In_ LONG cx, _In_ LONG cy)
{
    ULONG Stride, Bytes;

    return IntCompositionGetBufferSize(cx, cy, &Stride, &Bytes);
}

/* What dwm drew for one window. The USER lock guards the references. */
typedef struct _DWM_CHROME_PICTURE
{
    LONG References;
    HWND Window;
    LONG cx, cy;
    ULONG DxGeneration;
    ULONGLONG DxUpdateId;
    LONG DxClientX, DxClientY;
    ULONG DxDrawWidth, DxDrawHeight;
    ULONGLONG LastRead;
    ULONG Content;
    ULONGLONG ChildStamp; /* the child frames that Content holds and what is visible of them */
    ULONG Pixels[ANYSIZE_ARRAY];
} DWM_CHROME_PICTURE;

typedef struct _DWM_CHROME_READ
{
    LIST_ENTRY Link;
    KEVENT Event;
    ULONGLONG Request;
    DWM_CHROME_PICTURE *Picture;
    BOOLEAN Ready;
} DWM_CHROME_READ;

#define DWM_CHROME_KEEP_TIME (1000 * 10000ULL)

static ULONGLONG g_ChromeSequence;
static DWM_CHROME_PICTURE *g_ChromeKept;

static VOID
IntCompositionReleaseChrome(_In_opt_ DWM_CHROME_PICTURE *Picture)
{
    ASSERT(UserIsEnteredExclusive());
    if (!Picture)
        return;
    ASSERT(Picture->References > 0);
    if (--Picture->References == 0)
        ExFreePoolWithTag(Picture, USERTAG_REDIRECT);
}

static VOID
IntCompositionKeepChrome(_In_opt_ DWM_CHROME_PICTURE *Picture)
{
    DWM_CHROME_PICTURE *Previous = g_ChromeKept;

    ASSERT(UserIsEnteredExclusive());
    if (Picture)
    {
        ASSERT(Picture->References > 0);
        ++Picture->References;
    }
    g_ChromeKept = Picture;
    IntCompositionReleaseChrome(Previous);
}

static BOOLEAN
IntCompositionChromeHasFrame(_In_ const WND_REDIRECT *Redirect, _In_ const DWM_CHROME_PICTURE *Picture)
{
    return Picture->cx == Redirect->cx && Picture->cy == Redirect->cy &&
           Redirect->DxIssuedUpdateId == Redirect->DxPublishedUpdateId &&
           Redirect->DxPublishedUpdateId == Picture->DxUpdateId && Redirect->DxGeneration == Picture->DxGeneration &&
           Redirect->DxClientX == Picture->DxClientX && Redirect->DxClientY == Picture->DxClientY &&
           Redirect->DxDrawWidth == Picture->DxDrawWidth && Redirect->DxDrawHeight == Picture->DxDrawHeight;
}

static BOOLEAN
IntCompositionInReadableClient(_In_ const WND_REDIRECT *Redirect, _In_opt_ const POINTL *Point);

static BOOLEAN
IntCompositionInsideFrame(_In_ const WND_REDIRECT *Redirect, _In_ const RECTL *Area);

static PREGION
IntCompositionVisRgnBounded(_In_ PWND Wnd, _In_ PWND Ancestor, _In_ BOOL ClientArea, _In_ BOOL ClipChildren,
                            _In_ BOOL ClipSiblings);

/* Not 0 when child windows show frames that GDI reads, and another value when one of them shows something else. Hit is
 * set when one of them covers Pixel, Inside when an opaque one covers all of Area. */
static ULONGLONG
IntCompositionStampChildren(_In_ PWND TopWnd, _In_opt_ const POINTL *Pixel, _In_opt_ const RECTL *Area,
                            _Out_opt_ PBOOLEAN Hit, _Out_opt_ PBOOLEAN Inside)
{
    const WND_REDIRECT *Redirect;
    ULONGLONG Stamp = 14695981039346656037ULL;
    BOOLEAN Found = FALSE;
    PREGION Region;
    ULONG Index, Word;
    PWND Wnd;

    ASSERT(UserIsEnteredExclusive());
    if (Hit)
        *Hit = FALSE;
    if (Inside)
        *Inside = FALSE;
    for (Index = 0; Index < g_RedirectHighWater; ++Index)
    {
        Redirect = &g_Redirects[Index].Redirect;
        Wnd = g_ChildLayerWnds[Index];
        if (Wnd == NULL || Redirect->DxGlobalShare == 0 || IntCompositionTopLevel(Wnd) != TopWnd ||
            !IntCompositionInReadableClient(Redirect, NULL))
            continue;
        Region = IntCompositionVisRgnBounded(Wnd, TopWnd, TRUE, (Wnd->style & WS_CLIPCHILDREN) != 0, FALSE);
        if (Region == NULL)
            continue;
        Found = TRUE;
        Stamp = (Stamp ^ Redirect->DxPublishedUpdateId) * 1099511628211ULL;
        Stamp = (Stamp ^ Redirect->DxIssuedUpdateId) * 1099511628211ULL;
        Stamp = (Stamp ^ Redirect->DxGeneration) * 1099511628211ULL;
        for (Word = 0; Word < Region->rdh.nCount * sizeof(RECTL) / sizeof(ULONG); ++Word)
            Stamp = (Stamp ^ ((const ULONG *)Region->Buffer)[Word]) * 1099511628211ULL;
        Stamp = (Stamp ^ (ULONG)TopWnd->rcWindow.left) * 1099511628211ULL;
        Stamp = (Stamp ^ (ULONG)TopWnd->rcWindow.top) * 1099511628211ULL;
        REGION_Delete(Region);
        if (Hit && (!Pixel || IntCompositionInReadableClient(Redirect, Pixel)))
            *Hit = TRUE;
        if (Inside && !(Redirect->DxFlags & DWM_DX_PUBLISH_PREMULTIPLIED) &&
            (Pixel ? IntCompositionInReadableClient(Redirect, Pixel) : Area && IntCompositionInsideFrame(Redirect, Area)))
            *Inside = TRUE;
    }
    if (!Found)
        return 0;
    return Stamp != 0 ? Stamp : 1;
}

/* An opaque frame stays readable while other things change, but only for a program that goes on reading it */
static VOID
IntCompositionDropOldChrome(VOID)
{
    DWM_CHROME_PICTURE *Picture = g_ChromeKept;
    REDIRECT_ENTRY *Entry;
    PWND Wnd;

    ASSERT(UserIsEnteredExclusive());
    if (!Picture || DwmScreenCopyIsCurrent(&g_ChromeCopy))
        return;
    Wnd = ValidateHwndNoErr(Picture->Window);
    Entry = Wnd ? IntCompositionFind(Wnd) : NULL;
    if (!Entry || !(Picture->Content & (DWM_READ_CLIENT | DWM_READ_CHILDREN)) ||
        !IntCompositionChromeHasFrame(&Entry->Redirect, Picture) ||
        !IntIsWindowVisible(Wnd) || (Wnd->style & WS_MINIMIZE) ||
        KeQueryInterruptTime() - Picture->LastRead > DWM_CHROME_KEEP_TIME)
    {
        IntCompositionKeepChrome(NULL);
    }
}

VOID
IntCompositionDropChrome(_In_ PWND Wnd)
{
    ASSERT(UserIsEnteredExclusive());
    if (g_ChromeKept && g_ChromeKept->Window == UserHMGetHandle(Wnd))
        IntCompositionKeepChrome(NULL);
}

/* The kept picture still shows the window as long as dwm drew no newer frame and no change waits for one. The
 * inside of an opaque frame does not depend on that. */
static BOOLEAN
IntCompositionChromeIsCurrent(_In_ const WND_REDIRECT *Redirect, _In_ HWND Window, _In_ ULONG Content,
                              _In_ ULONGLONG ChildStamp, _In_ BOOLEAN InsideFrame, _In_ BOOLEAN InsideChild)
{
    const DWM_CHROME_PICTURE *Picture = g_ChromeKept;

    ASSERT(UserIsEnteredExclusive());
    ASSERT((Content & DWM_READ_CLIENT) || !InsideFrame);
    ASSERT((Content & DWM_READ_CHILDREN) || !InsideChild);
    ASSERT(!Picture || !(Picture->Content & DWM_READ_VISUALS));
    if (!Picture || Picture->Window != Window || (Content & ~Picture->Content) != 0 ||
        !IntCompositionChromeHasFrame(Redirect, Picture) ||
        ((Content & DWM_READ_CHILDREN) && Picture->ChildStamp != ChildStamp))
        return FALSE;
    return InsideChild || (InsideFrame && !(Redirect->DxFlags & DWM_DX_PUBLISH_PREMULTIPLIED)) ||
           (DwmScreenCopyIsCurrent(&g_ChromeCopy) &&
            InterlockedCompareExchange(&g_CompositionDamaged, FALSE, FALSE) == FALSE);
}

static VOID
IntCompositionCompleteChrome(DWM_CHROME_READ *Read, BOOLEAN Ready)
{
    PWND Wnd;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(!IsListEmpty(&Read->Link));
    RemoveEntryList(&Read->Link);
    InitializeListHead(&Read->Link);
    Read->Ready = Ready;
    /* A picture with DirectComposition visuals is never kept: a commit is not known here until dwm takes it */
    Wnd = Ready && !(Read->Picture->Content & DWM_READ_VISUALS) ? ValidateHwndNoErr(Read->Picture->Window) : NULL;
    if (Wnd && IntGetWindowDisplayAffinity(Wnd) == WDA_NONE)
    {
        IntCompositionKeepChrome(Read->Picture);
        DwmScreenCopyStored(&g_ChromeCopy);
    }
    KeSetEvent(&Read->Event, IO_NO_INCREMENT, FALSE);
    if (!IsListEmpty(&g_ChromeReads))
        IntCompositionDwmWake();
}

NTSTATUS
IntCompositionDwmChrome(_In_ PVOID Buffer)
{
    DWM_CHROME_COPY Copy;
    DWM_CHROME_READ *Read;
    NTSTATUS Status = STATUS_SUCCESS;
    DWM_CHROME_PICTURE *Picture;
    ULONG Row, Width;
    SIZE_T Size;

    ASSERT(UserIsEnteredExclusive());
    if (!g_DwmAttached || PsGetCurrentProcess() != g_DwmProcess)
        return STATUS_ACCESS_DENIED;
    if (IsListEmpty(&g_ChromeReads))
        return STATUS_NOT_FOUND;
    Read = CONTAINING_RECORD(g_ChromeReads.Flink, DWM_CHROME_READ, Link);
    Picture = Read->Picture;
    Width = (ULONG)Picture->cx * sizeof(ULONG);
    _SEH2_TRY
    {
        ProbeForRead(Buffer, sizeof(Copy), sizeof(ULONG));
        Copy = *(DWM_CHROME_COPY *)Buffer;
        if (Copy.Request != Read->Request)
            Status = STATUS_NOT_FOUND;
        else if (!Copy.Pixels || Copy.Width != (ULONG)Picture->cx ||
                 Copy.Height != (ULONG)Picture->cy || Copy.Pitch < Width ||
                 Copy.Pitch > MAXULONG / Copy.Height)
            Status = STATUS_INVALID_PARAMETER;
        else
        {
            Size = (SIZE_T)Copy.Pitch * Copy.Height;
            ProbeForRead((PVOID)(ULONG_PTR)Copy.Pixels, Size, sizeof(ULONG));
            for (Row = 0; Row < Copy.Height; ++Row)
            {
                RtlCopyMemory(Picture->Pixels + (SIZE_T)Row * Picture->cx,
                              (PUCHAR)(ULONG_PTR)Copy.Pixels + (SIZE_T)Row * Copy.Pitch, Width);
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (Status != STATUS_NOT_FOUND)
        IntCompositionCompleteChrome(Read, NT_SUCCESS(Status));
    return Status;
}

static VOID
IntCompositionFrameSize(_In_ PWND Wnd, _In_ LONG ClientY, _In_ BOOLEAN HasCaption,
                        _Out_ PLONG FrameX, _Out_ PLONG FrameY, _Out_ PLONG CaptionHeight)
{
    RECT Inside;

    NC_GetInsideRect(Wnd, &Inside);
    *FrameX = max(0L, Inside.left);
    *FrameY = max(0L, Inside.top);
    *CaptionHeight = 0;
    if (HasCaption && ClientY > 0)
    {
        LONG BarHeight = UserGetSystemMetrics((Wnd->ExStyle & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);

        *CaptionHeight = min(ClientY, *FrameY + max(1L, BarHeight));
    }
}

static BOOLEAN
IntCompositionInFrame(_In_ PWND Wnd, _In_ const POINTL *Point)
{
    LONG FrameX, FrameY, CaptionHeight;

    IntCompositionFrameSize(Wnd, Wnd->rcClient.top - Wnd->rcWindow.top, TRUE, &FrameX, &FrameY, &CaptionHeight);
    return Point->y < CaptionHeight || Point->x < FrameX ||
           Point->x >= Wnd->rcWindow.right - Wnd->rcWindow.left - FrameX ||
           Point->y >= Wnd->rcWindow.bottom - Wnd->rcWindow.top - FrameY;
}

static BOOLEAN
IntCompositionInReadableClient(_In_ const WND_REDIRECT *Redirect, _In_opt_ const POINTL *Point)
{
    if (Redirect->DxPublishedUpdateId == 0 || (Redirect->DxFlags & DWM_DX_PUBLISH_FLIP) ||
        Redirect->DxMergedUpdateId == Redirect->DxPublishedUpdateId)
        return FALSE;
    return Point == NULL ||
           (Point->x >= Redirect->DxClientX && Point->y >= Redirect->DxClientY &&
            Point->x - Redirect->DxClientX < (LONG)Redirect->DxDrawWidth &&
            Point->y - Redirect->DxClientY < (LONG)Redirect->DxDrawHeight);
}

static BOOLEAN
IntCompositionInsideFrame(_In_ const WND_REDIRECT *Redirect, _In_ const RECTL *Area)
{
    const POINTL First = {Area->left, Area->top}, Last = {Area->right - 1, Area->bottom - 1};

    return Area->left < Area->right && Area->top < Area->bottom && IntCompositionInReadableClient(Redirect, &First) &&
           IntCompositionInReadableClient(Redirect, &Last);
}

static VOID
IntCompositionClearWindow(_In_ PWND TopWnd, _In_ PWND Wnd, _In_ const POINTL *Origin, _Inout_ PSURFACE Image)
{
    PREGION Region = Wnd->hrgnClip && !(Wnd->style & WS_MINIMIZE) ? REGION_LockRgn(Wnd->hrgnClip) : NULL;
    RECTL Visible = Wnd->rcWindow, Whole = {0, 0, Wnd->rcWindow.right - Wnd->rcWindow.left,
                                            Wnd->rcWindow.bottom - Wnd->rcWindow.top};
    const RECTL Bounds = {Origin->x, Origin->y, Origin->x + Image->SurfObj.sizlBitmap.cx,
                          Origin->y + Image->SurfObj.sizlBitmap.cy};
    const RECTL *Shape = Region ? Region->Buffer : &Whole;
    ULONG Count = Region ? Region->rdh.nCount : 1, Index;
    PWND Parent = Wnd;
    LONG y;

    ASSERT(Wnd != TopWnd);
    ASSERT(Image->SurfObj.iBitmapFormat == BMF_32BPP);
    do
    {
        Parent = Parent->spwndParent;
        ASSERT(Parent != NULL);
        RECTL_bIntersectRect(&Visible, &Visible, &Parent->rcClient);
    } while (Parent != TopWnd);
    RECTL_vOffsetRect(&Visible, -TopWnd->rcWindow.left, -TopWnd->rcWindow.top);
    RECTL_bIntersectRect(&Visible, &Visible, &Bounds);
    for (Index = 0; Index < Count; ++Index)
    {
        RECTL Part = Shape[Index];

        RECTL_vOffsetRect(&Part, Wnd->rcWindow.left - TopWnd->rcWindow.left, Wnd->rcWindow.top - TopWnd->rcWindow.top);
        if (!RECTL_bIntersectRect(&Part, &Part, &Visible))
            continue;
        for (y = Part.top; y < Part.bottom; ++y)
            RtlZeroMemory((PULONG)((PUCHAR)Image->SurfObj.pvScan0 + (LONG_PTR)(y - Origin->y) * Image->SurfObj.lDelta) +
                              Part.left - Origin->x,
                          (Part.right - Part.left) * sizeof(ULONG));
    }
    if (Region)
        REGION_UnlockRgn(Region);
}

/* FIXME: without WS_CLIPCHILDREN the next frame covers a child until the child paints again; the child is kept here */
static VOID
IntCompositionClearCovered(_In_ PWND TopWnd, _In_ PWND SourceWnd, _In_ const POINTL *Origin, _Inout_ PSURFACE Image)
{
    PWND Parent = SourceWnd, Below = NULL, Wnd;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(IntCompositionTopLevel(SourceWnd) == TopWnd);
    for (;;)
    {
        for (Wnd = Parent->spwndChild; Wnd != NULL && Wnd != Below; Wnd = Wnd->spwndNext)
        {
            if ((Wnd->style & WS_VISIBLE) && !(Wnd->ExStyle & WS_EX_TRANSPARENT) && !IntLayeredHasNoContent(Wnd))
                IntCompositionClearWindow(TopWnd, Wnd, Origin, Image);
        }
        if (Parent == TopWnd)
            break;
        Below = Parent;
        Parent = Parent->spwndParent;
    }
}

/* The part of the picture that starts at Origin, in window coordinates */
static PSURFACE
IntCompositionCopyChrome(_In_ const DWM_CHROME_PICTURE *Picture, _In_ const POINTL *Origin, _In_ LONG cx, _In_ LONG cy)
{
    PSURFACE Image;
    HBITMAP Bitmap;
    ULONG Stride, Bytes;
    LONG y;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Origin->x >= 0 && Origin->x <= Picture->cx - cx);
    ASSERT(Origin->y >= 0 && Origin->y <= Picture->cy - cy);
    if (!IntCompositionGetBufferSize(cx, cy, &Stride, &Bytes))
        return NULL;
    Bitmap = GreCreateBitmapEx(cx, cy, Stride, BMF_32BPP, BMF_TOPDOWN, Bytes, NULL, 0);
    if (!Bitmap)
        return NULL;
    Image = SURFACE_ShareLockSurface(Bitmap);
    EngDeleteSurface((HSURF)Bitmap);
    if (!Image)
        return NULL;
    for (y = 0; y < cy; ++y)
    {
        RtlCopyMemory((PUCHAR)Image->SurfObj.pvScan0 + (LONG_PTR)y * Image->SurfObj.lDelta,
                      Picture->Pixels + (SIZE_T)(Origin->y + y) * Picture->cx + Origin->x, cx * sizeof(ULONG));
    }
    return Image;
}

/* With Pixel the result holds that pixel alone, otherwise the whole window. Area is the part of the window that the
 * caller needs of it, in pixels. */
PSURFACE
IntCompositionReadChrome(_In_ HDC Source, _In_opt_ const POINTL *Pixel, _In_opt_ const RECTL *Area,
                         _In_ BOOL FullContent, _Out_ PSURFACE *Backing,
                         _Out_opt_ PDWM_SHOWN_FRAMES Frames)
{
    DWM_CHROME_READ Read = {0};
    DWM_FLUSH_CLOCK Clock;
    REDIRECT_ENTRY *Entry;
    PWND Wnd, FrameWnd;
    PDC Dc;
    PSURFACE Image = NULL;
    HWND Window;
    BOOL Enter;
    NTSTATUS Status;
    ULONG Stride, Bytes;
    HWND Owner;
    POINTL Point = {0};
    BOOLEAN Frame, Client, InsideFrame, InsideChild = FALSE, InChild = FALSE;
    ULONGLONG ChildStamp = 0;
    ULONG Content = 0;
    ULONGLONG ShownUpdateId;

    ASSERT(!FullContent || !Pixel);
    *Backing = NULL;
    if (Frames)
        RtlZeroMemory(Frames, sizeof(*Frames));
    if (!g_DwmAttached || IntCompositionIsAttachedProcess() || UserIsEnteredShared() ||
        ExGetPreviousMode() != UserMode || KeGetCurrentIrql() != PASSIVE_LEVEL)
        return NULL;
    Dc = DC_LockDc(Source);
    if (!Dc)
        return NULL;
    if (Dc->dctype != DCTYPE_DIRECT || !Dc->ppdev || Dc->dclevel.pSurface == Dc->ppdev->pSurface)
    {
        DC_UnlockDc(Dc);
        return NULL;
    }
    if (Pixel)
    {
        Point = *Pixel;
        IntLPtoDP(Dc, &Point, 1);
        Point.x += Dc->ptlDCOrig.x;
        Point.y += Dc->ptlDCOrig.y;
    }
    DC_UnlockDc(Dc);
    Enter = !UserIsEnteredExclusive();
    if (Enter)
        UserEnterExclusive();
    Owner = IntWindowFromDCEx(Source, 0);
    Wnd = Owner ? IntCompositionTopLevel(UserGetWindowObject(Owner)) : NULL;
    if (!Wnd || !g_DwmAttached || IntCompositionHeld() || !IntIsWindowVisible(Wnd) ||
        (Wnd->style & WS_MINIMIZE) || IntGetWindowDisplayAffinity(Wnd) != WDA_NONE)
        goto Exit;
    Entry = IntCompositionFind(Wnd);
    if (!Entry)
        goto Exit;
    Window = UserHMGetHandle(Wnd);
    if (FullContent)
    {
        Content = DWM_READ_VISUALS;
        if (Entry->Redirect.DxPublishedUpdateId != Entry->Redirect.DxMergedUpdateId)
            Content |= DWM_READ_CLIENT;
    }
    else
    {
        ChildStamp = IntCompositionStampChildren(Wnd, Pixel ? &Point : NULL, Area, &InChild, &InsideChild);
        if (InChild || IntCompositionInReadableClient(&Entry->Redirect, Pixel ? &Point : NULL))
        {
            Content = (IntCompositionInReadableClient(&Entry->Redirect, NULL) ? DWM_READ_CLIENT : 0) |
                      (ChildStamp != 0 ? DWM_READ_CHILDREN : 0);
        }
        else
        {
            ChildStamp = 0;
        }
    }
    Client = (Content & DWM_READ_CLIENT) != 0;
    Frame = IntWindowFromDCEx(Source, DCX_WINDOW) == Window && (Wnd->style & WS_CAPTION) == WS_CAPTION &&
            !IntCompositionWindowNcDisabled(Wnd) && (!Pixel || IntCompositionInFrame(Wnd, &Point));
    if ((!Frame && !Content) || !Entry->Redirect.psurf ||
        !IntCompositionGetBufferSize(Entry->Redirect.cx, Entry->Redirect.cy, &Stride, &Bytes) ||
        (Pixel && (Point.x < 0 || Point.y < 0 || Point.x >= Entry->Redirect.cx || Point.y >= Entry->Redirect.cy)))
        goto Exit;
    ASSERT(Stride == (ULONG)Entry->Redirect.cx * sizeof(ULONG));
    InsideFrame = Client && (Pixel ? !Frame : Area && IntCompositionInsideFrame(&Entry->Redirect, Area));
    if (!FullContent &&
        IntCompositionChromeIsCurrent(&Entry->Redirect, Window, Content, ChildStamp, InsideFrame && !InChild, InsideChild))
    {
        Read.Picture = g_ChromeKept;
        ++Read.Picture->References;
        *Backing = Entry->Redirect.psurf;
        GDIOBJ_vReferenceObjectByPointer(&(*Backing)->BaseObject);
        Read.Ready = TRUE;
        goto Copy;
    }
    Read.Picture = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DWM_CHROME_PICTURE, Pixels) + (SIZE_T)Bytes,
                                         USERTAG_REDIRECT);
    if (!Read.Picture)
        goto Exit;
    RtlZeroMemory(Read.Picture, FIELD_OFFSET(DWM_CHROME_PICTURE, Pixels));
    Read.Picture->References = 1;
    Read.Picture->Window = Window;
    Read.Picture->cx = Entry->Redirect.cx;
    Read.Picture->cy = Entry->Redirect.cy;
    Read.Picture->DxGeneration = Entry->Redirect.DxGeneration;
    Read.Picture->DxUpdateId = Entry->Redirect.DxPublishedUpdateId;
    Read.Picture->DxClientX = Entry->Redirect.DxClientX;
    Read.Picture->DxClientY = Entry->Redirect.DxClientY;
    Read.Picture->DxDrawWidth = Entry->Redirect.DxDrawWidth;
    Read.Picture->DxDrawHeight = Entry->Redirect.DxDrawHeight;
    Read.Picture->Content = Content;
    Read.Picture->ChildStamp = ChildStamp;
    *Backing = Entry->Redirect.psurf;
    GDIOBJ_vReferenceObjectByPointer(&(*Backing)->BaseObject);
    Read.Request = ++g_ChromeSequence;
    KeInitializeEvent(&Read.Event, SynchronizationEvent, FALSE);
    InsertTailList(&g_ChromeReads, &Read.Link);
    IntCompositionDwmWake();
    DwmFlushClockStart(&Clock, g_DwmFrameIssued + 1, g_DwmFramePresented, KeQueryInterruptTime());
    while (!IsListEmpty(&Read.Link))
    {
        LARGE_INTEGER Timeout;
        ULONGLONG Now = KeQueryInterruptTime();

        if (DwmFlushClockExpired(&Clock, g_DwmFrameIssued, g_DwmFramePresented, Now))
        {
            IntCompositionCompleteChrome(&Read, FALSE);
            break;
        }
        ASSERT(Now < Clock.Deadline);
        Timeout.QuadPart = -(LONGLONG)(Clock.Deadline - Now);
        UserLeave();
        Status = KeWaitForSingleObject(&Read.Event, WrUserRequest, KernelMode, FALSE, &Timeout);
        ASSERT(Status == STATUS_SUCCESS || Status == STATUS_TIMEOUT);
        DBG_UNREFERENCED_LOCAL_VARIABLE(Status);
        UserEnterExclusive();
    }
Copy:
    Wnd = IntCompositionTopLevel(UserGetWindowObject(Owner));
    if (Read.Ready && IntWindowFromDCEx(Source, 0) == Owner && Wnd && IntGetWindowDisplayAffinity(Wnd) == WDA_NONE)
    {
        Image = IntCompositionCopyChrome(Read.Picture, &Point, Pixel ? 1 : Read.Picture->cx,
                                         Pixel ? 1 : Read.Picture->cy);
    }
    ShownUpdateId = Read.Picture->DxUpdateId;
    Read.Picture->LastRead = KeQueryInterruptTime();
    IntCompositionReleaseChrome(Read.Picture);
    if (!Image)
    {
        GDIOBJ_vDereferenceObject(&(*Backing)->BaseObject);
        *Backing = NULL;
    }
    else if (Client && !(Content & (DWM_READ_VISUALS | DWM_READ_CHILDREN)))
    {
        Entry = IntCompositionFind(Wnd);
        FrameWnd = Entry && Entry->Redirect.DxWindow && !(Entry->Redirect.DxFlags & DWM_DX_PUBLISH_FLIP) ?
            ValidateHwndNoErr((HWND)(ULONG_PTR)Entry->Redirect.DxWindow) : NULL;
        if (FrameWnd && IntCompositionTopLevel(FrameWnd) == Wnd)
            IntCompositionClearCovered(Wnd, FrameWnd, &Point, Image);
    }
    if (Frames && Image)
    {
        Frames->UpdateId = Client ? ShownUpdateId : 0;
        Frames->ChildStamp = ChildStamp;
    }
Exit:
    if (Enter)
        UserLeave();
    return Image;
}

static VOID
IntCompositionSetDirect(_Inout_ PWND_REDIRECT Redirect, _In_ LONG Presents)
{
    PWND Wnd = ValidateHwndNoErr((HWND)(ULONG_PTR)Redirect->DxWindow);

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Presents >= 0);
    if (Presents != 0 && (!Wnd || !UserSetProp(Wnd, AtomDwmDirectPresent, (HANDLE)1, FALSE)))
        Presents = 0;
    if (Presents == 0 && Wnd)
        UserRemoveProp(Wnd, AtomDwmDirectPresent, FALSE);
    InterlockedExchange(&Redirect->DxDirectPresents, Presents);
    Redirect->DxDirectWriter = NULL;
}

/* The calling thread draws the next frame of the window with GDI. FALSE when frames are layers of their own again */
static BOOLEAN
IntCompositionBeginDirect(_Inout_ PWND_REDIRECT Redirect, _In_ PWND SourceWnd)
{
    ASSERT(UserIsEnteredExclusive());
    if (Redirect->DxDirectPresents == 0 || (HWND)(ULONG_PTR)Redirect->DxWindow != UserHMGetHandle(SourceWnd) ||
        (Redirect->DxFlags & DWM_DX_PUBLISH_FLIP) || IntGetWindowDisplayAffinity(IntCompositionTopLevel(SourceWnd)) != WDA_NONE)
    {
        UserRemoveProp(SourceWnd, AtomDwmDirectPresent, FALSE);
        InterlockedExchange(&Redirect->DxDirectPresents, 0);
        return FALSE;
    }
    if (InterlockedDecrement(&Redirect->DxDirectPresents) == 0)
    {
        IntCompositionSetDirect(Redirect, 0);
        return FALSE;
    }
    Redirect->DxMergedUpdateId = Redirect->DxPublishedUpdateId;
    Redirect->DxDirectWriter = PsGetCurrentThread();
    return TRUE;
}

static const REDIRECT_ENTRY *
IntCompositionFindBacking(_In_ PSURFACE Backing)
{
    ULONG Index;

    ASSERT(Backing != NULL);
    for (Index = 0; Index < g_RedirectHighWater; ++Index)
    {
        if (g_Redirects[Index].Redirect.psurf == Backing)
            return &g_Redirects[Index];
    }
    return NULL;
}

/* The frame of a child window lies over the backing of its top-level window */
static BOOLEAN
IntCompositionGetFrameOnBacking(_In_ const REDIRECT_ENTRY *Top, _In_ const REDIRECT_ENTRY *Entry, _Out_ PRECTL Frame)
{
    const WND_REDIRECT *Redirect = &Entry->Redirect;

    if (Entry != Top && (g_ChildLayerWnds[Entry - g_Redirects] == NULL || Redirect->DxTopWnd != Top->Wnd))
        return FALSE;
    Frame->left = Redirect->DxClientX;
    Frame->top = Redirect->DxClientY;
    Frame->right = Frame->left + (LONG)Redirect->DxDrawWidth;
    Frame->bottom = Frame->top + (LONG)Redirect->DxDrawHeight;
    return IntCompositionInReadableClient(Redirect, NULL) || Redirect->DxDirectPresents != 0;
}

static VOID
IntCompositionClipChildLayer(_In_ PWND TopWnd, _In_ const REDIRECT_ENTRY *TopEntry, _In_ const REDIRECT_ENTRY *Layer,
                             _Inout_ PRECTL Clip);

/* A frame that was presented before the window became smaller reaches past the client area */
static BOOLEAN
IntCompositionClipFrame(_In_ const REDIRECT_ENTRY *Top, _In_ const REDIRECT_ENTRY *Entry, _Inout_ PRECTL Frame)
{
    PWND Wnd = Entry->Redirect.DxWindow ? ValidateHwndNoErr((HWND)(ULONG_PTR)Entry->Redirect.DxWindow) : NULL;
    RECTL Client;

    ASSERT(UserIsEntered());
    if (!Wnd || IntCompositionTopLevel(Wnd) != Top->Wnd)
        return FALSE;
    Client = *(PRECTL)&Wnd->rcClient;
    RECTL_vOffsetRect(&Client, -Top->Wnd->rcWindow.left, -Top->Wnd->rcWindow.top);
    if (Entry != Top)
        IntCompositionClipChildLayer(Top->Wnd, Top, Entry, &Client);
    return RECTL_bIntersectRect(Frame, Frame, &Client);
}

/* Finds the next frame from Index on. A hint without the user lock; the read of the window checks again. Bounds is what
 * the drawing can cover at most, in logical coordinates. With NewClip the clip region can still grow before the drawing. */
static BOOLEAN
IntCompositionDrawsOverFrame(_In_ HDC Dest, _In_opt_ const RECTL *Bounds, _In_ BOOLEAN NewClip,
                             _In_ BOOLEAN Clip, _Inout_ PULONG Index, _Out_ PBOOLEAN Covers)
{
    PDC Dc = DC_LockDc(Dest);
    const REDIRECT_ENTRY *Top;
    REDIRECT_ENTRY *Entry;
    BOOLEAN Over = FALSE;
    PREGION Region;
    RECTL Frame;

    *Covers = FALSE;
    if (!Dc)
        return FALSE;
    Top = (Dc->fs & DC_REDIRECTION) && Dc->dclevel.pSurface ? IntCompositionFindBacking(Dc->dclevel.pSurface) : NULL;
    for (; Top && *Index < g_RedirectHighWater; ++*Index)
    {
        Entry = &g_Redirects[*Index];
        if (!IntCompositionGetFrameOnBacking(Top, Entry, &Frame) || (Clip && !IntCompositionClipFrame(Top, Entry, &Frame)))
            continue;
        *Covers = FALSE;
        Region = Dc->prgnRao && !NewClip && !(Dc->fs & DC_DIRTY_RAO) ? Dc->prgnRao : Dc->prgnVis;
        RECTL_vOffsetRect(&Frame, -Dc->ptlDCOrig.x, -Dc->ptlDCOrig.y);
        if (Bounds)
        {
            POINTL Corners[4] = {{Bounds->left, Bounds->top}, {Bounds->right, Bounds->top},
                                 {Bounds->right, Bounds->bottom}, {Bounds->left, Bounds->bottom}};
            RECTL Drawn;
            ULONG Corner;

            IntLPtoDP(Dc, Corners, ARRAYSIZE(Corners));
            RECTL_vSetRect(&Drawn, Corners[0].x, Corners[0].y, Corners[0].x, Corners[0].y);
            for (Corner = 1; Corner < ARRAYSIZE(Corners); ++Corner)
            {
                Drawn.left = min(Drawn.left, Corners[Corner].x);
                Drawn.top = min(Drawn.top, Corners[Corner].y);
                Drawn.right = max(Drawn.right, Corners[Corner].x);
                Drawn.bottom = max(Drawn.bottom, Corners[Corner].y);
            }
            *Covers = Drawn.left <= Frame.left && Drawn.top <= Frame.top &&
                Drawn.right >= Frame.right && Drawn.bottom >= Frame.bottom;
            if (Dc->pdcattr->iMapMode != MM_TEXT || Dc->pdcattr->iGraphicsMode != GM_COMPATIBLE || Dc->pdcattr->dwLayout)
                RECTL_vInflateRect(&Drawn, 1, 1);
            Region = RECTL_bIntersectRect(&Frame, &Frame, &Drawn) ? Region : NULL;
        }
        Over = Region && REGION_RectInRegion(Region, &Frame);
        if (Over && Entry->Redirect.DxDirectPresents != 0)
        {
            if (Entry->Redirect.DxDirectWriter == PsGetCurrentThread())
                Entry->Redirect.DxDirectWriter = NULL;
            else
            {
                const LONG Left = Entry->Redirect.DxDirectPresents;
                const LONG Wanted = *Covers ? DWM_DX_DIRECT_PRESENTS : Entry->Redirect.DxDirectLinger;

                if (Left != 0 && Wanted > Left)
                    InterlockedCompareExchange(&Entry->Redirect.DxDirectPresents, Wanted, Left);
            }
        }
        Over = Over && IntCompositionInReadableClient(&Entry->Redirect, NULL);
        if (Over)
            break;
    }
    DC_UnlockDc(Dc);
    return Over;
}

static VOID
IntCompositionMergeFrameAt(_In_ HDC Dest, _In_opt_ const RECTL *Bounds, _In_ BOOLEAN NewClip, _In_ ULONG Index)
{
    REDIRECT_ENTRY *Entry = &g_Redirects[Index];
    const REDIRECT_ENTRY *Top;
    PSURFACE Image, Backing;
    DWM_SHOWN_FRAMES Shown;
    ULONGLONG UpdateId;
    PPDEVOBJ ppdev;
    BOOLEAN Merged, Covers;
    const POINTL Origin = {0, 0};
    RECTL Frame;
    ULONG Try, Found;
    LONG y;

    ASSERT(Index < COMPOSITION_MAX_WINDOWS);
    for (Try = 0; Try < 2; ++Try)
    {
        Found = Index;
        UserEnterShared();
        Merged = IntCompositionDrawsOverFrame(Dest, Bounds, NewClip, TRUE, &Found, &Covers) && Found == Index;
        UserLeave();
        if (!Merged)
            return;
        Image = IntCompositionReadChrome(Dest, NULL, NULL, FALSE, &Backing, &Shown);
        if (!Image)
            return;
        ASSERT(Backing != NULL);
        Merged = FALSE;
        UserEnterExclusive();
        Top = IntCompositionFindBacking(Backing);
        UpdateId = Shown.UpdateId;
        if (Top && Entry != Top)
        {
            UpdateId = Shown.ChildStamp != 0 &&
                Shown.ChildStamp == IntCompositionStampChildren(Top->Wnd, NULL, NULL, NULL, NULL) ?
                Entry->Redirect.DxPublishedUpdateId : 0;
        }
        if (Top && UpdateId != 0 && IntCompositionGetFrameOnBacking(Top, Entry, &Frame) &&
            (Entry == Top || IntCompositionClipFrame(Top, Entry, &Frame)) &&
            Entry->Redirect.DxPublishedUpdateId == UpdateId && IntCompositionInReadableClient(&Entry->Redirect, NULL))
        {
            const RECTL Whole = {0, 0, Top->Redirect.cx, Top->Redirect.cy};

            ppdev = IntCompositionLockDevice();
            if (ppdev && RECTL_bIntersectRect(&Frame, &Frame, &Whole))
            {
                IntGdiCompositeChrome(Image, Backing, &Origin);
                for (y = Frame.top; y < Frame.bottom; ++y)
                {
                    RtlCopyMemory((PULONG)((PUCHAR)Backing->SurfObj.pvScan0 + (LONG_PTR)y * Backing->SurfObj.lDelta) + Frame.left,
                                  (PULONG)((PUCHAR)Image->SurfObj.pvScan0 + (LONG_PTR)y * Image->SurfObj.lDelta) + Frame.left,
                                  (Frame.right - Frame.left) * sizeof(ULONG));
                }
                IntCompositionDamageBacking(Backing, &Frame);
                ASSERT(Entry->Redirect.DxMergedUpdateId < UpdateId);
                Entry->Redirect.DxDirectLinger = !Covers && Entry->Redirect.DxMergedUpdateId != 0 &&
                    UpdateId - Entry->Redirect.DxMergedUpdateId <= DWM_DX_DIRECT_REPEAT ?
                    DWM_DX_DIRECT_REPEAT : DWM_DX_DIRECT_PRESENTS;
                Entry->Redirect.DxMergedUpdateId = UpdateId;
                IntCompositionSetDirect(&Entry->Redirect, Entry->Redirect.DxDirectLinger);
                Merged = TRUE;
            }
            IntCompositionUnlockDevice(ppdev);
        }
        UserLeave();
        SURFACE_ShareUnlockSurface(Image);
        GDIOBJ_vDereferenceObject(&Backing->BaseObject);
        if (Merged)
            return;
    }
}

/* GDI is about to draw over a presented frame: the frame becomes part of the GDI picture until the next present */
VOID
IntCompositionMergeFrameEx(_In_ HDC Dest, _In_opt_ const RECTL *Bounds, _In_ BOOLEAN NewClip)
{
    BOOLEAN Covers;
    ULONG Index;

    if (!g_DwmAttached || !g_DxFrameSeen || UserIsEntered())
        return;
    for (Index = 0; IntCompositionDrawsOverFrame(Dest, Bounds, NewClip, FALSE, &Index, &Covers); ++Index)
        IntCompositionMergeFrameAt(Dest, Bounds, NewClip, Index);
}

VOID
IntCompositionMergeFrame(_In_ HDC Dest)
{
    IntCompositionMergeFrameEx(Dest, NULL, FALSE);
}

VOID
IntCompositionMergeRect(_In_ HDC Dest, _In_ LONG x, _In_ LONG y, _In_ LONG cx, _In_ LONG cy)
{
    const RECTL Bounds = {x, y, x + cx, y + cy};

    IntCompositionMergeFrameEx(Dest, &Bounds, FALSE);
}

/* The same for win32k calls that move the pixels of a window without a DC of the caller */
VOID
IntCompositionMergeWindowFrame(_In_ HWND hWnd)
{
    REDIRECT_ENTRY *Entry;
    HDC Dc = NULL;
    PWND Wnd;

    if (!g_DwmAttached || UserIsEntered())
        return;
    UserEnterExclusive();
    Wnd = ValidateHwndNoErr(hWnd);
    Entry = Wnd ? IntCompositionFind(IntCompositionTopLevel(Wnd)) : NULL;
    if (Entry && IntCompositionInReadableClient(&Entry->Redirect, NULL))
        Dc = UserGetDCEx(Wnd, NULL, DCX_CACHE | DCX_USESTYLE);
    UserLeave();
    if (!Dc)
        return;
    IntCompositionMergeFrame(Dc);
    UserEnterExclusive();
    UserReleaseDC(ValidateHwndNoErr(hWnd), Dc, FALSE);
    UserLeave();
}

BOOL
IntCompositionCopyLayeredBits(_In_ PWND Wnd, _In_ HDC hdcSrc, _In_ const RECTL *Dest, _In_ LONG SrcX, _In_ LONG SrcY)
{
    REDIRECT_ENTRY *e;
    PSURFACE psurfDst, psurfSrc;
    PPDEVOBJ ppdev;
    EXLATEOBJ exlo;
    RECTL rcDst, rcBacking;
    POINTL ptSrc;
    PDC pdcSrc;
    BOOL Ok;

    ASSERT(Wnd != NULL);
    ASSERT(Dest != NULL);
    if (!gbCompositionEnabled || Wnd->spwndParent != co_GetDesktopWindow(Wnd) || Wnd == co_GetDesktopWindow(Wnd))
        return FALSE;

    e = IntCompositionFind(Wnd);
    if (e == NULL)
        e = IntCompositionAlloc(Wnd);
    if (e == NULL)
        return FALSE;
    psurfDst = IntCompositionEnsureSurface(Wnd, &e->Redirect);
    if (psurfDst == NULL)
        return FALSE;

    pdcSrc = DC_LockDc(hdcSrc);
    if (pdcSrc == NULL)
        return FALSE;
    psurfSrc = pdcSrc->dclevel.pSurface;
    if (psurfSrc == NULL)
    {
        DC_UnlockDc(pdcSrc);
        return FALSE;
    }

    rcBacking.left = 0;
    rcBacking.top = 0;
    rcBacking.right = e->Redirect.cx;
    rcBacking.bottom = e->Redirect.cy;
    rcDst = *Dest;
    ptSrc.x = SrcX + pdcSrc->ptlDCOrig.x;
    ptSrc.y = SrcY + pdcSrc->ptlDCOrig.y;
    if (ptSrc.x < 0)
    {
        rcDst.left -= ptSrc.x;
        ptSrc.x = 0;
    }
    if (ptSrc.y < 0)
    {
        rcDst.top -= ptSrc.y;
        ptSrc.y = 0;
    }
    rcDst.right = min(rcDst.right, rcDst.left + psurfSrc->SurfObj.sizlBitmap.cx - ptSrc.x);
    rcDst.bottom = min(rcDst.bottom, rcDst.top + psurfSrc->SurfObj.sizlBitmap.cy - ptSrc.y);
    if (rcDst.left < 0)
    {
        ptSrc.x -= rcDst.left;
        rcDst.left = 0;
    }
    if (rcDst.top < 0)
    {
        ptSrc.y -= rcDst.top;
        rcDst.top = 0;
    }
    if (!RECTL_bIntersectRect(&rcDst, &rcDst, &rcBacking))
    {
        DC_UnlockDc(pdcSrc);
        return TRUE;
    }
    ASSERT(ptSrc.x >= 0 && ptSrc.y >= 0);
    ASSERT(ptSrc.x + (rcDst.right - rcDst.left) <= psurfSrc->SurfObj.sizlBitmap.cx);
    ASSERT(ptSrc.y + (rcDst.bottom - rcDst.top) <= psurfSrc->SurfObj.sizlBitmap.cy);

    EXLATEOBJ_vInitialize(&exlo, psurfSrc->ppal, psurfDst->ppal, 0xffffff, 0xffffff, 0);
    ppdev = IntCompositionLockDevice();
    Ok = IntEngCopyBits(&psurfDst->SurfObj, &psurfSrc->SurfObj, NULL, &exlo.xlo, &rcDst, &ptSrc);
    if (Ok)
    {
        IntCompositionDamageBacking(psurfDst, &rcDst);
        /* The compositor itself puts the pictures back when it starts, and its drawing is no damage */
        InterlockedExchange(&e->BackingDrawn, TRUE);
        e->Damaged = TRUE;
    }
    IntCompositionUnlockDevice(ppdev);
    EXLATEOBJ_vCleanup(&exlo);
    DC_UnlockDc(pdcSrc);
    return Ok;
}

BOOL
IntCompositionCopySurface(_In_ PSURFACE psurfDst, _In_ PSURFACE psurfSrc, _In_ const RECTL *Rect)
{
    PPDEVOBJ ppdev = IntCompositionLockDevice();
    POINTL Origin = {Rect->left, Rect->top};
    RECTL Target = *Rect;
    BOOL Ok;

    ASSERT(Rect->right <= min(psurfDst->SurfObj.sizlBitmap.cx, psurfSrc->SurfObj.sizlBitmap.cx));
    ASSERT(Rect->bottom <= min(psurfDst->SurfObj.sizlBitmap.cy, psurfSrc->SurfObj.sizlBitmap.cy));
    Ok = IntEngCopyBits(&psurfDst->SurfObj, &psurfSrc->SurfObj, NULL, NULL, &Target, &Origin);
    IntCompositionUnlockDevice(ppdev);
    return Ok;
}

static ULONG_PTR
IntCompositionAnimationScale(VOID)
{
    PWND Desktop = UserGetDesktopWindow();

    return Desktop != NULL && AtomDwmAnimationScale != 0 ? (ULONG_PTR)UserGetProp(Desktop, AtomDwmAnimationScale, FALSE) : 0;
}

VOID
IntCompositionOnWindowCreate(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    IntFlipWindowChanged(Wnd);
    if (!gbCompositionEnabled || !IntCompositionIsCompositable(Wnd))
        return;

    e = IntCompositionFind(Wnd);
    if (e == NULL)
        e = IntCompositionAlloc(Wnd);
    if (e == NULL)
        return;

    IntCompositionEnsureSurface(Wnd, &e->Redirect);
    IntFlipWindowChanged(Wnd);
    e->WindowRect = Wnd->rcWindow;
    e->WindowRectValid = TRUE;
    e->Minimized = (Wnd->style & WS_MINIMIZE) != 0;
    IntCompositionDamageWindow(Wnd);
}

/* A captioned top-level window that hides leaves its last frame to dwm for the theme's close transition */
VOID
IntCompositionOnWindowHide(_In_ PWND Wnd)
{
    PWND Desktop = UserGetDesktopWindow();
    REDIRECT_ENTRY *e;
    ULONG_PTR Close;

    ASSERT(UserIsEnteredExclusive());
    IntFlipWindowChanged(Wnd);
    if (!gbCompositionEnabled || !g_DwmAttached || Desktop == NULL || AtomDwmCloseTransition == 0 ||
        !gspv.animationinfo.iMinAnimate || Wnd->spwndParent != Desktop || !(Wnd->style & WS_VISIBLE) ||
        (Wnd->style & (WS_CHILD | WS_MINIMIZE)) || (Wnd->style & WS_CAPTION) != WS_CAPTION ||
        (Wnd->ExStyle & WS_EX_TOOLWINDOW) || IntCompositionHasNoRedirectionBitmap(Wnd))
        return;
    Close = (ULONG_PTR)UserGetProp(Desktop, AtomDwmCloseTransition, FALSE);
    if ((Close & 0x3FFu) == 0 || (Close & 0x3FFu) > 1000 || ((Close >> 10) & 0xFFu) == 0)
        return;
    e = IntCompositionFind(Wnd);
    if (e == NULL || !e->Redirect.FrontValid ||
        g_DwmClosedCount >= DWM_MAX_CLOSED_WINDOWS)
        return;
    g_DwmClosed[g_DwmClosedCount].SurfaceId = (ULONG)(e - g_Redirects);
    g_DwmClosed[g_DwmClosedCount].Generation = e->Redirect.Generation;
    g_DwmClosed[g_DwmClosedCount].Transition =
        ((ULONG)Close & ~(0xFFu << 10)) |
        (DwmScaleTransitionUnits((ULONG)(Close >> 10) & 0xFFu, IntCompositionAnimationScale()) << 10);
    g_DwmClosed[g_DwmClosedCount].Curve = AtomDwmCloseTransitionCurve != 0 ?
        (ULONG)(ULONG_PTR)UserGetProp(Desktop, AtomDwmCloseTransitionCurve, FALSE) : 0;
    ++g_DwmClosedCount;
    ASSERT(g_DwmClosedCount <= DWM_MAX_CLOSED_WINDOWS);
    IntCompositionMarkDamage(FALSE);
}

static VOID
IntCompositionFreeEntry(_Inout_ REDIRECT_ENTRY *e)
{
    ASSERT(g_RedirectWnds[e - g_Redirects] == e->Wnd);
    IntCompositionCancelAnimation(e);
    if (e->WindowRectValid && IntCompositionDamageHeld(&e->Redirect, &e->WindowRect))
        IntCompositionMarkDamage(FALSE);
    if (e->WindowRectValid &&
        IntCompositionAccumulatePositionDamage(&e->WindowRect))
    {
        IntCompositionMarkDamage(FALSE);
    }
    IntCompositionFreeSurface(&e->Redirect, FALSE);
    IntCompositionFreeBlur(e);
    IntCompositionRetirePulledFront(e);
    e->Wnd = NULL;
    g_RedirectWnds[e - g_Redirects] = NULL;
    e->WindowRectValid = FALSE;
}

static VOID
IntCompositionFreeChildLayer(_Inout_ REDIRECT_ENTRY *Layer)
{
    ASSERT(g_ChildLayerWnds[Layer - g_Redirects] == Layer->Wnd);
    if (Layer->WindowRectValid && IntCompositionAccumulatePositionDamage(&Layer->WindowRect))
        IntCompositionMarkDamage(FALSE);
    IntCompositionFreeSurface(&Layer->Redirect, FALSE);
    IntCompositionFreeBlur(Layer);
    Layer->Wnd = NULL;
    Layer->WindowRectValid = FALSE;
    g_ChildLayerWnds[Layer - g_Redirects] = NULL;
}

/* The frame is a layer of its own again, because the backing that it was merged into is not below it any more */
static VOID
IntCompositionForgetMerge(_Inout_ PWND_REDIRECT Redirect)
{
    IntCompositionSetDirect(Redirect, 0);
    IntCompositionForgetDxDirty(Redirect);
    Redirect->DxDirectLinger = 0;
    Redirect->DxMergedUpdateId = 0;
    Redirect->DxHiddenUpdateId = 0;
}

static VOID
IntCompositionForgetMergedFrames(_Inout_ REDIRECT_ENTRY *Top)
{
    ULONG Index;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Top->Wnd != NULL);
    IntCompositionForgetMerge(&Top->Redirect);
    for (Index = 0; Index < g_RedirectHighWater; ++Index)
    {
        if (g_ChildLayerWnds[Index] != NULL && g_Redirects[Index].Redirect.DxTopWnd == Top->Wnd)
            IntCompositionForgetMerge(&g_Redirects[Index].Redirect);
    }
}

static VOID
IntCompositionKeepOnlyFrame(_Inout_ REDIRECT_ENTRY *Entry)
{
    PWND Wnd = Entry->Wnd;
    WND_REDIRECT Redirect;
    PRECTL BlurRects = Entry->BlurRects;
    ULONG BlurRectCount = Entry->BlurRectCount;
    ULONG BlurFlags = Entry->BlurFlags;

    IntCompositionCancelAnimation(Entry);
    if (Entry->WindowRectValid && IntCompositionDamageHeld(&Entry->Redirect, &Entry->WindowRect))
        IntCompositionMarkDamage(FALSE);
    if (Entry->WindowRectValid && IntCompositionAccumulatePositionDamage(&Entry->WindowRect))
        IntCompositionMarkDamage(FALSE);
    IntCompositionRetirePulledFront(Entry);
    IntCompositionFreeSurface(&Entry->Redirect, TRUE);
    IntCompositionForgetMerge(&Entry->Redirect);
    Redirect = Entry->Redirect;
    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->Wnd = Wnd;
    Entry->Redirect = Redirect;
    Entry->BlurRects = BlurRects;
    Entry->BlurRectCount = BlurRectCount;
    Entry->BlurFlags = BlurFlags;
    Entry->Damaged = TRUE;
}

/* The entry changes its kind in place, because the compositor knows the frames it holds by the entry */
VOID
IntCompositionOnParentChange(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *Entry, *Layer;
    ULONG i;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Wnd != NULL);
    if (!gbCompositionEnabled)
        return;

    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_ChildLayerWnds[i] == NULL ||
            (g_ChildLayerWnds[i] != Wnd && !IntIsChildWindow(Wnd, g_ChildLayerWnds[i])))
            continue;
        if (g_Redirects[i].WindowRectValid && IntCompositionAccumulatePositionDamage(&g_Redirects[i].WindowRect))
            IntCompositionMarkDamage(FALSE);
        g_Redirects[i].WindowRectValid = FALSE;
        g_Redirects[i].Damaged = TRUE;
        IntCompositionForgetMerge(&g_Redirects[i].Redirect);
        g_Redirects[i].Redirect.DxTopWnd = IntCompositionTopLevel(g_ChildLayerWnds[i]);
    }

    Entry = IntCompositionFind(Wnd);
    Layer = IntCompositionFindChildLayer(Wnd);
    ASSERT(Entry == NULL || Layer == NULL || Entry->Redirect.DxGlobalShare == 0);
    if (IntCompositionIsTopLevel(Wnd))
    {
        if (Layer == NULL)
            return;
        if (Entry != NULL)
        {
            ASSERT(Layer->BlurRects == NULL);
            Layer->BlurRects = Entry->BlurRects;
            Layer->BlurRectCount = Entry->BlurRectCount;
            Layer->BlurFlags = Entry->BlurFlags;
            Entry->BlurRects = NULL;
            IntCompositionFreeEntry(Entry);
        }
        g_ChildLayerWnds[Layer - g_Redirects] = NULL;
        g_RedirectWnds[Layer - g_Redirects] = Wnd;
        Layer->Minimized = (Wnd->style & WS_MINIMIZE) != 0;
        Layer->Maximized = (Wnd->style & WS_MAXIMIZE) != 0;
        ASSERT(IntCompositionFind(Wnd) == Layer);
        ASSERT(IntCompositionFindChildLayer(Wnd) == NULL);
    }
    else if (Entry != NULL && Entry->Redirect.DxGlobalShare != 0)
    {
        if (!IntCompositionMayAddChildLayer(Wnd))
        {
            IntCompositionFreeDxSurface(&Entry->Redirect);
            return;
        }
        IntCompositionKeepOnlyFrame(Entry);
        g_RedirectWnds[Entry - g_Redirects] = NULL;
        g_ChildLayerWnds[Entry - g_Redirects] = Wnd;
        Entry->Redirect.DxTopWnd = IntCompositionTopLevel(Wnd);
        DceResetActiveDCEs(Wnd);
        ASSERT(IntCompositionFind(Wnd) == NULL);
        ASSERT(IntCompositionFindChildLayer(Wnd) == Entry);
    }
}

VOID
IntCompositionOnWindowDestroy(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;
    ULONG i;

    IntFlipWindowChanged(Wnd);
    for (i = 0; Wnd != NULL && i < DWM_MAX_GPU_OUTPUTS; ++i)
    {
        if (g_DwmGpuOutputs[i].Owner.Window == (ULONG_PTR)UserHMGetHandle(Wnd))
            (VOID)IntCompositionReleaseGpuOutput(&g_DwmGpuOutputs[i], TRUE);
    }

    if (Wnd != NULL)
    {
        IntDCompositionOnWindowDestroy(Wnd);
        IntCompositionDropChrome(Wnd);
    }

    /* Drop any GL mark: the PWND may be recycled for an unrelated window. */
    for (i = 0; i < COMPOSITION_MAX_GL; i++)
        if (g_GlWindows[i] == Wnd)
            g_GlWindows[i] = NULL;

    if (Wnd != NULL && (e = IntCompositionFindChildLayer(Wnd)) != NULL)
        IntCompositionFreeChildLayer(e);

    e = IntCompositionFind(Wnd);
    if (e != NULL)
        IntCompositionFreeEntry(e);
}

static VOID
IntCompositionDefaultMinimizeRect(_In_ PWND Wnd, _Out_ PRECTL prc)
{
    PMONITOR pMonitor = UserMonitorFromRect((PRECTL)&Wnd->rcWindow,
                                            MONITOR_DEFAULTTONEAREST);
    RECTL rcMonitor, rcWork;
    LONG cx, cy;

    if (pMonitor == NULL)
    {
        rcMonitor.left = 0;
        rcMonitor.top = 0;
        rcMonitor.right = UserGetSystemMetrics(SM_CXSCREEN);
        rcMonitor.bottom = UserGetSystemMetrics(SM_CYSCREEN);
        rcWork = rcMonitor;
    }
    else
    {
        rcMonitor = *(PRECTL)&pMonitor->rcMonitor;
        rcWork = *(PRECTL)&pMonitor->rcWork;
    }

    cx = UserGetSystemMetrics(SM_CXMINIMIZED);
    cy = UserGetSystemMetrics(SM_CYSIZE) + 2 * UserGetSystemMetrics(SM_CYSIZEFRAME);
    if (cx <= 0) cx = 160;
    if (cy <= 0) cy = 32;

    if (rcWork.bottom < rcMonitor.bottom)
    {
        prc->top = rcWork.bottom;
        prc->bottom = rcMonitor.bottom;
    }
    else if (rcWork.top > rcMonitor.top)
    {
        prc->top = rcMonitor.top;
        prc->bottom = rcWork.top;
    }
    else
    {
        prc->top = rcMonitor.bottom - cy;
        prc->bottom = rcMonitor.bottom;
    }

    if (rcWork.right < rcMonitor.right)
    {
        prc->left = rcWork.right;
        prc->right = rcMonitor.right;
        prc->top = (Wnd->rcWindow.top + Wnd->rcWindow.bottom) / 2 - cy / 2;
        prc->bottom = prc->top + cy;
    }
    else if (rcWork.left > rcMonitor.left)
    {
        prc->left = rcMonitor.left;
        prc->right = rcWork.left;
        prc->top = (Wnd->rcWindow.top + Wnd->rcWindow.bottom) / 2 - cy / 2;
        prc->bottom = prc->top + cy;
    }
    else
    {
        prc->left = (Wnd->rcWindow.left + Wnd->rcWindow.right) / 2 - cx / 2;
        prc->right = prc->left + cx;
    }
}

VOID
IntCompositionQueryMinimizeRect(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;
    RECTL rc;
    BOOL FromShell;

    if (!gbCompositionEnabled || !g_DwmAttached)
        return;
    if (IntCompositionFind(Wnd) == NULL)
        return;

    FromShell = co_IntGetShellMinRect(UserHMGetHandle(Wnd), &rc);

    e = IntCompositionFind(Wnd);
    if (e == NULL)
        return;
    if (!FromShell)
        IntCompositionDefaultMinimizeRect(Wnd, &rc);
    e->MinRect = rc;
    e->MinRectValid = (rc.right > rc.left && rc.bottom > rc.top);
}

/*
 * Stop an animation that has not run to completion. The last frame was drawn
 * at an interpolated rectangle that belongs to neither the window's old nor
 * its new bounds, so nothing else would ever recompose those pixels.
 */
static VOID
IntCompositionCancelAnimation(_Inout_ REDIRECT_ENTRY *Entry)
{
    if (Entry->AnimFlags == 0)
        return;

    IntCompositionEndDxAnimation(Entry);
    Entry->AnimFlags = 0;
    Entry->AnimPending = FALSE;
    if (IntCompositionAccumulatePositionDamage(&Entry->AnimDamage))
        IntCompositionMarkDamage(FALSE);
}

static VOID
IntCompositionStartAnimation(_Inout_ REDIRECT_ENTRY *Entry,
                             _In_ const RECTL *Window, _In_ const RECTL *Target,
                             _In_ ULONG Flags)
{
    /* A replaced animation leaves its last frame behind just like a cancelled one */
    IntCompositionCancelAnimation(Entry);

    if (!gspv.animationinfo.iMinAnimate)
        return;
    if (Window->right <= Window->left || Window->bottom <= Window->top ||
        Target->right <= Target->left || Target->bottom <= Target->top)
    {
        return;
    }

    if (Entry->Redirect.FrontHeld && Entry->Wnd != NULL && Flags != DWM_ANIM_MAXIMIZE)
    {
        IntCompositionDamageHeld(&Entry->Redirect, (PRECTL)&Entry->Wnd->rcWindow);
        Entry->Redirect.FrontScaled = TRUE;
        Entry->Redirect.FrontOffset.x = Entry->Redirect.FrontOffset.y = 0;
    }
    Entry->AnimRect = *Window;
    Entry->AnimTarget = *Target;
    Entry->AnimCurve = 0;
    Entry->AnimAnchor.x = (Target->left + Target->right) / 2;
    Entry->AnimAnchor.y = Target->top;
    Entry->AnimFlags = Flags;
    Entry->AnimStart = (LONGLONG)KeQueryInterruptTime();
    Entry->AnimDxValid = Flags == DWM_ANIM_MINIMIZE && Entry->Redirect.DxGlobalShare != 0 &&
                         Entry->Redirect.DxPublishedUpdateId != 0 && !IntCompositionFrameHidden(&Entry->Redirect);
    if (Entry->AnimDxValid)
    {
        Entry->AnimDxGlobalShare = Entry->Redirect.DxGlobalShare;
        Entry->AnimDxGeneration = Entry->Redirect.DxGeneration;
        Entry->AnimDxAdapterLuid = Entry->Redirect.DxAdapterLuid;
        Entry->AnimDxUpdateId = Entry->Redirect.DxPublishedUpdateId;
        Entry->AnimDxInfo = Entry->Redirect.DxInfo;
        Entry->AnimDxDrawWidth = Entry->Redirect.DxDrawWidth;
        Entry->AnimDxDrawHeight = Entry->Redirect.DxDrawHeight;
        Entry->AnimDxSourceWidth = Entry->Redirect.DxSourceWidth;
        Entry->AnimDxSourceHeight = Entry->Redirect.DxSourceHeight;
        Entry->AnimDxRotation = Entry->Redirect.DxRotation;
        Entry->AnimDxColorSpace = Entry->Redirect.DxColorSpace;
    }
    if (Flags == DWM_ANIM_MINIMIZE)
        Entry->AnimDuration = COMPOSITION_ANIM_MINIMIZE_100NS;
    else if (Flags == DWM_ANIM_MOVE || Flags == DWM_ANIM_MAXIMIZE)
        Entry->AnimDuration = COMPOSITION_ANIM_MOVE_100NS;
    else
        Entry->AnimDuration = COMPOSITION_ANIM_RESTORE_100NS;
    Entry->AnimDuration = DwmScaleAnimation(Entry->AnimDuration, IntCompositionAnimationScale());
    Entry->AnimDamage = (Flags == DWM_ANIM_MINIMIZE) ? *Window : *Target;
    if (Flags == DWM_ANIM_MOVE || Flags == DWM_ANIM_MAXIMIZE)
        RECTL_bUnionRect(&Entry->AnimDamage, (PRECTL)Window, (PRECTL)Target);
    IntCompositionMarkDamage(FALSE);
}

static ULONG
IntCompositionCubeRoot(_In_ ULONGLONG Value)
{
    ULONG Low = 0, High = COMPOSITION_ANIM_SCALE;

    while (Low < High)
    {
        ULONG Mid = (Low + High + 1) >> 1;

        if ((ULONGLONG)Mid * Mid * Mid <= Value)
            Low = Mid;
        else
            High = Mid - 1;
    }
    return Low;
}

static ULONG
IntCompositionEase(_In_ ULONG Progress, _In_ BOOL Accelerate)
{
    ULONGLONG t, p;

    if (Accelerate)
        Progress = COMPOSITION_ANIM_SCALE - Progress;
    t = IntCompositionCubeRoot((ULONGLONG)Progress << 32);
    p = ((3 * t * t) >> 16) - ((2 * t * t * t) >> 32);
    if (p > COMPOSITION_ANIM_SCALE)
        p = COMPOSITION_ANIM_SCALE;
    if (Accelerate)
        return COMPOSITION_ANIM_SCALE - (ULONG)p;
    return (ULONG)p;
}

static ULONG
IntCompositionBezierAxis(_In_ ULONG t, _In_ ULONG P1, _In_ ULONG P2)
{
    ULONGLONG a = COMPOSITION_ANIM_SCALE - t, aa = (a * a) >> 16, tt = ((ULONGLONG)t * t) >> 16;

    ASSERT(t <= COMPOSITION_ANIM_SCALE && P1 <= COMPOSITION_ANIM_SCALE && P2 <= COMPOSITION_ANIM_SCALE);
    return (ULONG)(((3 * ((aa * t) >> 16) * P1) >> 16) + ((3 * ((a * tt) >> 16) * P2) >> 16) + ((tt * t) >> 16));
}

static ULONG
IntCompositionCurve(_In_ ULONG Progress, _In_ ULONG Curve)
{
    ULONG X1 = ((Curve >> 24) & 0xFFu) * COMPOSITION_ANIM_SCALE / 255;
    ULONG Y1 = ((Curve >> 16) & 0xFFu) * COMPOSITION_ANIM_SCALE / 255;
    ULONG X2 = ((Curve >> 8) & 0xFFu) * COMPOSITION_ANIM_SCALE / 255;
    ULONG Y2 = (Curve & 0xFFu) * COMPOSITION_ANIM_SCALE / 255;
    ULONG Low = 0, High = COMPOSITION_ANIM_SCALE, Index, Value;

    if (Progress >= COMPOSITION_ANIM_SCALE)
        return COMPOSITION_ANIM_SCALE;
    for (Index = 0; Index < 20 && Low < High; ++Index)
    {
        ULONG Mid = (Low + High) / 2;

        if (IntCompositionBezierAxis(Mid, X1, X2) < Progress)
            Low = Mid + 1;
        else
            High = Mid;
    }
    Value = IntCompositionBezierAxis(Low, Y1, Y2);
    return min(Value, (ULONG)COMPOSITION_ANIM_SCALE);
}

static LONGLONG
IntCompositionDrivenElapsed(_In_opt_ PWND Wnd, _In_ LONGLONG Elapsed, _In_ LONGLONG Duration)
{
    ULONG_PTR Progress = Wnd != NULL && AtomDwmTransitionProgress != 0 ?
                         (ULONG_PTR)UserGetProp(Wnd, AtomDwmTransitionProgress, FALSE) : 0;

    if (Progress == 0 || Progress > 1001)
        return Elapsed;
    return (LONGLONG)(Progress - 1) * Duration / 1000;
}

static LONG
IntCompositionAnimEdge(_In_ LONG Edge, _In_ LONG Anchor, _In_ ULONG Scale)
{
    return Anchor + (LONG)(((LONGLONG)(Edge - Anchor) * Scale) /
                           COMPOSITION_ANIM_SCALE);
}

static VOID
IntCompositionRaiseMinimizeAnimations(_In_ ULONG Count)
{
    ULONG End = Count;
    ULONG Index;

    ASSERT(Count <= DWM_MAX_WINDOWS);
    for (Index = Count; Index-- > 0;)
    {
        DWM_WIN Animated;

        if (g_DwmFrameWindows[Index].AnimFlags != DWM_ANIM_MINIMIZE)
            continue;
        End--;
        if (Index == End)
            continue;
        Animated = g_DwmFrameWindows[Index];
        RtlMoveMemory(&g_DwmFrameWindows[Index], &g_DwmFrameWindows[Index + 1], (End - Index) * sizeof(DWM_WIN));
        g_DwmFrameWindows[End] = Animated;
    }
}

static BOOL
IntCompositionEvaluateAnimation(_Inout_ REDIRECT_ENTRY *Entry,
                                _In_ LONGLONG Now, _Out_ PRECTL prc,
                                _Out_ PRECTL prcDamage)
{
    LONGLONG Elapsed = IntCompositionDrivenElapsed(Entry->Wnd, Now - Entry->AnimStart, Entry->AnimDuration);
    ULONG u, s;
    RECTL rc;

    if (!gspv.animationinfo.iMinAnimate || Entry->AnimDuration <= 0 || Elapsed >= Entry->AnimDuration)
    {
        RECTL_bUnionRect(prcDamage, &Entry->AnimDamage, &Entry->AnimRect);
        /* A move ends at its target, not where it started: the window is drawn
         * there at full size on this frame, beyond the last interpolated rect. */
        if (Entry->AnimFlags == DWM_ANIM_MOVE || Entry->AnimFlags == DWM_ANIM_MAXIMIZE)
            RECTL_bUnionRect(prcDamage, prcDamage, &Entry->AnimTarget);
        IntCompositionEndDxAnimation(Entry);
        Entry->AnimFlags = 0;
        return FALSE;
    }
    if (Elapsed < 0)
        Elapsed = 0;

    u = (ULONG)((Elapsed * COMPOSITION_ANIM_SCALE) / Entry->AnimDuration);
    if (Entry->AnimFlags == DWM_ANIM_MINIMIZE)
        s = COMPOSITION_ANIM_SCALE - IntCompositionEase(u, TRUE);
    else if (Entry->AnimCurve != 0)
        s = IntCompositionCurve(u, Entry->AnimCurve);
    else
        s = IntCompositionEase(u, FALSE);

    if (Entry->AnimFlags == DWM_ANIM_MOVE || Entry->AnimFlags == DWM_ANIM_MAXIMIZE)
    {
        rc.left = IntCompositionAnimEdge(Entry->AnimTarget.left,
                                         Entry->AnimRect.left, s);
        rc.top = IntCompositionAnimEdge(Entry->AnimTarget.top,
                                        Entry->AnimRect.top, s);
        rc.right = IntCompositionAnimEdge(Entry->AnimTarget.right,
                                          Entry->AnimRect.right, s);
        rc.bottom = IntCompositionAnimEdge(Entry->AnimTarget.bottom,
                                           Entry->AnimRect.bottom, s);
    }
    else
    {
        rc.left = IntCompositionAnimEdge(Entry->AnimRect.left, Entry->AnimAnchor.x, s);
        rc.top = IntCompositionAnimEdge(Entry->AnimRect.top, Entry->AnimAnchor.y, s);
        rc.right = IntCompositionAnimEdge(Entry->AnimRect.right, Entry->AnimAnchor.x, s);
        rc.bottom = IntCompositionAnimEdge(Entry->AnimRect.bottom, Entry->AnimAnchor.y, s);
    }
    if (rc.right <= rc.left)
        rc.right = rc.left + 1;
    if (rc.bottom <= rc.top)
        rc.bottom = rc.top + 1;

    RECTL_bUnionRect(prcDamage, &Entry->AnimDamage, &rc);
    Entry->AnimDamage = rc;
    *prc = rc;
    return TRUE;
}

static VOID
IntCompositionUnpackPoint(_In_ ULONG_PTR Value, _Out_ LONG *px, _Out_ LONG *py)
{
    *px = (LONG)(Value & 0xFFFFu) - 0x8000;
    *py = (LONG)((Value >> 16) & 0xFFFFu) - 0x8000;
}

static VOID
IntCompositionApplyTransition(_Inout_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd, _In_ const RECTL *FromRect);

static VOID
IntCompositionStartTransition(_Inout_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd,
                              _In_ ULONG_PTR Request, _In_ LONGLONG Now)
{
    ULONG_PTR FromLT = 0, FromRB = 0;
    RECTL From = *(PRECTL)&Wnd->rcWindow;
    ULONG CurrentAlpha = 255;
    LONG CurrentDx = 0, CurrentDy = 0;
    BOOL Interrupted = FALSE;

    if (Entry->TransActive && Entry->TransDuration > 0 && Now > Entry->TransStart &&
        Now - Entry->TransStart < Entry->TransDuration)
    {
        ULONG Progress = (ULONG)(((Now - Entry->TransStart) * COMPOSITION_ANIM_SCALE) / Entry->TransDuration);
        ULONG Scale = Entry->TransCurve != 0 ? IntCompositionCurve(Progress, Entry->TransCurve) :
                                               IntCompositionEase(Progress, FALSE);

        CurrentAlpha = (ULONG)((LONG)Entry->TransFromAlpha +
                               (LONG)(((LONGLONG)((LONG)Entry->TransToAlpha - (LONG)Entry->TransFromAlpha) *
                                       Scale) / COMPOSITION_ANIM_SCALE));
        CurrentDx = (LONG)(((LONGLONG)Entry->TransDx * (COMPOSITION_ANIM_SCALE - Scale)) / COMPOSITION_ANIM_SCALE);
        CurrentDy = (LONG)(((LONGLONG)Entry->TransDy * (COMPOSITION_ANIM_SCALE - Scale)) / COMPOSITION_ANIM_SCALE);
        Interrupted = TRUE;
    }

    Entry->TransSeq = (ULONG)(Request >> 24) & 0xFFu;
    Entry->TransFromAlpha = (ULONG)Request & 0xFFu;
    Entry->TransToAlpha = (ULONG)(Request >> 8) & 0xFFu;
    Entry->TransDuration = (LONGLONG)((Request >> 16) & 0xFFu) *
                           DWM_TRANSITION_UNIT_MS * 10000LL;
    Entry->TransDuration = DwmScaleAnimation(Entry->TransDuration, IntCompositionAnimationScale());
    Entry->TransStart = Now;
    Entry->TransHold = FALSE;
    Entry->TransCurve = AtomDwmTransitionCurve != 0 ? (ULONG)(ULONG_PTR)UserGetProp(Wnd, AtomDwmTransitionCurve, FALSE) : 0;
    if (AtomDwmTransitionFromLT != 0 && AtomDwmTransitionFromRB != 0)
    {
        FromLT = (ULONG_PTR)UserGetProp(Wnd, AtomDwmTransitionFromLT, FALSE);
        FromRB = (ULONG_PTR)UserGetProp(Wnd, AtomDwmTransitionFromRB, FALSE);
    }
    if (FromLT != 0 && FromRB != 0)
    {
        IntCompositionUnpackPoint(FromLT, &From.left, &From.top);
        IntCompositionUnpackPoint(FromRB, &From.right, &From.bottom);
    }
    else if (Interrupted)
    {
        Entry->TransFromAlpha = CurrentAlpha;
        RECTL_vOffsetRect(&From, CurrentDx, CurrentDy);
    }
    IntCompositionApplyTransition(Entry, Wnd, &From);
}

static VOID
IntCompositionApplyTransition(_Inout_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd, _In_ const RECTL *FromRect)
{
    RECTL From = *FromRect;

    Entry->TransDx = From.left - Wnd->rcWindow.left;
    Entry->TransDy = From.top - Wnd->rcWindow.top;
    Entry->TransActive = gspv.animationinfo.iMinAnimate && Entry->TransDuration > 0 &&
                         From.right > From.left && From.bottom > From.top;
    if (!Entry->TransActive)
    {
        Entry->TransHold = Entry->TransToAlpha < 255;
        return;
    }
    if (From.right - From.left != Wnd->rcWindow.right - Wnd->rcWindow.left ||
        From.bottom - From.top != Wnd->rcWindow.bottom - Wnd->rcWindow.top)
    {
        Entry->TransDx = 0;
        Entry->TransDy = 0;
        IntCompositionStartAnimation(Entry, &From, (PRECTL)&Wnd->rcWindow, DWM_ANIM_MOVE);
        if (Entry->AnimFlags == DWM_ANIM_MOVE)
        {
            Entry->AnimDuration = Entry->TransDuration;
            Entry->AnimCurve = Entry->TransCurve;
        }
    }
    Entry->TransDamage = From;
    RECTL_bUnionRect(&Entry->TransDamage, &Entry->TransDamage, (PRECTL)&Wnd->rcWindow);
}

static VOID
IntCompositionStartOpenTransition(_Inout_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd, _In_ LONGLONG Now)
{
    PWND Desktop = UserGetDesktopWindow();
    ULONG_PTR Open;
    ULONG Scale;
    LONG Width, Height, InsetX, InsetY;
    RECTL From;

    if (AtomDwmOpenTransition == 0 || Desktop == NULL || Wnd->spwndParent != Desktop ||
        (Wnd->style & (WS_CHILD | WS_MINIMIZE)) || (Wnd->style & WS_CAPTION) != WS_CAPTION ||
        (Wnd->ExStyle & WS_EX_TOOLWINDOW))
        return;
    Open = (ULONG_PTR)UserGetProp(Desktop, AtomDwmOpenTransition, FALSE);
    Scale = (ULONG)Open & 0x3FFu;
    if (Scale == 0 || Scale > 1000 || ((Open >> 10) & 0xFFu) == 0)
        return;
    Width = Wnd->rcWindow.right - Wnd->rcWindow.left;
    Height = Wnd->rcWindow.bottom - Wnd->rcWindow.top;
    if (Width <= 0 || Height <= 0)
        return;
    InsetX = (LONG)(((LONGLONG)Width * (1000 - Scale)) / 2000);
    InsetY = (LONG)(((LONGLONG)Height * (1000 - Scale)) / 2000);
    From.left = Wnd->rcWindow.left + InsetX;
    From.top = Wnd->rcWindow.top + InsetY;
    From.right = Wnd->rcWindow.right - InsetX;
    From.bottom = Wnd->rcWindow.bottom - InsetY;
    Entry->TransFromAlpha = 0;
    Entry->TransToAlpha = 255;
    Entry->TransDuration = DwmScaleAnimation((LONGLONG)((Open >> 10) & 0xFFu) * DWM_TRANSITION_UNIT_MS * 10000LL,
                                             IntCompositionAnimationScale());
    Entry->TransStart = Now;
    Entry->TransHold = FALSE;
    Entry->TransCurve = AtomDwmOpenTransitionCurve != 0 ?
                        (ULONG)(ULONG_PTR)UserGetProp(Desktop, AtomDwmOpenTransitionCurve, FALSE) : 0;
    IntCompositionApplyTransition(Entry, Wnd, &From);
}

static ULONG
IntCompositionEvaluateTransition(_Inout_ REDIRECT_ENTRY *Entry, _In_ PWND Wnd,
                                 _In_ LONGLONG Now, _Inout_ PDWM_WIN Frame,
                                 _Inout_ PRECTL prcDamage)
{
    LONGLONG Elapsed;
    ULONG Scale, Progress;
    RECTL rcNow;
    LONG x, y;

    if (!Entry->TransActive)
        return Entry->TransHold ? Entry->TransToAlpha : 255;

    Elapsed = IntCompositionDrivenElapsed(Wnd, Now - Entry->TransStart, Entry->TransDuration);
    if (Elapsed < 0)
        Elapsed = 0;
    if (Elapsed >= Entry->TransDuration)
    {
        Entry->TransActive = FALSE;
        Entry->TransHold = Entry->TransToAlpha < 255;
        RECTL_bUnionRect(prcDamage, prcDamage, &Entry->TransDamage);
        RECTL_bUnionRect(prcDamage, prcDamage, (PRECTL)&Wnd->rcWindow);
        return Entry->TransToAlpha;
    }

    Progress = (ULONG)((Elapsed * COMPOSITION_ANIM_SCALE) / Entry->TransDuration);
    Scale = Entry->TransCurve != 0 ? IntCompositionCurve(Progress, Entry->TransCurve) : IntCompositionEase(Progress, FALSE);
    x = Frame->x +
        (LONG)(((LONGLONG)Entry->TransDx * (COMPOSITION_ANIM_SCALE - Scale)) / COMPOSITION_ANIM_SCALE);
    y = Frame->y +
        (LONG)(((LONGLONG)Entry->TransDy * (COMPOSITION_ANIM_SCALE - Scale)) / COMPOSITION_ANIM_SCALE);
    if (Entry->AnimFlags == 0)
    {
        Frame->x = x;
        Frame->y = y;
    }
    rcNow.left = x;
    rcNow.top = y;
    rcNow.right = x + Frame->cx;
    rcNow.bottom = y + Frame->cy;
    RECTL_bUnionRect(prcDamage, prcDamage, &Entry->TransDamage);
    RECTL_bUnionRect(prcDamage, prcDamage, &rcNow);
    Entry->TransDamage = rcNow;
    return (ULONG)((LONG)Entry->TransFromAlpha +
                   (LONG)(((LONGLONG)((LONG)Entry->TransToAlpha - (LONG)Entry->TransFromAlpha) *
                           Scale) / COMPOSITION_ANIM_SCALE));
}

static VOID
IntCompositionMoveBack(_Inout_ PWND_REDIRECT From, _Out_ PWND_REDIRECT To)
{
    RtlZeroMemory(To, sizeof(*To));
    To->psurf = From->psurf;
    To->hbmp = From->hbmp;
    To->BackSection = From->BackSection;
    To->BackView = From->BackView;
    To->BackViewSize = From->BackViewSize;
    To->cx = From->cx;
    To->cy = From->cy;
    From->psurf = NULL;
    From->hbmp = NULL;
    From->BackSection = NULL;
    From->BackView = NULL;
    From->BackViewSize = 0;
    From->BackGlobalShare = 0;
    From->cx = From->cy = 0;
}

static BOOL
IntCompositionCopyPicture(_Inout_ PSURFACE psurfTo, _In_ PSURFACE psurfFrom, _In_ LONG cx, _In_ LONG cy)
{
    RECTL Bounds = {0, 0, cx, cy};
    POINTL Origin = {0, 0};
    PPDEVOBJ ppdev = IntCompositionLockDevice();
    BOOL Copied;

    Copied = ppdev != NULL &&
             IntEngBitBlt(&psurfTo->SurfObj, &psurfFrom->SurfObj, NULL, NULL, NULL, &Bounds, &Origin,
                          NULL, NULL, NULL, ROP4_SRCCOPY);
    IntCompositionUnlockDevice(ppdev);
    return Copied;
}

static BOOL
IntCompositionRefreshBack(_Inout_ PWND_REDIRECT r)
{
    RECTL Bounds = {0, 0, r->cx, r->cy};
    POINTL Origin = {0, 0};
    PPDEVOBJ ppdev = IntCompositionLockDevice();
    BOOL Copied = ppdev != NULL;

    ASSERT(!r->Virtual);
    ASSERT(r->FrontCx == r->cx && r->FrontCy == r->cy);
    if (Copied && r->BackDirtyValid)
    {
        POINTL Source = {r->BackDirtyRect.left, r->BackDirtyRect.top};

        Copied = IntEngBitBlt(&r->psurfFront->SurfObj, &r->psurf->SurfObj, NULL, NULL, NULL, &r->BackDirtyRect, &Source,
                              NULL, NULL, NULL, ROP4_SRCCOPY);
    }
    Copied = Copied && IntEngBitBlt(&r->psurf->SurfObj, &r->psurfFront->SurfObj, NULL, NULL, NULL, &Bounds, &Origin,
                                    NULL, NULL, NULL, ROP4_SRCCOPY);
    IntCompositionUnlockDevice(ppdev);
    return Copied;
}

static VOID
IntCompositionKeepPicture(_Inout_ REDIRECT_ENTRY *Entry, _In_ BOOL Synchronized)
{
    PWND_REDIRECT r = &Entry->Redirect;
    WND_REDIRECT Kept;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_DisplayChange == CompositionDisplaySwitching);
    ASSERT(Entry->PictureSource == NULL);
    Entry->PictureComplete = r->FrontValid && !r->FrontHeld &&
                             !IntCompositionPaintOpen(Entry, (LONGLONG)KeQueryInterruptTime());
    if (!g_LostPicturesOwed)
        Entry->PictureLost = FALSE;
    if (r->BackSection != NULL)
    {
        if (r->FrontValid && !r->FrontHeld && !r->Virtual && IntCompositionIsGLWindow(Entry->Wnd) &&
            !IntCompositionRefreshBack(r))
        {
            Entry->PictureLost = TRUE;
        }
        IntCompositionMoveBack(r, &Kept);
    }
    else
    {
        RtlZeroMemory(&Kept, sizeof(Kept));
        if (r->psurf != NULL && Synchronized && (Entry->Wnd->style & WS_VISIBLE))
        {
            InterlockedExchangePointer((PVOID *)&Entry->PictureSource, r->psurf);
            Kept.psurf = IntCompositionCreateSharedBuffer(r->cx, r->cy, FALSE, &Kept.hbmp, &Kept.BackSection,
                                                          &Kept.BackView, &Kept.BackViewSize, &Kept.BackGlobalShare);
            ASSERT(Kept.BackGlobalShare == 0);
        }
        if (Kept.psurf != NULL)
        {
            Kept.cx = r->cx;
            Kept.cy = r->cy;
            if (!IntCompositionCopyPicture(Kept.psurf, r->psurf, r->cx, r->cy))
                IntCompositionFreeSurface(&Kept, TRUE);
        }
    }
    IntCompositionFreeSurface(r, TRUE);
    if (Kept.psurf == NULL)
        return;
    r->psurf = Kept.psurf;
    r->hbmp = Kept.hbmp;
    r->BackSection = Kept.BackSection;
    r->BackView = Kept.BackView;
    r->BackViewSize = Kept.BackViewSize;
    r->BackGeneration = ++g_FrontGeneration;
    r->cx = Kept.cx;
    r->cy = Kept.cy;
}

static VOID
IntCompositionRestorePicture(_Inout_ REDIRECT_ENTRY *Entry)
{
    PWND_REDIRECT r = &Entry->Redirect;
    WND_REDIRECT Kept;
    LONG cx, cy;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_DisplayChange == CompositionDisplayRestoring);
    ASSERT(r->psurfFront == NULL);
    ASSERT(!r->FrontValid);
    InterlockedExchangePointer((PVOID *)&Entry->PictureSource, r->psurf);
    IntCompositionMoveBack(r, &Kept);
    IntCompositionEnsureSurface(Entry->Wnd, r);
    cx = Kept.cx;
    cy = Kept.cy;
    if (r->psurf == NULL || Kept.psurf == NULL || r->cx != Kept.cx || r->cy != Kept.cy ||
        !IntCompositionCopyPicture(r->psurf, Kept.psurf, cx, cy))
    {
        Entry->PictureLost = TRUE;
    }
    else if (Entry->PictureComplete && !Entry->PictureLost && r->psurfFront != NULL &&
             IntCompositionCopyPicture(r->psurfFront, Kept.psurf, cx, cy))
    {
        r->FrontValid = TRUE;
        IntCompositionHideMergedFrames(Entry);
        r->BaseUpdateId = ++g_BaseUpdateSequence;
        r->BasePublishedFrame = g_DwmFrameIssued + 1;
        r->BackDirtyValid = FALSE;
        r->rcFrontClient = r->rcClient;
        r->FrontClientLogCx = r->ClientLogCx;
        r->FrontClientLogCy = r->ClientLogCy;
    }
    IntCompositionFreeSurface(&Kept, TRUE);
}

/*
 * A window's position/size/Z-order changed. Resize the backing when needed
 * (DceResetActiveDCEs then re-redirects any live DCs at the new surface —
 * this hook must run before it) and always schedule a recompose so pure
 * moves/Z-order changes reach the screen without waiting for a paint.
 */
VOID
IntCompositionOnDisplayChangeBegin(VOID)
{
    UINT64 Fence;
    BOOL Synchronized;
    LONG Change;
    ULONG i;

    if (!gbCompositionEnabled)
        return;

    ASSERT(UserIsEnteredExclusive());
    Change = InterlockedExchange(&g_DisplayChange, CompositionDisplaySwitching);
    ASSERT(Change == CompositionDisplayStable);
    IntFlipEvent();
    RtlZeroMemory(&g_Flip.Refused, sizeof(g_Flip.Refused));
    Synchronized = gpmdev != NULL && GreSynchronizeRedirectionBitmaps(gpmdev, &Fence) == 0;
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        REDIRECT_ENTRY *e = &g_Redirects[i];

        if (e->Wnd == NULL)
            continue;
        IntCompositionKeepPicture(e, Synchronized);
        InterlockedExchange(&e->BackComplete, FALSE);
        e->Damaged = TRUE;
        DceResetActiveDCEs(e->Wnd);
        InterlockedExchangePointer((PVOID *)&e->PictureSource, NULL);
    }
    IntCompositionMarkDamage(TRUE);
}

VOID
IntCompositionOnDisplayChangeEnd(_In_ BOOL Changed)
{
    LONG Change;
    ULONG i;

    if (!gbCompositionEnabled)
        return;

    ASSERT(UserIsEnteredExclusive());
    Change = InterlockedExchange(&g_DisplayChange, CompositionDisplayRestoring);
    ASSERT(Change == CompositionDisplaySwitching);

    for (i = 0; i < g_RedirectHighWater; i++)
    {
        REDIRECT_ENTRY *e = &g_Redirects[i];

        if (e->Wnd == NULL)
            continue;
        if (g_ChildLayerWnds[i] != NULL)
        {
            ASSERT(e->Redirect.psurf == NULL);
            ASSERT(!e->PictureSourceDrawn);
            continue;
        }
        if (IntCompositionIsCompositable(e->Wnd))
        {
            IntCompositionRestorePicture(e);
        }
        else
        {
            IntCompositionFreeSurface(&e->Redirect, TRUE);
            e->PictureLost = TRUE;
        }
        DceRedirectDCs(e->Wnd);
        DceResetActiveDCEs(e->Wnd);
        InterlockedExchangePointer((PVOID *)&e->PictureSource, NULL);
        if (InterlockedExchange(&e->PictureSourceDrawn, FALSE))
            e->PictureLost = TRUE;
        if (e->PictureLost)
        {
            g_LostPicturesOwed = TRUE;
            IntCompositionForgetMergedFrames(e);
        }
    }
    InterlockedExchange(&g_ScreenReadDiscarded, g_ScreenReadRequest);
    Change = InterlockedExchange(&g_DisplayChange, CompositionDisplayStable);
    ASSERT(Change == CompositionDisplayRestoring);
    IntCompositionMarkDamage(TRUE);
    if (!Changed && !IntCompositionRedrawLostPictures())
        UserRedrawDesktop();
}

BOOL
IntCompositionRedrawLostPictures(VOID)
{
    PWND Desktop = UserGetInputDesktopWindow();
    PWND Wnd;
    BOOL Redrawn = TRUE;

    ASSERT(UserIsEnteredExclusive());
    if (!gbCompositionEnabled || !g_DwmAttached || Desktop == NULL)
        return FALSE;

    for (Wnd = Desktop->spwndChild; Wnd != NULL; Wnd = Wnd->spwndNext)
    {
        REDIRECT_ENTRY *e = IntCompositionFind(Wnd);
        PREGION Rgn;

        if (e != NULL && !e->PictureLost)
            continue;
        if (!(Wnd->style & WS_VISIBLE))
        {
            if (e != NULL)
                e->PictureLost = FALSE;
            continue;
        }
        Rgn = IntSysCreateRectpRgnIndirect(&Wnd->rcWindow);
        if (Rgn == NULL)
        {
            Redrawn = FALSE;
            continue;
        }
        IntInvalidateWindows(Wnd, Rgn, RDW_FRAME | RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
        REGION_Delete(Rgn);
        if (e != NULL)
            e->PictureLost = FALSE;
    }
    g_LostPicturesOwed = !Redrawn;
    UserRedrawDesktopPicture();
    IntCompositionDamageWindow(NULL);
    return Redrawn;
}

static VOID
IntCompositionDamageChildLayers(_In_ PWND Wnd)
{
    BOOL Damaged = FALSE;
    ULONG i;

    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_ChildLayerWnds[i] != NULL &&
            (g_ChildLayerWnds[i] == Wnd || IntIsChildWindow(Wnd, g_ChildLayerWnds[i])))
        {
            g_Redirects[i].Damaged = TRUE;
            Damaged = TRUE;
        }
    }
    if (Damaged)
        IntCompositionMarkDamage(FALSE);
}

VOID
IntCompositionOnWindowResize(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;
    BOOL PositionDamaged = FALSE;
    BOOL Maximized;
    RECTL OldWindowRect;
    BOOL OldWindowRectValid;
    BOOL Minimized;
    BOOL WasMinimized;
    BOOL MaximizeStarted = FALSE;

    if (!gbCompositionEnabled)
        return;

    IntFlipWindowChanged(Wnd);
    e = IntCompositionFind(Wnd);
    if (e == NULL)
    {
        IntCompositionDamageChildLayers(Wnd);
        IntCompositionOnWindowCreate(Wnd);
        return;
    }

    OldWindowRect = e->WindowRect;
    OldWindowRectValid = e->WindowRectValid;
    WasMinimized = e->Minimized;
    if (OldWindowRectValid)
        PositionDamaged |= IntCompositionDamageHeld(&e->Redirect, &OldWindowRect);
    Minimized = (Wnd->style & WS_MINIMIZE) != 0;
    Maximized = (Wnd->style & WS_MAXIMIZE) != 0;

    if (!IntCompositionIsCompositable(Wnd))
    {
        IntCompositionCancelAnimation(e);
    }
    else if (Minimized && !e->Minimized)
    {
        if (g_DwmAttached && OldWindowRectValid && e->MinRectValid)
            IntCompositionStartAnimation(e, &OldWindowRect, &e->MinRect,
                                         DWM_ANIM_MINIMIZE);
    }
    else if (!Minimized && e->Minimized)
    {
        if (g_DwmAttached && e->MinRectValid)
            IntCompositionStartAnimation(e, (PRECTL)&Wnd->rcWindow,
                                         &e->MinRect,
                                         DWM_ANIM_RESTORE);
    }
    else if (g_DwmAttached && OldWindowRectValid &&
             Maximized != e->Maximized)
    {
        IntCompositionStartAnimation(e, &OldWindowRect, (PRECTL)&Wnd->rcWindow,
                                     Maximized ? DWM_ANIM_MAXIMIZE : DWM_ANIM_MOVE);
        MaximizeStarted = e->AnimFlags == DWM_ANIM_MAXIMIZE;
    }
    else if (e->AnimFlags != 0 && OldWindowRectValid &&
             (OldWindowRect.left != Wnd->rcWindow.left ||
              OldWindowRect.top != Wnd->rcWindow.top ||
              OldWindowRect.right != Wnd->rcWindow.right ||
              OldWindowRect.bottom != Wnd->rcWindow.bottom))
    {
        IntCompositionCancelAnimation(e);
    }
    e->Minimized = Minimized;
    e->Maximized = Maximized;

    /* Recompose every layer intersecting both the vacated and destination
     * bounds. This preserves strict Z order without turning a small move into
     * a full-screen clear, blend and scan-out. */
    if (e->WindowRectValid)
        PositionDamaged |= IntCompositionAccumulatePositionDamage(&e->WindowRect);
    if (IntCompositionIsCompositable(Wnd))
    {
        PositionDamaged |= IntCompositionAccumulatePositionDamage((PRECTL)&Wnd->rcWindow);
        e->WindowRect = Wnd->rcWindow;
        e->WindowRectValid = TRUE;
    }
    else
    {
        e->WindowRectValid = FALSE;
    }
    if (PositionDamaged)
        IntCompositionMarkDamage(FALSE);

    if (e->Redirect.psurf != NULL && !Minimized &&
        ((e->Redirect.FrontHeld && !e->WindowRectValid) ||
         (!OldWindowRectValid &&
          (e->Redirect.cx != Wnd->rcWindow.right - Wnd->rcWindow.left ||
           e->Redirect.cy != Wnd->rcWindow.bottom - Wnd->rcWindow.top))))
    {
        IntCompositionFreeSurface(&e->Redirect, TRUE);
    }

    {
        PSURFACE psurfOld = e->Redirect.psurf;

        IntCompositionEnsureSurface(Wnd, &e->Redirect);

        /* DceResetActiveDCEs, called by co_WinPosSetWindowPos immediately
         * after this hook, rebinds long-held DCs if the backing changed. */
        if (e->Redirect.psurf != psurfOld)
        {
            InterlockedExchange(&e->BackComplete, FALSE);
            e->Damaged = TRUE;
            if (e->Redirect.FrontHeld && e->AnimFlags != 0 &&
                e->AnimFlags != DWM_ANIM_MAXIMIZE)
            {
                e->Redirect.FrontScaled = TRUE;
                e->Redirect.FrontOffset.x = e->Redirect.FrontOffset.y = 0;
            }
            else if (e->Redirect.FrontHeld && !e->Redirect.FrontScaled &&
                     OldWindowRectValid && !WasMinimized)
            {
                e->Redirect.FrontOffset.x += OldWindowRect.left - Wnd->rcWindow.left;
                e->Redirect.FrontOffset.y += OldWindowRect.top - Wnd->rcWindow.top;
            }
        }
        if (MaximizeStarted && e->Redirect.FrontHeld && !e->Redirect.FrontScaled)
            e->AnimPending = TRUE;
        if (IntCompositionDamageHeld(&e->Redirect, (PRECTL)&Wnd->rcWindow))
            IntCompositionMarkDamage(FALSE);
    }
}

VOID
IntCompositionAnimateMove(_In_opt_ PWND Wnd, _In_opt_ const RECTL *From)
{
    REDIRECT_ENTRY *e;

    if (!gbCompositionEnabled || !g_DwmAttached || Wnd == NULL || From == NULL)
        return;
    if (!IntCompositionIsCompositable(Wnd))
        return;
    e = IntCompositionFind(Wnd);
    if (e == NULL)
        return;
    if (From->left == Wnd->rcWindow.left && From->top == Wnd->rcWindow.top &&
        From->right == Wnd->rcWindow.right &&
        From->bottom == Wnd->rcWindow.bottom)
        return;
    IntCompositionStartAnimation(e, From, (PRECTL)&Wnd->rcWindow,
                                 DWM_ANIM_MOVE);
}

VOID
IntCompositionDamageWindow(_In_opt_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    if (!gbCompositionEnabled)
        return;

    if (Wnd != NULL &&
        (e = IntCompositionFind(IntCompositionTopLevel(Wnd))) != NULL)
    {
        e->Damaged = TRUE;
        /* Explicit window damage must survive a simultaneous partial backing
         * publication, whose pixel bounds alone do not cover metadata changes. */
        IntCompositionAccumulatePositionDamage((PRECTL)&e->Wnd->rcWindow);
        IntCompositionDamageHeld(&e->Redirect, (PRECTL)&e->Wnd->rcWindow);
        IntCompositionMarkDamage(FALSE);
    }
    else
    {
        IntCompositionMarkDamage(TRUE);
    }
}

VOID
IntCompositionOnLayeredStyleChange(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    ASSERT(Wnd != NULL);
    e = IntCompositionFind(Wnd);
    if (e == NULL)
        return;

    e->KeepsPicture = (Wnd->ExStyle & WS_EX_LAYERED) != 0 &&
                      (Wnd->style & WS_VISIBLE) != 0 &&
                      e->Redirect.psurf != NULL;
}

VOID
IntCompositionFramePropChanged(_In_ PWND Wnd, _In_ ATOM Atom)
{
    ASSERT(UserIsEnteredExclusive());
    if ((Atom == AtomDwmCompositionHold || Atom == AtomDwmShellHold) && Wnd == UserGetDesktopWindow())
    {
        if (gbCompositionEnabled)
            IntCompositionDwmWake();
        return;
    }
    IntCompositionDamageWindowMetadata(Wnd);
}

VOID
IntCompositionDamageWindowMetadata(_In_opt_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    if (!gbCompositionEnabled)
        return;

    IntFlipWindowChanged(Wnd);
    if (Wnd != NULL &&
        (e = IntCompositionFind(IntCompositionTopLevel(Wnd))) != NULL &&
        e->WindowRectValid &&
        IntCompositionAccumulatePositionDamage(&e->WindowRect))
    {
        IntCompositionDamageHeld(&e->Redirect, &e->WindowRect);
        IntCompositionMarkDamage(FALSE);
    }
    else
    {
        IntCompositionDamageWindow(Wnd);
    }
}

/*
 * Damage from the GDI blit path — no window context, only the DC's surface.
 * A backing surface maps to its window (pointer compare only: entries may be
 * mutating under us without the USER lock, worst case a stray Damaged flag);
 * a direct write to the primary (drag artists, desktop paint) means the whole
 * frame must be re-asserted.
 */
VOID
IntCompositionDamageBacking(_In_opt_ PSURFACE psurf,
                              _In_ const RECTL *Bounds)
{
    ULONG i;

    if (!gbCompositionEnabled)
        return;

    /* A primary write by the attached compositor publishes its completed
     * frame; it is not new desktop damage. */
    if (PsGetCurrentProcess() == g_DwmProcess)
        return;

    if (psurf != NULL && g_DisplayChange != CompositionDisplayStable)
    {
        for (i = 0; i < g_RedirectHighWater; i++)
        {
            if (ReadPointerNoFence((PVOID *)&g_Redirects[i].PictureSource) == psurf)
                InterlockedExchange(&g_Redirects[i].PictureSourceDrawn, TRUE);
        }
    }

    if (psurf != NULL)
    {
        for (i = 0; i < g_RedirectHighWater; i++)
        {
            if (g_Redirects[i].Redirect.psurf == psurf)
            {
                PWND_REDIRECT Redirect = &g_Redirects[i].Redirect;
                RECTL SurfaceBounds = {0, 0, Redirect->cx, Redirect->cy};
                RECTL Dirty;

                if (!RECTL_bIntersectRect(&Dirty, (PRECTL)Bounds, &SurfaceBounds))
                    return;
                /* FinishBlit still owns the PDEV semaphore. GETFRAME takes
                 * that same semaphore before consuming these bounds. */
                if (Redirect->BackDirtyValid)
                    RECTL_bUnionRect(&Redirect->BackDirtyRect,
                                     &Redirect->BackDirtyRect, &Dirty);
                else
                    Redirect->BackDirtyRect = Dirty;
                InterlockedExchange(&Redirect->BackDirtyValid, TRUE);
                InterlockedExchange(&g_Redirects[i].BackingDrawn, TRUE);
                g_Redirects[i].Damaged = TRUE;
                if (g_Redirects[i].BatchOwner == PsGetCurrentThreadWin32Thread())
                {
                    if (!g_Redirects[i].BatchFlushing)
                    {
                        g_Redirects[i].BatchOwner = NULL;
                    }
                    else if ((LONGLONG)KeQueryInterruptTime() - g_Redirects[i].BatchStart <
                             COMPOSITION_DC_HOLD_100NS)
                    {
                        IntCompositionMarkPending();
                        return;
                    }
                }
                IntCompositionMarkDamage(FALSE);
                return;
            }
        }
    }

    IntCompositionMarkDamage(TRUE);
}

VOID
IntCompositionBatchBegin(_In_opt_ PSURFACE psurf)
{
    PTHREADINFO pti;
    ULONG i;

    if (!gbCompositionEnabled || psurf == NULL)
        return;

    pti = PsGetCurrentThreadWin32Thread();
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_Redirects[i].Redirect.psurf != psurf)
            continue;
        if (g_Redirects[i].BatchOwner != pti)
        {
            g_Redirects[i].BatchStart = (LONGLONG)KeQueryInterruptTime();
            g_Redirects[i].BatchOwner = pti;
        }
        g_Redirects[i].BatchFlushing = TRUE;
        return;
    }
}

VOID
IntCompositionBatchEnd(_In_opt_ PSURFACE psurf)
{
    PTHREADINFO pti;
    ULONG i;

    if (!gbCompositionEnabled || psurf == NULL)
        return;

    pti = PsGetCurrentThreadWin32Thread();
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_Redirects[i].Redirect.psurf != psurf)
            continue;
        if (g_Redirects[i].BatchOwner == pti)
        {
            g_Redirects[i].BatchOwner = NULL;
            g_Redirects[i].BatchFlushing = FALSE;
            if (g_Redirects[i].Damaged)
                IntCompositionMarkDamage(FALSE);
        }
        return;
    }
}

VOID
IntCompositionBatchComplete(VOID)
{
    PTHREADINFO pti;
    BOOL Completed = FALSE;
    ULONG i;

    if (!gbCompositionEnabled)
        return;

    pti = PsGetCurrentThreadWin32Thread();
    for (i = 0; i < g_RedirectHighWater; i++)
    {
        if (g_Redirects[i].BatchOwner != pti)
            continue;
        g_Redirects[i].BatchOwner = NULL;
        g_Redirects[i].BatchFlushing = FALSE;
        Completed = TRUE;
    }
    if (Completed)
        IntCompositionMarkDamage(FALSE);
}

VOID
IntCompositionCommitOpenGLFrame(_In_opt_ PSURFACE psurf,
                                _In_ const RECTL *prcDest)
{
    ULONG i, j;

    if (!gbCompositionEnabled || psurf == NULL || prcDest == NULL)
        return;

    for (i = 0; i < g_RedirectHighWater; i++)
    {
        REDIRECT_ENTRY *e = &g_Redirects[i];

        if (e->Redirect.psurf != psurf || e->Wnd == NULL)
            continue;

        for (j = 0; j < COMPOSITION_MAX_GL; j++)
        {
            if (g_GlWindows[j] == e->Wnd)
                break;
        }
        if (j == COMPOSITION_MAX_GL)
            return;

        if (prcDest->left == e->Redirect.rcClient.left &&
            prcDest->top == e->Redirect.rcClient.top &&
            prcDest->right == e->Redirect.rcClient.right &&
            prcDest->bottom == e->Redirect.rcClient.bottom)
        {
            InterlockedExchange(&e->BackComplete, TRUE);
        }
        return;
    }
}

static NTSTATUS
IntCompositionLookupRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _Out_ REDIRECT_ENTRY **RedirectEntry)
{
    REDIRECT_ENTRY *Entry;
    PWND Wnd;

    if (RedirectEntry == NULL)
        return STATUS_INVALID_PARAMETER;
    *RedirectEntry = NULL;

    if (Present == NULL || Present->Size != sizeof(*Present) ||
        Present->Flags != 0 || Present->Reserved != 0 ||
        Present->WindowHandle == 0 || Present->SurfaceHandle == 0 ||
        Present->OwnerProcess == NULL || Present->GlobalShare == 0 ||
        Present->UpdateId == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Wnd = UserGetWindowObject((HWND)(ULONG_PTR)Present->WindowHandle);
    Wnd = IntCompositionTopLevel(Wnd);
    if (Wnd == NULL || Wnd->head.pti == NULL || Wnd->head.pti->ppi == NULL ||
        Wnd->head.pti->ppi->peProcess != Present->OwnerProcess)
    {
        return STATUS_ACCESS_DENIED;
    }

    Entry = IntCompositionFind(Wnd);
    if (Entry == NULL ||
        Entry->Redirect.hbmp !=
            (HBITMAP)(ULONG_PTR)Present->SurfaceHandle ||
        Entry->Redirect.BackGlobalShare != Present->GlobalShare)
    {
        return STATUS_INVALID_PARAMETER;
    }

    *RedirectEntry = Entry;
    return STATUS_SUCCESS;
}

static NTSTATUS
IntCompositionValidateRedirectedBltRect(
    _In_ const REDIRECT_ENTRY *Entry,
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    if (Present->DestinationRect.left < Entry->Redirect.rcClient.left ||
        Present->DestinationRect.top < Entry->Redirect.rcClient.top ||
        Present->DestinationRect.right > Entry->Redirect.rcClient.right ||
        Present->DestinationRect.bottom > Entry->Redirect.rcClient.bottom ||
        Present->DestinationRect.left >= Present->DestinationRect.right ||
        Present->DestinationRect.top >= Present->DestinationRect.bottom)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
IntCompositionQueryRedirectedBltClient(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _Out_ RECT *ClientRect)
{
    REDIRECT_ENTRY *Entry;
    NTSTATUS Status;

    Status = IntCompositionLookupRedirectedBltPresent(Present, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;
    *ClientRect = Entry->Redirect.rcClient;
    return STATUS_SUCCESS;
}

NTSTATUS
IntCompositionAdmitRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    REDIRECT_ENTRY *Entry;
    NTSTATUS Status;

    Status = IntCompositionLookupRedirectedBltPresent(Present, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IntCompositionValidateRedirectedBltRect(Entry, Present);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Entry->Redirect.GdiIssuedUpdateId != Present->UpdateId ||
        Present->UpdateId <= Entry->Redirect.GdiConsumedUpdateId ||
        Entry->Redirect.GdiAdmittedUpdateId >= Present->UpdateId ||
        Entry->Redirect.GdiPublishedUpdateId >= Present->UpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Entry->Redirect.GdiAdmittedUpdateId = Present->UpdateId;
    return STATUS_SUCCESS;
}

NTSTATUS
IntCompositionValidateRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    REDIRECT_ENTRY *Entry;
    NTSTATUS Status;

    Status = IntCompositionLookupRedirectedBltPresent(Present, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IntCompositionValidateRedirectedBltRect(Entry, Present);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Entry->Redirect.GdiIssuedUpdateId != Present->UpdateId ||
        Entry->Redirect.GdiAdmittedUpdateId != Present->UpdateId ||
        Present->UpdateId <= Entry->Redirect.GdiConsumedUpdateId ||
        Entry->Redirect.GdiPublishedUpdateId >= Present->UpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
IntCompositionCancelRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    REDIRECT_ENTRY *Entry;
    NTSTATUS Status;

    Status = IntCompositionLookupRedirectedBltPresent(Present, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Entry->Redirect.GdiIssuedUpdateId != Present->UpdateId ||
        Entry->Redirect.GdiAdmittedUpdateId != Present->UpdateId ||
        Present->UpdateId <= Entry->Redirect.GdiConsumedUpdateId ||
        Entry->Redirect.GdiPublishedUpdateId >= Present->UpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }

    /* Retire the cancelled admitted update so future GDI updates
     * are not blocked by an issued-but-unpublished update. */
    Entry->Redirect.GdiConsumedUpdateId = Present->UpdateId;
    Entry->Redirect.GdiAdmittedUpdateId = Present->UpdateId;
    return STATUS_SUCCESS;
}

NTSTATUS
IntCompositionCompleteRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_reads_(ContextCount) const HANDLE *Contexts,
    _In_ UINT ContextCount)
{
    REDIRECT_ENTRY *Entry;
    PWND Wnd;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DirtyRects);
    UNREFERENCED_PARAMETER(DirtyRectCount);
    UNREFERENCED_PARAMETER(Contexts);
    UNREFERENCED_PARAMETER(ContextCount);

    Status = IntCompositionValidateRedirectedBltPresent(Present);
    if (!NT_SUCCESS(Status))
        return Status;

    Wnd = IntCompositionTopLevel(
              UserGetWindowObject(
                  (HWND)(ULONG_PTR)Present->WindowHandle));
    Entry = IntCompositionFind(Wnd);
    ASSERT(Entry != NULL);

    /* The GPU has completed its redirected blit. DestinationRect bounds its
     * writes even when the native presentation supplied several dirty rects. */
    {
        PPDEVOBJ ppdev = IntCompositionLockDevice();
        if (ppdev == NULL)
            return STATUS_DEVICE_NOT_READY;
        IntCompositionDamageBacking(Entry->Redirect.psurf,
                                      (const RECTL *)&Present->DestinationRect);
        IntCompositionUnlockDevice(ppdev);
    }
    Entry->Redirect.GdiPublishedUpdateId = Present->UpdateId;
    InterlockedExchange(&Entry->BackingDrawn, TRUE);
    if (Present->DestinationRect.left == Entry->Redirect.rcClient.left &&
        Present->DestinationRect.top == Entry->Redirect.rcClient.top &&
        Present->DestinationRect.right == Entry->Redirect.rcClient.right &&
        Present->DestinationRect.bottom == Entry->Redirect.rcClient.bottom)
    {
        InterlockedExchange(&Entry->BackComplete, TRUE);
    }
    Entry->Damaged = TRUE;
    IntCompositionMarkDamage(FALSE);
    return STATUS_SUCCESS;
}

BOOL
IntCompositionTakeDesktopErase(_In_ HDC hDC)
{
    PDC pdc;
    BOOL Display, Unity;
    RECTL Exposed;
    INT ClipType;

    ASSERT(UserIsEntered());
    if (!gbCompositionEnabled || !g_DwmAttached)
        return FALSE;
    ClipType = GdiGetClipBox(hDC, (PRECT)&Exposed);
    pdc = DC_LockDc(hDC);
    if (pdc == NULL)
        return FALSE;
    Display = pdc->dctype == DCTYPE_DIRECT && !(pdc->fs & DC_REDIRECTION);
    Unity = (DC_pmxWorldToDevice(pdc)->flAccel & (XFORM_SCALE | XFORM_UNITY)) == (XFORM_SCALE | XFORM_UNITY);
    RECTL_vOffsetRect(&Exposed, pdc->ptlDCOrig.x, pdc->ptlDCOrig.y);
    DC_UnlockDc(pdc);
    if (!Display)
        return FALSE;
    if (ClipType == NULLREGION)
        return TRUE;
    if (ClipType == ERROR || !Unity || RECTL_bIsEmptyRect(&Exposed))
    {
        IntCompositionMarkDamage(TRUE);
        return TRUE;
    }
    IntCompositionAccumulatePositionDamage(&Exposed);
    IntCompositionMarkDamage(FALSE);
    return TRUE;
}

BOOL
IntCompositionIsAttachedProcess(VOID)
{
    /* The attachment owns a process reference until its pointer is cleared.
     * Comparing identity does not dereference a concurrently detached owner. */
    return PsGetCurrentProcess() == InterlockedCompareExchangePointer(
        (PVOID volatile *)&g_DwmProcess, NULL, NULL);
}

/* The compositor's windows carry the composed picture and its own messages: none is input or content.
 * Its output window is on the screen before the output is claimed, so ownership decides, not the claim. */
BOOL
IntCompositionOwnsWindow(_In_opt_ PWND Window)
{
    return Window != NULL && Window->head.pti != NULL &&
           IntCompositionIsCompositorProcess(Window->head.pti->ppi->peProcess);
}

/* The attached compositor's primary output window, for that compositor
 * only. */
HWND
IntCompositionGetGpuOutputWindow(VOID)
{
    if (!g_DwmAttached || PsGetCurrentProcess() != g_DwmProcess)
        return NULL;
    return (HWND)InterlockedCompareExchangePointer(
        (PVOID volatile *)&g_DwmGpuOutputs[0].Window, NULL, NULL);
}

/* A complete output presented at its place on the desktop; a changed window means a concurrent claim. */
BOOL
IntCompositionIsGpuOutputPresent(_In_opt_ HWND Window,
                                 _In_ const RECT *SourceRect,
                                 _In_ const RECT *DestinationRect,
                                 _Out_opt_ PULONG VidPnSourceId)
{
    ULONG_PTR Registered;
    LONG X, Y, Width, Height, Source;
    ULONG Index;

    if (Window == NULL || SourceRect == NULL || DestinationRect == NULL ||
        !g_DwmAttached || PsGetCurrentProcess() != g_DwmProcess)
    {
        return FALSE;
    }

    for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; ++Index)
    {
        DWM_GPU_OUTPUT_SLOT *Slot = &g_DwmGpuOutputs[Index];

        Registered = (ULONG_PTR)InterlockedCompareExchangePointer(
            (PVOID volatile *)&Slot->Window, NULL, NULL);
        if (Registered == 0 || Registered != (ULONG_PTR)Window)
            continue;
        X = InterlockedCompareExchange(&Slot->X, 0, 0);
        Y = InterlockedCompareExchange(&Slot->Y, 0, 0);
        Width = InterlockedCompareExchange(&Slot->Width, 0, 0);
        Height = InterlockedCompareExchange(&Slot->Height, 0, 0);
        Source = InterlockedCompareExchange(&Slot->VidPnSourceId, 0, 0);
        if (Registered != (ULONG_PTR)InterlockedCompareExchangePointer(
                (PVOID volatile *)&Slot->Window, NULL, NULL))
            return FALSE;
        if (Width <= 0 || Height <= 0 ||
            SourceRect->left != 0 || SourceRect->top != 0 ||
            SourceRect->right != Width || SourceRect->bottom != Height ||
            DestinationRect->left != X || DestinationRect->top != Y ||
            DestinationRect->right - X != Width || DestinationRect->bottom - Y != Height)
            return FALSE;
        if (VidPnSourceId != NULL)
            *VidPnSourceId = (ULONG)Source;
        return TRUE;
    }
    return FALSE;
}

VOID
IntCompositionDamageFromGdi(VOID)
{
    /* The compositor's primary publication is not new desktop damage. */
    if (gbCompositionEnabled &&
        PsGetCurrentProcess() != g_DwmProcess)
    {
        IntCompositionMarkDamage(TRUE);
    }
}

static BOOL
IntCompositionPaintOpen(_In_ REDIRECT_ENTRY *Entry, _In_ LONGLONG Now)
{
    return InterlockedCompareExchange(&Entry->PaintCount, 0, 0) != 0 ||
           (Entry->BatchOwner != NULL &&
            Now - Entry->BatchStart < COMPOSITION_DC_HOLD_100NS);
}

static BOOL
IntCompositionPublishHeld(_Inout_ REDIRECT_ENTRY *Entry, _In_ LONGLONG Now,
                          _In_ BOOL Synchronized)
{
    PWND_REDIRECT Redirect = &Entry->Redirect;
    LONG FrontCx = Redirect->cx;
    LONG FrontCy = Redirect->cy;
    RECTL Bounds = {0, 0, FrontCx, FrontCy};
    POINTL Origin = {0, 0};
    WND_REDIRECT New, Old;
    PPDEVOBJ ppdev;
    UINT64 Fence;
    BOOL Copied;

    if (IntCompositionHasNoRedirectionBitmap(Entry->Wnd))
        return FALSE;
    if (!Redirect->FrontHeld || Redirect->psurf == NULL ||
        !IntCompositionIsCompositable(Entry->Wnd) ||
        IntCompositionPaintOpen(Entry, Now))
    {
        return FALSE;
    }
    if (Now - Redirect->HeldTime < COMPOSITION_FRAME_HOLD_100NS &&
        IntCompositionTreeHasPendingPaint(Entry->Wnd))
    {
        return FALSE;
    }
    if (Redirect->AllocFailTime != 0 &&
        Now - Redirect->AllocFailTime < (2LL * 10000000LL))
    {
        return FALSE;
    }
    if (!Synchronized && gpmdev != NULL &&
        GreSynchronizeRedirectionBitmaps(gpmdev, &Fence) != 0)
    {
        return FALSE;
    }

    RtlZeroMemory(&New, sizeof(New));
    New.psurfFront = IntCompositionCreateSharedBuffer(FrontCx, FrontCy,
                                                      IntCompositionDeviceBuffers(),
                                                      &New.hbmpFront,
                                                      &New.FrontSection,
                                                      &New.FrontView,
                                                      &New.FrontViewSize,
                                                      &New.FrontGlobalShare);
    if (New.psurfFront == NULL)
    {
        Redirect->AllocFailTime = Now;
        return FALSE;
    }

    ppdev = IntCompositionLockDevice();
    Copied = ppdev != NULL &&
             IntEngBitBlt(&New.psurfFront->SurfObj, &Redirect->psurf->SurfObj,
                          NULL, NULL, NULL, &Bounds, &Origin,
                          NULL, NULL, NULL, ROP4_SRCCOPY);
    if (Copied)
        InterlockedExchange(&Redirect->BackDirtyValid, FALSE);
    IntCompositionUnlockDevice(ppdev);
    if (!Copied)
    {
        IntCompositionFreeSurface(&New, TRUE);
        return FALSE;
    }

    IntCompositionDamageHeld(Redirect, (PRECTL)&Entry->Wnd->rcWindow);
    IntCompositionAccumulatePositionDamage((PRECTL)&Entry->Wnd->rcWindow);

    RtlZeroMemory(&Old, sizeof(Old));
    Old.psurfFront = Redirect->psurfFront;
    Old.hbmpFront = Redirect->hbmpFront;
    Old.FrontSection = Redirect->FrontSection;
    IntCompositionFreeSurface(&Old, TRUE);

    Redirect->psurfFront = New.psurfFront;
    Redirect->hbmpFront = New.hbmpFront;
    Redirect->FrontSection = New.FrontSection;
    Redirect->FrontView = New.FrontView;
    Redirect->FrontViewSize = New.FrontViewSize;
    Redirect->Generation = ++g_FrontGeneration;
    Redirect->FrontGlobalShare = New.FrontGlobalShare;
    Redirect->BaseGeneration = New.FrontGlobalShare != 0 ? Redirect->Generation : 0;
    Redirect->BasePreviousUpdateId = 0;
    Redirect->BaseUpdateId = ++g_BaseUpdateSequence;
    Redirect->BasePublishedFrame = g_DwmFrameIssued + 1;
    Redirect->BaseDirtyRect = Bounds;
    Redirect->FrontCx = FrontCx;
    Redirect->FrontCy = FrontCy;
    Redirect->FrontHeld = FALSE;
    Redirect->FrontScaled = FALSE;
    Redirect->FrontOffset.x = Redirect->FrontOffset.y = 0;
    Redirect->rcFrontClient = Redirect->rcClient;
    Redirect->FrontClientLogCx = Redirect->ClientLogCx;
    Redirect->FrontClientLogCy = Redirect->ClientLogCy;
    if (Redirect->GdiPublishedUpdateId > Redirect->GdiConsumedUpdateId)
        Redirect->GdiConsumedUpdateId = Redirect->GdiPublishedUpdateId;
    InterlockedExchange(&Entry->BackComplete, FALSE);
    Entry->PaintDeferred = FALSE;
    Entry->Damaged = TRUE;
    return TRUE;
}

static VOID
IntCompositionCommitHeld(_Inout_ REDIRECT_ENTRY *Entry)
{
    if (!Entry->Redirect.FrontHeld || !UserIsEnteredExclusive())
        return;
    if (IntCompositionPublishHeld(Entry, (LONGLONG)KeQueryInterruptTime(), FALSE))
        IntCompositionMarkDamage(FALSE);
}

static VOID
IntCompositionBackPublished(_Inout_ REDIRECT_ENTRY *Entry, _In_ const RECTL *Bounds)
{
    PWND_REDIRECT Redirect = &Entry->Redirect;

    Redirect->FrontValid = TRUE;
    Entry->PaintDeferred = FALSE;
    IntCompositionHideMergedFrames(Entry);
    if (Redirect->BasePublishedFrame > g_DwmFrameIssued)
        RECTL_bUnionRect(&Redirect->BaseDirtyRect, &Redirect->BaseDirtyRect, Bounds);
    else
    {
        Redirect->BasePreviousUpdateId = Redirect->BaseUpdateId;
        Redirect->BaseDirtyRect = *Bounds;
    }
    Redirect->BaseUpdateId = ++g_BaseUpdateSequence;
    Redirect->BasePublishedFrame = g_DwmFrameIssued + 1;
    Redirect->BackDirtyValid = FALSE;
    Redirect->rcFrontClient = Redirect->rcClient;
    Redirect->FrontClientLogCx = Redirect->ClientLogCx;
    Redirect->FrontClientLogCy = Redirect->ClientLogCy;
    if (Redirect->GdiPublishedUpdateId > Redirect->GdiConsumedUpdateId)
        Redirect->GdiConsumedUpdateId = Redirect->GdiPublishedUpdateId;
}

static BOOL
IntCompositionPublishPainted(_Inout_ REDIRECT_ENTRY *Entry, _In_ PWND Painted)
{
    PWND_REDIRECT Redirect = &Entry->Redirect;
    LONGLONG Now = (LONGLONG)KeQueryInterruptTime();
    RECTL Bounds = {0, 0, Redirect->cx, Redirect->cy};
    POINTL Origin;
    PPDEVOBJ ppdev;
    UINT64 Fence;
    BOOL Copied;

    if (Redirect->FrontHeld || Redirect->psurf == NULL || Redirect->psurfFront == NULL ||
        Redirect->BackGeneration != Entry->PaintGeneration || !UserIsEnteredExclusive() ||
        !InterlockedCompareExchange(&Entry->BackingDrawn, FALSE, FALSE) ||
        !(Entry->Wnd->style & WS_VISIBLE) || (Entry->Wnd->style & WS_MINIMIZE) ||
        IntCompositionHasNoRedirectionBitmap(Entry->Wnd) || !IntCompositionIsCompositable(Entry->Wnd) ||
        IntCompositionPaintOpen(Entry, Now))
    {
        return FALSE;
    }
    if (Redirect->FrontValid)
    {
        if (!Entry->PaintDeferred || !Redirect->BackDirtyValid || g_DwmFrameFinished != g_DwmFrameIssued)
            return FALSE;
    }
    else if ((Entry->TreePendingStart == 0 || Now - Entry->TreePendingStart < COMPOSITION_FRAME_HOLD_100NS) &&
             IntCompositionTreeHasOtherPendingPaint(Entry->Wnd, Painted))
    {
        return FALSE;
    }
    if (gpmdev != NULL && GreSynchronizeRedirectionBitmaps(gpmdev, &Fence) != 0)
        return FALSE;

    ppdev = IntCompositionLockDevice();
    if (Redirect->FrontValid)
        Bounds = Redirect->BackDirtyRect;
    Origin.x = Bounds.left;
    Origin.y = Bounds.top;
    Copied = ppdev != NULL &&
             IntEngBitBlt(&Redirect->psurfFront->SurfObj, &Redirect->psurf->SurfObj,
                          NULL, NULL, NULL, &Bounds, &Origin, NULL, NULL, NULL, ROP4_SRCCOPY);
    if (Copied)
    {
        InterlockedExchange(&Entry->BackComplete, FALSE);
        IntCompositionBackPublished(Entry, &Bounds);
    }
    IntCompositionUnlockDevice(ppdev);
    return Copied;
}

VOID
IntCompositionPaintBegin(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    if (!gbCompositionEnabled)
        return;

    e = IntCompositionFind(IntCompositionTopLevel(Wnd));
    if (e == NULL)
        return;

    if (InterlockedIncrement(&e->PaintCount) == 1)
    {
        e->PaintOwner = PsGetCurrentThreadWin32Thread();
        e->PaintGeneration = e->Redirect.BackGeneration;
    }
}

/* A thread that asks for its next message, or exits, has finished the paints
 * it began. Close any bracket it still holds, such as a cache DC it never
 * released, so its completed backing is published; an open bracket otherwise
 * hides every later draw. Brackets opened by other threads are left to them. */
VOID
IntCompositionEndThreadPaints(_In_ PTHREADINFO pti)
{
    BOOL Ended = FALSE;
    ULONG i;

    if (!gbCompositionEnabled)
        return;

    for (i = 0; i < g_RedirectHighWater; ++i)
    {
        REDIRECT_ENTRY *e = &g_Redirects[i];

        if (e->Wnd == NULL)
            continue;
        if (e->PaintOwner == pti &&
            InterlockedCompareExchange(&e->PaintCount, 0, 0) != 0)
        {
            InterlockedExchange(&e->PaintCount, 0);
            e->Damaged = TRUE;
            Ended = TRUE;
        }
        if (e->DcOwner == pti &&
            InterlockedCompareExchange(&e->DcCount, 0, 0) != 0)
        {
            InterlockedExchange(&e->DcCount, 0);
            e->Damaged = TRUE;
            Ended = TRUE;
        }
        if (e->BatchOwner == pti)
        {
            e->BatchOwner = NULL;
            e->BatchFlushing = FALSE;
            Ended = TRUE;
        }
        if (e->Wnd->head.pti == pti)
            IntCompositionCommitHeld(e);
    }
    if (Ended)
        IntCompositionMarkDamage(FALSE);
}

VOID
IntCompositionPaintEnd(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;
    BOOL Open;

    if (!gbCompositionEnabled)
        return;

    e = IntCompositionFind(IntCompositionTopLevel(Wnd));
    if (e == NULL)
        return;

    if (e->PaintCount > 0)
        InterlockedDecrement(&e->PaintCount);
    Open = e->PaintCount != 0;
    if (e->BatchOwner == PsGetCurrentThreadWin32Thread())
        e->BatchOwner = NULL;

    /* Thread's whole paint batch drained: all of its windows are quiescent,
     * so force the bracket counter to 0 (self-heals any acquire/release drift
     * that would otherwise defer the window until the stale guard). */
    if (Wnd->head.pti->cPaintsReady == 0)
        e->PaintCount = 0;

    e->Damaged = TRUE;
    IntCompositionCommitHeld(e);
    if ((!Open && IntCompositionPublishPainted(e, Wnd)) || !IntCompositionTreeHasPendingPaint(e->Wnd))
        IntCompositionMarkDamage(FALSE);
}

/* Cache-DC hold bracket for redirected windows. A classic common DC may be
 * retained indefinitely by an application, so its lifetime is not a valid
 * global scan-out transaction. Classic BeginPaint and multi-window USER
 * operations establish their own bounded present batches instead. */
UCHAR
IntCompositionDcAcquire(_In_opt_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    if (Wnd == NULL || IntCompositionIsGLWindow(Wnd))
        return COMPOSITION_DC_NONE;

    if (!gbCompositionEnabled)
        return COMPOSITION_DC_NONE;

    e = IntCompositionFind(IntCompositionTopLevel(Wnd));
    if (e == NULL)
        return COMPOSITION_DC_NONE;
    if (InterlockedIncrement(&e->DcCount) == 1)
        e->DcOwner = PsGetCurrentThreadWin32Thread();
    return COMPOSITION_DC_REDIRECTED;
}

VOID
IntCompositionDcRelease(_In_opt_ PWND Wnd, _In_ UCHAR State)
{
    REDIRECT_ENTRY *e;
    LONG DcCount;

    if (State == COMPOSITION_DC_NONE)
        return;

    if (Wnd == NULL || State != COMPOSITION_DC_REDIRECTED)
        return;

    e = IntCompositionFind(IntCompositionTopLevel(Wnd));
    if (e == NULL)
        return;

    DcCount = e->DcCount;
    if (DcCount > 0)
        DcCount = InterlockedDecrement(&e->DcCount);
    if (e->BatchOwner == PsGetCurrentThreadWin32Thread())
        e->BatchOwner = NULL;

    /* If the session drew, flag damage; the compose runs on the batch-done
     * commit, the throttled tick, or the pre-idle flush (not per release, so
     * a burst of small draws doesn't serialize behind a compose each). */
    if (e->Damaged && DcCount == 0 &&
        InterlockedCompareExchange(&e->PaintCount, 0, 0) == 0 &&
        !IntCompositionTreeHasPendingPaint(e->Wnd))
        IntCompositionMarkDamage(FALSE);
}

/* A top-level backing is shared by its whole child tree. Do not publish its
 * first FRONT merely because one window completed EndPaint: controls later in
 * the tree may still have update regions, which would expose a zeroed/partial
 * backing as a large black frame. GETFRAME also requires proof that a GDI draw
 * reached the backing. The explicit stack bounds kernel stack use; overflow
 * conservatively means "still pending". */
static BOOL
IntCompositionTreeHasOtherPendingPaint(_In_ PWND Root, _In_opt_ PWND Painted)
{
    PWND Stack[DWM_MAX_TOP_LEVEL_WINDOWS];
    ULONG Count = 0;

    Stack[Count++] = Root;
    while (Count != 0)
    {
        PWND Wnd = Stack[--Count];
        PWND Child;

        if (!(Wnd->style & WS_VISIBLE))
            continue;
        if (Wnd != Painted && (Wnd->hrgnUpdate != NULL || (Wnd->state & WNDS_INTERNALPAINT)))
            return TRUE;

        for (Child = Wnd->spwndChild; Child != NULL; Child = Child->spwndNext)
        {
            if (Count == ARRAYSIZE(Stack))
                return TRUE;
            Stack[Count++] = Child;
        }
    }
    return FALSE;
}

static BOOL
IntCompositionTreeHasPendingPaint(_In_ PWND Root)
{
    return IntCompositionTreeHasOtherPendingPaint(Root, NULL);
}

static BOOL
IntCompositionHasVisibleChild(_In_ PWND Wnd)
{
    PWND Child;

    for (Child = Wnd->spwndChild; Child != NULL; Child = Child->spwndNext)
    {
        if (Child->style & WS_VISIBLE)
            return TRUE;
    }
    return FALSE;
}

static VOID
IntCompositionCopyRect(_Inout_ PWND_REDIRECT r, _In_ const RECTL *prc)
{
    POINTL Source;

    if (prc->left >= prc->right || prc->top >= prc->bottom)
        return;
    ASSERT(r->psurf != NULL && r->psurfFront != NULL);

    Source.x = prc->left;
    Source.y = prc->top;
    IntEngBitBlt(&r->psurf->SurfObj, &r->psurfFront->SurfObj,
                 NULL, NULL, NULL, (PRECTL)prc, &Source,
                 NULL, NULL, NULL, ROP4_SRCCOPY);
}

static VOID
IntCompositionExchangeBuffers(_Inout_ PWND_REDIRECT r)
{
    PVOID Pointer;
    SIZE_T Size;
    ULONG Generation;
    RECTL Rect;

    ASSERT(r->psurf != NULL && r->psurfFront != NULL);
    Pointer = r->psurf->SurfObj.pvBits;
    r->psurf->SurfObj.pvBits = r->psurfFront->SurfObj.pvBits;
    r->psurfFront->SurfObj.pvBits = Pointer;
    Pointer = r->psurf->SurfObj.pvScan0;
    r->psurf->SurfObj.pvScan0 = r->psurfFront->SurfObj.pvScan0;
    r->psurfFront->SurfObj.pvScan0 = Pointer;

    Pointer = r->BackSection;
    r->BackSection = r->FrontSection;
    r->FrontSection = Pointer;
    Pointer = r->BackView;
    r->BackView = r->FrontView;
    r->FrontView = Pointer;
    Size = r->BackViewSize;
    r->BackViewSize = r->FrontViewSize;
    r->FrontViewSize = Size;
    Generation = r->BackGeneration;
    r->BackGeneration = r->Generation;
    r->Generation = Generation;

    /* The next GL present replaces the whole client, but not the window's
     * non-client frame. Seed only those narrow bands in the new BACK so the
     * next exchange keeps the current frame without restoring a full-surface
     * copy. */
    Rect.left = 0;
    Rect.top = 0;
    Rect.right = r->cx;
    Rect.bottom = r->rcClient.top;
    IntCompositionCopyRect(r, &Rect);
    Rect.top = r->rcClient.bottom;
    Rect.bottom = r->cy;
    IntCompositionCopyRect(r, &Rect);
    Rect.left = 0;
    Rect.top = r->rcClient.top;
    Rect.right = r->rcClient.left;
    Rect.bottom = r->rcClient.bottom;
    IntCompositionCopyRect(r, &Rect);
    Rect.left = r->rcClient.right;
    Rect.right = r->cx;
    IntCompositionCopyRect(r, &Rect);
}

static VOID
IntCompositionExportDxLayer(
    _In_ PWND TopWnd,
    _Inout_ PWND_REDIRECT Redirect,
    _In_ BOOLEAN Frozen,
    _In_ LONG FrozenCx,
    _In_ LONG FrozenCy,
    _Out_ PRECTL Visible);

static ULONG
IntCompositionListChildLayers(
    _In_ PWND TopWnd,
    _Out_writes_(Limit) REDIRECT_ENTRY **Layers,
    _In_ ULONG Limit)
{
    PWND Wnd = TopWnd;
    ULONG Count = 0;

    for (;;)
    {
        REDIRECT_ENTRY *Layer;

        while (Wnd->spwndChild != NULL)
            Wnd = Wnd->spwndChild;
        for (;;)
        {
            if (Wnd == TopWnd)
                return Count;
            Layer = IntCompositionFindChildLayer(Wnd);
            if (Layer != NULL && Layer->Redirect.DxGlobalShare != 0 && Layer->Redirect.DxPublishedUpdateId != 0)
            {
                if (Count == Limit)
                    return Count;
                Layers[Count++] = Layer;
            }
            if (Wnd->spwndNext != NULL)
                break;
            Wnd = Wnd->spwndParent;
        }
        Wnd = Wnd->spwndNext;
    }
}

static VOID
IntCompositionClipChildLayer(
    _In_ PWND TopWnd,
    _In_ const REDIRECT_ENTRY *TopEntry,
    _In_ const REDIRECT_ENTRY *Layer,
    _Inout_ PRECTL Clip)
{
    PWND Wnd;

    for (Wnd = Layer->Wnd; Wnd != TopWnd; Wnd = Wnd->spwndParent)
    {
        RECTL Parent = *(PRECTL)&Wnd->spwndParent->rcClient;

        RECTL_vOffsetRect(&Parent, -TopWnd->rcWindow.left, -TopWnd->rcWindow.top);
        if (TopEntry->Redirect.FrontHeld && Wnd->spwndParent == TopWnd)
            Parent = TopEntry->Redirect.rcFrontClient;
        if (!(Wnd->style & WS_VISIBLE) || !RECTL_bIntersectRect(Clip, Clip, &Parent))
        {
            RECTL_vSetEmptyRect(Clip);
            return;
        }
    }
}

static VOID
IntCompositionExportChildLayer(
    _In_ PWND TopWnd,
    _In_ const REDIRECT_ENTRY *TopEntry,
    _In_ const DWM_WIN *Top,
    _In_ BOOLEAN Frozen,
    _Inout_ REDIRECT_ENTRY *Layer,
    _Out_ PDWM_WIN Window)
{
    PWND_REDIRECT Redirect = &Layer->Redirect;
    DWM_DX_PUBLICATION *Publication = IntCompositionShownDxPublication(Layer);

    if (Publication != NULL)
    {
        Publication->Delivered = TRUE;
        Publication->Idle = FALSE;
    }
    Redirect->Virtual = TopEntry->Redirect.Virtual;

    RtlZeroMemory(Window, sizeof(*Window));
    Window->x = Top->x;
    Window->y = Top->y;
    Window->cx = Top->cx;
    Window->cy = Top->cy;
    Window->SurfaceId = (ULONG)(Layer - g_Redirects);
    Window->Alpha = Top->Alpha;
    Window->ColorKey = Top->ColorKey;
    Window->LayerFlags = Top->LayerFlags & (DWM_LWA_COLORKEY | DWM_LWA_ALPHA | DWM_WINDOW_SHAPED |
                                            DWM_WINDOW_PREMULTIPLIED_ALPHA);
    if (Redirect->DxFlags & DWM_DX_PUBLISH_PREMULTIPLIED)
        Window->LayerFlags |= DWM_WINDOW_DX_PREMULTIPLIED_ALPHA;
    if (Redirect->DxFlags & DWM_DX_PUBLISH_RETAINED)
        Window->LayerFlags |= DWM_WINDOW_DX_RETAINED;
    if (Redirect->DxFlags & DWM_DX_PUBLISH_SCANOUT)
        Window->LayerFlags |= DWM_WINDOW_DX_SCANOUT;
    if (Redirect->DxFlags & DWM_DX_PUBLISH_FLIP)
        Window->LayerFlags |= DWM_WINDOW_DX_FLIP;
    Window->DxGlobalShare = Redirect->DxGlobalShare;
    Window->DxGeneration = Redirect->DxGeneration;
    Window->DxAdapterLuid = Redirect->DxAdapterLuid;
    Window->DxUpdateId = IntCompositionFrameHidden(Redirect) ? 0 : Redirect->DxPublishedUpdateId;
    IntCompositionExportDxLayer(TopWnd, Redirect, Frozen, Top->cx, Top->cy, &Window->DxClip);
    if (!Frozen)
        IntCompositionClipChildLayer(TopWnd, TopEntry, Layer, &Window->DxClip);
    Window->DxClientX = Redirect->DxClientX;
    Window->DxClientY = Redirect->DxClientY;
    Window->DxWidth = Redirect->DxInfo.Width;
    Window->DxHeight = Redirect->DxInfo.Height;
    Window->DxPitch = Redirect->DxInfo.Pitch;
    Window->DxFormat = Redirect->DxInfo.Format;
    Window->DxDrawWidth = Redirect->DxDrawWidth ? Redirect->DxDrawWidth : Redirect->DxInfo.Width;
    Window->DxDrawHeight = Redirect->DxDrawHeight ? Redirect->DxDrawHeight : Redirect->DxInfo.Height;
    Window->DxSourceX = Redirect->DxSourceX;
    Window->DxSourceY = Redirect->DxSourceY;
    Window->DxSourceWidth = Redirect->DxSourceWidth ? Redirect->DxSourceWidth : Redirect->DxInfo.Width;
    Window->DxSourceHeight = Redirect->DxSourceHeight ? Redirect->DxSourceHeight : Redirect->DxInfo.Height;
    Window->ClientX = Top->ClientX;
    Window->ClientY = Top->ClientY;
    Window->ClientWidth = Top->ClientWidth;
    Window->ClientHeight = Top->ClientHeight;
    Window->AnimFlags = Top->AnimFlags;
    Window->AnimX = Top->AnimX;
    Window->AnimY = Top->AnimY;
    Window->AnimCx = Top->AnimCx;
    Window->AnimCy = Top->AnimCy;
    Window->CornerRadius = Top->CornerRadius;
    Window->ResizeBorderLeft = Top->ResizeBorderLeft;
    Window->ResizeBorderRight = Top->ResizeBorderRight;
    Window->ResizeBorderBottom = Top->ResizeBorderBottom;
    Window->ResizeBorderTop = Top->ResizeBorderTop;
    Window->ShapeRectBase = Top->ShapeRectBase;
    Window->ShapeRectCount = Top->ShapeRectCount;
    Window->CaptionColor = Window->BorderColor = Window->TextColor = DWM_COLOR_NONE;
    Window->ChromeFlags = DWM_CHROME_NO_REDIRECTION | (Top->ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS);
}

static BOOL
IntCompositionDamageChildLayer(
    _Inout_ REDIRECT_ENTRY *Layer,
    _Inout_ PDWM_WIN Window,
    _Inout_ PRECTL Damage,
    _Inout_ PRECTL Content)
{
    RECTL Shown = Window->DxClip;
    BOOL Moved, Pending;

    RECTL_vOffsetRect(&Shown, Window->x, Window->y);
    Moved = InterlockedExchange((volatile LONG *)&Layer->Damaged, FALSE) != FALSE || !Layer->WindowRectValid ||
            !RtlEqualMemory(&Shown, &Layer->WindowRect, sizeof(Shown));
    Pending = Layer->Redirect.DxPublishedUpdateId > Layer->Redirect.DxConsumedUpdateId;
    if (Moved)
    {
        if (Layer->WindowRectValid)
            RECTL_bUnionRect(Damage, Damage, &Layer->WindowRect);
        RECTL_bUnionRect(Damage, Damage, &Shown);
    }
    else if (Pending)
    {
        RECTL_bUnionRect(Content, Content, &Shown);
    }
    Layer->WindowRect = Shown;
    Layer->WindowRectValid = TRUE;
    Window->Damaged = Moved || Pending;
    return Moved || Pending;
}

/*
 * NtUserDwmGetFrame (ONEPARAM_ROUTINE_DWMGETFRAME): hand the user-mode dwm.exe
 * one frame. Fills the dwm-provided buffer with [header][DWM_WIN...][pixels]:
 * the Z-ordered (bottom-to-top) compositable windows and a top-down copy of
 * each one's most-complete backing (live BACK when quiescent, last FRONT when
 * mid-paint). dwm blends + presents; the kernel compose pass stays yielded.
 * Runs under the USER lock (NtUserCallOneParam is exclusive).
 */
NTSTATUS
IntCompositionDwmGetFrame(_In_ PVOID pUser)
{
    ULONG FlipRetry;
    DWM_FRAME_HEADER Frame;
    DWM_FRAME_HEADER Input = {0};
    static PWND s_stack[DWM_MAX_TOP_LEVEL_WINDOWS];
    static REDIRECT_ENTRY *s_layers[COMPOSITION_MAX_CHILD_LAYERS];
    PWND pwndDesktop, pwndChild;
    PPDEVOBJ ppdev;
    SIZEL sizl = {0, 0};
    ULONG count = 0, blurRectCount = 0, shapeRectCount = 0, n = 0, i, OutputBytes;
    LONGLONG now = (LONGLONG)KeQueryInterruptTime();
    LONG dirty, fullDamage;
    BOOL DeferredDamage = FALSE;
    BOOL PaintDamageDeferred = FALSE;
    BOOL ReadyDamage = FALSE;
    BOOL AnimRunning = FALSE;
    BOOL ResizeOnly;
    BOOL PositionDamageValid;
    BOOLEAN Direct;
    RECTL PositionDamage;
    RECTL rcDmg = {0, 0, 0, 0};
    RECTL rcContent = {0, 0, 0, 0};
    NTSTATUS Status = STATUS_SUCCESS;

    if (PsGetCurrentProcess() != g_DwmProcess)
        return STATUS_ACCESS_DENIED;
    if (!gbCompositionEnabled)
        return STATUS_DEVICE_NOT_READY;

    _SEH2_TRY
    {
        ProbeForWrite(pUser, sizeof(Input), sizeof(ULONG));
        Input = *(PDWM_FRAME_HEADER)pUser;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;
    if (Input.Magic != DWM_FRAME_MAGIC)
        return STATUS_INVALID_PARAMETER;
    if (Input.BufBytes < DWM_FRAME_BYTES)
        return STATUS_BUFFER_TOO_SMALL;
    IntFlipRecheck();
    if (IntCompositionHeld())
    {
        IntCompositionScreenReadAnswered(Input.ScreenReadServed);
        RtlZeroMemory(&Frame, sizeof(Frame));
        Frame.Magic = DWM_FRAME_MAGIC;
        Frame.BufBytes = Input.BufBytes;
        Frame.WinArrayBase = DWM_WINARRAY_BASE;
        Frame.BlurRectArrayBase = DWM_BLURRECTARRAY_BASE;
        Frame.ShapeRectArrayBase = DWM_SHAPERECTARRAY_BASE;
        Frame.Held = 1;
        if (g_ScreenReadRequest != g_ScreenReadServed)
            Frame.ScreenReadRequest = (ULONG)g_ScreenReadRequest;
        Frame.IdleRetryMs = 4;
        _SEH2_TRY
        {
            ProbeForWrite(pUser, sizeof(Frame), sizeof(ULONG));
            *(PDWM_FRAME_HEADER)pUser = Frame;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        return Status;
    }

    InterlockedExchange64(&g_DwmWakePendingTime, 0);

    /* The previous frame's imports and GPU reads have completed before DWM
     * pulls another frame. Release the FRONT handles kept alive for it. */
    IntCompositionReleaseFrameSurfaces();

    /* Each new pull follows completion of the compositor's preceding GPU
     * reads. A removed window absent from this frame can now release an old
     * publication even when its old-tuple acknowledgement raced destruction. */
    IntCompositionDrainDxPublications(g_DwmProcess);

    pwndDesktop = UserGetInputDesktopWindow();
    if (pwndDesktop == NULL || ScreenDeviceContext == NULL)
        return STATUS_DEVICE_NOT_READY;

    /* Position-only frames need metadata, not the display-device semaphore.
     * Taking hsemDevLock here while the syscall holds the global USER lock
     * serializes pointer input behind an unrelated scan-out. Reference the
     * PDEV only long enough to obtain the mode size; acquire its semaphore
     * lazily below if a backing really has to be copied. */
    ppdev = IntCompositionReferenceDevice();
    if (ppdev == NULL)
        return STATUS_DEVICE_NOT_READY;
    PDEVOBJ_sizl(ppdev, &sizl);
    IntCompositionDereferenceDevice(ppdev);
    ppdev = NULL;

    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Magic = DWM_FRAME_MAGIC;
    IntCompositionUpdateCursorSuppression(Input.PointerComposed != 0);
    g_DwmScreenMirror = Input.ScreenMirror != 0;
    IntCompositionScreenReadAnswered(Input.ScreenReadServed);
    /* Keeps the last discarded request close to the served one, so that their distance never overflows */
    if (IntCompositionScreenCopyKept())
        InterlockedExchange(&g_ScreenReadDiscarded, (LONG)((ULONG)g_ScreenReadServed - 1));
    if (g_ScreenReadRequest != g_ScreenReadServed)
        Frame.ScreenReadRequest = (ULONG)g_ScreenReadRequest;
    {
        PSYSTEM_CURSORINFO CurInfo = IntGetSysCursorInfo();
        PCURICON_OBJECT Cursor = CurInfo->CurrentCursorObject;

        Frame.PointerX = gpsi->ptCursor.x;
        Frame.PointerY = gpsi->ptCursor.y;
        if (Cursor != NULL && CurInfo->ShowingCursor >= 0)
        {
            Frame.PointerHandle = (ULONGLONG)(ULONG_PTR)UserHMGetHandle(Cursor);
            if (Cursor->CURSORF_flags & CURSORF_ACON)
                Frame.PointerStep = ((PACON)Cursor)->iicur;
        }
    }
    Frame.BufBytes = Input.BufBytes;
    Frame.ScreenW = (ULONG)sizl.cx;
    Frame.ScreenH = (ULONG)sizl.cy;
    Frame.WinArrayBase = DWM_WINARRAY_BASE;
    Frame.BlurRectArrayBase = DWM_BLURRECTARRAY_BASE;

    /* Keep returning the current FRONT metadata even on an idle pull. DWM may
     * need to retry a full compose after OPENSURFACE raced a resize or a
     * present bracket failed; returning Count=0 here would make that retry
     * publish a windowless frame. Idle pulls do not copy BACK->FRONT below. */
    dirty = InterlockedCompareExchange(&g_CompositionDamaged, FALSE, FALSE);
    fullDamage = InterlockedCompareExchange(&g_CompositionFullDamage, FALSE, FALSE);

    /* Top-first walk; emit bottom-first so dwm blits back-to-front. */
    for (pwndChild = pwndDesktop->spwndChild;
         pwndChild != NULL && n < DWM_MAX_TOP_LEVEL_WINDOWS;
         pwndChild = pwndChild->spwndNext)
    {
        if (IntCompositionIsCompositable(pwndChild))
            s_stack[n++] = pwndChild;
    }
    Direct = IntFlipStays(&Frame, s_stack, n);

    /* A D3D present may have written a CDD redirection bitmap through the
     * GPU after GDI last touched it. Complete those writes and make their
     * system backing CPU-visible before BACK is copied into the published
     * FRONT snapshot. */
    if (gpmdev != NULL)
    {
        UINT64 RedirectionFence;

        if (GreSynchronizeRedirectionBitmaps(gpmdev, &RedirectionFence) != 0)
            return STATUS_GRAPHICS_ALLOCATION_BUSY;
    }

    for (i = 0; i < n; i++)
    {
        REDIRECT_ENTRY *e = IntCompositionFind(s_stack[i]);

        if (e == NULL)
            continue;
        ASSERT(e->Wnd == NULL || !IntCompositionHasNoRedirectionBitmap(e->Wnd) ||
               IntCompositionFrontStateAbsent(&e->Redirect));
        if (IntCompositionPublishHeld(e, now, TRUE))
            InterlockedExchange(&g_CompositionDamaged, TRUE);
        else if (e->Redirect.FrontHeld)
            PaintDamageDeferred = TRUE;
    }

    /* Consume only the damage that existed before this snapshot. A GDI draw
     * cannot enter while the PDEV is locked; a later draw sets the flags again
     * after unlock and therefore cannot be lost by this frame. */
    dirty = InterlockedExchange(&g_CompositionDamaged, FALSE);
    fullDamage = InterlockedExchange(&g_CompositionFullDamage, FALSE);
    PositionDamageValid = g_CompositionPositionDamageValid;
    PositionDamage = g_CompositionPositionDamage;
    g_CompositionPositionDamageValid = FALSE;

    if (PositionDamageValid)
        rcDmg = PositionDamage;

    for (i = 0; i < n && count < DWM_MAX_WINDOWS; i++)
    {
        PWND w = s_stack[n - 1 - i];
        REDIRECT_ENTRY *e = IntCompositionFind(w);
        BOOL wasDamaged;
        BOOL BackingChanged = FALSE;
        BOOL BackingDeferred = FALSE;
        BOOL PaintDeferred = FALSE;
        BOOL DxPublished;
        BOOL ChildPublished;
        BOOL DxPending;
        BOOL EntryDamaged;
        BOOL Held;
        BOOL HiddenMinimized = FALSE;
        BOOL NoRedirection;
        ULONG DCompFlags;
        BOOL Frozen;
        RECTL Shown;

        DCompFlags = IntDCompositionQueryWindowTargets(w);
        if (e == NULL && DCompFlags != 0 && IntCompositionIsCompositable(w))
        {
            IntCompositionOnWindowCreate(w);
            e = IntCompositionFind(w);
        }
        if (e == NULL || (Direct && (ULONG_PTR)UserHMGetHandle(w) == g_Flip.Window))
            continue;
        if (!IntCompositionHasPicture(e, w))
            continue;
        ChildPublished = IntCompositionHasPublishedChildLayer(w);
        NoRedirection = IntCompositionHasNoRedirectionBitmap(w);
        ASSERT(!NoRedirection || IntCompositionFrontStateAbsent(&e->Redirect));
        if (w->style & WS_MINIMIZE)
        {
            PWND Desktop = UserGetInputDesktopWindow();
            RECTL Visible;

            HiddenMinimized = Desktop != NULL &&
                              !RECTL_bIntersectRect(&Visible, (PRECTL)&w->rcWindow, (PRECTL)&Desktop->rcWindow);
        }
        DxPublished = e->Redirect.DxGlobalShare != 0 &&
                      e->Redirect.DxPublishedUpdateId != 0;
        DxPending = DxPublished &&
                    e->Redirect.DxPublishedUpdateId > e->Redirect.DxConsumedUpdateId;

        /* Sync a window's BACK->FRONT only when it is not mid-paint. The
         * device lock is acquired on the first actual copy and then held for
         * the remainder of the snapshot, serializing it against redirected
         * GDI drawing. */
        if (!NoRedirection)
        {
            BOOL bBusy = IntCompositionPaintOpen(e, now);
            BOOL bBackingDrawn =
                InterlockedCompareExchange(&e->BackingDrawn, FALSE, FALSE) != FALSE;
            BOOL bBackingDirty =
                InterlockedCompareExchange(&e->Redirect.BackDirtyValid, FALSE, FALSE) != FALSE;
            BOOL bTreePending = IntCompositionTreeHasPendingPaint(w);
            if (!bTreePending)
                e->TreePendingStart = 0;
            else if (e->TreePendingStart == 0)
                e->TreePendingStart = now;
            else if (now - e->TreePendingStart >= COMPOSITION_FRAME_HOLD_100NS)
                bTreePending = FALSE;
            /* An OpenGL client can publish its first complete shared surface
             * without ever drawing through GDI. Waiting for BackingDrawn in
             * that case excludes the window from GETFRAME forever, so DWM
             * cannot acknowledge it and every later swap remains busy.
             * Pending GDI/non-client paints still defer publication below.
             */
            BOOL bDxPublished = DxPublished || ChildPublished;
            BOOL bPaintPending = !e->Redirect.FrontValid && ((!bBackingDrawn && !bDxPublished) || bTreePending);

            if ((!e->Redirect.FrontValid || bBackingDirty) &&
                !bBusy && !HiddenMinimized &&
                !bPaintPending && !e->Redirect.FrontHeld &&
                e->Redirect.psurf != NULL && e->Redirect.psurfFront != NULL)
            {
                BOOL BackingPublished = FALSE;
                RECTL PublishedBounds = {0, 0, e->Redirect.cx, e->Redirect.cy};

                if (ppdev == NULL)
                    ppdev = IntCompositionLockDevice();

                if (ppdev == NULL)
                {
                    BackingDeferred = TRUE;
                    DeferredDamage = TRUE;
                }
                else if (!e->Redirect.Virtual &&
                         InterlockedCompareExchange(&e->BackComplete, FALSE, TRUE) &&
                         IntCompositionIsGLWindow(w) &&
                         !IntCompositionHasVisibleChild(w) &&
                         e->Redirect.BackGlobalShare == 0 &&
                         e->Redirect.FrontGlobalShare == 0)
                {
                    IntCompositionExchangeBuffers(&e->Redirect);
                    BackingPublished = TRUE;
                }
                else
                {
                    POINTL Source;
                    if (e->Redirect.FrontValid && e->Redirect.BackDirtyValid)
                        PublishedBounds = e->Redirect.BackDirtyRect;
                    Source.x = PublishedBounds.left;
                    Source.y = PublishedBounds.top;
                    BackingPublished = IntEngBitBlt(
                        &e->Redirect.psurfFront->SurfObj,
                        &e->Redirect.psurf->SurfObj,
                        NULL, NULL, NULL, &PublishedBounds, &Source,
                        NULL, NULL, NULL, ROP4_SRCCOPY);
                    if (BackingPublished)
                        InterlockedExchange(&e->BackComplete, FALSE);
                }
                if (BackingPublished)
                {
                    IntCompositionBackPublished(e, &PublishedBounds);
                }
                else if (ppdev != NULL)
                {
                    BackingDeferred = TRUE;
                    DeferredDamage = TRUE;
                }
            }
            else if (e->Damaged && !HiddenMinimized && (!e->Redirect.FrontValid || bBackingDirty))
            {
                if (bBusy || bPaintPending ||
                    e->Redirect.FrontHeld)
                    PaintDeferred = e->PaintDeferred = TRUE;
                else
                    DeferredDamage = TRUE;
            }
            BackingChanged = e->Redirect.BasePublishedFrame > g_DwmFrameIssued;
        }

        /* A GPU client present cannot wait for its owner to dispatch a
         * pending GDI paint: that thread may be inside Present waiting for
         * our consumed event. Keep the last complete GDI FRONT, or expose
         * BaseUpdateId 0 until one exists, and publish the completed GPU layer
         * independently. This applies to both linear OpenGL publications and
         * opaque native textures. Never copy an unfinished GDI BACK here. */
        if (NoRedirection)
        {
            ASSERT(DxPublished || ChildPublished || DCompFlags != 0 ||
                   IntCompositionWindowHasFrame(w) ||
                   (e->BlurFlags & DWM_BLUR_ENABLE) != 0 ||
                   IntCompositionEffectiveBackdropType(w) != 0);
        }
        else if ((!e->Redirect.FrontValid && !DxPublished && !ChildPublished && DCompFlags == 0) ||
                 e->Redirect.psurfFront == NULL ||
                 (e->Redirect.FrontSection == NULL &&
                  e->Redirect.FrontGlobalShare == 0))
        {
            if (PaintDeferred)
                PaintDamageDeferred = TRUE;
            else if (e->Damaged && !HiddenMinimized)
                DeferredDamage = TRUE;
            continue;
        }

        if (BackingDeferred || PaintDeferred)
            EntryDamaged = FALSE;
        else if (dirty || fullDamage)
            EntryDamaged = InterlockedExchange((volatile LONG *)&e->Damaged, FALSE) != FALSE;
        else
            EntryDamaged = FALSE;
        /* A GDI write can arrive after this entry's dirty hint was read on
         * the previous pull. Its pending bounds survive independently of the
         * metadata damage flag; publishing them must always wake a redraw. */
        wasDamaged = EntryDamaged || BackingChanged || DxPending;
        if (wasDamaged)
            ReadyDamage = TRUE;
        if (PaintDeferred)
            PaintDamageDeferred = TRUE;
        Held = e->Redirect.FrontHeld;
        Frozen = NoRedirection && (w->style & WS_MINIMIZE) && e->RestoreCx > 0 && e->RestoreCy > 0;
        if (NoRedirection && !(w->style & WS_MINIMIZE))
        {
            e->RestoreCx = w->rcWindow.right - w->rcWindow.left;
            e->RestoreCy = w->rcWindow.bottom - w->rcWindow.top;
        }
        Shown = *(PRECTL)&w->rcWindow;
        IntCompositionHeldRect(&e->Redirect, (PRECTL)&w->rcWindow, &Shown);
        /* DWM still takes the frames of a cloaked window, but shows it nowhere */
        if (IntIsWindowCloaked(w))
            RECTL_vOffsetRect(&Shown, COMPOSITION_CLOAKED_OFFSET, COMPOSITION_CLOAKED_OFFSET);
        g_DwmFrameWindows[count].x = Shown.left;
        g_DwmFrameWindows[count].y = Shown.top;
        g_DwmFrameWindows[count].cx = Frozen ? e->RestoreCx : NoRedirection ? w->rcWindow.right - w->rcWindow.left :
            (Held ? e->Redirect.FrontCx : e->Redirect.cx);
        g_DwmFrameWindows[count].cy = Frozen ? e->RestoreCy : NoRedirection ? w->rcWindow.bottom - w->rcWindow.top :
            (Held ? e->Redirect.FrontCy : e->Redirect.cy);
        g_DwmFrameWindows[count].SurfaceId = (ULONG)(e - g_Redirects);
        g_DwmFrameWindows[count].Generation = NoRedirection ? 0 : e->Redirect.Generation;
        if (!NoRedirection)
            IntCompositionPinPulledFront(e);
        g_DwmFrameWindows[count].Stride = NoRedirection ? 0 :
            (ULONG)e->Redirect.psurfFront->SurfObj.lDelta;
        g_DwmFrameWindows[count].Damaged = wasDamaged ? 1 : 0;
        g_DwmFrameWindows[count].DxGlobalShare = e->Redirect.DxGlobalShare;
        g_DwmFrameWindows[count].DxGeneration = e->Redirect.DxGeneration;
        g_DwmFrameWindows[count].DxAdapterLuid = e->Redirect.DxAdapterLuid;
        g_DwmFrameWindows[count].DxUpdateId = IntCompositionFrameHidden(&e->Redirect) ? 0 : e->Redirect.DxPublishedUpdateId;
        if (e->AnimDxValid && e->AnimFlags == DWM_ANIM_MINIMIZE)
        {
            g_DwmFrameWindows[count].DxGlobalShare = e->AnimDxGlobalShare;
            g_DwmFrameWindows[count].DxGeneration = e->AnimDxGeneration;
            g_DwmFrameWindows[count].DxAdapterLuid = e->AnimDxAdapterLuid;
            g_DwmFrameWindows[count].DxUpdateId = e->AnimDxUpdateId;
        }
        {
            /* The compositor may read this frame from now on, so only it
             * may release a retained publication. */
            DWM_DX_PUBLICATION *Publication = IntCompositionShownDxPublication(e);
            if (Publication != NULL)
            {
                Publication->Delivered = TRUE;
                Publication->Idle = FALSE;
            }
        }
        IntCompositionExportDxLayer(w, &e->Redirect, Frozen, e->RestoreCx, e->RestoreCy,
                                    &g_DwmFrameWindows[count].DxClip);
        g_DwmFrameWindows[count].DxClientX = e->Redirect.DxClientX;
        g_DwmFrameWindows[count].DxClientY = e->Redirect.DxClientY;
        g_DwmFrameWindows[count].DxWidth = e->Redirect.DxInfo.Width;
        g_DwmFrameWindows[count].DxHeight = e->Redirect.DxInfo.Height;
        g_DwmFrameWindows[count].DxDrawWidth = e->Redirect.DxDrawWidth ? e->Redirect.DxDrawWidth : e->Redirect.DxInfo.Width;
        g_DwmFrameWindows[count].DxDrawHeight = e->Redirect.DxDrawHeight ? e->Redirect.DxDrawHeight : e->Redirect.DxInfo.Height;
        g_DwmFrameWindows[count].DxSourceX = e->Redirect.DxSourceX;
        g_DwmFrameWindows[count].DxSourceY = e->Redirect.DxSourceY;
        g_DwmFrameWindows[count].DxSourceWidth = e->Redirect.DxSourceWidth ? e->Redirect.DxSourceWidth : e->Redirect.DxInfo.Width;
        g_DwmFrameWindows[count].DxSourceHeight = e->Redirect.DxSourceHeight ? e->Redirect.DxSourceHeight : e->Redirect.DxInfo.Height;
        g_DwmFrameWindows[count].DxRotation = e->Redirect.DxRotation;
        g_DwmFrameWindows[count].DxColorSpace = e->Redirect.DxColorSpace;
        g_DwmFrameWindows[count].DxPitch = e->Redirect.DxInfo.Pitch;
        g_DwmFrameWindows[count].DxFormat = e->Redirect.DxInfo.Format;
        if (e->AnimDxValid && e->AnimFlags == DWM_ANIM_MINIMIZE)
        {
            g_DwmFrameWindows[count].DxWidth = e->AnimDxInfo.Width;
            g_DwmFrameWindows[count].DxHeight = e->AnimDxInfo.Height;
            g_DwmFrameWindows[count].DxDrawWidth = e->AnimDxDrawWidth ? e->AnimDxDrawWidth : e->AnimDxInfo.Width;
            g_DwmFrameWindows[count].DxDrawHeight = e->AnimDxDrawHeight ? e->AnimDxDrawHeight : e->AnimDxInfo.Height;
            g_DwmFrameWindows[count].DxSourceWidth = e->AnimDxSourceWidth ? e->AnimDxSourceWidth : e->AnimDxInfo.Width;
            g_DwmFrameWindows[count].DxSourceHeight = e->AnimDxSourceHeight ? e->AnimDxSourceHeight : e->AnimDxInfo.Height;
            g_DwmFrameWindows[count].DxRotation = e->AnimDxRotation;
            g_DwmFrameWindows[count].DxColorSpace = e->AnimDxColorSpace;
            g_DwmFrameWindows[count].DxPitch = e->AnimDxInfo.Pitch;
            g_DwmFrameWindows[count].DxFormat = e->AnimDxInfo.Format;
        }
        IntCompositionExportDxDirty(&e->Redirect,
                                    !Held && !Frozen && !(e->AnimDxValid && e->AnimFlags == DWM_ANIM_MINIMIZE),
                                    &g_DwmFrameWindows[count]);
        g_DwmFrameWindows[count].BaseGlobalShare =
            NoRedirection ? 0 : e->Redirect.FrontGlobalShare;
        g_DwmFrameWindows[count].BaseGeneration =
            NoRedirection ? 0 : e->Redirect.BaseGeneration;
        g_DwmFrameWindows[count].BaseUpdateId =
            NoRedirection ? 0 : e->Redirect.BaseUpdateId;
        g_DwmFrameWindows[count].BasePreviousUpdateId =
            NoRedirection ? 0 : e->Redirect.BasePreviousUpdateId;
        g_DwmFrameWindows[count].BaseDirtyRect =
            e->Redirect.BaseDirtyRect;
        if (NoRedirection)
            RECTL_vSetEmptyRect(&g_DwmFrameWindows[count].BaseDirtyRect);
        g_DwmFrameWindows[count].BaseWidth = NoRedirection ? 0 : (ULONG)e->Redirect.FrontCx;
        g_DwmFrameWindows[count].BaseHeight = NoRedirection ? 0 : (ULONG)e->Redirect.FrontCy;
        g_DwmFrameWindows[count].BasePitch = NoRedirection ? 0 :
            (ULONG)e->Redirect.psurfFront->SurfObj.lDelta;
        g_DwmFrameWindows[count].BaseFormat =
            NoRedirection ? 0 : DWM_DX_FORMAT_B8G8R8A8_UNORM;
        g_DwmFrameWindows[count].BlurFlags = e->BlurFlags;
        g_DwmFrameWindows[count].ProgressiveBlur = 0;
        if ((e->BlurFlags & DWM_BLUR_ENABLE) && AtomDwmBackgroundEffect != 0)
        {
            ULONG Effect = (ULONG)(ULONG_PTR)UserGetProp(w, AtomDwmBackgroundEffect, FALSE);

            if (Effect == DWM_BACKGROUND_EFFECT_BLUR)
            {
                g_DwmFrameWindows[count].BlurFlags |= DWM_BLUR_BACKGROUND_EFFECT;
            }
            else if (DWM_BACKGROUND_EFFECT_KIND(Effect) == DWM_BACKGROUND_EFFECT_KIND(DWM_BACKGROUND_EFFECT_PROGRESSIVE(0, 0)) &&
                     DWM_PROGRESSIVE_SIDE(Effect) <= DWM_PROGRESSIVE_BOTTOM && DWM_PROGRESSIVE_STRENGTH(Effect) != 0 &&
                     Effect == DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_SIDE(Effect), DWM_PROGRESSIVE_STRENGTH(Effect)))
            {
                g_DwmFrameWindows[count].BlurFlags |= DWM_BLUR_BACKGROUND_EFFECT | DWM_BLUR_PROGRESSIVE;
                g_DwmFrameWindows[count].ProgressiveBlur = Effect;
            }
        }
        g_DwmFrameWindows[count].BlurRectBase = blurRectCount;
        g_DwmFrameWindows[count].BlurRectCount = 0;
        g_DwmFrameWindows[count].BackdropType = 0;
        g_DwmFrameWindows[count].BackdropOpacity = 255;
        g_DwmFrameWindows[count].BackdropColor = 0;
        g_DwmFrameWindows[count].BackdropColorization = 0;
        g_DwmFrameWindows[count].BackdropRegion = 0;
        g_DwmFrameWindows[count].ContentBackdrop = 0;
        g_DwmFrameWindows[count].BackdropNcExtend = 0;
        g_DwmFrameWindows[count].BackdropNcExtendLeft = 0;
        g_DwmFrameWindows[count].BackdropNcExtendRight = 0;
        g_DwmFrameWindows[count].BackdropNcExtendBottom = 0;
        RtlZeroMemory(g_DwmFrameWindows[count].CaptionButtons,
                      sizeof(g_DwmFrameWindows[count].CaptionButtons));
        g_DwmFrameWindows[count].CaptionState = 0;
        g_DwmFrameWindows[count].CornerRadius = IntCompositionCornerRadius(w);
        {
            const RECTL *Client = Held ? &e->Redirect.rcFrontClient : &e->Redirect.rcClient;
            RECTL LiveClient;

            if (Frozen)
            {
                Client = &e->RestoreClient;
            }
            else if (NoRedirection)
            {
                LiveClient.left = max(w->rcClient.left - w->rcWindow.left, 0);
                LiveClient.top = max(w->rcClient.top - w->rcWindow.top, 0);
                LiveClient.right = min(w->rcClient.right - w->rcWindow.left,
                                       w->rcWindow.right - w->rcWindow.left);
                LiveClient.bottom = min(w->rcClient.bottom - w->rcWindow.top,
                                        w->rcWindow.bottom - w->rcWindow.top);
                Client = &LiveClient;
                if (!(w->style & WS_MINIMIZE))
                    e->RestoreClient = LiveClient;
            }
            g_DwmFrameWindows[count].ClientX = Client->left;
            g_DwmFrameWindows[count].ClientY = Client->top;
            g_DwmFrameWindows[count].ClientWidth = Client->right - Client->left;
            g_DwmFrameWindows[count].ClientHeight = Client->bottom - Client->top;
            g_DwmFrameWindows[count].BaseClientWidth = 0;
            g_DwmFrameWindows[count].BaseClientHeight = 0;
            if (!Frozen && !NoRedirection && e->Redirect.Virtual)
            {
                LONG LogW = Held ? e->Redirect.FrontClientLogCx : e->Redirect.ClientLogCx;
                LONG LogH = Held ? e->Redirect.FrontClientLogCy : e->Redirect.ClientLogCy;

                if (LogW > 0 && LogH > 0 &&
                    (LogW != g_DwmFrameWindows[count].ClientWidth ||
                     LogH != g_DwmFrameWindows[count].ClientHeight))
                {
                    g_DwmFrameWindows[count].BaseClientWidth = (ULONG)LogW;
                    g_DwmFrameWindows[count].BaseClientHeight = (ULONG)LogH;
                }
            }
        }
        g_DwmFrameWindows[count].ResizeBorderLeft = 0;
        g_DwmFrameWindows[count].ResizeBorderRight = 0;
        g_DwmFrameWindows[count].ResizeBorderBottom = 0;
        g_DwmFrameWindows[count].ResizeBorderTop = 0;
        g_DwmFrameWindows[count].SourceX = 0;
        g_DwmFrameWindows[count].SourceY = 0;
        g_DwmFrameWindows[count].WindowHandle = (ULONGLONG)(ULONG_PTR)UserHMGetHandle(w);
        g_DwmFrameWindows[count].DCompTargetFlags = DCompFlags;
        g_DwmFrameWindows[count].ChromeFlags = 0;
        g_DwmFrameWindows[count].CaptionColor = IntCompositionDecodeColorProperty(w, AtomDwmCaptionColor);
        g_DwmFrameWindows[count].BorderColor = IntCompositionDecodeColorProperty(w, AtomDwmBorderColor);
        g_DwmFrameWindows[count].TextColor = IntCompositionDecodeColorProperty(w, AtomDwmTextColor);
        g_DwmFrameWindows[count].TitleStamp = 0;
        g_DwmFrameWindows[count].IconHandle = 0;
        {
            BOOLEAN NcDisabled = IntCompositionWindowNcDisabled(w);
            BOOLEAN ThemedFrame = gspv.bThemeActive &&
                                  AtomDwmThemedFrame != 0 &&
                                  UserGetProp(w, AtomDwmThemedFrame, FALSE) != NULL;
            BOOLEAN HasCaption = !NcDisabled && !(w->style & WS_MINIMIZE) &&
                                 (w->style & WS_CAPTION) == WS_CAPTION;
            BOOLEAN HasFrame = !NcDisabled && !(w->style & WS_MINIMIZE) &&
                               (HasCaption || UserHasWindowEdge(w->style, w->ExStyle) ||
                                (w->style & WS_BORDER) != 0);
            BOOLEAN ClassicFrame = !gspv.bThemeActive &&
                                   (HasCaption || (HasFrame && NoRedirection)) &&
                                   !(w->style & WS_CHILD);
            ULONG Chrome = 0;
            RECT Inside;
            LONG FrameX = 0, FrameY = 0, CapHeight = 0;

            if (HasFrame && !(w->style & WS_CHILD))
            {
                NC_GetInsideRect(w, &Inside);
                FrameX = max(0L, Inside.left);
                FrameY = max(0L, Inside.top);
            }
            if (HasCaption && g_DwmFrameWindows[count].ClientY > 0)
            {
                LONG CapBarH = (w->ExStyle & WS_EX_TOOLWINDOW) ?
                               UserGetSystemMetrics(SM_CYSMCAPTION) :
                               UserGetSystemMetrics(SM_CYCAPTION);
                CapHeight = min(g_DwmFrameWindows[count].ClientY, FrameY + max(1L, CapBarH));
                if (CapHeight <= 0)
                    CapHeight = g_DwmFrameWindows[count].ClientY;
            }
            g_DwmFrameWindows[count].FrameBorderX = FrameX;
            g_DwmFrameWindows[count].FrameBorderY = FrameY;
            g_DwmFrameWindows[count].CaptionHeight = CapHeight;

            if (NoRedirection)
                Chrome |= DWM_CHROME_NO_REDIRECTION;
            if (ThemedFrame)
                Chrome |= DWM_CHROME_THEMED;
            if (ClassicFrame)
                Chrome |= DWM_CHROME_CLASSIC;
            if (w->style & WS_MAXIMIZE)
                Chrome |= DWM_CHROME_MAXIMIZED;
            if (w->style & WS_SYSMENU)
                Chrome |= DWM_CHROME_SYSMENU;
            if (w->ExStyle & WS_EX_TOOLWINDOW)
                Chrome |= DWM_CHROME_TOOLWINDOW;
            if ((w->ExStyle & WS_EX_LAYOUTRTL) ||
                IntCompositionFrameProperty(w, AtomDwmNcRtlLayout) != 0)
            {
                Chrome |= DWM_CHROME_RTL_LAYOUT;
            }
            if (HasCaption && CapHeight > 0)
            {
                Chrome |= DWM_CHROME_HAS_CAPTION;
                if ((ThemedFrame || ClassicFrame || NoRedirection) && !(w->style & WS_CHILD))
                {
                    LONG MinCapH = UserGetWindowViewMetric(
                        w, (w->ExStyle & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);
                    if (g_DwmFrameWindows[count].ClientY >= MinCapH || NoRedirection)
                        Chrome |= DWM_CHROME_DWM_CAPTION;
                }
            }
            if (HasFrame && !(w->style & WS_MAXIMIZE) &&
                g_DwmFrameWindows[count].BorderColor != DWM_COLOR_NONE &&
                (ThemedFrame || ClassicFrame || NoRedirection ||
                 g_DwmFrameWindows[count].CornerRadius != 0 ||
                 g_DwmFrameWindows[count].BorderColor != DWM_COLOR_DEFAULT))
            {
                Chrome |= DWM_CHROME_HAS_BORDER;
            }
            if ((Chrome & (DWM_CHROME_DWM_CAPTION | DWM_CHROME_CLASSIC | DWM_CHROME_NO_REDIRECTION)) != 0)
                Chrome |= DWM_CHROME_DWM_FRAME;
            g_DwmFrameWindows[count].ChromeFlags = Chrome;
            if ((Chrome & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)) != 0 &&
                (Chrome & DWM_CHROME_HAS_CAPTION))
            {
                g_DwmFrameWindows[count].TitleStamp = IntCompositionTitleStamp(w);
                if ((Chrome & DWM_CHROME_SYSMENU) && !(Chrome & DWM_CHROME_TOOLWINDOW))
                {
                    PCURICON_OBJECT IconObj = NC_IconForWindow(w);
                    if (IconObj != NULL)
                    {
                        g_DwmFrameWindows[count].IconHandle =
                            (ULONGLONG)(ULONG_PTR)UserHMGetHandle(IconObj);
                    }
                }
            }
        }
        ResizeOnly = !(w->style & (WS_CHILD | WS_MINIMIZE | WS_MAXIMIZE)) &&
                     IntCompositionFrameProperty(w, AtomDwmResizeOnlyFrame) != 0;
        if (!(w->style & (WS_CHILD | WS_MINIMIZE)) &&
            ((w->style & WS_THICKFRAME) || (w->style & WS_CAPTION) == WS_CAPTION))
        {
            PDWM_WIN Frame = &g_DwmFrameWindows[count];
            LONG EdgeX = ResizeOnly ? 0 : UserGetSystemMetrics(SM_CXBORDER);
            LONG EdgeY = ResizeOnly ? 0 : UserGetSystemMetrics(SM_CYBORDER);
            SIZE Border;

            if (w->style & WS_MAXIMIZE)
            {
                RECTL Shown = { Frame->x, Frame->y, Frame->x + Frame->cx, Frame->y + Frame->cy };
                PMONITOR Monitor = UserMonitorFromRect(&Shown, MONITOR_DEFAULTTONEAREST);

                if (Monitor != NULL)
                {
                    Frame->ResizeBorderLeft = max(0, Monitor->rcWork.left - Shown.left);
                    Frame->ResizeBorderTop = max(0, Monitor->rcWork.top - Shown.top);
                    Frame->ResizeBorderRight = max(0, Shown.right - Monitor->rcWork.right);
                    Frame->ResizeBorderBottom = max(0, Shown.bottom - Monitor->rcWork.bottom);
                }
            }
            else
            {
                UserGetWindowBorders(w, w->style, w->ExStyle, &Border, FALSE);
                if (!ResizeOnly && (Frame->ClientY > ((w->style & WS_CAPTION) == WS_CAPTION ? Border.cy : 0) ||
                                    (IntCompositionFrameProperty(w, AtomDwmCaptionState) & DWM_CAPTION_STATE_VALID)))
                {
                    Frame->ChromeFlags |= DWM_CHROME_KEEP_RESIZE_BORDERS;
                }

                Frame->ResizeBorderLeft = max(0, min(Border.cx, Frame->ClientX) - EdgeX);
                Frame->ResizeBorderRight = max(0, min(Border.cx, Frame->cx - Frame->ClientX - Frame->ClientWidth) - EdgeX);
                Frame->ResizeBorderBottom = max(0, min(Border.cy, Frame->cy - Frame->ClientY - Frame->ClientHeight) - EdgeY);
                if (ResizeOnly)
                    Frame->ResizeBorderTop = max(0, min(Border.cy, Frame->ClientY));
            }
        }
        if (AtomDwmTransition != 0)
        {
            ULONG_PTR Request = (ULONG_PTR)UserGetProp(w, AtomDwmTransition, FALSE);

            if (((Request >> 24) & 0xFFu) != 0 &&
                ((Request >> 24) & 0xFFu) != e->TransSeq)
            {
                IntCompositionStartTransition(e, w, Request, now);
            }
        }
        if (!e->OpenChecked && !Held)
        {
            e->OpenChecked = TRUE;
            IntCompositionStartOpenTransition(e, w, now);
        }
        g_DwmFrameWindows[count].AnimFlags = 0;
        g_DwmFrameWindows[count].AnimX = 0;
        g_DwmFrameWindows[count].AnimY = 0;
        g_DwmFrameWindows[count].AnimCx = 0;
        g_DwmFrameWindows[count].AnimCy = 0;
        if (e->AnimPending && !Held)
        {
            e->AnimPending = FALSE;
            e->AnimStart = now;
        }
        if (e->AnimFlags != 0 && !e->AnimPending)
        {
            RECTL rcAnim, rcAnimDamage;
            ULONG AnimFlags = e->AnimFlags;

            AnimRunning = TRUE;
            if (IntCompositionEvaluateAnimation(e, now, &rcAnim, &rcAnimDamage))
            {
                g_DwmFrameWindows[count].AnimFlags = AnimFlags;
                g_DwmFrameWindows[count].AnimX = rcAnim.left;
                g_DwmFrameWindows[count].AnimY = rcAnim.top;
                g_DwmFrameWindows[count].AnimCx = rcAnim.right - rcAnim.left;
                g_DwmFrameWindows[count].AnimCy = rcAnim.bottom - rcAnim.top;
            }
            RECTL_bUnionRect(&rcDmg, &rcDmg, &rcAnimDamage);
        }
        if (g_DwmFrameWindows[count].AnimFlags == 0 && Held && e->Redirect.FrontScaled)
        {
            g_DwmFrameWindows[count].AnimFlags = DWM_ANIM_MOVE;
            g_DwmFrameWindows[count].AnimX = w->rcWindow.left;
            g_DwmFrameWindows[count].AnimY = w->rcWindow.top;
            g_DwmFrameWindows[count].AnimCx = w->rcWindow.right - w->rcWindow.left;
            g_DwmFrameWindows[count].AnimCy = w->rcWindow.bottom - w->rcWindow.top;
        }
        if ((e->BlurFlags & DWM_BLUR_ENABLE) &&
            !(e->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW) &&
            e->BlurRectCount != 0 && e->BlurRects != NULL)
        {
            ULONG CopyCount = e->BlurRectCount;

            if (CopyCount > DWM_MAX_BLUR_RECTS - blurRectCount)
                CopyCount = DWM_MAX_BLUR_RECTS - blurRectCount;
            if (CopyCount != 0)
            {
                RtlCopyMemory(&g_DwmFrameBlurRects[blurRectCount],
                              e->BlurRects,
                              (SIZE_T)CopyCount * sizeof(RECTL));
                g_DwmFrameWindows[count].BlurRectCount = CopyCount;
                blurRectCount += CopyCount;
            }
        }
        {
            BYTE alpha = 255;
            COLORREF key = 0;
            DWORD lf = 0;
            IntCompositionGetLayered(w, &alpha, &key, &lf);
            if (AtomDwmSheetOfGlass != 0 &&
                UserGetProp(w, AtomDwmSheetOfGlass, FALSE) != NULL &&
                RtlEqualMemory(&w->rcClient, &w->rcWindow, sizeof(RECT)))
            {
                lf |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
            }
            if ((!(w->style & (WS_MINIMIZE | WS_MAXIMIZE)) ||
                 ((w->style & WS_MAXIMIZE) &&
                  (g_DwmFrameWindows[count].AnimFlags == DWM_ANIM_MOVE ||
                   g_DwmFrameWindows[count].AnimFlags == DWM_ANIM_MAXIMIZE ||
                   e->AnimPending))) &&
                UserHasWindowEdge(w->style, w->ExStyle))
            {
                lf |= DWM_WINDOW_NC_SHADOW;
            }
            if (gpqForeground != NULL &&
                gpqForeground->spwndActive == w)
            {
                lf |= DWM_WINDOW_ACTIVE;
            }
            if (AtomDwmDarkMode != 0 &&
                UserGetProp(w, AtomDwmDarkMode, FALSE) != NULL)
            {
                lf |= DWM_WINDOW_DARK;
            }
            g_DwmFrameWindows[count].Alpha = alpha;
            g_DwmFrameWindows[count].ColorKey = (ULONG)key;
            if (e->Redirect.DxFlags & DWM_DX_PUBLISH_PREMULTIPLIED)
                lf |= DWM_WINDOW_DX_PREMULTIPLIED_ALPHA;
            if (e->Redirect.DxFlags & DWM_DX_PUBLISH_RETAINED)
                lf |= DWM_WINDOW_DX_RETAINED;
            if (e->Redirect.DxFlags & DWM_DX_PUBLISH_SCANOUT)
                lf |= DWM_WINDOW_DX_SCANOUT;
            if (e->Redirect.DxFlags & DWM_DX_PUBLISH_UNSCALED)
                lf |= DWM_WINDOW_DX_UNSCALED;
            g_DwmFrameWindows[count].LayerFlags = lf;
        }
        {
            ULONG TransAlpha;

            if (e->TransActive)
                AnimRunning = TRUE;
            TransAlpha = IntCompositionEvaluateTransition(e, w, now,
                                                          &g_DwmFrameWindows[count],
                                                          &rcDmg);
            if (TransAlpha < 255)
            {
                g_DwmFrameWindows[count].Alpha =
                    (g_DwmFrameWindows[count].Alpha * TransAlpha) / 255;
                g_DwmFrameWindows[count].LayerFlags |= DWM_LWA_ALPHA;
            }
        }
        IntCompositionPublishShape(w, &g_DwmFrameWindows[count], &shapeRectCount);
        if (IntCompositionPublishShown(w, &e->Redirect, DCompFlags, &g_DwmFrameWindows[count], &shapeRectCount))
        {
            ReadyDamage = TRUE;
            RECTL_bUnionRect(&rcDmg, &rcDmg, &Shown);
        }
        g_DwmFrameWindows[count].BackdropGlass =
            AtomDwmBackdropGlass != 0 ? (ULONG)(ULONG_PTR)UserGetProp(w, AtomDwmBackdropGlass, FALSE) : 0;
        {
            ULONG PublicType = (ULONG)IntCompositionFrameProperty(w, AtomDwmSystemBackdropType);
            BOOLEAN ExplicitPublic = (PublicType >= DWM_BACKDROP_MAIN &&
                                      PublicType <= DWM_BACKDROP_TABBED) ||
                                     (PublicType == 0 &&
                                      IntCompositionFrameProperty(w, AtomDwmMicaEffect) != 0);
            BOOLEAN SheetOfGlass = AtomDwmSheetOfGlass != 0 &&
                                   UserGetProp(w, AtomDwmSheetOfGlass, FALSE) != NULL;
            ULONG EffectiveType = IntCompositionEffectiveBackdropType(w);

            if (EffectiveType == 0 && PublicType != DWM_BACKDROP_NONE &&
                NoRedirection &&
                (g_DwmFrameWindows[count].ChromeFlags & DWM_CHROME_HAS_CAPTION) &&
                g_DwmFrameWindows[count].CaptionColor == DWM_COLOR_DEFAULT)
            {
                EffectiveType = DWM_BACKDROP_MAIN;
            }

            if (EffectiveType >= DWM_BACKDROP_MAIN && EffectiveType <= DWM_BACKDROP_TABBED)
            {
                ULONG_PTR Encoded;
                ULONG_PTR RegionValue;
                BOOLEAN Dark = (g_DwmFrameWindows[count].LayerFlags & DWM_WINDOW_DARK) != 0;
                BOOLEAN HasColor = FALSE;

                g_DwmFrameWindows[count].BackdropType = EffectiveType;
                Encoded = IntCompositionFrameProperty(w, AtomDwmBackdropOpacity);
                if (Encoded != 0 && Encoded <= 256)
                {
                    g_DwmFrameWindows[count].BackdropOpacity = (ULONG)(Encoded - 1);
                }
                else if (EffectiveType == DWM_BACKDROP_TABBED)
                {
                    g_DwmFrameWindows[count].BackdropOpacity = Dark ? 224u : 220u;
                }
                else if (EffectiveType == DWM_BACKDROP_MAIN)
                {
                    g_DwmFrameWindows[count].BackdropOpacity = Dark ? 216u : 212u;
                }
                else
                {
                    g_DwmFrameWindows[count].BackdropOpacity = Dark ? 196u : 204u;
                }

                Encoded = IntCompositionFrameProperty(w, AtomDwmBackdropColor);
                if (Encoded != 0 && Encoded <= 0x01000000)
                {
                    g_DwmFrameWindows[count].BackdropColor = (ULONG)(Encoded - 1);
                    HasColor = TRUE;
                }
                else if (EffectiveType == DWM_BACKDROP_TABBED)
                {
                    g_DwmFrameWindows[count].BackdropColor =
                        Dark ? RGB(32, 32, 32) : RGB(218, 224, 232);
                }
                else if (EffectiveType == DWM_BACKDROP_MAIN)
                {
                    g_DwmFrameWindows[count].BackdropColor =
                        Dark ? RGB(32, 32, 32) : RGB(243, 243, 243);
                }
                else
                {
                    g_DwmFrameWindows[count].BackdropColor =
                        Dark ? RGB(44, 44, 44) : RGB(249, 249, 249);
                }

                Encoded = IntCompositionFrameProperty(w, AtomDwmBackdropColorization);
                if (HasColor && Encoded != 0 && Encoded <= 0x01000000)
                {
                    g_DwmFrameWindows[count].BackdropColorization =
                        (ULONG)(Encoded - 1);
                }
                else
                {
                    g_DwmFrameWindows[count].BackdropColorization =
                        g_DwmFrameWindows[count].BackdropColor;
                }

                RegionValue = IntCompositionFrameProperty(w, AtomDwmBackdropRegion);
                if (ExplicitPublic && SheetOfGlass)
                {
                    g_DwmFrameWindows[count].BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
                }
                else if (RegionValue == DWM_BACKDROP_REGION_NONCLIENT ||
                         RegionValue == DWM_BACKDROP_REGION_WINDOW)
                {
                    g_DwmFrameWindows[count].BackdropRegion = (ULONG)RegionValue;
                }
                else
                {
                    g_DwmFrameWindows[count].BackdropRegion =
                        SheetOfGlass ? DWM_BACKDROP_REGION_WINDOW :
                                       DWM_BACKDROP_REGION_NONCLIENT;
                }

                if (AtomDwmContentBackdrop != 0)
                {
                    g_DwmFrameWindows[count].ContentBackdrop =
                        UserGetProp(w, AtomDwmContentBackdrop, FALSE) != NULL;
                }
                g_DwmFrameWindows[count].BackdropNcExtend =
                    IntCompositionFrameExtent(w, AtomDwmBackdropNcExtend);
                g_DwmFrameWindows[count].BackdropNcExtendLeft =
                    IntCompositionFrameExtent(w, AtomDwmBackdropNcExtendLeft);
            }
        }
        IntCompositionReadFrameExtension(w, &g_DwmFrameWindows[count]);
        IntCompositionCaptionCache(&e->FrontCaption, Held, e->Redirect.Generation,
                                   &g_DwmFrameWindows[count]);
        if (e->Redirect.FrontGlobalShare != 0)
        {
            SURFACE_ShareLockByPointer(e->Redirect.psurfFront);
            g_DwmFrameSurfaceRefs[g_DwmFrameSurfaceRefCount++] =
                e->Redirect.psurfFront;
        }
        count++;

        if (wasDamaged && BackingChanged && !DxPending && e->Redirect.Virtual)
        {
            const RECTL *ClientRect = Held ? &e->Redirect.rcFrontClient : &e->Redirect.rcClient;
            RECTL VirtBounds = e->Redirect.BaseDirtyRect;

            IntCompositionExpandVirtualClientDamage(&e->Redirect, ClientRect, &VirtBounds);
            RECTL_vOffsetRect(&VirtBounds, w->rcWindow.left, w->rcWindow.top);
            if (VirtBounds.left <= w->rcWindow.left && VirtBounds.top <= w->rcWindow.top &&
                VirtBounds.right >= w->rcWindow.left + e->Redirect.FrontCx &&
                VirtBounds.bottom >= w->rcWindow.top + e->Redirect.FrontCy)
                RECTL_bUnionRect(&rcDmg, &rcDmg, &VirtBounds);
            else
                RECTL_bUnionRect(&rcContent, &rcContent, &VirtBounds);
        }

        /* A publication alone replaces only the client layer; the frame,
         * shadow and placement it is composed with are unchanged. A resized
         * or moved client layer also uncovers base pixels. */
        {
            ULONG DxDrawWidth = e->Redirect.DxDrawWidth ? e->Redirect.DxDrawWidth : e->Redirect.DxInfo.Width;
            ULONG DxDrawHeight = e->Redirect.DxDrawHeight ? e->Redirect.DxDrawHeight : e->Redirect.DxInfo.Height;

            if (wasDamaged && DxPending && !EntryDamaged && !BackingChanged &&
                !(Held && e->Redirect.FrontScaled) &&
                e->Redirect.DxFrameWidth == DxDrawWidth &&
                e->Redirect.DxFrameHeight == DxDrawHeight &&
                e->Redirect.DxFrameClientX == e->Redirect.DxClientX &&
                e->Redirect.DxFrameClientY == e->Redirect.DxClientY)
            {
                const DWM_WIN *Window = &g_DwmFrameWindows[count - 1];
                const RECTL Layer = {0, 0, (LONG)DxDrawWidth, (LONG)DxDrawHeight};
                const BOOLEAN Exact = Window->DxPreviousUpdateId != 0;
                ULONG Index;

                ASSERT(Window->SurfaceId == (ULONG)(e - g_Redirects));
                for (Index = 0; Index < (Exact ? Window->DxDirty.Count : 1); ++Index)
                {
                    RECTL Bounds = Exact ? Window->DxDirty.Rects[Index] : Layer;

                    RECTL_vOffsetRect(&Bounds, Shown.left + e->Redirect.DxClientX, Shown.top + e->Redirect.DxClientY);
                    RECTL_bUnionRect(&rcContent, &rcContent, &Bounds);
                }
            }
            else if (wasDamaged)
            {
                RECTL Bounds = Shown;
                PRECTL Damage = &rcDmg;

                /* BACK->FRONT already records the exact pixels published. A small
                 * GDI update must not invalidate its entire top-level window.
                 * Position/metadata damage is accumulated independently above. */
                if (BackingChanged && !DxPending)
                {
                    Bounds = e->Redirect.BaseDirtyRect;
                    /* Only a whole new front can show a window whose shadow is not composed yet. */
                    if (Bounds.left > 0 || Bounds.top > 0 ||
                        Bounds.right < e->Redirect.FrontCx || Bounds.bottom < e->Redirect.FrontCy)
                        Damage = &rcContent;
                    RECTL_vOffsetRect(&Bounds, w->rcWindow.left, w->rcWindow.top);
                }
                RECTL_bUnionRect(Damage, Damage, &Bounds);
            }
            if (wasDamaged)
            {
                e->Redirect.DxFrameWidth = DxDrawWidth;
                e->Redirect.DxFrameHeight = DxDrawHeight;
                e->Redirect.DxFrameClientX = e->Redirect.DxClientX;
                e->Redirect.DxFrameClientY = e->Redirect.DxClientY;
            }
        }

        if (ChildPublished)
        {
            DWM_WIN *Top = &g_DwmFrameWindows[count - 1];
            ULONG LayerCount = IntCompositionListChildLayers(w, s_layers, ARRAYSIZE(s_layers));

            ASSERT(count + LayerCount + (n - 1 - i) <= DWM_MAX_WINDOWS);
            while (LayerCount-- > 0)
            {
                IntCompositionExportChildLayer(w, e, Top, Frozen, s_layers[LayerCount], &g_DwmFrameWindows[count]);
                if (!Frozen && IntCompositionPublishShown(w, &s_layers[LayerCount]->Redirect, 0, &g_DwmFrameWindows[count],
                                                          &shapeRectCount))
                    InterlockedExchange((volatile LONG *)&s_layers[LayerCount]->Damaged, TRUE);
                if (IntCompositionDamageChildLayer(s_layers[LayerCount], &g_DwmFrameWindows[count], &rcDmg, &rcContent))
                    ReadyDamage = TRUE;
                if (LayerCount == 0)
                {
                    Top->LayerFlags |= DWM_WINDOW_HAS_CHILD_LAYERS;
                    g_DwmFrameWindows[count].LayerFlags |= DWM_WINDOW_LAST_CHILD_LAYER;
                    g_DwmFrameWindows[count].WindowHandle = Top->WindowHandle;
                    g_DwmFrameWindows[count].DCompTargetFlags = Top->DCompTargetFlags & DWM_DCOMP_TARGET_TOPMOST;
                }
                ++count;
            }
        }
    }

    IntCompositionUnlockDevice(ppdev);

    /* A deferred backing needs another compositor pass. Resource contention
     * wakes DWM immediately. An incomplete paint tree only retains the dirty
     * bit: its final EndPaint normally wakes DWM, while the idle poll remains
     * a bounded fallback without spinning on a long-running paint. */
    if (DeferredDamage || AnimRunning)
        IntCompositionMarkDamage(FALSE);
    else if (PaintDamageDeferred)
        InterlockedExchange(&g_CompositionDamaged, TRUE);

    IntCompositionRaiseMinimizeAnimations(count);
    Frame.Count = count;
    Frame.FullDamage = fullDamage ? 1 : 0;
    Frame.DCompPending = IntDCompositionHasPending() ? 1 : 0;
    Frame.Dirty = (fullDamage || PositionDamageValid || ReadyDamage ||
                   AnimRunning || Frame.DCompPending) ? 1 : 0;
    Frame.IdleRetryMs = PaintDamageDeferred ? DWM_DEFERRED_RETRY_MS : 0;
    if (UserGetDesktopWindow() != NULL && AtomDwmCloseTransitionProgress != 0)
        Frame.CloseProgress = (ULONG)(ULONG_PTR)UserGetProp(UserGetDesktopWindow(), AtomDwmCloseTransitionProgress, FALSE);
    Frame.ClosedCount = g_DwmClosedCount;
    Frame.Displays = gpmdev != NULL ? gpmdev->cDev : 1;
    for (ULONG Display = 0; gpmdev != NULL && Display < min(gpmdev->cDev, 16); Display++)
        Frame.Turns |= IntCompositionDisplayOrientation(gpmdev->dev[Display].ppdev) << (2 * Display);
    Frame.GlassClip = UserGetDesktopWindow() != NULL && AtomDwmGlassClip != 0 &&
                      UserGetProp(UserGetDesktopWindow(), AtomDwmGlassClip, FALSE) != NULL;
    C_ASSERT(sizeof(Frame.Shadow) == 2 * LNT_SHADOW_LAYERS * sizeof(DWM_SHADOW_LAYER));
    for (ULONG Layer = 0; Layer < LNT_SHADOW_LAYERS; Layer++)
    {
        Frame.Shadow[Layer].OffsetY = gspv.lntshadow.Active[Layer].iOffsetY;
        Frame.Shadow[Layer].Blur = gspv.lntshadow.Active[Layer].uBlur;
        Frame.Shadow[Layer].Alpha = gspv.lntshadow.Active[Layer].uAlpha;
        Frame.Shadow[LNT_SHADOW_LAYERS + Layer].OffsetY = gspv.lntshadow.Inactive[Layer].iOffsetY;
        Frame.Shadow[LNT_SHADOW_LAYERS + Layer].Blur = gspv.lntshadow.Inactive[Layer].uBlur;
        Frame.Shadow[LNT_SHADOW_LAYERS + Layer].Alpha = gspv.lntshadow.Inactive[Layer].uAlpha;
    }
    RtlCopyMemory(Frame.Closed, g_DwmClosed, g_DwmClosedCount * sizeof(DWM_CLOSED_WINDOW));
    if (g_DwmClosedCount != 0)
        Frame.Dirty = 1;
    ASSERT(Frame.IdleRetryMs == 0 || InterlockedCompareExchange(&g_CompositionDamaged, FALSE, FALSE) != FALSE);
    FlipRetry = IntFlipRetry();
    if (FlipRetry && (!Frame.IdleRetryMs || FlipRetry < Frame.IdleRetryMs))
        Frame.IdleRetryMs = FlipRetry;
    /* The damage was on no shown window: dwm's copy still shows the screen and answers the read */
    if (Frame.ScreenReadRequest != 0 && Frame.Dirty == 0 &&
        IntCompositionScreenCopyIsCurrent())
    {
        ASSERT(UserIsEnteredExclusive());
        IntCompositionScreenReadAnswered(Frame.ScreenReadRequest);
        Frame.ScreenReadRequest = 0;
    }
    if (!IsListEmpty(&g_ChromeReads))
    {
        DWM_CHROME_READ *Read = CONTAINING_RECORD(g_ChromeReads.Flink, DWM_CHROME_READ, Link);
        Frame.ChromeRequest = Read->Request;
        Frame.ChromeWindow = (ULONGLONG)(ULONG_PTR)Read->Picture->Window;
        Frame.ChromeContent = Read->Picture->Content;
    }
    Frame.DmgL = rcDmg.left;
    Frame.DmgT = rcDmg.top;
    Frame.DmgR = rcDmg.right;
    Frame.DmgB = rcDmg.bottom;
    Frame.ContentL = rcContent.left;
    Frame.ContentT = rcContent.top;
    Frame.ContentR = rcContent.right;
    Frame.ContentB = rcContent.bottom;
    Frame.BlurRectCount = blurRectCount;
    Frame.ShapeRectArrayBase = DWM_SHAPERECTARRAY_BASE;
    Frame.ShapeRectCount = shapeRectCount;
    OutputBytes = shapeRectCount != 0 ? DWM_SHAPERECTARRAY_BASE + shapeRectCount * sizeof(RECTL) :
                                        DWM_BLURRECTARRAY_BASE + blurRectCount * sizeof(RECTL);

    if (!Direct)
        IntFlipChoose(&Frame, s_stack, n);

    _SEH2_TRY
    {
        ProbeForWrite(pUser, OutputBytes, sizeof(ULONG));
        *(PDWM_FRAME_HEADER)pUser = Frame;
        if (count != 0)
            RtlCopyMemory((PUCHAR)pUser + DWM_WINARRAY_BASE, g_DwmFrameWindows, count * sizeof(DWM_WIN));
        if (blurRectCount != 0)
            RtlCopyMemory((PUCHAR)pUser + DWM_BLURRECTARRAY_BASE,
                          g_DwmFrameBlurRects,
                          blurRectCount * sizeof(RECTL));
        if (shapeRectCount != 0)
            RtlCopyMemory((PUCHAR)pUser + DWM_SHAPERECTARRAY_BASE,
                          g_DwmFrameShapeRects,
                          shapeRectCount * sizeof(RECTL));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        IntCompositionMarkDamage(TRUE);
    else
    {
        g_DwmClosedCount = 0;
        IntCompositionFrameIssued(Frame.Dirty != 0);
        IntFlipSnapshot(&Frame, g_DwmFrameIssued);
        g_DwmLastFrameTime = (LONGLONG)KeQueryInterruptTime();
    }
    return Status;
}

/* Create a synchronization event in the caller's handle table and return a
 * referenced pointer for kernel-side signaling. Both NULL on failure. */
static HANDLE
IntCompositionCreateDwmEvent(_Out_ PKEVENT *ppEvent)
{
    OBJECT_ATTRIBUTES oa;
    HANDLE hEvent = NULL;
    PKEVENT pkev = NULL;
    NTSTATUS Status;

    *ppEvent = NULL;

    InitializeObjectAttributes(&oa, NULL, 0, NULL, NULL);
    Status = ZwCreateEvent(&hEvent, EVENT_ALL_ACCESS, &oa,
                           SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return NULL;

    Status = ObReferenceObjectByHandle(hEvent, EVENT_MODIFY_STATE,
                                       *ExEventObjectType, UserMode,
                                       (PVOID *)&pkev, NULL);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(hEvent);
        return NULL;
    }

    *ppEvent = pkev;
    return hEvent;
}

static BOOL
IntCompositionIsDwmProcess(VOID)
{
    static const UNICODE_STRING DwmSuffix = RTL_CONSTANT_STRING(L"\\System32\\dwm.exe");
    UNICODE_STRING SystemRoot;
    PUNICODE_STRING ImageName;
    PVOID Buffer;
    ULONG Length = 0;
    NTSTATUS Status;
    BOOL IsDwm = FALSE;

    Status = ZwQueryInformationProcess(NtCurrentProcess(), ProcessImageFileNameWin32, NULL, 0, &Length);
    if (Status != STATUS_INFO_LENGTH_MISMATCH || Length < sizeof(UNICODE_STRING) || Length > 0x10000)
        return FALSE;

    Buffer = ExAllocatePoolWithTag(PagedPool, Length, 'mwDC');
    if (Buffer == NULL)
        return FALSE;

    Status = ZwQueryInformationProcess(NtCurrentProcess(), ProcessImageFileNameWin32, Buffer, Length, &Length);
    if (NT_SUCCESS(Status))
    {
        ImageName = (PUNICODE_STRING)Buffer;
        RtlInitUnicodeString(&SystemRoot, SharedUserData->NtSystemRoot);
        if (ImageName->Buffer != NULL &&
            ImageName->Length <= ImageName->MaximumLength &&
            ImageName->Length == SystemRoot.Length + DwmSuffix.Length)
        {
            UNICODE_STRING RootPart;
            UNICODE_STRING SuffixPart;

            RootPart.Length = RootPart.MaximumLength = SystemRoot.Length;
            RootPart.Buffer = ImageName->Buffer;
            SuffixPart.Length = SuffixPart.MaximumLength = DwmSuffix.Length;
            SuffixPart.Buffer = (PWCHAR)((PUCHAR)ImageName->Buffer + SystemRoot.Length);
            IsDwm = RtlEqualUnicodeString(&RootPart, &SystemRoot, TRUE) &&
                    RtlEqualUnicodeString(&SuffixPart, &DwmSuffix, TRUE);
        }
    }
    ExFreePoolWithTag(Buffer, 'mwDC');
    return IsDwm;
}

BOOL FASTCALL
IntCompositionIsCompositorProcess(_In_opt_ PEPROCESS Process)
{
    ASSERT(UserIsEntered());
    return g_DwmAttached && Process != NULL && Process == g_DwmProcess;
}

static VOID
IntCompositionDropScreenCopy(VOID)
{
    PPDEVOBJ ppdev;

    ASSERT(!g_DwmAttached);
    ASSERT(g_DwmProcess == NULL);
    ppdev = IntCompositionLockDevice();
    if (ppdev != NULL && ppdev->DriverFunctions.Escape != NULL && ppdev->pSurface != NULL)
        ppdev->DriverFunctions.Escape(&ppdev->pSurface->SurfObj, CDD_ESCAPE_MIRROR_DROP, 0, NULL, 0, NULL);
    IntCompositionUnlockDevice(ppdev);
}

/* Release the attached dwm, drop the wake-event reference, and clear the
 * compositor identity. */
static VOID
IntCompositionDwmTeardown(VOID)
{
    PEPROCESS Process;
    PKEVENT WakeEvent;

    IntFlipEvent();
    g_DwmAttached = FALSE;
    while (!IsListEmpty(&g_ChromeReads))
        IntCompositionCompleteChrome(CONTAINING_RECORD(g_ChromeReads.Flink, DWM_CHROME_READ, Link), FALSE);
    IntCompositionKeepChrome(NULL);
    g_DwmOutputOccluded = FALSE;
    IntCompositionUpdateCursorSuppression(FALSE);
    g_DwmScreenMirror = FALSE;
    InterlockedExchange(&g_ScreenCopy.Current, FALSE);
    ASSERT(!g_DwmAttached);
    if (g_ScreenReadEvent != NULL)
        KeSetEvent(g_ScreenReadEvent, IO_NO_INCREMENT, FALSE);
    IntCompositionWakeFlushWaiters();
    IntCompositionReleaseFrameSurfaces();
    (VOID)IntCompositionReleaseGpuOutputs(TRUE);
    /* Damage raised from the GDI finish path holds this same PDEV lock while
     * reading/signaling g_DwmWakeEvent. Clear it before dropping the object
     * reference so KeSetEvent can never race a freed event. */
    {
        PPDEVOBJ ppdev = IntCompositionLockDevice();
        WakeEvent = InterlockedExchangePointer((PVOID volatile *)&g_DwmWakeEvent, NULL);
        IntCompositionUnlockDevice(ppdev);
    }

    if (WakeEvent != NULL)
        ObDereferenceObject(WakeEvent);

    Process = g_DwmProcess;
    g_DwmProcess = NULL;
    IntCompositionDropScreenCopy();
    if (Process != NULL)
    {
        IntDCompositionDisconnectProcess(Process);
        ObDereferenceObject(Process);
    }
}

/*
 * dxgkrnl: a miniport withdrew the overlay planes dwm presented with, so the
 * frame on screen is no longer the one dwm composed.  Compose and present it
 * whole.  Every dwm teardown runs under the exclusive USER lock; holding it
 * shared keeps the wake event alive while it is signalled.
 */
VOID
NTAPI
DxgkEngRefreshComposition(VOID)
{
    BOOL Entered;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return;
    Entered = UserIsEntered();
    if (!Entered)
        UserEnterShared();
    if (gbCompositionEnabled && g_DwmAttached)
        IntCompositionMarkDamage(TRUE);
    if (!Entered)
        UserLeave();
}

VOID
IntCompositionUnload(VOID)
{
    PKEVENT ScreenReadEvent = InterlockedExchangePointer((PVOID *)&g_ScreenReadEvent, NULL);

    if (ScreenReadEvent != NULL)
        ExFreePoolWithTag(ScreenReadEvent, 'rSwD');
}

VOID
IntCompositionCleanupProcess(_In_ PEPROCESS Process)
{
    PWND Desktop;
    ULONG i;

    ASSERT(UserIsEnteredExclusive());
    if (g_Flip.Surface < g_RedirectHighWater && g_Redirects[g_Flip.Surface].Redirect.DxProcess == Process)
        IntFlipEvent();
    /* FIXME: Windows 11 keeps showing the last flip frame in a window whose presenting process ended */
    for (i = 0; i < g_RedirectHighWater; ++i)
    {
        REDIRECT_ENTRY *Entry = &g_Redirects[i];

        if (Entry->Wnd == NULL || Entry->Redirect.DxProcess != Process || Entry->Wnd->head.pti->ppi->peProcess == Process)
            continue;
        if (g_ChildLayerWnds[i] != NULL)
        {
            IntCompositionFreeChildLayer(Entry);
            continue;
        }
        IntCompositionFreeDxSurface(&Entry->Redirect);
        IntCompositionDamageWindow(Entry->Wnd);
    }

    IntCompositionOrphanDxPublications(Process);
    if (g_DwmProcess != Process)
        return;
    IntCompositionDwmTeardown();
    IntCompositionSetEnabled(FALSE);
    Desktop = UserGetInputDesktopWindow();
    if (Desktop != NULL)
        co_UserRedrawWindow(Desktop, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    UserPostMessage(HWND_BROADCAST, WM_DWMCOMPOSITIONCHANGED, 0, 0);
}

NTSTATUS
IntCompositionDwmSetGpuOutput(_In_ PVOID pUser)
{
    DWM_GPU_OUTPUT Request = {0};
    PWND Window;

    if (pUser == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(pUser, sizeof(Request), sizeof(ULONG));
        Request = *(PDWM_GPU_OUTPUT)pUser;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request) ||
        !g_DwmAttached || PsGetCurrentProcess() != g_DwmProcess)
    {
        return STATUS_ACCESS_DENIED;
    }
    Request.Device[ARRAYSIZE(Request.Device) - 1] = UNICODE_NULL;
    if (Request.Output >= DWM_MAX_GPU_OUTPUTS)
        return STATUS_INVALID_PARAMETER;
    if (Request.Window == 0)
        return IntCompositionReleaseGpuOutput(&g_DwmGpuOutputs[Request.Output], FALSE);
    if (Request.Width == 0 || Request.Height == 0 ||
        Request.Width > MAXLONG || Request.Height > MAXLONG ||
        Request.Window > MAXULONG_PTR)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Window = UserGetWindowObject((HWND)(ULONG_PTR)Request.Window);
    if (Window == NULL || Window->head.pti == NULL ||
        Window->head.pti->ppi != PsGetCurrentProcessWin32Process())
    {
        return STATUS_ACCESS_DENIED;
    }

    return IntCompositionClaimGpuOutput(&Request, Window);
}

/*
 * dwm.exe attach/detach (ONEPARAM_ROUTINE_DWMATTACH, DWM_ATTACH exchange).
 * On attach, creates a damage wake event in the caller's handle table and
 * keeps a referenced pointer so dwm can block instead of polling when idle.
 */
NTSTATUS
IntCompositionDwmAttach(_In_ PVOID pUser)
{
    DWM_ATTACH req = {0};
    HANDLE hWake = NULL;
    PKEVENT WakeEvent = NULL;
    PEPROCESS CurrentProcess = PsGetCurrentProcess();
    NTSTATUS Status = STATUS_SUCCESS;
    NTSTATUS RegisterStatus;
    BOOL WasEnabled = gbCompositionEnabled;
    ULONG Index;

    if (g_ScreenReadEvent == NULL)
    {
        PKEVENT ScreenReadEvent = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*ScreenReadEvent), 'rSwD');

        if (ScreenReadEvent == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        KeInitializeEvent(ScreenReadEvent, NotificationEvent, FALSE);
        if (InterlockedCompareExchangePointer((PVOID *)&g_ScreenReadEvent, ScreenReadEvent, NULL) != NULL)
            ExFreePoolWithTag(ScreenReadEvent, 'rSwD');
    }

    _SEH2_TRY
    {
        ProbeForWrite(pUser, sizeof(DWM_ATTACH), sizeof(ULONG));
        req = *(PDWM_ATTACH)pUser;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (req.Attach > 1)
        return STATUS_INVALID_PARAMETER;
    if (g_DwmProcess != NULL && g_DwmProcess != CurrentProcess)
        return STATUS_ACCESS_DENIED;

    if (req.Attach)
    {
        if (!IntCompositionIsDwmProcess())
            return STATUS_ACCESS_DENIED;

        /* Allocate the mandatory wake channel before disturbing an existing
         * attachment. Re-attach is therefore failure-atomic. */
        hWake = IntCompositionCreateDwmEvent(&WakeEvent);
        if (hWake == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        IntCompositionDwmTeardown();
        g_DwmWakeEvent = WakeEvent;
        ObReferenceObject(CurrentProcess);
        g_DwmProcess = CurrentProcess;
        g_DwmAttached = TRUE;
        DceUpdateDesktopVisRgns();
        g_DwmLastFrameTime = (LONGLONG)KeQueryInterruptTime();

        _SEH2_TRY
        {
            ((PDWM_ATTACH)pUser)->hWake = hWake;
            ((PDWM_ATTACH)pUser)->hVblank = NULL;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            IntCompositionDwmTeardown();
            ZwClose(hWake);
            return Status;
        }

        RegisterStatus = WddmBridgeRegisterDwmProcess();
        if (!NT_SUCCESS(RegisterStatus))
            ERR("DWM registration with dxgkrnl failed 0x%08lx\n", RegisterStatus);

        /* The compositor now owns the frame: turn redirection on, retarget
         * every live DC (held GL DCs included) into window backings, and
         * repaint the desktop so each window fills its fresh backing. */
        IntCompositionSetEnabled(TRUE);
        if (!WasEnabled)
        {
            IntCompositionAdoptDxPublications();
            for (Index = 0; Index < g_RedirectHighWater; ++Index)
                IntCompositionOnWindowCreate(g_Redirects[Index].Wnd);
            IntLayeredRestorePictures();
        }
        DceRedirectDCs(NULL);
        {
            PWND pwndDesktop = UserGetInputDesktopWindow();
            if (pwndDesktop != NULL)
            {
                co_UserRedrawWindow(pwndDesktop, NULL, NULL,
                                    RDW_INVALIDATE | RDW_ERASE | RDW_FRAME |
                                    RDW_ALLCHILDREN);
            }
        }
        IntCompositionDamageFromGdi();
    }
    else
    {
        /* The attached compositor drains its GPU before explicitly detaching.
         * A watchdog timeout cannot provide this completion guarantee. */
        IntCompositionOrphanDxPublications(CurrentProcess);
        /* No compositor: back to classic direct drawing. */
        IntCompositionDwmTeardown();
        IntCompositionSetEnabled(FALSE);

        _SEH2_TRY
        {
            ((PDWM_ATTACH)pUser)->hWake = NULL;
            ((PDWM_ATTACH)pUser)->hVblank = NULL;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    {
        PWND pwndDesktop = UserGetInputDesktopWindow();
        if (pwndDesktop != NULL)
            co_UserRedrawWindow(pwndDesktop, NULL, NULL,
                                RDW_INVALIDATE | RDW_ERASE | RDW_FRAME |
                                RDW_ALLCHILDREN);
    }
    if (gbCompositionEnabled != WasEnabled)
        UserPostMessage(HWND_BROADCAST, WM_DWMCOMPOSITIONCHANGED, 0, 0);

    return Status;
}

/*
 * DWMOPENSURFACE: open a read-only handle to a window's FRONT section in
 * dwm's process (see DWM_OPEN_SURFACE in dwmframe.h). The (SurfaceId,
 * Generation) pair comes from the frame metadata; a stale generation means
 * the surface was recreated since that frame — dwm re-pulls.
 */
NTSTATUS
IntCompositionDwmOpenSurface(_In_ PVOID pUser)
{
    DWM_OPEN_SURFACE req = {0};
    REDIRECT_ENTRY *e;
    HANDLE hSection = NULL;
    PVOID Section;
    NTSTATUS Status;

    ASSERT(UserIsEnteredExclusive());
    if (!gbCompositionEnabled)
        return STATUS_DEVICE_NOT_READY;
    if (PsGetCurrentProcess() != g_DwmProcess)
        return STATUS_ACCESS_DENIED;

    _SEH2_TRY
    {
        ProbeForWrite(pUser, sizeof(DWM_OPEN_SURFACE), sizeof(ULONG));
        req = *(PDWM_OPEN_SURFACE)pUser;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (req.SurfaceId >= g_RedirectHighWater)
        return STATUS_INVALID_PARAMETER;

    e = &g_Redirects[req.SurfaceId];
    if (req.Generation == 0)
        return STATUS_INVALID_PARAMETER;
    if (e->Wnd != NULL && e->Redirect.Generation == req.Generation && e->Redirect.FrontSection != NULL)
        Section = e->Redirect.FrontSection;
    else if (e->Wnd != NULL && e->PulledGeneration == req.Generation)
        Section = e->PulledFrontSection;
    else
        Section = IntCompositionFindRetiredFront(req.SurfaceId, req.Generation);
    if (Section == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = ObOpenObjectByPointer(Section, 0, NULL,
                                   SECTION_MAP_READ, MmSectionObjectType,
                                   UserMode, &hSection);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        ((PDWM_OPEN_SURFACE)pUser)->hSection = hSection;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        ObCloseHandle(hSection, UserMode);
    return Status;
}

static BOOLEAN
IntCompositionValidDxLayer(_In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const LONG Limit = DWM_DX_LAYER_COORDINATE_LIMIT;

    return Request->Info.Width <= DWM_DX_LAYER_DIMENSION_LIMIT &&
           Request->Info.Height <= DWM_DX_LAYER_DIMENSION_LIMIT &&
           Request->LayerOffsetX >= -Limit && Request->LayerOffsetX <= Limit &&
           Request->LayerOffsetY >= -Limit && Request->LayerOffsetY <= Limit &&
           Request->LayerClip.left >= -Limit && Request->LayerClip.right <= Limit &&
           Request->LayerClip.top >= -Limit && Request->LayerClip.bottom <= Limit &&
           Request->LayerClip.left <= Request->LayerClip.right &&
           Request->LayerClip.top <= Request->LayerClip.bottom;
}

static VOID
IntCompositionSetDxLayer(
    _In_ PWND SourceWnd,
    _In_ PWND TopWnd,
    _In_opt_ const DWM_DX_SURFACE_EXCHANGE *Layer,
    _Inout_ PWND_REDIRECT Redirect)
{
    Redirect->DxClientX = SourceWnd->rcClient.left - TopWnd->rcWindow.left;
    Redirect->DxClientY = SourceWnd->rcClient.top - TopWnd->rcWindow.top;
    if (Layer == NULL)
        return;
    Redirect->DxLayerX = Layer->LayerOffsetX;
    Redirect->DxLayerY = Layer->LayerOffsetY;
    Redirect->DxLayerClip = Layer->LayerClip;
    if (Redirect->Virtual)
    {
        Redirect->DxLayerX = UserDpiToPhysical(Redirect->DxLayerX);
        Redirect->DxLayerY = UserDpiToPhysical(Redirect->DxLayerY);
        UserDpiRectToPhysical((PRECT)&Redirect->DxLayerClip);
    }
    Redirect->DxClientX += Redirect->DxLayerX;
    Redirect->DxClientY += Redirect->DxLayerY;
}

static VOID
IntCompositionExportDxLayer(
    _In_ PWND TopWnd,
    _Inout_ PWND_REDIRECT Redirect,
    _In_ BOOLEAN Frozen,
    _In_ LONG FrozenCx,
    _In_ LONG FrozenCy,
    _Out_ PRECTL Visible)
{
    PWND SourceWnd = Redirect->DxWindow ?
        ValidateHwndNoErr((HWND)(ULONG_PTR)Redirect->DxWindow) : NULL;
    RECTL Backing = {0, 0, Redirect->Virtual ? Redirect->PhysCx : Redirect->cx,
                     Redirect->Virtual ? Redirect->PhysCy : Redirect->cy};
    RECTL Client, Clip;

    ASSERT(!Frozen || (FrozenCx > 0 && FrozenCy > 0));
    if (Backing.right <= 0 || Backing.bottom <= 0)
    {
        Backing.right = Frozen ? FrozenCx : TopWnd->rcWindow.right - TopWnd->rcWindow.left;
        Backing.bottom = Frozen ? FrozenCy : TopWnd->rcWindow.bottom - TopWnd->rcWindow.top;
    }
    RtlZeroMemory(Visible, sizeof(*Visible));
    if (SourceWnd == NULL)
        return;
    if (Frozen)
    {
        Client = Redirect->DxRestoreClient;
    }
    else
    {
        Client.left = SourceWnd->rcClient.left - TopWnd->rcWindow.left;
        Client.top = SourceWnd->rcClient.top - TopWnd->rcWindow.top;
        Client.right = Client.left + (SourceWnd->rcClient.right - SourceWnd->rcClient.left);
        Client.bottom = Client.top + (SourceWnd->rcClient.bottom - SourceWnd->rcClient.top);
        if (!(TopWnd->style & WS_MINIMIZE))
            Redirect->DxRestoreClient = Client;
    }
    if (Redirect->FrontHeld)
    {
        Backing = Redirect->rcFrontClient;
        if (SourceWnd == TopWnd)
            Client = Backing;
    }
    Redirect->DxClientX = Client.left;
    Redirect->DxClientY = Client.top;
    /* The frame of a flip chain follows the size of its window until the next one */
    if ((Redirect->DxFlags & DWM_DX_PUBLISH_FLIP) && Client.right > Client.left && Client.bottom > Client.top)
    {
        ASSERT(!(Redirect->DxFlags & DWM_DX_PUBLISH_LAYER));
        Redirect->DxDrawWidth = (ULONG)(Client.right - Client.left);
        Redirect->DxDrawHeight = (ULONG)(Client.bottom - Client.top);
    }
    if (!RECTL_bIntersectRect(Visible, &Client, &Backing))
    {
        RtlZeroMemory(Visible, sizeof(*Visible));
        return;
    }
    if (!(Redirect->DxFlags & DWM_DX_PUBLISH_LAYER))
        return;
    Redirect->DxClientX += Redirect->DxLayerX;
    Redirect->DxClientY += Redirect->DxLayerY;
    Clip = Redirect->DxLayerClip;
    RECTL_vOffsetRect(&Clip, Client.left, Client.top);
    if (!RECTL_bIntersectRect(Visible, Visible, &Clip))
        RtlZeroMemory(Visible, sizeof(*Visible));
}

static BOOLEAN
IntCompositionUpdateDxPlacement(
    _In_ PWND SourceWnd,
    _In_ PWND TopWnd,
    _Inout_ PWND_REDIRECT Redirect)
{
    LONG Width = SourceWnd->rcClient.right - SourceWnd->rcClient.left;
    LONG Height = SourceWnd->rcClient.bottom - SourceWnd->rcClient.top;
    RECTL Logical = {0, 0, Width, Height};

    if (Redirect->Virtual)
        UserDpiGetLogicalClientRect(SourceWnd, &Logical);
    if (Width <= 0 || Height <= 0 ||
        (Redirect->DxInfo.Version != DWM_DX_SURFACE_INFO_VERSION_GPU &&
         ((ULONG)Logical.right != Redirect->DxInfo.Width ||
          (ULONG)Logical.bottom != Redirect->DxInfo.Height)))
    {
        return FALSE;
    }

    Redirect->DxDrawWidth = (ULONG)Width;
    Redirect->DxDrawHeight = (ULONG)Height;
    IntCompositionSetDxLayer(SourceWnd, TopWnd, NULL, Redirect);
    return TRUE;
}

static BOOLEAN
IntCompositionGdiSurfaceInSystemMemory(
    _In_ PWND TopWnd,
    _Inout_ PWND_REDIRECT Redirect)
{
    PSURFACE psurf;

    ASSERT(UserIsEnteredExclusive());
    if (IntCompositionHasNoRedirectionBitmap(TopWnd))
        return FALSE;
    psurf = IntCompositionEnsureSurface(TopWnd, Redirect);
    if (psurf == NULL || Redirect->BackGlobalShare == 0)
        return FALSE;
    ASSERT(psurf == Redirect->psurf);
    return (psurf->SurfObj.fjBitmap & BMF_NOTSYSMEM) == 0;
}

static NTSTATUS
IntCompositionIssueGdiUpdate(
    _Inout_ REDIRECT_ENTRY *Entry,
    _In_ PWND TopWnd,
    _In_ BOOLEAN SupersedeUnadmitted,
    _Out_ PULONGLONG UpdateId)
{
    if (IntCompositionHasNoRedirectionBitmap(TopWnd))
        return STATUS_NOT_SUPPORTED;
    if (IntCompositionEnsureSurface(TopWnd, &Entry->Redirect) == NULL ||
        Entry->Redirect.BackGlobalShare == 0)
    {
        return STATUS_NOT_SUPPORTED;
    }
    /* An issued update that never reached the GPU only versions the surface; a newer present replaces it. */
    if (SupersedeUnadmitted &&
        Entry->Redirect.GdiIssuedUpdateId > Entry->Redirect.GdiConsumedUpdateId &&
        Entry->Redirect.GdiAdmittedUpdateId != Entry->Redirect.GdiIssuedUpdateId &&
        Entry->Redirect.GdiPublishedUpdateId != Entry->Redirect.GdiIssuedUpdateId)
    {
        Entry->Redirect.GdiConsumedUpdateId = Entry->Redirect.GdiIssuedUpdateId;
    }
    if (Entry->Redirect.GdiIssuedUpdateId >
        Entry->Redirect.GdiConsumedUpdateId &&
        Entry->Redirect.GdiPublishedUpdateId !=
        Entry->Redirect.GdiIssuedUpdateId)
    {
        /* Nothing was sent for this frame, or its present was refused: Windows 11 returns the same frame */
        if (Entry->Redirect.GdiAdmittedUpdateId != Entry->Redirect.GdiIssuedUpdateId)
        {
            ASSERT(Entry->Redirect.GdiAdmittedUpdateId < Entry->Redirect.GdiIssuedUpdateId);
            *UpdateId = Entry->Redirect.GdiIssuedUpdateId;
            return STATUS_SUCCESS;
        }
        return STATUS_DEVICE_BUSY;
    }

    ASSERT(UserIsEnteredExclusive());
    if (++g_GdiUpdateSequence == 0)
        ++g_GdiUpdateSequence;
    Entry->Redirect.GdiIssuedUpdateId = g_GdiUpdateSequence;
    Entry->Redirect.GdiAdmittedUpdateId =
        Entry->Redirect.GdiConsumedUpdateId;
    Entry->Redirect.GdiPublishedUpdateId =
        Entry->Redirect.GdiConsumedUpdateId;
    *UpdateId = g_GdiUpdateSequence;
    return STATUS_SUCCESS;
}

static NTSTATUS
IntCompositionCancelGdiUpdate(
    _Inout_ REDIRECT_ENTRY *Entry,
    _In_ ULONGLONG UpdateId)
{
    if (UpdateId == 0 ||
        UpdateId != Entry->Redirect.GdiIssuedUpdateId ||
        UpdateId <= Entry->Redirect.GdiConsumedUpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Entry->Redirect.GdiAdmittedUpdateId == UpdateId)
        return STATUS_DEVICE_BUSY;
    return STATUS_SUCCESS;
}

static REDIRECT_ENTRY *
IntCompositionFindOwnedWindow(
    _In_ HWND hWnd,
    _Out_ PWND *SourceWnd,
    _Out_ PWND *TopWnd)
{
    PPROCESSINFO ProcessInfo = PsGetCurrentProcessWin32Process();

    *SourceWnd = ValidateHwndNoErr(hWnd);
    *TopWnd = IntCompositionTopLevel(*SourceWnd);
    if (*SourceWnd == NULL || *TopWnd == NULL || (*SourceWnd)->head.pti == NULL ||
        ProcessInfo == NULL || (*SourceWnd)->head.pti->ppi != ProcessInfo)
    {
        return NULL;
    }
    return IntCompositionFind(*TopWnd);
}

NTSTATUS
IntCompositionIssueWindowBltTarget(
    _In_ HWND hWnd,
    _Out_ PDXGKRNL_WINDOW_BLT_TARGET Target)
{
    REDIRECT_ENTRY *Entry;
    PWND SourceWnd;
    PWND TopWnd;
    RECTL Client;
    NTSTATUS Status;

    if (!gbCompositionEnabled || !g_DwmAttached)
        return STATUS_DEVICE_NOT_READY;
    Entry = IntCompositionFindOwnedWindow(hWnd, &SourceWnd, &TopWnd);
    if (Entry == NULL)
        return STATUS_NOT_FOUND;

    Status = IntCompositionIssueGdiUpdate(Entry, TopWnd, TRUE, &Target->UpdateId);
    if (!NT_SUCCESS(Status))
        return Status;

    Client.left = max(SourceWnd->rcClient.left - TopWnd->rcWindow.left, Entry->Redirect.rcClient.left);
    Client.top = max(SourceWnd->rcClient.top - TopWnd->rcWindow.top, Entry->Redirect.rcClient.top);
    Client.right = min(SourceWnd->rcClient.right - TopWnd->rcWindow.left, Entry->Redirect.rcClient.right);
    Client.bottom = min(SourceWnd->rcClient.bottom - TopWnd->rcWindow.top, Entry->Redirect.rcClient.bottom);
    if (Client.right <= Client.left || Client.bottom <= Client.top)
    {
        (VOID)IntCompositionCancelGdiUpdate(Entry, Target->UpdateId);
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    }

    Target->GlobalShare = Entry->Redirect.BackGlobalShare;
    Target->ClientRect.left = Client.left;
    Target->ClientRect.top = Client.top;
    Target->ClientRect.right = Client.right;
    Target->ClientRect.bottom = Client.bottom;
    return STATUS_SUCCESS;
}

NTSTATUS
IntCompositionCancelWindowBltTarget(
    _In_ HWND hWnd,
    _In_ ULONGLONG UpdateId)
{
    REDIRECT_ENTRY *Entry;
    PWND SourceWnd;
    PWND TopWnd;

    Entry = IntCompositionFindOwnedWindow(hWnd, &SourceWnd, &TopWnd);
    if (Entry == NULL)
        return STATUS_NOT_FOUND;
    return IntCompositionCancelGdiUpdate(Entry, UpdateId);
}

static VOID
IntCompositionWriteDxExchange(_Out_ PDWM_DX_SURFACE_EXCHANGE User,
                              _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
                              _In_ ULONG ProducerNtHandle)
{
    DWM_DX_SURFACE_EXCHANGE Output = *Request;

    if (ProducerNtHandle != 0)
    {
        Output.GlobalShare = ProducerNtHandle;
        Output.Flags |= DWM_DX_PUBLISH_NT_HANDLE;
    }
    *User = Output;
}

static NTSTATUS
IntCompositionExchangeDxSurface(_In_ PVOID pUser, _Inout_ REDIRECT_ENTRY **ChildLayer)
{
    RXGK_PRIMARY_FRAME Primary = {0};
    DWM_DX_SURFACE_EXCHANGE Request;
    REDIRECT_ENTRY *Entry = NULL;
    PWND SourceWnd = NULL;
    PWND TopWnd = NULL;
    PPROCESSINFO ProcessInfo;
    ULONG ProducerNtHandle = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(pUser, sizeof(Request), sizeof(ULONG));
        Request = *(PDWM_DX_SURFACE_EXCHANGE)pUser;
        if (Request.Action == DWM_DX_SURFACE_PRIMARY)
        {
            DWM_PRIMARY_PUBLICATION *Extended = pUser;
            ProbeForRead(&Extended->Frame, sizeof(Primary), sizeof(ULONG));
            Primary = Extended->Frame;
            Request.Action = DWM_DX_SURFACE_PUBLISH;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request))
        return STATUS_INFO_LENGTH_MISMATCH;

    if (Request.Action == DWM_DX_SURFACE_NOMINATE)
        return IntFlipNominate(&Request, g_DwmFrameIssued);
    if (Request.Action == DWM_DX_SURFACE_FLIP_STATS)
    {
        C_ASSERT(sizeof(DWM_FLIP_STATS) <= sizeof(Request));
        IntFlipCheck();
        _SEH2_TRY
        {
            RtlCopyMemory(pUser, &g_Flip.Stats, sizeof(g_Flip.Stats));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        return Status;
    }
    if (Request.Action == DWM_DX_SURFACE_CONSUMED ||
        Request.Action == DWM_DX_SURFACE_IDLE ||
        Request.Action == DWM_DX_SURFACE_RELEASE)
    {
        ULONG Index;
        for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
        {
            DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];
            if (Publication->ReadyEvent != NULL &&
                Publication->Compositor == PsGetCurrentProcess() &&
                Publication->SurfaceId == Request.SurfaceId &&
                Publication->Generation == Request.Generation &&
                Publication->UpdateId == Request.UpdateId)
            {
                if (Request.Action == DWM_DX_SURFACE_CONSUMED && Publication->SurfaceId < g_RedirectHighWater)
                    IntCompositionAcceptDxDirty(&g_Redirects[Publication->SurfaceId].Redirect, Request.UpdateId);
                if (Request.Action == DWM_DX_SURFACE_IDLE)
                {
                    if (!Publication->Retained || !Publication->Delivered)
                        return STATUS_INVALID_PARAMETER;
                    IntCompositionIdleDxPublication(Publication);
                }
                else if (Request.Action == DWM_DX_SURFACE_RELEASE || !Publication->Retained)
                {
                    IntCompositionCompleteDxPublication(Publication);
                }
                else if (Publication->SurfaceId < g_RedirectHighWater)
                {
                    /* The compositor keeps sampling a retained frame; this
                     * only acknowledges it, ending its pending damage. */
                    PWND_REDIRECT Redirect = &g_Redirects[Publication->SurfaceId].Redirect;
                    if (Redirect->DxGeneration == Publication->Generation &&
                        Redirect->DxPublishedUpdateId == Publication->UpdateId)
                    {
                        Redirect->DxConsumedUpdateId = Publication->UpdateId;
                    }
                }
                goto CopyOutput;
            }
        }
        /* A retained frame can already have been retired by teardown. */
        if (Request.Action != DWM_DX_SURFACE_CONSUMED)
            return STATUS_NOT_FOUND;
        if (PsGetCurrentProcess() != g_DwmProcess)
            return STATUS_ACCESS_DENIED;
        if (Request.SurfaceId >= g_RedirectHighWater)
            return STATUS_INVALID_PARAMETER;

        Entry = &g_Redirects[Request.SurfaceId];
        if (Entry->Wnd == NULL ||
            Entry->Redirect.DxGeneration != Request.Generation ||
            Request.UpdateId == 0 ||
            Request.UpdateId != Entry->Redirect.DxPublishedUpdateId)
        {
            return STATUS_INVALID_PARAMETER;
        }

        if (Request.UpdateId > Entry->Redirect.DxConsumedUpdateId)
            Entry->Redirect.DxConsumedUpdateId = Request.UpdateId;
        if (Entry->Redirect.DxReadyEvent != NULL)
            KeSetEvent(Entry->Redirect.DxReadyEvent, IO_NO_INCREMENT, FALSE);
        goto CopyOutput;
    }

    if ((!gbCompositionEnabled || !g_DwmAttached) && Request.Action != DWM_DX_SURFACE_UNREGISTER &&
        (Request.Action != DWM_DX_SURFACE_PUBLISH || !(Request.Flags & DWM_DX_PUBLISH_FLIP)))
    {
        return STATUS_DEVICE_NOT_READY;
    }

    if (Request.Window == 0 ||
        Request.Window > (ULONGLONG)MAXULONG_PTR)
    {
        return STATUS_INVALID_HANDLE;
    }

    SourceWnd = UserGetWindowObject((HWND)(ULONG_PTR)Request.Window);
    TopWnd = IntCompositionTopLevel(SourceWnd);
    ProcessInfo = PsGetCurrentProcessWin32Process();
    if (SourceWnd == NULL && Request.Action == DWM_DX_SURFACE_UNREGISTER)
        return STATUS_NOT_FOUND;
    /* The desktop window is the composition backdrop: it has no surface to
     * publish into, whichever process presents to it. */
    if (SourceWnd != NULL && SourceWnd == co_GetDesktopWindow(SourceWnd))
        return STATUS_NOT_FOUND;
    if (SourceWnd == NULL || TopWnd == NULL || SourceWnd->head.pti == NULL || ProcessInfo == NULL)
        return STATUS_ACCESS_DENIED;
    if (Request.Action == DWM_DX_SURFACE_PUBLISH || Request.Action == DWM_DX_SURFACE_RESERVE)
    {
        if (!IntCompositionMayPresent(SourceWnd, ProcessInfo, Request.Flags))
            return STATUS_ACCESS_DENIED;
    }
    else if (SourceWnd->head.pti->ppi != ProcessInfo && Request.Action != DWM_DX_SURFACE_UNREGISTER)
    {
        return STATUS_ACCESS_DENIED;
    }

    Entry = IntCompositionFind(TopWnd);
    if (Entry == NULL &&
        (Request.Action == DWM_DX_SURFACE_REGISTER ||
         Request.Action == DWM_DX_SURFACE_PUBLISH ||
         Request.Action == DWM_DX_SURFACE_RESERVE) &&
        IntCompositionIsCompositable(TopWnd))
    {
        IntCompositionOnWindowCreate(TopWnd);
        Entry = IntCompositionFind(TopWnd);
    }
    /* The window gets its surface when it is shown; until then the entry only holds the frame. */
    if (Entry == NULL && Request.Action == DWM_DX_SURFACE_PUBLISH && (Request.Flags & DWM_DX_PUBLISH_FLIP) &&
        IntCompositionIsTopLevel(TopWnd))
    {
        Entry = IntCompositionAlloc(TopWnd);
        if (Entry != NULL)
        {
            Entry->Minimized = (TopWnd->style & WS_MINIMIZE) != 0;
            Entry->Maximized = (TopWnd->style & WS_MAXIMIZE) != 0;
        }
    }
    if (Entry == NULL)
        return STATUS_NOT_FOUND;
    if (Request.Action != DWM_DX_SURFACE_ISSUE_GDI && Request.Action != DWM_DX_SURFACE_CANCEL_GDI &&
        Request.Action != DWM_DX_SURFACE_UPDATE_GDI)
    {
        REDIRECT_ENTRY *Layer = IntCompositionFindChildLayer(SourceWnd);

        if (SourceWnd != TopWnd)
        {
            BOOL Virtual = Entry->Redirect.Virtual;

            if (Layer == NULL &&
                (Request.Action == DWM_DX_SURFACE_REGISTER || Request.Action == DWM_DX_SURFACE_PUBLISH ||
                 Request.Action == DWM_DX_SURFACE_RESERVE))
            {
                Layer = IntCompositionAllocChildLayer(SourceWnd);
                if (Layer == NULL)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (Layer == NULL)
                return STATUS_NOT_FOUND;
            *ChildLayer = Layer;
            Entry = Layer;
            Entry->Redirect.Virtual = Virtual;
            Entry->Redirect.DxTopWnd = TopWnd;
        }
        else
        {
            ASSERT(Layer == NULL);
        }
    }
    if (Request.Action == DWM_DX_SURFACE_RESERVE)
        return STATUS_SUCCESS;
    if (Request.Action == DWM_DX_SURFACE_UNREGISTER && SourceWnd->head.pti->ppi != ProcessInfo &&
        Entry->Redirect.DxProcess != ProcessInfo->peProcess)
    {
        return STATUS_ACCESS_DENIED;
    }

    if (Request.Flags & DWM_DX_PUBLISH_NT_HANDLE)
    {
        if ((Request.Action != DWM_DX_SURFACE_PUBLISH && Request.Action != DWM_DX_SURFACE_UNREGISTER &&
             Request.Action != DWM_DX_SURFACE_PLACE && Request.Action != DWM_DX_SURFACE_ISSUE) ||
            Request.GlobalShare == 0)
        {
            return STATUS_INVALID_PARAMETER;
        }
        ProducerNtHandle = Request.GlobalShare;
        Status = WddmBridgeResolveSharedResourceNtHandle(ULongToHandle(ProducerNtHandle), &Request.GlobalShare);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(Request.GlobalShare != 0);
        IntFlipResolveShares(&Primary, ProducerNtHandle, Request.GlobalShare);
        Request.Flags &= ~DWM_DX_PUBLISH_NT_HANDLE;
    }

    switch (Request.Action)
    {
        case DWM_DX_SURFACE_REGISTER:
        case DWM_DX_SURFACE_PUBLISH:
        {
            ULONG ClientWidth = SourceWnd->rcClient.right - SourceWnd->rcClient.left;
            ULONG ClientHeight = SourceWnd->rcClient.bottom - SourceWnd->rcClient.top;
            RECTL ClientLogical = {0, 0, (LONG)ClientWidth, (LONG)ClientHeight};
            BOOL Publish = Request.Action == DWM_DX_SURFACE_PUBLISH;
            BOOL Layer = Publish && (Request.Flags & DWM_DX_PUBLISH_LAYER) != 0;
            BOOL Supersede;
            BOOL SameResource;
            BOOLEAN ExactDirty;
            PKEVENT ReadyEvent;
            DWM_DX_PUBLICATION *Publication = NULL;

            if (Entry->Redirect.Virtual)
                UserDpiGetLogicalClientRect(SourceWnd, &ClientLogical);
            if (Request.GlobalShare == 0 || Request.ReadyEvent == 0 ||
                Request.ReadyEvent > (ULONGLONG)MAXULONG_PTR ||
                Request.Info.Magic != DWM_DX_SURFACE_INFO_MAGIC ||
                Request.Info.Width == 0 || Request.Info.Height == 0 ||
                (!Layer && !Publish && (Request.Info.Width != (ULONG)ClientLogical.right ||
                                        Request.Info.Height != (ULONG)ClientLogical.bottom)) ||
                (Layer && !IntCompositionValidDxLayer(&Request)) ||
                Request.Info.Width > MAXLONG || Request.Info.Height > MAXLONG)
            {
                return STATUS_INVALID_PARAMETER;
            }
            if (Publish)
            {
                if (Request.Info.Version != DWM_DX_SURFACE_INFO_VERSION_GPU ||
                    Request.Info.Pitch != 0 ||
                    (Request.Flags & ~(DWM_DX_PUBLISH_PREMULTIPLIED | DWM_DX_PUBLISH_RETAINED |
                                       DWM_DX_PUBLISH_SCANOUT | DWM_DX_PUBLISH_LAYER |
                                       DWM_DX_PUBLISH_SOURCE_REGION | DWM_DX_PUBLISH_FLIP |
                                       DWM_DX_PUBLISH_UNSCALED)) != 0 ||
                    Request.Rotation > DWM_DX_ROTATION_270 ||
                    (Request.ColorSpace != 0 &&
                     !DwmDxColorSpaceSupported(Request.Info.Format, Request.ColorSpace)) ||
                    ((Request.Rotation > DWM_DX_ROTATION_IDENTITY || Request.ColorSpace != 0 ||
                      (Request.Flags & DWM_DX_PUBLISH_UNSCALED)) &&
                     (Request.Flags & (DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_SCANOUT))) ||
                    ((Request.Flags & DWM_DX_PUBLISH_FLIP) &&
                     (!(Request.Flags & DWM_DX_PUBLISH_RETAINED) || (Request.Flags & DWM_DX_PUBLISH_LAYER))) ||
                    ((Request.Flags & DWM_DX_PUBLISH_SOURCE_REGION) &&
                     ((Request.Flags & (DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_SCANOUT)) ||
                      Request.SourceWidth == 0 || Request.SourceHeight == 0 ||
                      Request.SourceX >= Request.Info.Width ||
                      Request.SourceY >= Request.Info.Height ||
                      Request.SourceWidth > Request.Info.Width - Request.SourceX ||
                      Request.SourceHeight > Request.Info.Height - Request.SourceY)) ||
                    ((Request.Flags & DWM_DX_PUBLISH_SCANOUT) &&
                     !(Request.Flags & DWM_DX_PUBLISH_RETAINED)) ||
                    (Request.Info.Format != DWM_DX_FORMAT_B8G8R8A8_UNORM &&
                     Request.Info.Format != DWM_DX_FORMAT_R8G8B8A8_UNORM &&
                     Request.Info.Format != DWM_DX_FORMAT_R10G10B10A2_UNORM &&
                     Request.Info.Format != DWM_DX_FORMAT_R16G16B16A16_FLOAT) ||
                    Request.UpdateRect.left != 0 || Request.UpdateRect.top != 0 ||
                    (ULONG)Request.UpdateRect.right != Request.Info.Width ||
                    (ULONG)Request.UpdateRect.bottom != Request.Info.Height ||
                    !IntCompositionValidDxDirty(&Request))
                {
                    return STATUS_INVALID_PARAMETER;
                }
            }
            else if (Request.Info.Version != DWM_DX_SURFACE_INFO_VERSION ||
                     Request.Info.Format != DWM_DX_FORMAT_B8G8R8A8_UNORM ||
                     Request.Info.Width > MAXULONG / sizeof(ULONG) ||
                     Request.Info.Pitch < Request.Info.Width * sizeof(ULONG) ||
                     Request.Info.Height > MAXULONG / Request.Info.Pitch)
            {
                return STATUS_INVALID_PARAMETER;
            }
            /* Replacing a registration must not release a buffer which the
             * compositor has already received and may still be reading. A
             * retained frame is released separately, so a newer retained
             * frame can replace it at any time. */
            Supersede = Publish && (Request.Flags & DWM_DX_PUBLISH_RETAINED) &&
                        (Entry->Redirect.DxFlags & DWM_DX_PUBLISH_RETAINED);
            if (!Supersede &&
                Entry->Redirect.DxIssuedUpdateId > Entry->Redirect.DxConsumedUpdateId)
            {
                return STATUS_DEVICE_BUSY;
            }
            if (Publish)
            {
                ULONG Index;
                Status = WddmBridgeValidateSharedResourceOwner(&Request.AdapterLuid, Request.GlobalShare);
                /* Without the bridge a global share handle exists only for legacy sharing, which any process may open */
                /* TODO: validate the share owner through a graphics kernel that has no bridge */
                if (Status == STATUS_INVALID_DEVICE_REQUEST &&
                    WddmBridgeRequireReady() == STATUS_INVALID_DEVICE_REQUEST)
                {
                    Status = STATUS_SUCCESS;
                }
                if (!NT_SUCCESS(Status))
                    return Status;
                for (Index = 0; Index < ARRAYSIZE(g_DxPublications); ++Index)
                {
                    if (g_DxPublications[Index].ReadyEvent == NULL)
                    {
                        Publication = &g_DxPublications[Index];
                        break;
                    }
                }
                if (Publication == NULL)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }

            Status = ObReferenceObjectByHandle(
                (HANDLE)(ULONG_PTR)Request.ReadyEvent,
                EVENT_MODIFY_STATE,
                *ExEventObjectType,
                UserMode,
                (PVOID *)&ReadyEvent,
                NULL);
            if (!NT_SUCCESS(Status))
                return Status;
            if (Publish && ReadyEvent->Header.Type != NotificationEvent)
            {
                ObDereferenceObject(ReadyEvent);
                return STATUS_INVALID_PARAMETER;
            }

            SameResource = Entry->Redirect.DxWindow == Request.Window &&
                           Entry->Redirect.DxGlobalShare == Request.GlobalShare &&
                           RtlEqualMemory(&Entry->Redirect.DxAdapterLuid,
                                          &Request.AdapterLuid, sizeof(Request.AdapterLuid)) &&
                           RtlEqualMemory(&Entry->Redirect.DxInfo, &Request.Info, sizeof(Request.Info));

            ExactDirty = Publish && IntCompositionIsDxDirtyExact(&Entry->Redirect, &Request);

            if (Publish)
            {
                Request.SurfaceId = (ULONG)(Entry - g_Redirects);
                Request.Generation = Entry->Redirect.DxGeneration;
                if (!SameResource)
                {
                    Request.Generation = ++g_FrontGeneration;
                    if (Request.Generation == 0)
                        Request.Generation = ++g_FrontGeneration;
                }
                if (++g_DxUpdateSequence == 0)
                    ++g_DxUpdateSequence;
                Request.UpdateId = g_DxUpdateSequence;
                /* A failed output copy must not leave an admitted frame that
                 * its producer believes failed. USER excludes GETFRAME while
                 * the complete result is copied and then committed below. */
                _SEH2_TRY
                {
                    IntCompositionWriteDxExchange(pUser, &Request, ProducerNtHandle);
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    Status = _SEH2_GetExceptionCode();
                }
                _SEH2_END;
                if (!NT_SUCCESS(Status))
                {
                    ObDereferenceObject(ReadyEvent);
                    return Status;
                }
            }

            if (Supersede)
            {
                /* A frame the compositor never received or no longer reads
                 * is released now; any other by the compositor. */
                DWM_DX_PUBLICATION *Previous = IntCompositionCurrentDxPublication(Entry);
                if (Previous != NULL && (!Previous->Delivered || Previous->Idle) &&
                    !IntCompositionAnimatesDxPublication(Entry, Previous))
                {
                    IntCompositionCompleteDxPublication(Previous);
                }
            }
            if (Entry->Redirect.DxReadyEvent != NULL)
            {
                if (!Supersede)
                {
                    KeSetEvent(Entry->Redirect.DxReadyEvent,
                               IO_NO_INCREMENT,
                               FALSE);
                }
                ObDereferenceObject(Entry->Redirect.DxReadyEvent);
            }

            if (ExactDirty)
                IntCompositionAddDxDirty(&Entry->Redirect, &Request.Dirty);
            else
                IntCompositionForgetDxDirty(&Entry->Redirect);
            Entry->Redirect.DxGlobalShare = Request.GlobalShare;
            Entry->Redirect.DxAdapterLuid = Request.AdapterLuid;
            Entry->Redirect.DxInfo = Request.Info;
            Entry->Redirect.DxDrawWidth = Layer ? (Entry->Redirect.Virtual ? (ULONG)UserDpiToPhysical(Request.Info.Width) : Request.Info.Width) : ClientWidth;
            Entry->Redirect.DxDrawHeight = Layer ? (Entry->Redirect.Virtual ? (ULONG)UserDpiToPhysical(Request.Info.Height) : Request.Info.Height) : ClientHeight;
            Entry->Redirect.DxSourceX = (Request.Flags & DWM_DX_PUBLISH_SOURCE_REGION) ? Request.SourceX : 0;
            Entry->Redirect.DxSourceY = (Request.Flags & DWM_DX_PUBLISH_SOURCE_REGION) ? Request.SourceY : 0;
            Entry->Redirect.DxSourceWidth = (Request.Flags & DWM_DX_PUBLISH_SOURCE_REGION) ? Request.SourceWidth : Request.Info.Width;
            Entry->Redirect.DxSourceHeight = (Request.Flags & DWM_DX_PUBLISH_SOURCE_REGION) ? Request.SourceHeight : Request.Info.Height;
            ASSERT(Entry->Redirect.DxSourceX < Entry->Redirect.DxInfo.Width);
            ASSERT(Entry->Redirect.DxSourceY < Entry->Redirect.DxInfo.Height);
            ASSERT(Entry->Redirect.DxSourceWidth <= Entry->Redirect.DxInfo.Width - Entry->Redirect.DxSourceX);
            ASSERT(Entry->Redirect.DxSourceHeight <= Entry->Redirect.DxInfo.Height - Entry->Redirect.DxSourceY);
            Entry->Redirect.DxRotation = Publish ? Request.Rotation : 0;
            Entry->Redirect.DxColorSpace = Publish ? Request.ColorSpace : 0;
            Entry->Redirect.DxFlags = Publish ? Request.Flags : 0;
            Entry->Redirect.DxWindow = Request.Window;
            Entry->Redirect.DxProcess = PsGetCurrentProcess();
            IntCompositionSetDxLayer(SourceWnd, TopWnd, Layer ? &Request : NULL,
                                     &Entry->Redirect);
            Entry->Redirect.DxReadyEvent = ReadyEvent;
            if (!Publish)
            {
                Entry->Redirect.DxGeneration = ++g_FrontGeneration;
                if (Entry->Redirect.DxGeneration == 0)
                    Entry->Redirect.DxGeneration = ++g_FrontGeneration;
            }

            if (Publish)
            {
                Entry->Redirect.DxGeneration = Request.Generation;
                Entry->Redirect.DxIssuedUpdateId = Request.UpdateId;
                Entry->Redirect.DxPublishedUpdateId = Request.UpdateId;
                if (!(Request.Flags & DWM_DX_PUBLISH_FLIP))
                    InterlockedExchange(&g_DxFrameSeen, TRUE);
                KeClearEvent(ReadyEvent);
                ObReferenceObject(ReadyEvent);
                Publication->ReadyEvent = ReadyEvent;
                if (g_DwmProcess != NULL)
                    ObReferenceObject(g_DwmProcess);
                Publication->Compositor = g_DwmProcess;
                Publication->SurfaceId = (ULONG)(Entry - g_Redirects);
                Publication->Generation = Entry->Redirect.DxGeneration;
                Publication->UpdateId = Request.UpdateId;
                Publication->Published = KeQueryInterruptTime();
                Publication->Retained = (Request.Flags & DWM_DX_PUBLISH_RETAINED) != 0;
                Publication->Scanout = (Request.Flags & DWM_DX_PUBLISH_SCANOUT) != 0;
                Publication->Delivered = FALSE;
                Publication->Idle = FALSE;
                Entry->Redirect.DxPublication = (ULONG)(Publication - g_DxPublications) + 1;
                if (IntFlipPublish(Entry, Publication, &Request, &Primary, &Status))
                    return Status;
                /* The next frame damages the pending client layer itself. */
                if (!Entry->Redirect.FrontValid)
                    Entry->Damaged = TRUE;
                IntCompositionMarkDamage(FALSE);
                return STATUS_SUCCESS;
            }
            else
            {
                Entry->Redirect.DxPublication = 0;
                Entry->Redirect.DxIssuedUpdateId = 0;
                Entry->Redirect.DxPublishedUpdateId = 0;
                Entry->Redirect.DxConsumedUpdateId = 0;
                Entry->Redirect.DxMergedUpdateId = 0;
                Entry->Redirect.DxHiddenUpdateId = 0;
            }

            Request.SurfaceId = (ULONG)(Entry - g_Redirects);
            Request.Generation = Entry->Redirect.DxGeneration;
            break;
        }

        case DWM_DX_SURFACE_DIRECT:
            if (!IntCompositionBeginDirect(&Entry->Redirect, SourceWnd))
                return STATUS_NOT_SUPPORTED;
            break;

        case DWM_DX_SURFACE_UNREGISTER:
            if (Request.Window != Entry->Redirect.DxWindow ||
                Request.GlobalShare != Entry->Redirect.DxGlobalShare ||
                Request.Generation != Entry->Redirect.DxGeneration ||
                !RtlEqualMemory(&Request.AdapterLuid, &Entry->Redirect.DxAdapterLuid,
                                sizeof(Request.AdapterLuid)))
            {
                /* The old tuple was retired or replaced. Do not unregister
                 * a new owner's publication when an old swapchain releases. */
                return STATUS_NOT_FOUND;
            }
            /* Retained frames stay valid until the compositor lets them go. */
            if (!(Entry->Redirect.DxFlags & DWM_DX_PUBLISH_RETAINED) &&
                Entry->Redirect.DxIssuedUpdateId > Entry->Redirect.DxConsumedUpdateId)
            {
                return STATUS_DEVICE_BUSY;
            }
            if (SourceWnd != TopWnd)
            {
                IntCompositionFreeChildLayer(Entry);
                break;
            }
            IntCompositionFreeDxSurface(&Entry->Redirect);
            IntCompositionDamageDxPublication(Entry, TopWnd);
            break;

        case DWM_DX_SURFACE_PLACE:
            if (Request.Window != Entry->Redirect.DxWindow ||
                Request.GlobalShare == 0 ||
                Request.GlobalShare != Entry->Redirect.DxGlobalShare ||
                !(Entry->Redirect.DxFlags & DWM_DX_PUBLISH_LAYER) ||
                Request.Flags != DWM_DX_PUBLISH_LAYER ||
                !IntCompositionValidDxLayer(&Request))
            {
                return STATUS_INVALID_PARAMETER;
            }
            IntCompositionSetDxLayer(SourceWnd, TopWnd, &Request, &Entry->Redirect);
            IntCompositionDamageDxPublication(Entry, TopWnd);
            break;

        case DWM_DX_SURFACE_ISSUE:
            if (Request.Window != Entry->Redirect.DxWindow ||
                (Entry->Redirect.DxFlags & DWM_DX_PUBLISH_LAYER) ||
                !IntCompositionUpdateDxPlacement(SourceWnd, TopWnd,
                                                 &Entry->Redirect) ||
                Request.GlobalShare != Entry->Redirect.DxGlobalShare ||
                !RtlEqualMemory(&Request.AdapterLuid,
                                &Entry->Redirect.DxAdapterLuid,
                                sizeof(Request.AdapterLuid)))
            {
                return STATUS_INVALID_PARAMETER;
            }
            if (Entry->Redirect.DxIssuedUpdateId >
                Entry->Redirect.DxConsumedUpdateId &&
                Entry->Redirect.DxPublishedUpdateId !=
                Entry->Redirect.DxIssuedUpdateId)
            {
                return STATUS_DEVICE_BUSY;
            }
            if (Entry->Redirect.DxReadyEvent == NULL)
                return STATUS_INVALID_DEVICE_STATE;

            if (++g_DxUpdateSequence == 0)
                ++g_DxUpdateSequence;
            Entry->Redirect.DxIssuedUpdateId = g_DxUpdateSequence;
            KeClearEvent(Entry->Redirect.DxReadyEvent);
            Request.SurfaceId = (ULONG)(Entry - g_Redirects);
            Request.Generation = Entry->Redirect.DxGeneration;
            Request.UpdateId = g_DxUpdateSequence;
            break;

        case DWM_DX_SURFACE_ISSUE_GDI:
            if (IntCompositionGdiSurfaceInSystemMemory(TopWnd, &Entry->Redirect))
            {
                Request.Flags = DWM_DX_ISSUE_GDI_SYSTEM_MEMORY;
                Request.GlobalShare = 0;
                Request.UpdateId = 0;
                break;
            }
            Status = IntCompositionIssueGdiUpdate(Entry, TopWnd, FALSE, &Request.UpdateId);
            if (!NT_SUCCESS(Status))
                return Status;

            Request.Flags = 0;
            Request.GlobalShare = Entry->Redirect.BackGlobalShare;
            Request.SurfaceId = (ULONG)(Entry - g_Redirects);
            Request.Generation = Entry->Redirect.BackGeneration;
            Request.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
            Request.Info.Version = DWM_DX_SURFACE_INFO_VERSION;
            Request.Info.Width = (ULONG)Entry->Redirect.cx;
            Request.Info.Height = (ULONG)Entry->Redirect.cy;
            Request.Info.Pitch =
                (ULONG)Entry->Redirect.psurf->SurfObj.lDelta;
            Request.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
            Request.UpdateRect = Entry->Redirect.rcClient;
            if (Entry->Redirect.Virtual)
            {
                RECT Client = TopWnd->rcClient, Window = TopWnd->rcWindow;

                UserDpiRectToLogical(&Client);
                UserDpiRectToLogical(&Window);
                RECTL_vOffsetRect((PRECTL)&Client, -Window.left, -Window.top);
                Request.UpdateRect = *(PRECTL)&Client;
            }
            break;

        case DWM_DX_SURFACE_CANCEL_GDI:
            Status = IntCompositionCancelGdiUpdate(Entry, Request.UpdateId);
            if (!NT_SUCCESS(Status))
                return Status;
            break;

        case DWM_DX_SURFACE_UPDATE_GDI:
        {
            PPDEVOBJ ppdev;
            RECTL SurfaceBounds = {0, 0, Entry->Redirect.cx, Entry->Redirect.cy};
            RECTL Dirty;

            if (IntCompositionHasNoRedirectionBitmap(TopWnd))
                return STATUS_NOT_SUPPORTED;
            if (Request.UpdateId == 0 ||
                Request.UpdateId != Entry->Redirect.GdiIssuedUpdateId ||
                Request.UpdateId <= Entry->Redirect.GdiConsumedUpdateId ||
                Entry->Redirect.GdiAdmittedUpdateId == Request.UpdateId ||
                Entry->Redirect.GdiPublishedUpdateId >= Request.UpdateId)
            {
                return STATUS_INVALID_PARAMETER;
            }
            /* Windows 11 accepts every rectangle, also an empty one or one outside the window */
            if (RECTL_bIntersectRect(&Dirty, &Request.UpdateRect, &SurfaceBounds))
            {
                if (!DxgkEngAddRedirBitmapD3DDirtyRgn((ULONG_PTR)Entry->Redirect.hbmp,
                                                      (const RECT *)&Dirty, 1, NULL, 0))
                {
                    return STATUS_UNSUCCESSFUL;
                }
                ppdev = IntCompositionLockDevice();
                if (ppdev == NULL)
                    return STATUS_DEVICE_NOT_READY;
                IntCompositionDamageBacking(Entry->Redirect.psurf, &Dirty);
                IntCompositionUnlockDevice(ppdev);
                InterlockedExchange(&Entry->BackingDrawn, TRUE);
                if (Dirty.left <= Entry->Redirect.rcClient.left &&
                    Dirty.top <= Entry->Redirect.rcClient.top &&
                    Dirty.right >= Entry->Redirect.rcClient.right &&
                    Dirty.bottom >= Entry->Redirect.rcClient.bottom)
                {
                    InterlockedExchange(&Entry->BackComplete, TRUE);
                }
                Entry->Damaged = TRUE;
            }
            Entry->Redirect.GdiPublishedUpdateId = Request.UpdateId;
            IntCompositionMarkDamage(FALSE);
            break;
        }

        case DWM_DX_SURFACE_UPDATE:
            if (Entry->Redirect.DxGlobalShare == 0)
                return STATUS_NOT_FOUND;
            if (Request.Window != Entry->Redirect.DxWindow ||
                (Entry->Redirect.DxFlags & DWM_DX_PUBLISH_LAYER) ||
                Request.UpdateId == 0 ||
                Request.UpdateId != Entry->Redirect.DxIssuedUpdateId)
            {
                return STATUS_INVALID_PARAMETER;
            }
            if (!IntCompositionUpdateDxPlacement(SourceWnd, TopWnd, &Entry->Redirect))
            {
                if (Request.UpdateId > Entry->Redirect.DxConsumedUpdateId)
                    Entry->Redirect.DxConsumedUpdateId = Request.UpdateId;
                if (Entry->Redirect.DxReadyEvent != NULL)
                    KeSetEvent(Entry->Redirect.DxReadyEvent, IO_NO_INCREMENT, FALSE);
                return STATUS_NOT_FOUND;
            }

            if (Request.Flags & DWM_DX_UPDATE_CANCEL)
            {
                if (Request.Flags != DWM_DX_UPDATE_CANCEL ||
                    Request.UpdateId <= Entry->Redirect.DxConsumedUpdateId)
                {
                    return STATUS_INVALID_PARAMETER;
                }
                if (Request.UpdateId == Entry->Redirect.DxPublishedUpdateId)
                    return STATUS_DEVICE_BUSY;
                Entry->Redirect.DxConsumedUpdateId = Request.UpdateId;
                if (Entry->Redirect.DxReadyEvent != NULL)
                    KeSetEvent(Entry->Redirect.DxReadyEvent,
                               IO_NO_INCREMENT,
                               FALSE);
                break;
            }
            /* The ICD update rectangle addresses the client-sized shared
             * allocation. The compositor applies rcClient when placing that
             * allocation in the top-level window backing store. */
            if ((Request.Flags & ~(1u | DWM_DX_UPDATE_PREMULTIPLIED)) != 0)
                return STATUS_INVALID_PARAMETER;
            if (Request.Flags & DWM_DX_UPDATE_PREMULTIPLIED)
                Entry->Redirect.DxFlags |= DWM_DX_PUBLISH_PREMULTIPLIED;
            else
                Entry->Redirect.DxFlags &= ~DWM_DX_PUBLISH_PREMULTIPLIED;
            ASSERT(!!(Entry->Redirect.DxFlags & DWM_DX_PUBLISH_PREMULTIPLIED) ==
                   !!(Request.Flags & DWM_DX_UPDATE_PREMULTIPLIED));
            RECTL_vOffsetRect(&Request.UpdateRect,
                              SourceWnd->rcWindow.left - SourceWnd->rcClient.left,
                              SourceWnd->rcWindow.top - SourceWnd->rcClient.top);
            Request.UpdateRect.left = max(Request.UpdateRect.left, 0);
            Request.UpdateRect.top = max(Request.UpdateRect.top, 0);
            Request.UpdateRect.right = min(Request.UpdateRect.right, (LONG)Entry->Redirect.DxInfo.Width);
            Request.UpdateRect.bottom = min(Request.UpdateRect.bottom, (LONG)Entry->Redirect.DxInfo.Height);
            if (Request.UpdateRect.right <= Request.UpdateRect.left ||
                Request.UpdateRect.bottom <= Request.UpdateRect.top)
            {
                Request.UpdateRect.left = 0;
                Request.UpdateRect.top = 0;
                Request.UpdateRect.right = (LONG)Entry->Redirect.DxInfo.Width;
                Request.UpdateRect.bottom = (LONG)Entry->Redirect.DxInfo.Height;
            }

            Entry->Redirect.DxPublishedUpdateId = Request.UpdateId;
            InterlockedExchange(&g_DxFrameSeen, TRUE);
            IntCompositionForgetDxDirty(&Entry->Redirect);
            /* The next frame damages the pending client layer itself. */
            if (!Entry->Redirect.FrontValid)
                Entry->Damaged = TRUE;
            IntCompositionMarkDamage(FALSE);
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

CopyOutput:
    _SEH2_TRY
    {
        IntCompositionWriteDxExchange(pUser, &Request, ProducerNtHandle);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
IntCompositionDwmDxSurface(_In_ PVOID pUser)
{
    REDIRECT_ENTRY *ChildLayer = NULL;
    NTSTATUS Status;

    ASSERT(UserIsEnteredExclusive());
    Status = IntCompositionExchangeDxSurface(pUser, &ChildLayer);
    /* A refused publication gives back the surface it was going to use */
    if (!NT_SUCCESS(Status) && ChildLayer != NULL && ChildLayer->Redirect.DxGlobalShare == 0)
        IntCompositionFreeChildLayer(ChildLayer);
    return Status;
}

NTSTATUS
IntCompositionDwmSetBlur(_In_ PVOID pUser)
{
    DWM_BLUR_REQUEST Request = {0};
    REDIRECT_ENTRY *Entry;
    PRECTL NewRects = NULL;
    ULONG NewRectCount = 0;
    PWND Wnd;
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(pUser, sizeof(Request), sizeof(ULONG));
        Request = *(PDWM_BLUR_REQUEST)pUser;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request) ||
        Request.Flags == 0 ||
        (Request.Flags & ~DWM_BLUR_REQUEST_VALID_FLAGS) != 0 ||
        Request.Window == 0 || Request.Window > (ULONGLONG)MAXULONG_PTR ||
        Request.Region > (ULONGLONG)MAXULONG_PTR)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!gbCompositionEnabled)
        return STATUS_DEVICE_NOT_READY;

    Wnd = UserGetWindowObject((HWND)(ULONG_PTR)Request.Window);
    if (Wnd == NULL)
        return STATUS_INVALID_HANDLE;

    if ((Request.Flags & DWM_BLUR_REQUEST_REGION) && Request.Region != 0)
    {
        PREGION Region = REGION_LockRgn((HRGN)(ULONG_PTR)Request.Region);
        SIZE_T Bytes;

        if (Region == NULL)
            return STATUS_INVALID_HANDLE;
        NewRectCount = Region->rdh.nCount;
        if (NewRectCount > DWM_MAX_BLUR_RECTS)
        {
            Status = STATUS_BUFFER_OVERFLOW;
        }
        else if (NewRectCount != 0)
        {
            Bytes = (SIZE_T)NewRectCount * sizeof(*NewRects);
            NewRects = ExAllocatePoolWithTag(PagedPool, Bytes, 'rBwD');
            if (NewRects == NULL)
                Status = STATUS_NO_MEMORY;
            else
                RtlCopyMemory(NewRects, Region->Buffer, Bytes);
        }
        REGION_UnlockRgn(Region);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Entry = IntCompositionFind(Wnd);
    if (Entry == NULL)
        Entry = IntCompositionAlloc(Wnd);
    if (Entry == NULL)
    {
        if (NewRects != NULL)
            ExFreePoolWithTag(NewRects, 'rBwD');
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    if (Request.Flags & DWM_BLUR_REQUEST_ENABLE)
    {
        if (Request.Enable)
            Entry->BlurFlags |= DWM_BLUR_ENABLE;
        else
            Entry->BlurFlags &= ~DWM_BLUR_ENABLE;
    }
    if (Request.Flags & DWM_BLUR_REQUEST_TRANSITION)
    {
        if (Request.TransitionOnMaximized)
            Entry->BlurFlags |= DWM_BLUR_TRANSITION_ON_MAXIMIZED;
        else
            Entry->BlurFlags &= ~DWM_BLUR_TRANSITION_ON_MAXIMIZED;
    }
    if (Request.Flags & DWM_BLUR_REQUEST_REGION)
    {
        if (Entry->BlurRects != NULL)
            ExFreePoolWithTag(Entry->BlurRects, 'rBwD');
        Entry->BlurRects = NewRects;
        Entry->BlurRectCount = NewRectCount;
        if (Request.Region == 0)
            Entry->BlurFlags |= DWM_BLUR_REGION_ENTIRE_WINDOW;
        else
            Entry->BlurFlags &= ~DWM_BLUR_REGION_ENTIRE_WINDOW;
        NewRects = NULL;
    }

    Entry->Damaged = TRUE;
    IntCompositionMarkDamage(TRUE);
    return STATUS_SUCCESS;
}

/* Subtract pwnd's window rect (narrowed by its window region, if any) from
 * VisRgn — the sibling/child occlusion step of the classic DCE clipping. */
static VOID
IntCompositionClipOutWindow(_Inout_ PREGION VisRgn, _In_ PWND pwnd)
{
    PREGION ClipRgn = IntSysCreateRectpRgnIndirect(&pwnd->rcWindow);

    if (ClipRgn == NULL)
        return;

    if (pwnd->hrgnClip && !(pwnd->style & WS_MINIMIZE))
    {
        PREGION WndClipRgn = REGION_LockRgn(pwnd->hrgnClip);
        if (WndClipRgn)
        {
            REGION_bOffsetRgn(ClipRgn,
                              -pwnd->rcWindow.left,
                              -pwnd->rcWindow.top);
            IntGdiCombineRgn(ClipRgn, ClipRgn, WndClipRgn, RGN_AND);
            REGION_bOffsetRgn(ClipRgn,
                              pwnd->rcWindow.left,
                              pwnd->rcWindow.top);
            REGION_UnlockRgn(WndClipRgn);
        }
    }
    IntGdiCombineRgn(VisRgn, VisRgn, ClipRgn, RGN_DIFF);
    REGION_Delete(ClipRgn);
}

/*
 * Classic DCE visibility semantics, bounded at the top-level ancestor: clip by
 * ancestor client areas, siblings above (per WS_CLIPSIBLINGS / DCX_CLIPSIBLINGS),
 * children (DCX_CLIPCHILDREN) and window regions exactly like
 * VIS_ComputeVisibleRegion, but STOP the parent walk at the top-level window -
 * occlusion by other top-level windows must not clip a redirected paint. NULL
 * means "clipped to nothing" (hidden window) - callers substitute an empty rgn.
 */
static PREGION
IntCompositionVisRgnBounded(
    _In_ PWND Wnd,
    _In_ PWND Ancestor,
    _In_ BOOL ClientArea,
    _In_ BOOL ClipChildren,
    _In_ BOOL ClipSiblings)
{
    PREGION VisRgn, ClipRgn;
    PWND PreviousWindow, CurrentWindow, CurrentSibling;

    if (Wnd == NULL || !(Wnd->style & WS_VISIBLE))
        return NULL;

    VisRgn = IntSysCreateRectpRgnIndirect(ClientArea ? (PRECTL)&Wnd->rcClient
                                                     : (PRECTL)&Wnd->rcWindow);
    if (VisRgn == NULL)
        return NULL;

    PreviousWindow = Wnd;
    CurrentWindow = Wnd->spwndParent;
    while (CurrentWindow != NULL && PreviousWindow != Ancestor)
    {
        if (!VerifyWnd(CurrentWindow) || !(CurrentWindow->style & WS_VISIBLE))
        {
            REGION_Delete(VisRgn);
            return NULL;
        }

        ClipRgn = IntSysCreateRectpRgnIndirect(&CurrentWindow->rcClient);
        if (ClipRgn != NULL)
        {
            IntGdiCombineRgn(VisRgn, VisRgn, ClipRgn, RGN_AND);
            REGION_Delete(ClipRgn);
        }

        if ((PreviousWindow->style & WS_CLIPSIBLINGS) ||
            (PreviousWindow == Wnd && ClipSiblings))
        {
            CurrentSibling = CurrentWindow->spwndChild;
            while (CurrentSibling != NULL && CurrentSibling != PreviousWindow)
            {
                if ((CurrentSibling->style & WS_VISIBLE) &&
                    !(CurrentSibling->ExStyle & WS_EX_TRANSPARENT) &&
                    !IntLayeredHasNoContent(CurrentSibling))
                {
                    IntCompositionClipOutWindow(VisRgn, CurrentSibling);
                }
                CurrentSibling = CurrentSibling->spwndNext;
            }
        }

        PreviousWindow = CurrentWindow;
        CurrentWindow = CurrentWindow->spwndParent;
    }

    if (ClipChildren)
    {
        CurrentWindow = Wnd->spwndChild;
        while (CurrentWindow != NULL)
        {
            if ((CurrentWindow->style & WS_VISIBLE) &&
                !(CurrentWindow->ExStyle & WS_EX_TRANSPARENT) &&
                !IntLayeredHasNoContent(CurrentWindow))
            {
                IntCompositionClipOutWindow(VisRgn, CurrentWindow);
            }
            CurrentWindow = CurrentWindow->spwndNext;
        }
    }

    if (Wnd->hrgnClip && !(Wnd->style & WS_MINIMIZE))
    {
        PREGION WndClipRgn = REGION_LockRgn(Wnd->hrgnClip);
        if (WndClipRgn)
        {
            REGION_bOffsetRgn(VisRgn, -Wnd->rcWindow.left, -Wnd->rcWindow.top);
            IntGdiCombineRgn(VisRgn, VisRgn, WndClipRgn, RGN_AND);
            REGION_bOffsetRgn(VisRgn, Wnd->rcWindow.left, Wnd->rcWindow.top);
            REGION_UnlockRgn(WndClipRgn);
        }
    }

    return VisRgn;
}

PREGION
IntCompositionComputeVisibleRegion(
    _In_ PWND Wnd,
    _In_ BOOLEAN ClientArea,
    _In_ BOOLEAN ClipChildren,
    _In_ BOOLEAN ClipSiblings)
{
    PWND Ancestor = gbCompositionEnabled ? IntCompositionTopLevel(Wnd) : NULL;

    if (Ancestor != NULL && Ancestor != Wnd && IntCompositionGetRedirectSurface(Ancestor) != NULL)
        return IntCompositionVisRgnBounded(Wnd, Ancestor, ClientArea, ClipChildren, ClipSiblings);

    return VIS_ComputeVisibleRegion(Wnd, ClientArea, ClipChildren, ClipSiblings);
}

static BOOLEAN
IntCompositionFrameIsOverlapped(_In_ PWND TopWnd, _In_ PWND SourceWnd)
{
    PWND Wnd;

    if ((SourceWnd->style & WS_CLIPCHILDREN) && SourceWnd->spwndChild != NULL)
        return TRUE;
    for (Wnd = SourceWnd; Wnd != TopWnd; Wnd = Wnd->spwndParent)
    {
        if ((Wnd->style & WS_CLIPSIBLINGS) && Wnd->spwndParent->spwndChild != Wnd)
            return TRUE;
    }
    return FALSE;
}

/* Returns the part of the composition targets of a window that the windows above them leave visible, NULL for all of it. */
static PREGION
IntCompositionTargetVisRgn(_In_ PWND TopWnd)
{
    PREGION Region = NULL, Part;
    BOOLEAN Overlapped = FALSE;
    UINT BindingId = 0;
    PWND Wnd;

    ASSERT(UserIsEnteredExclusive());
    /* FIXME: with several targets, a parent target also shows through the transparent parts of a child target */
    while ((Wnd = IntDCompositionNextTargetWindow(TopWnd, &BindingId)) != NULL)
    {
        Part = IntCompositionVisRgnBounded(Wnd, TopWnd, TRUE, (Wnd->style & WS_CLIPCHILDREN) != 0, FALSE);
        if (Part == NULL)
            continue;
        Overlapped |= IntCompositionFrameIsOverlapped(TopWnd, Wnd);
        if (Region == NULL)
        {
            Region = Part;
            continue;
        }
        IntGdiCombineRgn(Region, Region, Part, RGN_OR);
        REGION_Delete(Part);
    }
    if (Region != NULL && !Overlapped)
    {
        REGION_Delete(Region);
        Region = NULL;
    }
    return Region;
}

/* Reports the part of a frame that the windows above it leave visible. Returns whether it changed. */
static BOOLEAN
IntCompositionPublishShown(
    _In_ PWND TopWnd,
    _Inout_ PWND_REDIRECT Redirect,
    _In_ ULONG DCompFlags,
    _Inout_ PDWM_WIN Window,
    _Inout_ PULONG ShapeRectCount)
{
    PWND SourceWnd = NULL;
    PREGION Region = NULL;
    ULONGLONG Stamp = 0;
    BOOLEAN Changed;
    ULONG Count = 0, Index;
    RECTL Client;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(*ShapeRectCount <= DWM_MAX_SHAPE_RECTS);
    Window->LayerFlags &= ~DWM_WINDOW_DX_CLIPPED;
    Window->DxShownBase = *ShapeRectCount;
    Window->DxShownCount = 0;
    if (Window->DxGlobalShare != 0 && !(Redirect->DxFlags & DWM_DX_PUBLISH_LAYER))
        SourceWnd = ValidateHwndNoErr((HWND)(ULONG_PTR)Redirect->DxWindow);
    else if (DCompFlags != 0 && !(TopWnd->style & WS_MINIMIZE) && !Redirect->FrontHeld)
        Region = IntCompositionTargetVisRgn(TopWnd);
    if (SourceWnd != NULL && !(TopWnd->style & WS_MINIMIZE) && !Redirect->FrontHeld &&
        IntCompositionTopLevel(SourceWnd) == TopWnd && IntCompositionFrameIsOverlapped(TopWnd, SourceWnd))
    {
        Region = IntCompositionVisRgnBounded(SourceWnd, TopWnd, TRUE, (SourceWnd->style & WS_CLIPCHILDREN) != 0, FALSE);
    }
    if (Region != NULL)
    {
        REGION_bOffsetRgn(Region, -TopWnd->rcWindow.left, -TopWnd->rcWindow.top);
        Count = Region->rdh.nCount;
        Client = *(PRECTL)&(SourceWnd != NULL ? SourceWnd : TopWnd)->rcClient;
        RECTL_vOffsetRect(&Client, -TopWnd->rcWindow.left, -TopWnd->rcWindow.top);
        if (Count == 1 && RtlEqualMemory(Region->Buffer, &Client, sizeof(Client)))
        {
            REGION_Delete(Region);
            Region = NULL;
        }
    }
    if (Region != NULL)
    {
        Stamp = 14695981039346656037ULL;
        for (Index = 0; Index < Count * sizeof(RECTL) / sizeof(ULONG); ++Index)
            Stamp = (Stamp ^ ((const ULONG *)Region->Buffer)[Index]) * 1099511628211ULL;
        if (Stamp == 0)
            Stamp = 1;
        if (Count <= DWM_MAX_SHAPE_RECTS - *ShapeRectCount)
        {
            RtlCopyMemory(&g_DwmFrameShapeRects[*ShapeRectCount], Region->Buffer, Count * sizeof(RECTL));
            Window->LayerFlags |= DWM_WINDOW_DX_CLIPPED;
            Window->DxShownCount = Count;
            *ShapeRectCount += Count;
        }
        else
        {
            /* FIXME: a frame with more visible rectangles than the list has room for covers the windows above it */
            Stamp = 0;
        }
        REGION_Delete(Region);
    }
    ASSERT(*ShapeRectCount <= DWM_MAX_SHAPE_RECTS);
    ASSERT(Window->DxShownBase + Window->DxShownCount == *ShapeRectCount);
    Changed = Redirect->DxShownStamp != Stamp;
    Redirect->DxShownStamp = Stamp;
    return Changed;
}

/* Restore a locked, redirected DC to the PDEV primary (mirrors DC_vUpdateDC). */
static VOID
IntCompositionRestoreDC(_Inout_ PDC pdc)
{
    if (pdc->dclevel.pSurface != NULL)
        SURFACE_ShareUnlockSurface(pdc->dclevel.pSurface);
    pdc->dclevel.pSurface = PDEVOBJ_pSurface(pdc->ppdev);
    PDEVOBJ_sizl(pdc->ppdev, &pdc->dclevel.sizl);
    pdc->dhpdev = pdc->ppdev->dhpdev;
    pdc->flGraphicsCaps = pdc->ppdev->devinfo.flGraphicsCaps;
    pdc->flGraphicsCaps2 = pdc->ppdev->devinfo.flGraphicsCaps2;
    pdc->pdcattr->ulDirty_ |= DIRTY_CHARSET | DIRTY_BACKGROUND | DIRTY_TEXT | DIRTY_LINE | DIRTY_FILL;
    pdc->dctype = DCTYPE_DIRECT;
    pdc->fs = (pdc->fs & ~DC_REDIRECTION) | DC_DIRTY_RAO;
}

/*
 * Redirect a window DC so drawing lands in the top-level ancestor's backing
 * surface instead of the primary. Idempotent: origin and clip are derived
 * absolutely from the window rects, so re-running it (UserGetDCEx reuse,
 * DceResetActiveDCEs after a move/resize) always yields the current state.
 */
/* PrintWindow without composition gives the printed top-level window a backing for the length of the call */
static PWND g_PrintRedirectWnd = NULL;
/* The window paints in here when its own backing holds a picture from UpdateLayeredWindow */
static WND_REDIRECT g_PrintRedirect;

/* GDI drawing clears the alpha byte, so this black pixel is one that the window did not paint */
#define PRINT_UNPAINTED_PIXEL 0x01000000

static PULONG
IntCompositionGetPrintRow(_In_ LONG y)
{
    PSURFACE psurf = g_PrintRedirect.psurf;

    ASSERT(psurf != NULL && psurf->SurfObj.iBitmapFormat == BMF_32BPP);
    ASSERT(y >= 0 && y < g_PrintRedirect.cy);
    return (PULONG)((PUCHAR)psurf->SurfObj.pvScan0 + (LONG_PTR)y * psurf->SurfObj.lDelta);
}

static BOOL
IntCompositionCopyPrintRect(_In_ PSURFACE psurfDst, _In_ XLATEOBJ *pxlo, _In_ const RECTL *Rect)
{
    RECTL rcDst = *Rect;
    POINTL ptSrc = { Rect->left, Rect->top };

    if (RECTL_bIsEmptyRect(&rcDst))
        return TRUE;
    return IntEngCopyBits(&psurfDst->SurfObj, &g_PrintRedirect.psurf->SurfObj, NULL, pxlo, &rcDst, &ptSrc);
}

BOOL
IntCompositionMergePrint(_In_ PWND Wnd, _In_opt_ PSURFACE psurfPicture)
{
    PSURFACE psurfDst = psurfPicture;
    REDIRECT_ENTRY *e;
    EXLATEOBJ exlo;
    RECTL Part = { 0 }, Painted = { 0 };
    PPDEVOBJ ppdev;
    PULONG Row;
    LONG x, y, Start, cx, cy;
    BOOL Ret = TRUE;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(g_PrintRedirectWnd == Wnd && g_PrintRedirect.psurf != NULL);

    if (psurfDst == NULL && gbCompositionEnabled && IntIsUpdateLayeredWindow(Wnd))
    {
        e = IntCompositionFind(Wnd);
        if (e != NULL && e->Redirect.Virtual == g_PrintRedirect.Virtual)
            psurfDst = e->Redirect.psurf;
    }
    cx = psurfDst != NULL ? min(g_PrintRedirect.cx, psurfDst->SurfObj.sizlBitmap.cx) : 0;
    cy = psurfDst != NULL ? min(g_PrintRedirect.cy, psurfDst->SurfObj.sizlBitmap.cy) : 0;

    ppdev = IntCompositionLockDevice();
    if (psurfDst != NULL)
        EXLATEOBJ_vInitialize(&exlo, g_PrintRedirect.psurf->ppal, psurfDst->ppal, 0xffffff, 0xffffff, 0);
    for (y = 0; y < cy; y++)
    {
        Row = IntCompositionGetPrintRow(y);
        for (x = 0; x < cx; x++)
        {
            if (Row[x] == PRINT_UNPAINTED_PIXEL)
                continue;
            for (Start = x; x < cx && Row[x] != PRINT_UNPAINTED_PIXEL; x++);
            if (Part.left != Start || Part.right != x || Part.bottom != y)
            {
                Ret = IntCompositionCopyPrintRect(psurfDst, &exlo.xlo, &Part) && Ret;
                RECTL_bUnionRect(&Painted, &Painted, &Part);
                RECTL_vSetRect(&Part, Start, y, x, y);
            }
            Part.bottom = y + 1;
        }
    }
    if (psurfDst != NULL)
    {
        Ret = IntCompositionCopyPrintRect(psurfDst, &exlo.xlo, &Part) && Ret;
        RECTL_bUnionRect(&Painted, &Painted, &Part);
        if (psurfPicture == NULL && !RECTL_bIsEmptyRect(&Painted))
            IntCompositionDamageBacking(psurfDst, &Painted);
        EXLATEOBJ_vCleanup(&exlo);
    }
    for (y = 0; y < g_PrintRedirect.cy; y++)
    {
        Row = IntCompositionGetPrintRow(y);
        for (x = 0; x < g_PrintRedirect.cx; x++)
        {
            if (Row[x] == PRINT_UNPAINTED_PIXEL)
                Row[x] = 0;
        }
    }
    IntCompositionUnlockDevice(ppdev);
    return Ret;
}

BOOL
IntCompositionBeginPrintRedirect(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;
    PPDEVOBJ ppdev;
    PULONG Row;
    LONG x, y;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Wnd != NULL);

    if (g_PrintRedirectWnd != NULL)
        return FALSE;
    if (Wnd == co_GetDesktopWindow(Wnd) || Wnd->spwndParent != co_GetDesktopWindow(Wnd))
        return FALSE;

    ASSERT(g_PrintRedirect.psurf == NULL);
    if (IntIsUpdateLayeredWindow(Wnd))
    {
        if (IntCompositionEnsureSurface(Wnd, &g_PrintRedirect) == NULL)
        {
            IntCompositionFreeSurface(&g_PrintRedirect, FALSE);
            RtlZeroMemory(&g_PrintRedirect, sizeof(g_PrintRedirect));
            return FALSE;
        }
        ppdev = IntCompositionLockDevice();
        for (y = 0; y < g_PrintRedirect.cy; y++)
        {
            Row = IntCompositionGetPrintRow(y);
            for (x = 0; x < g_PrintRedirect.cx; x++)
                Row[x] = PRINT_UNPAINTED_PIXEL;
        }
        IntCompositionUnlockDevice(ppdev);
        g_PrintRedirectWnd = Wnd;
        DceResetActiveDCEs(Wnd);
        return TRUE;
    }
    if (gbCompositionEnabled)
        return FALSE;

    e = IntCompositionFind(Wnd);
    ASSERT(e == NULL || e->Redirect.psurf == NULL);
    if (e == NULL)
        e = IntCompositionAlloc(Wnd);
    if (e == NULL)
        return FALSE;

    if (IntCompositionEnsureSurface(Wnd, &e->Redirect) == NULL)
    {
        IntCompositionRetireEntry(e);
        return FALSE;
    }

    g_PrintRedirectWnd = Wnd;
    DceResetActiveDCEs(Wnd);
    return TRUE;
}

VOID
IntCompositionEndPrintRedirect(_In_ PWND Wnd)
{
    REDIRECT_ENTRY *e;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Wnd != NULL);
    ASSERT(g_PrintRedirectWnd == Wnd);

    g_PrintRedirectWnd = NULL;

    if (g_PrintRedirect.psurf != NULL)
    {
        if (!gbCompositionEnabled)
            DceUnredirectAllDCs();
        DceResetActiveDCEs(Wnd);
        IntCompositionFreeSurface(&g_PrintRedirect, FALSE);
        RtlZeroMemory(&g_PrintRedirect, sizeof(g_PrintRedirect));
        return;
    }

    /* Composition switched on during the paint keeps the backing as its own */
    if (gbCompositionEnabled)
        return;

    DceUnredirectAllDCs();
    e = IntCompositionFind(Wnd);
    if (e != NULL)
        IntCompositionRetireEntry(e);
    DceResetActiveDCEs(Wnd);
}

static PDC
IntCompositionLockWindowDC(_In_ HDC hDC, _Out_ PBOOL Foreign)
{
    PDC pdc = DC_LockDc(hDC);

    *Foreign = FALSE;
    if (pdc == NULL)
    {
        ASSERT(UserIsEnteredExclusive());
        pdc = DC_LockDcAnyOwner(hDC);
        *Foreign = (pdc != NULL);
    }
    return pdc;
}

VOID
IntCompositionRedirectDC(_In_opt_ PWND Wnd, _In_ HDC hDC, _In_ ULONG DcxFlags, _In_opt_ HRGN hrgnClip, _In_ BOOL Revalidate)
{
    PWND ancestor = NULL;
    REDIRECT_ENTRY *e;
    PWND_REDIRECT Redirect = NULL;
    PDC pdc;
    RECTL rcOwn, rcSurf;
    POINTL Origin, AncestorOrigin;
    PREGION prgn;
    BOOL bPrint;
    BOOL Virtual;
    BOOL ClientSpace;
    BOOL Foreign;

    /* UpdateLayeredWindow draws its picture outside the backing that PrintWindow reads */
    bPrint = Wnd != NULL && g_PrintRedirectWnd != NULL && IntCompositionTopLevel(Wnd) == g_PrintRedirectWnd &&
             (g_PrintRedirect.psurf == NULL || g_UpdateLayeredDrawWnd != g_PrintRedirectWnd);
    if (bPrint && g_PrintRedirect.psurf != NULL)
    {
        ancestor = g_PrintRedirectWnd;
        Redirect = &g_PrintRedirect;
    }
    else if (Wnd != NULL && (gbCompositionEnabled || bPrint))
    {
        ancestor = IntCompositionTopLevel(Wnd);
        if (ancestor != NULL)
        {
            e = IntCompositionFind(ancestor);
            if ((e == NULL || e->Redirect.psurf == NULL) && g_DisplayChange != CompositionDisplaySwitching)
            {
                /* The backing may not exist yet — GL apps fetch their DC (and
                 * bind the GL context to it) before the window is shown, so
                 * the create/show hooks haven't allocated one. Create it here
                 * even for a still-HIDDEN window (IsCompositable refuses
                 * those, which broke this very path): the redirect must be
                 * live before the app's first present, or a held CS_OWNDC DC
                 * keeps drawing into a direct DC with a stale VisRgn after
                 * the window is shown — an eternally black GL window. */
                if (ancestor->head.pti != NULL &&
                    ancestor->spwndParent == co_GetDesktopWindow(ancestor) &&
                    ancestor != co_GetDesktopWindow(ancestor))
                {
                    if (e == NULL)
                        e = IntCompositionAlloc(ancestor);
                    if (e != NULL)
                    {
                        IntCompositionEnsureSurface(ancestor, &e->Redirect);
                        IntCompositionDamageWindow(ancestor);
                    }
                }
            }
            if (e != NULL && e->Redirect.psurf != NULL)
                Redirect = &e->Redirect;
        }
    }

    pdc = IntCompositionLockWindowDC(hDC, &Foreign);
    if (pdc == NULL)
        return;

    if (Redirect == NULL)
    {
        /* A reused DC that was previously redirected (recycled cache entry,
         * or composition disabled meanwhile): restore the primary so the
         * backing reference is not stranded. */
        /* TODO: restore the primary of a DC owned by another process; it keeps its backing until its owner gets it again */
        if ((pdc->fs & DC_REDIRECTION) && !Foreign)
            IntCompositionRestoreDC(pdc);
        DC_UnlockDc(pdc);
        return;
    }

    /* TODO: rebuild the clip of another process's DC with a DCE clip region; that region is the owner's */
    if (pdc->dctype != DCTYPE_DIRECT ||
        (Foreign && (DcxFlags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN)) && hrgnClip != NULL))
    {
        DC_UnlockDc(pdc);
        return;
    }

    /*
     * Surface-level redirect: keep the DC a DIRECT *window* DC and swap only
     * the surface it draws into. The DC_REDIRECTION flag makes
     * DC_vPrepareDCsForBlit skip the DC_vUpdateDC surface-revert (dclife.c),
     * so the backing sticks across blits. The origin maps the window/client
     * top-left from screen space to backing space, absolutely (idempotent).
     */
    rcOwn = (DcxFlags & DCX_WINDOW) ? Wnd->rcWindow : Wnd->rcClient;
    /* Public DC queries still use screen coordinates, including when a
     * move leaves the origin within the backing surface unchanged. */
    pdc->erclWindow = rcOwn;
    Virtual = Redirect->Virtual;
    ClientSpace = Virtual && (Wnd != ancestor || !(DcxFlags & DCX_WINDOW));
    if (ClientSpace)
    {
        POINT AncestorClientLog = { ancestor->rcClient.left, ancestor->rcClient.top };
        POINT OwnLog = { rcOwn.left, rcOwn.top };

        UserDpiPointToLogical(&AncestorClientLog);
        UserDpiPointToLogical(&OwnLog);
        Origin.x = (ancestor->rcClient.left - ancestor->rcWindow.left) + (OwnLog.x - AncestorClientLog.x);
        Origin.y = (ancestor->rcClient.top - ancestor->rcWindow.top) + (OwnLog.y - AncestorClientLog.y);
    }
    else
    {
        AncestorOrigin.x = ancestor->rcWindow.left;
        AncestorOrigin.y = ancestor->rcWindow.top;
        Origin.x = rcOwn.left - AncestorOrigin.x;
        Origin.y = rcOwn.top - AncestorOrigin.y;
    }

    /* Cached DCE with a still-valid clip (no DCHF_VALIDATEVISRGN, no new clip
     * region) already redirected at the current backing and origin: the VisRgn
     * rebuild below would recompute the identical region — the dominant
     * per-GetDC cost on paint-heavy trees. Skip it. */
    if (!Revalidate &&
        (pdc->fs & DC_REDIRECTION) &&
        pdc->dclevel.pSurface == Redirect->psurf &&
        pdc->ptlDCOrig.x == Origin.x &&
        pdc->ptlDCOrig.y == Origin.y)
    {
        DC_UnlockDc(pdc);
        return;
    }

    /* Keep the old surface+clip pair live while the replacement region is
     * built. Installing the backing before its VisRgn opened a race where a
     * drawing thread used screen-space clipping against backing coordinates. */
    DC_UnlockDc(pdc);

    /*
     * VisRgn: classic DCE clipping (children/siblings/parent-clip/window
     * region), computed WITHIN the top-level ancestor - occlusion by other
     * top-level windows must not clip a redirected paint (every window renders
     * fully into its backing; the compositor handles overlap), but sibling and
     * child clipping keep their classic meaning: a lower sibling's erase (tab
     * control under a property-sheet page) must not wipe an upper sibling's
     * already-rendered content out of the shared backing.
     */
    if (DcxFlags & DCX_PARENTCLIP)
    {
        PWND parent = Wnd->spwndParent;
        if (parent != NULL)
            prgn = IntCompositionVisRgnBounded(parent, ancestor, TRUE, FALSE,
                                               (parent->style & WS_CLIPSIBLINGS) != 0);
        else
            prgn = NULL;
    }
    else
    {
        prgn = IntCompositionVisRgnBounded(Wnd, ancestor,
                                           !(DcxFlags & DCX_WINDOW),
                                           (DcxFlags & DCX_CLIPCHILDREN) != 0,
                                           (DcxFlags & DCX_CLIPSIBLINGS) != 0);
    }

    if (prgn == NULL)
        prgn = IntSysCreateRectpRgn(0, 0, 0, 0);
    if (prgn == NULL)
        return;
    if ((Redirect != &g_PrintRedirect && ancestor != g_UpdateLayeredDrawWnd && IntIsUpdateLayeredWindow(ancestor)) ||
        IntLayeredHidesChildDrawing(Wnd))
        REGION_SetRectRgn(prgn, 0, 0, 0, 0);
    if (ClientSpace)
    {
        LONG ClientPhysX = ancestor->rcClient.left - ancestor->rcWindow.left;
        LONG ClientPhysY = ancestor->rcClient.top - ancestor->rcWindow.top;
        PREGION prgnLogical, prgnClientScreen;

        prgnClientScreen = IntSysCreateRectpRgnIndirect(&ancestor->rcClient);
        if (prgnClientScreen != NULL)
        {
            IntGdiCombineRgn(prgn, prgn, prgnClientScreen, RGN_AND);
            REGION_Delete(prgnClientScreen);
        }
        REGION_bOffsetRgn(prgn, -ancestor->rcClient.left, -ancestor->rcClient.top);
        prgnLogical = UserDpiCreateLogicalRegion(prgn);
        REGION_Delete(prgn);
        prgn = prgnLogical;
        if (prgn == NULL)
            return;

        REGION_bOffsetRgn(prgn, ClientPhysX, ClientPhysY);
        rcSurf.left = ClientPhysX;
        rcSurf.top = ClientPhysY;
        rcSurf.right = Redirect->ClientLogCx > 0 ? min(ClientPhysX + Redirect->ClientLogCx, Redirect->cx) : ClientPhysX;
        rcSurf.bottom = Redirect->ClientLogCy > 0 ? min(ClientPhysY + Redirect->ClientLogCy, Redirect->cy) : ClientPhysY;
    }
    else
    {
        /* Screen -> backing coordinates, clamped to the backing extent. */
        REGION_bOffsetRgn(prgn, -AncestorOrigin.x, -AncestorOrigin.y);
        rcSurf.left = 0;
        rcSurf.top = 0;
        rcSurf.right = Redirect->cx;
        rcSurf.bottom = Redirect->cy;
    }
    {
        PREGION prgnBounds = IntSysCreateRectpRgnIndirect(&rcSurf);
        if (prgnBounds != NULL)
        {
            IntGdiCombineRgn(prgn, prgn, prgnBounds, RGN_AND);
            REGION_Delete(prgnBounds);
        }
    }

    if (DcxFlags & (DCX_INTERSECTRGN | DCX_EXCLUDERGN))
    {
        PREGION prgnClip = NULL;

        if (hrgnClip != NULL && hrgnClip != HRGN_WINDOW)
            prgnClip = REGION_LockRgn(hrgnClip);

        if (prgnClip != NULL)
        {
            if (ClientSpace)
            {
                PREGION prgnTmp = IntSysCreateRectpRgn(0, 0, 0, 0);
                if (prgnTmp != NULL)
                {
                    PREGION prgnLogical;

                    IntGdiCombineRgn(prgnTmp, prgnClip, NULL, RGN_COPY);
                    REGION_bOffsetRgn(prgnTmp, -ancestor->rcClient.left, -ancestor->rcClient.top);
                    prgnLogical = UserDpiCreateLogicalRegion(prgnTmp);
                    REGION_Delete(prgnTmp);
                    if (prgnLogical != NULL)
                    {
                        REGION_bOffsetRgn(prgnLogical,
                                          ancestor->rcClient.left - ancestor->rcWindow.left,
                                          ancestor->rcClient.top - ancestor->rcWindow.top);
                        IntGdiCombineRgn(prgn, prgn, prgnLogical,
                                         (DcxFlags & DCX_INTERSECTRGN) ? RGN_AND : RGN_DIFF);
                        REGION_Delete(prgnLogical);
                    }
                }
            }
            else
            {
                /* The DCE clip region is in screen coordinates; bring it into
                 * backing coordinates before combining. */
                PREGION prgnTmp = IntSysCreateRectpRgn(0, 0, 0, 0);
                if (prgnTmp != NULL)
                {
                    IntGdiCombineRgn(prgnTmp, prgnClip, NULL, RGN_COPY);
                    REGION_bOffsetRgn(prgnTmp, -AncestorOrigin.x, -AncestorOrigin.y);
                    IntGdiCombineRgn(prgn, prgn, prgnTmp,
                                     (DcxFlags & DCX_INTERSECTRGN) ? RGN_AND : RGN_DIFF);
                    REGION_Delete(prgnTmp);
                }
            }
            REGION_UnlockRgn(prgnClip);
        }
        else if (DcxFlags & DCX_INTERSECTRGN)
        {
            /* Intersect with nothing: empty, like DceUpdateVisRgn. */
            REGION_SetRectRgn(prgn, 0, 0, 0, 0);
        }
    }

    /* LockWindowUpdate suppression applies to redirected paints too. */
    if (IntIsLockUpdateSuppressed(Wnd, DcxFlags))
        REGION_SetRectRgn(prgn, 0, 0, 0, 0);

    pdc = IntCompositionLockWindowDC(hDC, &Foreign);
    if (pdc == NULL)
    {
        REGION_Delete(prgn);
        return;
    }
    if (pdc->dctype != DCTYPE_DIRECT)
    {
        DC_UnlockDc(pdc);
        REGION_Delete(prgn);
        return;
    }

    /* Publish surface, origin and visibility atomically under the DC lock. */
    DC_vSelectSurface(pdc, Redirect->psurf);
    pdc->ptlDCOrig = Origin;
    DC_vSetBrushOrigin(pdc, pdc->dclevel.ptlBrushOrigin.x, pdc->dclevel.ptlBrushOrigin.y);
    pdc->dclevel.sizl.cx = Redirect->cx;
    pdc->dclevel.sizl.cy = Redirect->cy;
    pdc->fs = (pdc->fs & ~DC_PHYSICAL_DPI) | DC_REDIRECTION | DC_DIRTY_RAO;
    REGION_bCopy(pdc->prgnVis, prgn);
    REGION_bOffsetRgn(pdc->prgnVis, -pdc->ptlDCOrig.x, -pdc->ptlDCOrig.y);
    DC_UnlockDc(pdc);
    REGION_Delete(prgn);
}

/*
 * Compositor liveness watchdog, called from the message pump (a periodic
 * PASSIVE context that holds the USER lock). There is no kernel compositor
 * to fall back to: if the attached dwm goes silent, redirection is torn
 * down and the desktop reverts to classic direct drawing (then repaints).
 */
VOID
IntCompositionWatchdog(VOID)
{
    LONGLONG Now;
    LONGLONG WakePending;
    ULONG Index;

    for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; ++Index)
    {
        if (g_DwmGpuOutputs[Index].Window == NULL && g_DwmGpuOutputs[Index].Owner.Generation != 0)
            (VOID)IntCompositionReleaseGpuOutput(&g_DwmGpuOutputs[Index], TRUE);
    }

    if (!g_DwmAttached || g_DwmProcess == NULL)
        return;

    Now = (LONGLONG)KeQueryInterruptTime();
    if (Now - g_DwmWatchdogLastCheck > (50LL * 1000000LL))
        g_DwmWatchdogStart = Now;
    g_DwmWatchdogLastCheck = Now;
    WakePending = InterlockedCompareExchange64(&g_DwmWakePendingTime, 0, 0);
    if (WakePending == 0)
        return;
    if (Now - max(max(g_DwmLastFrameTime, WakePending), g_DwmWatchdogStart) <= (300LL * 1000000LL))
        return; /* alive within 30 s */

    ERR("DWM went silent - tearing down composition, reverting to direct draw\n");

    IntCompositionDwmTeardown();
    IntCompositionSetEnabled(FALSE);

    {
        PWND pwndDesktop = UserGetInputDesktopWindow();
        if (pwndDesktop != NULL)
            co_UserRedrawWindow(pwndDesktop, NULL, NULL,
                                RDW_INVALIDATE | RDW_ERASE | RDW_FRAME |
                                RDW_ALLCHILDREN);
    }
    UserPostMessage(HWND_BROADCAST, WM_DWMCOMPOSITIONCHANGED, 0, 0);
}

/*
 * Undo a DC redirect: release the backing-surface ref and restore the PDEV
 * primary. Called when a cache DC is released/recycled and when a window's
 * DCEs are freed. Deliberately NOT gated on gbCompositionEnabled: a redirect
 * applied before composition was disabled must still be undone.
 */
VOID
IntCompositionUnredirectDC(_In_ HDC hDC)
{
    PDC pdc;

    pdc = DC_LockDc(hDC);
    if (pdc == NULL)
        return;

    if (pdc->fs & DC_REDIRECTION)
        IntCompositionRestoreDC(pdc);

    DC_UnlockDc(pdc);
}

NTSTATUS
IntCompositionSetEnabled(_In_ BOOL bEnable)
{
    if (bEnable == gbCompositionEnabled)
        return STATUS_SUCCESS;

    gbCompositionEnabled = bEnable;
    UserDpiUpdateVirtualization();

    if (bEnable)
    {
        g_CompositionPositionDamageValid = FALSE;
        IntCompositionMarkDamage(TRUE);
    }
    else
    {
        ULONG i;
        DceUnredirectAllDCs();
        for (i = 0; i < COMPOSITION_MAX_WINDOWS; i++)
        {
            if (g_Redirects[i].Wnd != NULL)
            {
                IntLayeredKeepPicture(g_Redirects[i].Wnd, g_Redirects[i].Redirect.psurf);
                if (IntCompositionKeepOrphan(&g_Redirects[i]))
                    continue;
                IntCompositionFreeSurface(&g_Redirects[i].Redirect, FALSE);
                IntCompositionFreeBlur(&g_Redirects[i]);
                IntCompositionReleasePulledFront(&g_Redirects[i]);
                g_Redirects[i].Wnd = NULL;
                g_RedirectWnds[i] = NULL;
                g_ChildLayerWnds[i] = NULL;
            }
        }
        for (i = 0; i < COMPOSITION_MAX_GL; i++)
            g_GlWindows[i] = NULL;
        g_CompositionPositionDamageValid = FALSE;
    }

    return STATUS_SUCCESS;
}
