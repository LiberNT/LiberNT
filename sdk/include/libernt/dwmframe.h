/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared ABI between win32k (one DwmKm* call per operation)
 *              and the user-mode dwm.exe compositor.
 *
 * Zero-copy design: each full-WDDM window FRONT is a CDD-owned shareable
 * allocation. Display-only adapters retain a pageable-section fallback. The
 * frame pull returns METADATA only — Z-ordered DWM_WIN descriptors naming the
 * current resource. dwm opens either the shared allocation or section and a
 * generation change (resize/recreate) tells it to remap. The kernel never
 * copies pixels into the pull buffer and never composites once attached.
 *
 * Frame pulling, surface opening and presentation acknowledgement are limited
 * to the attached compositor. Producer surface calls validate window ownership;
 * FLUSH waits only for the calling process's published updates.
 * Win10 equivalents of this contract (ours ride the DwmKm* calls until the
 * D3DKMT flip-model path replaces them):
 *   DWMATTACH       ~ NtUserDwmStartRedirection(TRUE/FALSE)
 *   DWMOPENSURFACE  ~ NtUserDwmGetDxSharedSurface (section vs DX alloc)
 *   DWMGETFRAME     ~ the DWM change-feed (window list + dirty regions)
 */
#pragma once

#define DWM_FRAME_MAGIC   0x384d5744u
#define DWM_MAX_TOP_LEVEL_WINDOWS 256
#define DWM_MAX_WINDOWS    2048
#define DWM_MAX_SURFACES   2304         /* every DWM_WIN SurfaceId is below */

#ifdef __cplusplus
extern "C" {
#endif
LONG NTAPI DwmKmAttach(ULONG_PTR Param);
LONG NTAPI DwmKmGetFrame(ULONG_PTR Param);
BOOL NTAPI DwmKmIsEnabled(ULONG_PTR Param);
LONG NTAPI DwmKmOpenSurface(ULONG_PTR Param);
LONG NTAPI DwmKmDxSurface(ULONG_PTR Param);
LONG NTAPI DwmKmSetBlur(ULONG_PTR Param);
LONG NTAPI DwmKmSetGpuOutput(ULONG_PTR Param);
LONG NTAPI DwmKmFlush(ULONG_PTR Param);
LONG NTAPI DwmKmPresented(ULONG_PTR Param);
LONG NTAPI DwmKmDComposition(ULONG_PTR Param);
LONG NTAPI DwmKmChrome(ULONG_PTR Param);
LONG NTAPI DwmKmCloak(HWND Window, BOOL Cloak);
BOOL NTAPI DwmKmIsCloaked(HWND Window);
#ifdef __cplusplus
}
#endif

typedef struct _DWM_CHROME_COPY
{
    ULONGLONG Request;
    ULONGLONG Pixels;
    ULONG Pitch;
    ULONG Width;
    ULONG Height;
} DWM_CHROME_COPY;

#define DWM_READ_CLIENT  0x00000001u /* the client's DirectX or OpenGL frame */
#define DWM_READ_VISUALS 0x00000002u /* the DirectComposition visuals */
#define DWM_READ_CHILDREN 0x00000004u /* the frames of child windows that are not from a flip chain */

#define DWM_DCOMP_TARGET_NORMAL  0x00000001u
#define DWM_DCOMP_TARGET_TOPMOST 0x00000002u

/* DwmKmPresented parameter: the frame was presented, or the output is occluded and nothing was presented */
#define DWM_PRESENTED_FRAME      0
#define DWM_PRESENTED_OCCLUDED   1

/*
 * Internal win32k control channel to the canonical display driver (DrvEscape).
 * NtGdiExtEscape rejects kernel-only mutations and restricts bitmap publication
 * to attached DWM; these are ReactOS-private contracts, not Windows public APIs. The values spell "DWM" in the
 * high bytes:
 *   SUPPRESS_CURSOR  - the compositor draws the cursor itself, so cdd stops
 *                      drawing the hardware/software cursor while suppressed.
 *   PRESENT_STATS    - read-only present-path counters (DXGK_PRESENT_STATS in
 *                      the escape output buffer) so a test can measure how much
 *                      scan-out work a GDI/cursor operation costs.
 */
#define CDD_ESCAPE_SUPPRESS_CURSOR  0x44574D01
#define CDD_ESCAPE_PRESENT_STATS    0x44574D04
/* User-facing bitmap-handle request, accepted only from attached DWM. The
 * source form is kernel-only; NtGdiExtEscape resolves and pins the bitmap. */
#define DWM_ESCAPE_PRESENT_BITMAP  0x44574D05
#define CDD_ESCAPE_PRESENT_SOURCE  0x44574D06
/* LONG out: non-zero when the display device has a hardware pointer. */
#define CDD_ESCAPE_HW_POINTER      0x44574D08
/* Accepted only from attached DWM: gives CDD a composed frame for screen reads. */
#define DWM_ESCAPE_MIRROR_FRAME    0x44574D09
/* LONG out: non-zero when screen reads need DWM's copy of the composed desktop. */
#define CDD_ESCAPE_MIRROR_NEEDED   0x44574D0A
typedef struct _DWM_MIRROR_FRAME
{
    ULONG Width;
    ULONG Height;
    ULONG Pitch;
    ULONG ReadRequest;      /* the screen-read request this copy serves, 0 = none */
    ULONG CaptureStamp;     /* DWM_FRAME_HEADER.CaptureStamp of a copy without the capture-excluded windows, or 0 */
} DWM_MIRROR_FRAME;

/* Pixels at DestRect were at SourcePoint in the previous frame; Rect still covers DestRect. */
#define DWM_PRESENT_MAX_MOVES 8u
typedef struct _DWM_MOVE_RECT
{
    POINTL SourcePoint;
    RECTL DestRect;
} DWM_MOVE_RECT;

typedef struct _DWM_PRESENT_BITMAP
{
    ULONG_PTR Bitmap;
    RECTL Rect;
    ULONG MoveCount;
    DWM_MOVE_RECT Moves[DWM_PRESENT_MAX_MOVES];
} DWM_PRESENT_BITMAP;

typedef struct _CDD_PRESENT_SOURCE
{
    ULONG_PTR Bits;
    ULONG Width;
    ULONG Height;
    ULONG Pitch;
    RECTL Rect;
    ULONG MoveCount;
    DWM_MOVE_RECT Moves[DWM_PRESENT_MAX_MOVES];
} CDD_PRESENT_SOURCE;


/*
 * cdd -> dxgkrnl present-path IOCTLs (kernel side of the same contract).
 *   PRESENT_DIRTY_RECT - dirty-rectangle notification: cdd draws straight
 *                        into the mapped DOD primary and records the rectangle
 *                        with dxgkrnl, which scans it out through the
 *                        miniport's DxgkDdiPresentDisplayOnly. Input is a
 *                        variable-length DXGK_PRESENT_DIRTY_RECTS_INPUT.
 *                        Individual notifications accumulate damage; FLUSH
 *                        publishes one completed GDI frame.
 */
#define IOCTL_VIDEO_DXGK_PRESENT_DIRTY_RECT \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x920, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VIDEO_DXGK_PRESENT_STATS \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x924, METHOD_BUFFERED, FILE_ANY_ACCESS)

/*
 * Generic display-driver -> miniport escape conduit. The buffered payload is
 * handed to the WDDM miniport's DxgkDdiEscape verbatim and rewritten in place
 * with the miniport's reply; dxgkrnl never interprets it. This is how a
 * GDI display driver (framebuf/cdd) reaches vendor GPU services -- e.g. the
 * OpenGL ICD render escapes -- without dxgkrnl learning vendor protocols.
 */
#define IOCTL_VIDEO_DXGK_GPU_ESCAPE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x925, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x926, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x927, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x928, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VIDEO_DXGK_SYNCHRONIZE_REDIRECTION_SURFACES \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x929, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_VIDEO_DXGK_CAPTURE_DESKTOP \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x92b, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* Kernel-only: a ULONG, nonzero when a monitor is connected to an output the source drives, or to an output
 * no source drives that pairs with this source by order among the sources the committed VidPN does not use */
#define IOCTL_VIDEO_DXGK_QUERY_SOURCE_MONITOR \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x92c, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* Kernel-only: a ULONG, zero when the source left the desktop and its outputs turn off, nonzero when it rejoins */
#define IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x92d, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* Kernel-only: a ULONG, zero when the source was taken off the desktop, by whichever session. A request to switch a source on
 * holds even when it fails, so whoever gives the source up asks here first and switches it off again */
#define IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x92e, METHOD_BUFFERED, FILE_ANY_ACCESS)
#pragma pack(push, 4)

/* Kernel-only CDD readback. Destination is a caller-owned kernel bitmap,
 * valid for the synchronous request. Flags is zero on input; HAS_IMAGE on
 * output means the composed GPU desktop was copied into Region, the part
 * of the desktop the caller reads; the rest of Destination is untouched.
 * Without a compositor, CDD continues reading its ordinary GDI drawing
 * surface. */
#define DXGK_DESKTOP_CAPTURE_HAS_IMAGE 0x00000001u
/* The driver has no staging surface to capture through; only the compositor can supply the image. */
#define DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR 0x00000002u
typedef struct _DXGK_DESKTOP_CAPTURE
{
    ULONG StructSize;
    ULONG Flags;
    ULONG Width;
    ULONG Height;
    ULONG Pitch;
    ULONG BufferSize;
    ULONGLONG Destination;
    RECTL Region;
} DXGK_DESKTOP_CAPTURE, *PDXGK_DESKTOP_CAPTURE;

typedef struct _DXGK_PRESENT_DIRTY_RECTS_INPUT
{
    ULONG StructSize;
    ULONG Flags;
    ULONG RectCount;
    ULONG SourcePitch;
    ULONG SourceSize;
    ULONG_PTR Source;
    ULONG MoveCount;
    DWM_MOVE_RECT Moves[DWM_PRESENT_MAX_MOVES];
    RECTL Rects[ANYSIZE_ARRAY];
} DXGK_PRESENT_DIRTY_RECTS_INPUT, *PDXGK_PRESENT_DIRTY_RECTS_INPUT;

/* The core present packet has room for this many source subrectangles. */
#define DXGK_PRESENT_DIRTY_MAX_RECTS 64u

#define DXGK_PRESENT_DIRTY_FLUSH   0x00000004u

/*
 * Present-path counters (CDD_ESCAPE_PRESENT_STATS / IOCTL_VIDEO_DXGK_PRESENT_STATS).
 * DirtyRectRequests counts the present requests cdd sends for drawing that
 * reached the primary; ScanoutCopies counts the shadow->scan-out copies those
 * requests produced. Both are free-running since adapter start.
 */
typedef struct _DXGK_PRESENT_STATS
{
    ULONG StructSize;          /* out: sizeof(DXGK_PRESENT_STATS) */
    ULONG DirtyRectRequests;
    ULONG ScanoutCopies;
    ULONG PendingDirtyRect;    /* 1 = a recorded rect is not scanned out yet */
    ULONG PresentCalls;
    ULONGLONG PresentTotalUs;
    ULONGLONG PresentMaxUs;
    ULONG HardwarePointerSupported;
    ULONG PointerShapeCalls;
    ULONG PointerPositionCalls;
    ULONG PointerFailures;
    ULONG PresentQueueDepth;
    ULONG PresentQueueHighWatermark;
    ULONG PresentQueued;
    ULONG PresentCompleted;
    ULONG PresentFailed;
    ULONG PresentRejected;
    ULONG PresentSynchronous;
} DXGK_PRESENT_STATS, *PDXGK_PRESENT_STATS;

/* Kernel-only cdd/dxgkrnl contract for a shareable, CPU-visible window
 * redirection allocation. The allocation and resource handles are opaque to
 * cdd; dxgkrnl validates both again when the surface is destroyed. */
typedef struct _DXGK_REDIRECTION_SURFACE_CREATE
{
    ULONG StructSize;
    ULONG Flags;
    ULONG Width;
    ULONG Height;
    ULONG Format;
    ULONG Pitch;
    ULONGLONG AllocationBytes;
    ULONGLONG AllocationHandle;
    ULONG ResourceHandle;
    ULONG GlobalShare;
    ULONGLONG CpuAddress;
} DXGK_REDIRECTION_SURFACE_CREATE, *PDXGK_REDIRECTION_SURFACE_CREATE;

#define DXGK_REDIRECTION_SURFACE_VIDEO_MEMORY 0x00000001u

typedef struct _DXGK_REDIRECTION_SURFACE_DESTROY
{
    ULONG StructSize;
    ULONG Flags;
    ULONGLONG AllocationHandle;
    ULONG ResourceHandle;
    ULONG GlobalShare;
} DXGK_REDIRECTION_SURFACE_DESTROY, *PDXGK_REDIRECTION_SURFACE_DESTROY;

typedef struct _DXGK_REDIRECTION_SURFACE_ASSOCIATE
{
    ULONG StructSize;
    ULONG Flags;
    ULONGLONG AllocationHandle;
    ULONG ResourceHandle;
    ULONG GlobalShare;
    ULONGLONG SurfaceHandle;
} DXGK_REDIRECTION_SURFACE_ASSOCIATE,
 *PDXGK_REDIRECTION_SURFACE_ASSOCIATE;

typedef struct _DXGK_REDIRECTION_SURFACE_SYNC_ENTRY
{
    ULONGLONG AllocationHandle;
    ULONG ResourceHandle;
    ULONG GlobalShare;
    ULONG Pitch;
    RECTL DirtyRect;
} DXGK_REDIRECTION_SURFACE_SYNC_ENTRY,
 *PDXGK_REDIRECTION_SURFACE_SYNC_ENTRY;

typedef struct _DXGK_REDIRECTION_SURFACES_SYNC
{
    ULONG StructSize;
    ULONG Flags;
    ULONG SurfaceCount;
    ULONG Reserved;
    ULONGLONG FenceId;
    DXGK_REDIRECTION_SURFACE_SYNC_ENTRY Surfaces[ANYSIZE_ARRAY];
} DXGK_REDIRECTION_SURFACES_SYNC, *PDXGK_REDIRECTION_SURFACES_SYNC;

/* LayerFlags bits (match winuser LWA_*). */
#define DWM_LWA_COLORKEY 0x00000001u
#define DWM_LWA_ALPHA    0x00000002u

/* Compositor-owned attributes carried in the unused high LayerFlags bits. */
#define DWM_WINDOW_MOUSE_DRAG 0x00010000u
#define DWM_WINDOW_HAS_CHILD_LAYERS 0x00200000u /* its topmost composition target is drawn with the last child */
#define DWM_WINDOW_LAST_CHILD_LAYER 0x00400000u
#define DWM_WINDOW_DX_FLIP     0x00040000u /* the frame is not part of the window for GDI */
#define DWM_WINDOW_CAPTURE_EXCLUDED 0x00020000u /* WDA_EXCLUDEFROMCAPTURE */
#define DWM_WINDOW_SHAPED      0x00800000u /* shown only inside ShapeRectCount rectangles */
#define DWM_WINDOW_FRAME_ALPHA 0x01000000u
#define DWM_WINDOW_DX_SCANOUT  0x02000000u /* see DWM_DX_PUBLISH_SCANOUT */
#define DWM_WINDOW_DX_RETAINED 0x04000000u /* see DWM_DX_PUBLISH_RETAINED */
#define DWM_WINDOW_DX_CLIPPED 0x00080000u /* the frame is shown only inside DxShownCount rectangles */
#define DWM_WINDOW_DX_PREMULTIPLIED_ALPHA 0x08000000u
#define DWM_WINDOW_PREMULTIPLIED_ALPHA 0x10000000u
#define DWM_WINDOW_DARK      0x20000000u
#define DWM_WINDOW_ACTIVE    0x40000000u
#define DWM_WINDOW_NC_SHADOW 0x80000000u
#define DWM_WINDOW_DX_UNSCALED 0x00100000u /* see DWM_DX_PUBLISH_UNSCALED */

/* Private window properties shared by UXTheme, win32k and the compositor. */
#define DWM_PROP_PREFIX               L"LiberNT.Dwm."
#define DWM_PROP_SYSTEM_BACKDROP_TYPE L"LiberNT.Dwm.SystemBackdropType"
#define DWM_PROP_UXTHEME_BACKDROP_TYPE L"LiberNT.Dwm.UxthemeBackdropType"
#define DWM_PROP_BACKDROP_OPACITY     L"LiberNT.Dwm.BackdropOpacity"
#define DWM_PROP_BACKDROP_COLOR       L"LiberNT.Dwm.BackdropColor"
#define DWM_PROP_BACKDROP_COLORIZATION L"LiberNT.Dwm.BackdropColorization"
#define DWM_PROP_BACKDROP_REGION      L"LiberNT.Dwm.BackdropRegion"
#define DWM_PROP_BACKDROP_GLASS       L"LiberNT.Dwm.BackdropGlass"
#define DWM_PROP_CONTENT_BACKDROP     L"LiberNT.Dwm.ContentBackdrop"
#define DWM_PROP_BORDER_COLOR         L"LiberNT.Dwm.BorderColor"
#define DWM_PROP_CAPTION_COLOR        L"LiberNT.Dwm.CaptionColor"
#define DWM_PROP_TEXT_COLOR           L"LiberNT.Dwm.TextColor"
#define DWM_PROP_MICA_EFFECT          L"LiberNT.Dwm.MicaEffect"
#define DWM_PROP_NC_RTL_LAYOUT        L"LiberNT.Dwm.NcRtlLayout"
#define DWM_PROP_IMMERSIVE_DARK_MODE  L"LiberNT.Dwm.ImmersiveDarkMode"
#define DWM_PROP_BACKDROP_NC_EXTEND   L"LiberNT.Dwm.BackdropNcExtend"
#define DWM_PROP_BACKDROP_NC_EXTEND_LEFT L"LiberNT.Dwm.BackdropNcExtendLeft"
#define DWM_PROP_BACKDROP_NC_EXTEND_RIGHT L"LiberNT.Dwm.BackdropNcExtendRight"
#define DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM L"LiberNT.Dwm.BackdropNcExtendBottom"
#define DWM_PROP_FRAME_ALPHA          L"LiberNT.Dwm.FrameAlpha"
/* The window's GDI painting in its extended frame is opaque, black aside, as LiberNT's shell windows expect */
#define DWM_PROP_OPAQUE_FRAME_PAINT   L"LiberNT.Dwm.OpaqueFramePaint"
#define DWM_PROP_CAPTION_CLOSE        L"LiberNT.Dwm.CaptionClose"
#define DWM_PROP_CAPTION_MAXIMIZE     L"LiberNT.Dwm.CaptionMaximize"
#define DWM_PROP_CAPTION_MINIMIZE     L"LiberNT.Dwm.CaptionMinimize"
#define DWM_PROP_CAPTION_ROW          L"LiberNT.Dwm.CaptionRow"
#define DWM_PROP_CAPTION_STATE        L"LiberNT.Dwm.CaptionState"
#define DWM_CAPTION_PACK(Low, High) \
    ((((ULONG)(Low)) & 0xFFFFu) | ((((ULONG)(High)) & 0xFFFFu) << 16))
#define DWM_PROP_SHEET_OF_GLASS       L"LiberNT.Dwm.SheetOfGlass"
#define DWM_PROP_FRAME_EXTEND_TOP     L"LiberNT.Dwm.FrameExtendTop"
#define DWM_PROP_CORNER_RADIUS        L"LiberNT.Dwm.CornerRadius"
#define DWM_PROP_BACKGROUND_EFFECT    L"LiberNT.Dwm.BackgroundEffect"
#define DWM_BACKGROUND_EFFECT_BLUR    1u
/* The spec's progressive blur over the blur-behind window: 5 layers of Strength / 16 .. Strength px toward Side */
#define DWM_BACKGROUND_EFFECT_PROGRESSIVE(Side, Strength) (2u | (((ULONG)(Side) & 0xFFu) << 8) | (((ULONG)(Strength) & 0xFFu) << 16))
#define DWM_BACKGROUND_EFFECT_KIND(Value) ((ULONG)(Value) & 0xFFu)
#define DWM_PROGRESSIVE_SIDE(Value)       (((ULONG)(Value) >> 8) & 0xFFu)
#define DWM_PROGRESSIVE_STRENGTH(Value)   (((ULONG)(Value) >> 16) & 0xFFu)
#define DWM_PROGRESSIVE_TOP           0u
#define DWM_PROGRESSIVE_BOTTOM        1u
#define DWM_PROP_WINDOW_CORNER_PREFERENCE L"LiberNT.Dwm.WindowCornerPreference"
#define DWM_PROP_THEMED_FRAME         L"LiberNT.Dwm.ThemedFrame"
#define DWM_PROP_RESIZE_ONLY_FRAME    L"LiberNT.Dwm.ResizeOnlyFrame"
#define DWM_PROP_NC_RENDERING_POLICY  L"LiberNT.Dwm.NcRenderingPolicy"
#define DWM_PROP_TRANSITION           L"LiberNT.Dwm.Transition"
#define DWM_PROP_TRANSITION_FROM_LT   L"LiberNT.Dwm.TransitionFromLT"
#define DWM_PROP_TRANSITION_FROM_RB   L"LiberNT.Dwm.TransitionFromRB"
#define DWM_TRANSITION_UNIT_MS        5u
#define DWM_TRANSITION_PACK(Seq, FromAlpha, ToAlpha, Ms) \
    ((((ULONG)(Seq) & 0xFFu) << 24) | \
     ((((ULONG)(Ms) / DWM_TRANSITION_UNIT_MS) & 0xFFu) << 16) | \
     (((ULONG)(ToAlpha) & 0xFFu) << 8) | ((ULONG)(FromAlpha) & 0xFFu))
#define DWM_PROP_TRANSITION_CURVE     L"LiberNT.Dwm.TransitionCurve"
#define DWM_PROP_TRANSITION_PROGRESS  L"LiberNT.Dwm.TransitionProgress"
#define DWM_PROP_OPEN_TRANSITION      L"LiberNT.Dwm.OpenTransition"
#define DWM_PROP_COMPOSITION_HOLD     L"LiberNT.Dwm.CompositionHold"
/* The taskbar's own hold: ending it leaves the hold of a theme change in place */
#define DWM_PROP_SHELL_HOLD           L"LiberNT.Dwm.ShellHold"
#define DWM_COMPOSITION_HOLD_MS       5000u
/* On the desktop window: how long window, menu and flyout animations take, in percent of their own duration */
#define DWM_PROP_ANIMATION_SCALE      L"LiberNT.Dwm.AnimationScale"
#define DWM_ANIMATION_SCALE_MIN       25u
#define DWM_ANIMATION_SCALE_MAX       200u

static __inline LONGLONG
DwmScaleAnimation(LONGLONG Duration, ULONG_PTR Percent)
{
    if (Percent < DWM_ANIMATION_SCALE_MIN || Percent > DWM_ANIMATION_SCALE_MAX)
        return Duration;
    return Duration * (LONGLONG)Percent / 100;
}

static __inline ULONG
DwmScaleTransitionUnits(ULONG Units, ULONG_PTR Percent)
{
    LONGLONG Scaled = DwmScaleAnimation(Units, Percent);

    return Scaled > 0xFF ? 0xFFu : Scaled == 0 && Units != 0 ? 1u : (ULONG)Scaled;
}

/* On the desktop window: DWM_BLUR_SCALE(percent) of every theme glass and material blur, absent = 100 */
#define DWM_PROP_BLUR_SCALE           L"LiberNT.Dwm.BlurScale"
#define DWM_BLUR_SCALE_MAX            200u
#define DWM_BLUR_SCALE(Percent)       ((ULONG_PTR)(Percent) + 1u)

static __inline ULONG
DwmScaleBlur(ULONG Radius, ULONG_PTR Scale)
{
    if (Scale == 0 || Scale > DWM_BLUR_SCALE(DWM_BLUR_SCALE_MAX))
        return Radius;
    return (ULONG)(Radius * (Scale - 1) / 100);
}

#define DWM_PROP_WALLPAPER_DIM        L"LiberNT.Dwm.WallpaperDim"
/* On the desktop window: theme glass blurs only the backdrop under its window, mirrored at the edges, as CSS does */
#define DWM_PROP_GLASS_CLIP           L"LiberNT.Dwm.GlassClip"
#define DWM_PROP_CLOSE_TRANSITION     L"LiberNT.Dwm.CloseTransition"
#define DWM_PROP_CLOSE_TRANSITION_CURVE L"LiberNT.Dwm.CloseTransitionCurve"
#define DWM_PROP_CLOSE_TRANSITION_PROGRESS L"LiberNT.Dwm.CloseTransitionProgress"
/* On a window: DWMWA_TRANSITIONS_FORCEDISABLED, non-zero = no transition */
#define DWM_PROP_TRANSITIONS_DISABLED L"LiberNT.Dwm.TransitionsDisabled"
#define DWM_PROP_OPEN_TRANSITION_CURVE L"LiberNT.Dwm.OpenTransitionCurve"
#define DWM_TRANSITION_CURVE(X1, Y1, X2, Y2) \
    ((((ULONG)(X1) & 0xFFu) << 24) | (((ULONG)(Y1) & 0xFFu) << 16) | (((ULONG)(X2) & 0xFFu) << 8) | ((ULONG)(Y2) & 0xFFu))
#define DWM_OPEN_TRANSITION_PACK(ScaleMilli, Ms) \
    (((ULONG)(ScaleMilli) & 0x3FFu) | ((((ULONG)(Ms) / DWM_TRANSITION_UNIT_MS) & 0xFFu) << 10))
#define DWM_PROP_MENU_TRANSITION      L"LiberNT.Dwm.MenuTransition"
#define DWM_PROP_MENU_TRANSITION_CURVE L"LiberNT.Dwm.MenuTransitionCurve"
#define DWM_MENU_TRANSITION_PACK(ScaleMilli, Ms, OffsetY) \
    (DWM_OPEN_TRANSITION_PACK(ScaleMilli, Ms) | ((((ULONG)(LONG)(OffsetY)) & 0xFFu) << 18))
#define DWM_TRANSITION_POINT(x, y) \
    ((((ULONG)((LONG)(x) + 0x8000)) & 0xFFFFu) | \
     ((((ULONG)((LONG)(y) + 0x8000)) & 0xFFFFu) << 16))
#define DWM_PROP_GPU_OUTPUT           L"LiberNT.Dwm.GpuOutput"
/* Set by win32k on a window that mixes GDI drawing with presents: DWM_DX_SURFACE_DIRECT asks for the next frame */
#define DWM_PROP_DIRECT_PRESENT       L"LiberNT.Dwm.DirectPresent"
#define DWM_DX_SURFACE_DIRECT  14u
/* Presents that go into the window after GDI drew over a frame, and after it did so again within that many */
#define DWM_DX_DIRECT_PRESENTS 8
#define DWM_DX_DIRECT_REPEAT   128

/* Values intentionally match DWM_SYSTEMBACKDROP_TYPE in dwmapi.h. */
#define DWM_BACKDROP_NONE       1u
#define DWM_BACKDROP_MAIN       2u
#define DWM_BACKDROP_TRANSIENT  3u
#define DWM_BACKDROP_TABBED     4u

#define DWM_CORNER_DEFAULT      0u
#define DWM_CORNER_DONOTROUND   1u
#define DWM_CORNER_ROUND        2u
#define DWM_CORNER_ROUNDSMALL   3u

#define DWM_NC_RENDERING_DISABLED   1u

#define DWM_CORNER_RADIUS_96        7u
#define DWM_CORNER_RADIUS_SMALL_96  4u
#define DWM_CORNER_RADIUS_MAX       64u

/* Theme glass: the backdrop blurred by a Gaussian of Blur96 pixels at 96 DPI and saturated like CSS saturate(), in
 * percent, without noise; the material colour, opacity and region still come from the other backdrop properties */
#define DWM_BACKDROP_GLASS(Blur96, Saturation100) \
    ((ULONG)(((ULONG)(Saturation100) << 16) | ((ULONG)(Blur96) & 0xFFFFu)))
#define DWM_BACKDROP_GLASS_BLUR(Glass)       ((ULONG)(Glass) & 0xFFFFu)
#define DWM_BACKDROP_GLASS_SATURATION(Glass) ((ULONG)(Glass) >> 16)

#define DWM_CAPTION_BUTTON_CLOSE    0u
#define DWM_CAPTION_BUTTON_MAXIMIZE 1u
#define DWM_CAPTION_BUTTON_MINIMIZE 2u
#define DWM_CAPTION_BUTTONS         3u

#define DWM_CAPTION_STATE_HOT(Button)      (1u << (Button))
#define DWM_CAPTION_STATE_PRESSED(Button)  (1u << ((Button) + 3))
#define DWM_CAPTION_STATE_DISABLED(Button) (1u << ((Button) + 6))
#define DWM_CAPTION_STATE_RESTORE          0x00000200u
#define DWM_CAPTION_STATE_TOOLWINDOW       0x00000400u
#define DWM_CAPTION_STATE_RIGHT(Button)    (1u << ((Button) + 11))
#define DWM_CAPTION_STATE_VALID            0x80000000u

#define DWM_BACKDROP_REGION_NONCLIENT 1u
#define DWM_BACKDROP_REGION_WINDOW    2u
#define DWM_MATERIAL_TINT_BAND 48u

#define DWM_COLOR_DEFAULT      0xFFFFFFFFu
#define DWM_COLOR_NONE         0xFFFFFFFEu
#define DWM_COLOR_IS_SET(Color) ((Color) < DWM_COLOR_NONE)
#define DWM_COLOR_PROP_RGB_BIT 0x01000000u

#define DWM_CHROME_HAS_BORDER     0x00000001u
#define DWM_CHROME_HAS_CAPTION    0x00000002u
#define DWM_CHROME_NO_REDIRECTION 0x00000004u
#define DWM_CHROME_SYSMENU        0x00000008u
#define DWM_CHROME_TOOLWINDOW     0x00000010u
#define DWM_CHROME_RTL_LAYOUT     0x00000020u
#define DWM_CHROME_MAXIMIZED      0x00000040u
#define DWM_CHROME_THEMED         0x00000080u
#define DWM_CHROME_KEEP_RESIZE_BORDERS 0x00000100u
#define DWM_CHROME_DWM_CAPTION    0x00000200u
#define DWM_CHROME_CLASSIC        0x00000400u
#define DWM_CHROME_DWM_FRAME      0x00000800u
#define DWM_CHROME_OPAQUE_PAINT   0x00001000u /* see DWM_PROP_OPAQUE_FRAME_PAINT */

#define DWM_ANIM_MINIMIZE 1u
#define DWM_ANIM_RESTORE  2u
#define DWM_ANIM_MOVE     3u
#define DWM_ANIM_MAXIMIZE 4u

/* DwmEnableBlurBehindWindow state carried to the user-mode compositor. */
#define DWM_BLUR_ENABLE                  0x00000001u
#define DWM_BLUR_REGION_ENTIRE_WINDOW    0x00000002u
#define DWM_BLUR_TRANSITION_ON_MAXIMIZED 0x00000004u
/* Compositor-local preference; does not change application pixel alpha. */
#define DWM_BLUR_DISABLE_FILTER          0x00000008u
#define DWM_BLUR_BACKGROUND_EFFECT       0x00000010u
#define DWM_BLUR_PROGRESSIVE             0x00000020u
/* Compositor-local: the glass blur reads nothing outside its window. */
#define DWM_BLUR_INSIDE_WINDOW           0x00000040u
#define DWM_BLUR_REQUEST_ENABLE          0x00000001u
#define DWM_BLUR_REQUEST_REGION          0x00000002u
#define DWM_BLUR_REQUEST_TRANSITION      0x00000004u
#define DWM_BLUR_REQUEST_VALID_FLAGS     0x00000007u
#define DWM_MAX_BLUR_RECTS               4096u
#define DWM_MAX_SHAPE_RECTS              4096u
#define DWM_MAX_NC_EXTEND                4096u

#define DWM_MAX_DX_DIRTY_RECTS 8u

typedef struct _DWM_DX_DIRTY
{
    ULONG Count;
    RECTL Rects[DWM_MAX_DX_DIRTY_RECTS];
} DWM_DX_DIRTY, *PDWM_DX_DIRTY;

static __inline LONGLONG
DwmDxDirtyUnionArea(const RECTL *A, const RECTL *B, RECTL *Union)
{
    Union->left = A->left < B->left ? A->left : B->left;
    Union->top = A->top < B->top ? A->top : B->top;
    Union->right = A->right > B->right ? A->right : B->right;
    Union->bottom = A->bottom > B->bottom ? A->bottom : B->bottom;
    return ((LONGLONG)Union->right - Union->left) * ((LONGLONG)Union->bottom - Union->top);
}

static __inline void
DwmDxDirtyAdd(PDWM_DX_DIRTY Dirty, const RECTL *Rect)
{
    RECTL Added = *Rect, Union;

    for (;;)
    {
        LONGLONG Area = DwmDxDirtyUnionArea(&Added, &Added, &Union), Least = 0;
        ULONG Index, Best = 0;

        for (Index = 0; Index < Dirty->Count; ++Index)
        {
            RECTL Other;
            LONGLONG Waste = DwmDxDirtyUnionArea(&Added, &Dirty->Rects[Index], &Other) - Area -
                             DwmDxDirtyUnionArea(&Dirty->Rects[Index], &Dirty->Rects[Index], &Union);

            if (Index == 0 || Waste < Least)
            {
                Least = Waste;
                Best = Index;
            }
        }
        if (Dirty->Count == 0 || (Least > 0 && Dirty->Count < DWM_MAX_DX_DIRTY_RECTS))
        {
            Dirty->Rects[Dirty->Count++] = Added;
            return;
        }
        (void)DwmDxDirtyUnionArea(&Added, &Dirty->Rects[Best], &Union);
        Added = Union;
        Dirty->Rects[Best] = Dirty->Rects[--Dirty->Count];
    }
}

typedef struct _DWM_WIN
{
    LONG  x, y;          /* window top-left in screen coords    */
    LONG  cx, cy;        /* backing dimensions (== window size) */
    ULONG SurfaceId;     /* kernel surface slot                  */
    ULONG Generation;    /* bumps on recreate — remap the view  */
    ULONG Stride;        /* bytes per row (cx * 4, top-down)    */
    ULONG Damaged;       /* window changed since last frame     */
    ULONG Alpha;         /* constant alpha 0-255 (255 = opaque) */
    ULONG ColorKey;      /* BGRX colorkey when LWA_COLORKEY set */
    ULONG LayerFlags;    /* DWM_LWA_* | DWM_WINDOW_*              */
    ULONG DxGlobalShare; /* D3DKMT shared client surface, or 0   */
    ULONG DxGeneration;  /* changes when the shared resource does */
    LUID  DxAdapterLuid;
    ULONGLONG DxUpdateId;/* latest completed GPU update          */
    LONG  DxClientX;     /* client origin inside window backing  */
    LONG  DxClientY;
    ULONG DxWidth;
    ULONG DxHeight;
    ULONG DxPitch;
    ULONG DxFormat;
    ULONG BaseGlobalShare; /* CDD-owned window FRONT, or 0 for section fallback */
    ULONG BaseGeneration;  /* changes when the CDD resource is recreated        */
    ULONGLONG BaseUpdateId;/* changes after each completed BACK->FRONT copy     */
    ULONG BaseWidth;
    ULONG BaseHeight;
    ULONG BasePitch;
    ULONG BaseFormat;
    ULONG BlurFlags;
    ULONG BlurRectBase;  /* index in the frame's RECTL blur array */
    ULONG BlurRectCount;
    ULONG BackdropType;  /* DWM_BACKDROP_* material                    */
    ULONG BackdropOpacity; /* themed background opacity, 0..255       */
    ULONG BackdropColor; /* COLORREF identifying the background brush */
    ULONG BackdropColorization; /* optional second background brush   */
    ULONG BackdropRegion;/* DWM_BACKDROP_REGION_*                     */
    ULONG ContentBackdrop;
    ULONG BackdropNcExtend;
    ULONG BackdropNcExtendLeft;
    LONG  ClientX;
    LONG  ClientY;
    LONG  ClientWidth;
    LONG  ClientHeight;
    ULONG AnimFlags;
    LONG  AnimX, AnimY;
    LONG  AnimCx, AnimCy;
    ULONG CornerRadius;
    /* BaseDirtyRect describes the pixels changed from BasePreviousUpdateId
     * to BaseUpdateId, in backing coordinates. Consumers that missed that
     * predecessor must refresh the complete FRONT. These IDs also apply to
     * section-backed GDI surfaces; movement alone does not change them. */
    ULONGLONG BasePreviousUpdateId;
    RECTL BaseDirtyRect;
    RECTL DxClip;
    ULONG BackdropNcExtendRight;
    ULONG BackdropNcExtendBottom;
    RECTL CaptionButtons[DWM_CAPTION_BUTTONS];
    ULONG CaptionState;
    ULONG DxDrawWidth;
    ULONG DxDrawHeight;
    ULONG DxSourceX;
    ULONG DxSourceY;
    ULONG DxSourceWidth; /* top-left texels shown over the draw size */
    ULONG DxSourceHeight;
    ULONG DxRotation;    /* DXGI_MODE_ROTATION, or 0 */
    ULONG DxColorSpace;  /* DXGI_COLOR_SPACE_TYPE */
    LONG  ResizeBorderLeft;
    LONG  ResizeBorderRight;
    LONG  ResizeBorderBottom;
    LONG  ResizeBorderTop;
    LONG  SourceX;
    LONG  SourceY;
    ULONGLONG WindowHandle;
    ULONG DCompTargetFlags;
    ULONG ChromeFlags;
    ULONG CaptionColor;
    ULONG BorderColor;
    ULONG TextColor;
    ULONG TitleStamp;
    ULONGLONG IconHandle;
    ULONG ShapeRectBase;  /* index in the frame's RECTL shape array, window coordinates */
    ULONG ShapeRectCount;
    ULONG DxShownBase;    /* index in the frame's RECTL shape array, window coordinates */
    ULONG DxShownCount;
    ULONG BackdropGlass;  /* DWM_BACKDROP_GLASS, or 0 for the system material */
    ULONG ProgressiveBlur; /* DWM_BACKGROUND_EFFECT_PROGRESSIVE with DWM_BLUR_PROGRESSIVE */
    ULONG BaseClientWidth; /* logical client pixels in backing when DPI-virtualized, or 0 */
    ULONG BaseClientHeight;
    LONG  CaptionHeight;   /* top frame + caption bar height in physical px (excludes menu bar) */
    LONG  FrameBorderX;    /* outer left/right frame border thickness in physical px */
    LONG  FrameBorderY;    /* outer top/bottom frame border thickness in physical px */
    /* DxDirty is what changed in the client layer after DxPreviousUpdateId; 0 there means all of it */
    ULONGLONG DxPreviousUpdateId;
    DWM_DX_DIRTY DxDirty;
} DWM_WIN, *PDWM_WIN;

#define DWM_MAX_CLOSED_WINDOWS 4u

typedef struct _DWM_CLOSED_WINDOW
{
    ULONG SurfaceId;
    ULONG Generation;
    ULONG Transition;         /* DWM_OPEN_TRANSITION_PACK of the end scale and duration */
    ULONG Curve;              /* DWM_TRANSITION_CURVE, 0 = ease */
} DWM_CLOSED_WINDOW, *PDWM_CLOSED_WINDOW;

typedef struct _DWM_SHADOW_LAYER
{
    LONG OffsetY;             /* px at 96 DPI */
    ULONG Blur;               /* CSS blur radius in px at 96 DPI: Gaussian sigma = Blur / 2 */
    ULONG Alpha;              /* 0..255 */
} DWM_SHADOW_LAYER, *PDWM_SHADOW_LAYER;

#define DWM_MIRROR_POSSIBLE 0x1u /* dwm can mirror frames for screen reads */
#define DWM_MIRROR_NEEDED   0x2u /* the display cannot capture the desktop itself */

typedef struct _DWM_FRAME_HEADER
{
    ULONG Magic;         /* DWM_FRAME_MAGIC                          */
    ULONG BufBytes;      /* in : total size of this buffer          */
    ULONG ScreenW;       /* out                                     */
    ULONG ScreenH;       /* out                                     */
    ULONG Count;         /* out : DWM_WIN slots filled (<= MAX)     */
    ULONG FullDamage;    /* out : whole frame must be re-presented  */
    ULONG Dirty;         /* out : 0 = nothing changed, skip present */
    ULONG WinArrayBase;  /* out : byte offset of DWM_WIN[0]         */
    LONG  DmgL, DmgT;    /* out : changed-region union, screen px   */
    LONG  DmgR, DmgB;    /*       (present only this; empty if R<=L) */
    ULONG BlurRectArrayBase; /* out: byte offset of RECTL[0]          */
    ULONG BlurRectCount;     /* out: total blur rectangles in frame  */
    LONG  ContentL, ContentT; /* out: union of changed published     */
    LONG  ContentR, ContentB; /*      client pixels; no frame, shadow */
                              /*      or placement changed with them */
    ULONG PointerComposed;    /* in : dwm draws the pointer: wake it on changes */
    LONG  PointerX, PointerY; /* out: hot spot position, screen px   */
    ULONG PointerStep;        /* out: frame of an animated cursor    */
    ULONGLONG PointerHandle;  /* out: HCURSOR, 0 = hidden            */
    ULONG ScreenMirror;       /* in : DWM_MIRROR_* */
    ULONG ScreenReadServed;   /* in : last request mirrored, 0 = none */
    ULONG ScreenReadRequest;  /* out: a screen read waits for a mirror */
    ULONG IdleRetryMs;
    ULONG DCompPending;
    ULONG ShapeRectArrayBase; /* out: byte offset of the shape RECTL[0] */
    ULONG ShapeRectCount;     /* out: total shape rectangles in frame */
    ULONG Held;               /* out: composition is held, present nothing and pull again after IdleRetryMs */
    ULONG CloseProgress;      /* out: DWM_PROP_CLOSE_TRANSITION_PROGRESS, 0 = the transitions follow the clock */
    ULONG ClosedCount;        /* out: windows hidden since the last frame that play the close transition */
    DWM_CLOSED_WINDOW Closed[DWM_MAX_CLOSED_WINDOWS];
    DWM_SHADOW_LAYER Shadow[4]; /* out: SPI_SETLNTWINDOWSHADOW active then inactive layers, all 0 = system shadow */
    ULONG GlassClip;          /* out: DWM_PROP_GLASS_CLIP is set on the desktop window */
    ULONGLONG ChromeRequest;
    ULONGLONG ChromeWindow;
    ULONG Displays;           /* out: displays the desktop is on, each of a duplicated group */
    ULONG ChromeContent;      /* out: DWM_READ_* parts that ChromeRequest wants besides the frame */
    ULONG CaptureStamp;       /* out: changes when a window becomes excluded from capture, 0 = the frame has none */
    ULONG PointerSoftware;    /* out: draw the pointer into frames even with a hardware pointer */
    ULONG FlipWindow;         /* out: 1 + the DWM_WIN that alone covers the monitor below, 0 = none */
    ULONG FlipDirect;         /* out: a window outside this frame is shown on the monitor below without dwm */
    LONG  FlipL, FlipT;       /* out: that monitor, screen px */
    LONG  FlipR, FlipB;
    ULONG Turns;              /* out: the DMDO_ value of each of Displays, two bits each */
} DWM_FRAME_HEADER, *PDWM_FRAME_HEADER;

#define DWM_DEFERRED_RETRY_MS 200

/* DwmEnableBlurBehindWindow exchange. The HRGN is consumed synchronously in
 * the caller's GDI handle table and copied into kernel-owned window state. */
typedef struct _DWM_BLUR_REQUEST
{
    ULONG StructSize;
    ULONG Flags;         /* DWM_BB_*: only bits 0..2 are accepted */
    ULONGLONG Window;
    ULONGLONG Region;
    ULONG Enable;
    ULONG TransitionOnMaximized;
} DWM_BLUR_REQUEST, *PDWM_BLUR_REQUEST;

/* DWMOPENSURFACE exchange: dwm names a surface from the frame metadata; the
 * kernel opens a read-only section handle for it in dwm's process. */
typedef struct _DWM_OPEN_SURFACE
{
    ULONG  SurfaceId;    /* in  : from DWM_WIN                     */
    ULONG  Generation;   /* in  : must match the current surface   */
    HANDLE hSection;     /* out : SECTION_MAP_READ handle          */
} DWM_OPEN_SURFACE, *PDWM_OPEN_SURFACE;

/* DWMATTACH exchange. On attach the kernel returns a damage event in the
 * caller's handle table. hVblank is retained for compatibility with older
 * ReactOS dwm binaries and is always NULL. */
typedef struct _DWM_ATTACH
{
    ULONG  Attach;       /* in  : 1 attach, 0 detach               */
    HANDLE hWake;        /* out : damage wake event                */
    HANDLE hVblank;      /* out : reserved, always NULL            */
} DWM_ATTACH, *PDWM_ATTACH;

/* Registers, per output, the monitor-sized swapchain whose completed GPU
 * allocations the attached compositor is allowed to flip directly to the
 * VidPn source scanning that monitor out. Output 0 is the primary monitor.
 * A zero Window unregisters the output. */
#define DWM_MAX_GPU_OUTPUTS 4

typedef struct _DWM_GPU_OUTPUT
{
    ULONG StructSize;
    ULONG Output;
    ULONGLONG Window;
    ULONG Width;
    ULONG Height;
    WCHAR Device[32];
} DWM_GPU_OUTPUT, *PDWM_GPU_OUTPUT;

/* Version 1 also serves as runtime-private metadata for a linear D3DKMT
 * shared resource. Version 2 describes a native GPU texture for publication
 * only: its layout is opaque, Pitch must be zero, and the compositor validates
 * the actual texture descriptor through the owning graphics runtime. */
#define DWM_DX_SURFACE_INFO_MAGIC   0x53585744u /* 'DWXS' */
#define DWM_DX_SURFACE_INFO_VERSION 1u
#define DWM_DX_SURFACE_INFO_VERSION_GPU 2u
#define DWM_DX_FORMAT_B8G8R8A8_UNORM 87u
#define DWM_DX_FORMAT_R8G8B8A8_UNORM 28u
#define DWM_DX_FORMAT_R10G10B10A2_UNORM 24u
#define DWM_DX_FORMAT_R16G16B16A16_FLOAT 10u

typedef struct _DWM_DX_SHARED_SURFACE_INFO
{
    ULONG Magic;
    ULONG Version;
    ULONG Width;
    ULONG Height;
    ULONG Pitch;
    ULONG Format;
} DWM_DX_SHARED_SURFACE_INFO, *PDWM_DX_SHARED_SURFACE_INFO;

#define DWM_DX_SURFACE_REGISTER  1u
#define DWM_DX_SURFACE_ISSUE     2u
#define DWM_DX_SURFACE_UPDATE    3u
#define DWM_DX_SURFACE_CONSUMED  4u
#define DWM_DX_SURFACE_ISSUE_GDI 5u
#define DWM_DX_SURFACE_CANCEL_GDI 6u
#define DWM_DX_SURFACE_PUBLISH    7u
#define DWM_DX_SURFACE_UNREGISTER 8u
#define DWM_DX_SURFACE_RELEASE    9u
#define DWM_DX_SURFACE_PLACE      10u
#define DWM_DX_SURFACE_UPDATE_GDI 11u
#define DWM_DX_SURFACE_IDLE       12u
#define DWM_DX_SURFACE_RESERVE    13u /* fails when a child window can get no surface */

#define DWM_DX_REDIRECTION_GDI_SURFACE 0x00000010u
#define DWM_DX_ISSUE_GDI_SYSTEM_MEMORY 0x00000020u

#define DWM_DX_PUBLISH_PREMULTIPLIED 0x00000001u
#define DWM_DX_PUBLISH_RETAINED      0x00000002u
/* The retained buffer can also be scanned out as an overlay plane. */
#define DWM_DX_PUBLISH_SCANOUT       0x00000004u
#define DWM_DX_PUBLISH_LAYER         0x00000008u
/* SourceWidth x SourceHeight at the texture origin is stretched over the client. */
#define DWM_DX_PUBLISH_SOURCE_REGION 0x00000010u
/* A flip chain: a hidden window keeps the frame and shows it once it is visible. */
#define DWM_DX_PUBLISH_FLIP          0x00000020u
/* GlobalShare holds the producer's NT handle to an NT-shared resource. */
#define DWM_DX_PUBLISH_NT_HANDLE     0x00000040u
/* The texels keep their size at the top left of the client; the bottom right texel fills the rest. */
#define DWM_DX_PUBLISH_UNSCALED      0x00000080u

/* DXGI_MODE_ROTATION */
#define DWM_DX_ROTATION_IDENTITY 1u
#define DWM_DX_ROTATION_270      4u

/* The DXGI_COLOR_SPACE_TYPE values that a window can show for a buffer format. */
static __inline BOOLEAN
DwmDxColorSpaceSupported(ULONG Format, ULONG ColorSpace)
{
    if (Format == 10u /* DWM_DX_FORMAT_R16G16B16A16_FLOAT */)
        return ColorSpace == 1;
    return ColorSpace == 0 || ColorSpace == 2 || ColorSpace == 3 || ColorSpace == 12 || ColorSpace == 14 ||
           ColorSpace == 17 || ColorSpace == 20 || ColorSpace == 21;
}

#define DWM_DX_UPDATE_PREMULTIPLIED 0x00000100u
#define DWM_DX_UPDATE_CANCEL     0x80000000u

/* Fixed-width NtUser exchange used by dwmapi, OpenGL32 and dwm.exe. Window is
 * a zero-extended HWND so the structure has one layout for native and WOW64
 * clients. Producer actions are restricted to the window owner; CONSUMED is
 * restricted to the attached compositor. PUBLISH atomically registers a
 * completed native GPU texture and issues/publishes its update. Its manual
 * reset ReadyEvent remains clear until DWM has finished copying that texture;
 * neither replacement nor UNREGISTER may retire an unconsumed publication.
 * The producer must finish GPU writes before PUBLISH and keep its resource
 * alive and unchanged until consumption. UpdateRect is the complete client
 * rectangle. A producer that knows which pixels differ from its previous
 * publication passes them in Dirty, and that publication's id in UpdateId;
 * without either, or when another publication came between, all of them do.
 *
 * A RETAINED publication comes from a producer that owns other buffers. The
 * compositor samples it directly and owns it from the GETFRAME that reports
 * it; CONSUMED then only acknowledges the frame. The compositor RELEASEs it
 * after a later GETFRAME reports a newer frame of that surface, and calls
 * GETFRAME only once its GPU reads of earlier frames are complete. Window
 * teardown releases it too, but a delivered SCANOUT frame can be on the
 * display: after a teardown only RELEASE, IDLE or the compositor's exit
 * releases it. RELEASE sets the ReadyEvent. A newer retained
 * publication supersedes one no GETFRAME reported yet, releasing it at once.
 * IDLE says that the compositor finished reading a retained frame and reads it
 * again only if a later GETFRAME reports it: the next publication releases it
 * at once too, so a producer does not wait for the display to refresh. */
typedef struct _DWM_DX_SURFACE_EXCHANGE
{
    ULONG StructSize;
    ULONG Action;
    ULONGLONG Window;
    LUID AdapterLuid;
    ULONG GlobalShare;
    ULONG SurfaceId;
    ULONG Generation;
    ULONG Flags;
    DWM_DX_SHARED_SURFACE_INFO Info;
    ULONGLONG ReadyEvent;
    ULONGLONG UpdateId;
    RECTL UpdateRect;
    LONG LayerOffsetX;
    LONG LayerOffsetY;
    RECTL LayerClip;
    ULONG SourceX;
    ULONG SourceY;
    ULONG SourceWidth;
    ULONG SourceHeight;
    ULONG Rotation;   /* DXGI_MODE_ROTATION */
    ULONG ColorSpace; /* DXGI_COLOR_SPACE_TYPE */
    DWM_DX_DIRTY Dirty; /* PUBLISH: in pixels of the shared texture */
} DWM_DX_SURFACE_EXCHANGE, *PDWM_DX_SURFACE_EXCHANGE;

#define DWM_DCOMP_OP_WAIT_CHANNEL     1u
#define DWM_DCOMP_OP_BIND_TARGET      2u
#define DWM_DCOMP_OP_UNBIND_TARGET    3u
#define DWM_DCOMP_OP_SURFACE_CREATE   4u
#define DWM_DCOMP_OP_SURFACE_DESTROY  5u
#define DWM_DCOMP_OP_SURFACE_PUBLISH  6u
#define DWM_DCOMP_OP_SURFACE_RELEASE  7u
#define DWM_DCOMP_OP_PULL_BATCHES     8u
#define DWM_DCOMP_OP_COMPLETE_BATCHES 9u
#define DWM_DCOMP_OP_SURFACE_OPEN     10u
#define DWM_DCOMP_OP_SET_INPUT_REGIONS 11u

#define DWM_DCOMP_SURFACE_PREMULTIPLIED  0x00000001u
#define DWM_DCOMP_SURFACE_RETAINED       0x00000002u
#define DWM_DCOMP_SURFACE_DESTROYED      0x00000004u
#define DWM_DCOMP_SURFACE_STRAIGHT_ALPHA 0x00000008u
#define DWM_DCOMP_SURFACE_CLEAR          0x00000010u
/* GlobalShare holds the producer's NT handle to an NT-shared resource. */
#define DWM_DCOMP_SURFACE_NT_HANDLE      0x00000020u

typedef struct _DWM_DCOMP_EXCHANGE
{
    ULONG StructSize;
    ULONG Op;
    ULONG ChannelId;
    ULONG CommitId;
    ULONG Flags;
    ULONG BindingId;
    ULONGLONG Window;
    ULONGLONG SurfaceToken;
    LUID AdapterLuid;
    ULONG GlobalShare;
    ULONG Generation;
    ULONGLONG UpdateId;
    ULONGLONG ReadyEvent;
    DWM_DX_SHARED_SURFACE_INFO Info;
    ULONGLONG Buffer;
    ULONG BufferBytes;
    ULONG BytesWritten;
    ULONGLONG BatchSeq;
    ULONG HasMore;
    ULONG TimeoutMs;
    ULONG SourceWidth; /* top-left texels the surface shows, 0 for all */
    ULONG SourceHeight;
} DWM_DCOMP_EXCHANGE, *PDWM_DCOMP_EXCHANGE;

#define DWM_DCOMP_INPUT_MAX_REGIONS 4096u
#define DWM_DCOMP_INPUT_MAX_POINTS  32u
#define DWM_DCOMP_INPUT_SCALE       256

/* A convex polygon, clockwise, in 1/256 pixels of the client area of Window. SET_INPUT_REGIONS
 * passes all of them in Buffer, topmost first. Sink is the value of DCompMilSetInputSink, 0 for
 * a visual that takes no input but hides what is below it. Transform holds the bits of a 4x4
 * float matrix from the visual with the sink to the client area. */
typedef struct _DWM_DCOMP_INPUT_REGION
{
    ULONGLONG Window;
    ULONGLONG Sink;
    ULONG Topmost;
    ULONG PointCount;
    POINTL Points[DWM_DCOMP_INPUT_MAX_POINTS];
    ULONG Transform[16];
} DWM_DCOMP_INPUT_REGION, *PDWM_DCOMP_INPUT_REGION;

#define DWM_DCOMP_RECORD_BATCH_OPEN      1u
#define DWM_DCOMP_RECORD_BATCH_CLOSE     2u
#define DWM_DCOMP_RECORD_BATCH_COMMANDS  3u
#define DWM_DCOMP_RECORD_SURFACE_UPDATE  4u
#define DWM_DCOMP_RECORD_TARGET_DETACHED 5u

typedef struct _DWM_DCOMP_RECORD_HEADER
{
    ULONG Type;
    ULONG ByteCount;
    ULONG ChannelId;
    ULONG CommitId;
    ULONGLONG Sequence;
} DWM_DCOMP_RECORD_HEADER, *PDWM_DCOMP_RECORD_HEADER;

typedef struct _DWM_DCOMP_SURFACE_UPDATE_RECORD
{
    ULONGLONG SurfaceToken;
    LUID AdapterLuid;
    ULONG GlobalShare;
    ULONG Generation;
    ULONGLONG UpdateId;
    ULONG Width;
    ULONG Height;
    ULONG Format;
    ULONG Flags;
    ULONG SourceWidth;
    ULONG SourceHeight;
} DWM_DCOMP_SURFACE_UPDATE_RECORD, *PDWM_DCOMP_SURFACE_UPDATE_RECORD;

typedef struct _DWM_DCOMP_TARGET_DETACHED_RECORD
{
    ULONGLONG Window;
    ULONG BindingId;
    ULONG Topmost;
} DWM_DCOMP_TARGET_DETACHED_RECORD, *PDWM_DCOMP_TARGET_DETACHED_RECORD;

#pragma pack(pop)

/* Fixed layout: window descriptors followed by bounded variable region data;
 * pixels continue to live in the per-window sections. */
#define DWM_WINARRAY_BASE  ((ULONG)sizeof(DWM_FRAME_HEADER))
#define DWM_BLURRECTARRAY_BASE \
    (DWM_WINARRAY_BASE + DWM_MAX_WINDOWS * (ULONG)sizeof(DWM_WIN))
#define DWM_SHAPERECTARRAY_BASE \
    (DWM_BLURRECTARRAY_BASE + DWM_MAX_BLUR_RECTS * (ULONG)sizeof(RECTL))
#define DWM_FRAME_BYTES \
    (DWM_SHAPERECTARRAY_BASE + DWM_MAX_SHAPE_RECTS * (ULONG)sizeof(RECTL))
