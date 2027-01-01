/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The redirection bitmaps of top-level windows and the attached compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "gdi/gdip.h"
#include <libernt/dwmframe.h>
#include <libernt/dwmflip.h>
#include <libernt/displayrotate.h>
#include "../include/w32kdwm.h"

#define W32K_DX_LAYER_COORDINATE_LIMIT 0x1000000
#define W32K_DX_LAYER_DIMENSION_LIMIT 16384
#define W32K_DX_MAX_PUBLICATIONS (2 * DWM_MAX_SURFACES)
#define W32K_HOLD_RETRY_MS 4
/* How long the screen waits for a window that has not finished painting */
#define W32K_HELD_PICTURE_TIME 10000000LL
/* How long a WM_PAINT that drew nothing waits for a program that draws from another thread */
#define W32K_LATE_CONTENT_TIME 1000000LL
#define W32K_FIRST_DRAW_MS 100
#define W32K_MAX_CHILD_FRAMES (DWM_MAX_WINDOWS - DWM_MAX_TOP_LEVEL_WINDOWS)

C_ASSERT(W32K_MAX_CHILD_FRAMES + 2 * DWM_MAX_TOP_LEVEL_WINDOWS <= DWM_MAX_SURFACES);

typedef struct _W32K_DX_PUBLICATION
{
    LIST_ENTRY Link;
    PKEVENT ReadyEvent;
    /* The buffers of the swap chain when the display can show them as they are */
    RXGK_PRIMARY_SET Primaries;
    ULONG SurfaceId;
    ULONG Generation;
    ULONGLONG UpdateId;
    ULONGLONG Published;
    BOOLEAN Retained;
    BOOLEAN Scanout;
    BOOLEAN Delivered;
    BOOLEAN Idle;
    BOOLEAN Retired;
} W32K_DX_PUBLICATION, *PW32K_DX_PUBLICATION;

typedef struct _W32K_DX_SURFACE
{
    ULONGLONG Window;
    PEPROCESS Producer;
    LUID AdapterLuid;
    ULONG GlobalShare;
    ULONG Generation;
    ULONG Flags;
    DWM_DX_SHARED_SURFACE_INFO Info;
    PKEVENT ReadyEvent;
    ULONGLONG IssuedUpdateId;
    ULONGLONG PublishedUpdateId;
    ULONGLONG ConsumedUpdateId;
    PW32K_DX_PUBLICATION Publication;
    ULONG SourceX;
    ULONG SourceY;
    ULONG SourceWidth;
    ULONG SourceHeight;
    /* The size of the window when the frame came, in the pixels of the display */
    LONG DrawWidth;
    LONG DrawHeight;
    ULONG Rotation;
    ULONG ColorSpace;
    /* What changed after the frame the compositor acknowledged, and after the frame it was given last; an id of 0: not known */
    ULONGLONG AcceptedUpdateId;
    ULONGLONG FrameUpdateId;
    DWM_DX_DIRTY Dirty;
    DWM_DX_DIRTY FrameDirty;
    LONG LayerX;
    LONG LayerY;
    RECTL LayerClip;
    /* The last frame that the bitmap of the window holds, below what GDI drew since: it is no layer of its own then */
    ULONGLONG MergedUpdateId;
    /* The presents that still go into the bitmap, what a drawing over the frame sets that to, and who draws one now */
    volatile LONG DirectPresents;
    LONG DirectLinger;
    PKTHREAD DirectWriter;
} W32K_DX_SURFACE, *PW32K_DX_SURFACE;

typedef struct _W32K_DWM_BLUR
{
    ULONG Flags;
    BOOLEAN Region;
    ULONG Count;
    PRECT Rects;
    RECT Bounds;
} W32K_DWM_BLUR, *PW32K_DWM_BLUR;

/* How a window goes from one place or opacity to another on the screen, while its own place is already the new one */
typedef struct _W32K_MOTION
{
    /* DWM_ANIM_*, or 0 */
    ULONG Kind;
    ULONG Curve;
    ULONGLONG Start;
    LONGLONG Duration;
    RECTL From;
    RECTL To;
    RECTL Damage;
    RECTL MinimizeRect;
    /* Where a window that is being minimized was, and the frame its client area showed */
    RECT WindowRect;
    RECT ClientRect;
    W32K_DX_SURFACE Frame;
    /* The number of the last fade a program asked for */
    ULONG Request;
    ULONG FromAlpha;
    ULONG ToAlpha;
    ULONG FadeCurve;
    ULONGLONG FadeStart;
    LONGLONG FadeDuration;
    LONG OffsetX;
    LONG OffsetY;
    RECTL FadeDamage;
    BOOLEAN Fading;
    /* The window has been on the screen since it was shown */
    BOOLEAN Opened;
    BOOLEAN Minimized;
    BOOLEAN Maximized;
} W32K_MOTION, *PW32K_MOTION;

/* The last picture of a window that got another size: the screen keeps it until the window has painted the new one */
typedef struct _W32K_HELD_PICTURE
{
    PVOID Section;
    ULONG Generation;
    ULONG Stride;
    LONG Width;
    LONG Height;
    ULONGLONG UpdateId;
    ULONGLONG PreviousUpdateId;
    RECTL Dirty;
    RECTL PublishedDirty;
    RECT WindowRect;
    RECT ClientRect;
    ULONGLONG Since;
    /* The window while it has the new bitmap */
    RECT NextWindow;
    RECT NextClient;
    /* The client area in the new bitmap, and whether anything was drawn there since; under the damage lock */
    RECTL Content;
    BOOLEAN ContentDrawn;
    /* Whether and when a WM_PAINT for the new size ended */
    BOOLEAN Painted;
    ULONGLONG PaintedAt;
} W32K_HELD_PICTURE, *PW32K_HELD_PICTURE;

struct _W32K_REDIRECTION
{
    LIST_ENTRY Link;
    PW32K_WINDOW Window;
    PW32K_SURFACE Surface;
    HSURF Handle;
    PVOID Section;
    LONG Width;
    LONG Height;
    ULONG Stride;
    ULONG SurfaceId;
    ULONG Generation;
    /* What the window paints for PrintWindow while its picture comes from UpdateLayeredWindow */
    PW32K_SURFACE PrintSurface;
    HSURF PrintHandle;
    PVOID PrintSection;
    RECTL Dirty;
    ULONGLONG UpdateId;
    ULONGLONG PreviousUpdateId;
    RECTL PublishedDirty;
    ULONG FrameSequence;
    BOOLEAN Shown;
    /* A program reads the frame of the window, which must not wait for a first drawing */
    BOOLEAN Revealed;
    ULONGLONG UndrawnSince;
    RECT ShownRect;
    RECT ShownClient;
    W32K_HELD_PICTURE Held;
    /* BeginPaint calls without their EndPaint, in the whole tree of the window */
    ULONG OpenPaints;
    ULONGLONG PaintSince;
    W32K_DX_SURFACE Dx;
    W32K_MOTION Motion;
    W32K_DWM_BLUR Blur;
    /* What the windows above the frame hide of it, 0 when they hide nothing */
    ULONGLONG ShownStamp;
    /* Where the last frame showed the layer of the client area */
    RECTL ShownLayer;
    RECTL ShownClip;
    BOOLEAN WholeDamaged;
    /* Only the pixels of that layer changed */
    BOOLEAN LayerDamaged;
    /* The entry holds the frame of a child window, and its bitmap if it is a layered one */
    BOOLEAN Child;
};

typedef struct _W32K_PRESENT_GATE
{
    LONG References;
    KEVENT Event;
    struct _W32K_PRESENT_GATE *Next;
} W32K_PRESENT_GATE, *PW32K_PRESENT_GATE;

typedef struct _W32K_GPU_OUTPUT_OWNER
{
    LUID AdapterLuid;
    ULONG VidPnSourceId;
    HANDLE ProcessId;
    ULONG_PTR Window;
    ULONGLONG Generation;
} W32K_GPU_OUTPUT_OWNER, *PW32K_GPU_OUTPUT_OWNER;

typedef struct _W32K_GPU_OUTPUT
{
    ULONG_PTR Window;
    ULONG Width;
    ULONG Height;
    /* The DMDO_ value of the display; Width and Height are those of the scanout */
    ULONG Turn;
    W32K_GPU_OUTPUT_OWNER Owner;
} W32K_GPU_OUTPUT, *PW32K_GPU_OUTPUT;

typedef enum _W32K_FLIP_PHASE
{
    W32kFlipComposed,
    W32kFlipCandidate,
    W32kFlipIndependent,
    W32kFlipLeaving
} W32K_FLIP_PHASE;

/* The window that covers a monitor alone: nominated by the compositor, then shown by the display itself */
typedef struct _W32K_FLIP_STATE
{
    W32K_FLIP_PHASE Phase;
    DWM_FLIP_STATS Stats;
    /* The number of the frame that offered the window, 0 when none waits for its present */
    ULONG Snapshot;
    ULONGLONG Window;
    ULONGLONG Update;
    ULONG Surface;
    ULONG Generation;
    BOOLEAN Nominated;
    BOOLEAN Beside;
    ULONG Output;
    RECT Monitor;
    /* When the grant was given with a newer frame waiting, which only the next direct frame replaces */
    ULONGLONG BehindSince;
    RXGK_PRIMARY_SET Refused;
    RXGK_FLIP_REQUEST Grant;
    W32K_GPU_OUTPUT Outputs[DWM_MAX_GPU_OUTPUTS];
} W32K_FLIP_STATE, *PW32K_FLIP_STATE;

/* The frame a picture shows and where in the window, UpdateId 0 without one */
typedef struct _W32K_FRAME_PLACE
{
    ULONGLONG UpdateId;
    ULONG Generation;
    RECTL Area;
} W32K_FRAME_PLACE, *PW32K_FRAME_PLACE;

/* What the compositor drew for one window, transparent where the bitmap of the window shows; the pixels never change
 * once the read is done */
typedef struct _W32K_WINDOW_PICTURE
{
    volatile LONG References;
    HWND Window;
    ULONG Width;
    ULONG Height;
    ULONG Content;
    W32K_FRAME_PLACE Frame;
    ULONGLONG ChildStamp;
    ULONGLONG LastRead;
    ULONG Merges;
    ULONG Pixels[ANYSIZE_ARRAY];
} W32K_WINDOW_PICTURE, *PW32K_WINDOW_PICTURE;

typedef struct _W32K_WINDOW_READ
{
    LIST_ENTRY Link;
    KEVENT Done;
    ULONGLONG Request;
    PW32K_WINDOW_PICTURE Picture;
    BOOLEAN Ready;
} W32K_WINDOW_READ, *PW32K_WINDOW_READ;

typedef struct _W32K_SCREEN_READ
{
    LIST_ENTRY Link;
    KEVENT Done;
    ULONG Request;
} W32K_SCREEN_READ, *PW32K_SCREEN_READ;

#define W32K_CLOCK_FRAMES 16

/* A frame of the compositor clock: when it started, when it should be shown and whether it was */
typedef struct _W32K_CLOCK_FRAME
{
    ULONGLONG FrameId;
    ULONGLONG Start;
    ULONGLONG Target;
    ULONGLONG Period;
    BOOLEAN Presented;
} W32K_CLOCK_FRAME, *PW32K_CLOCK_FRAME;

typedef struct _W32K_COMPOSE_SESSION
{
    PEPROCESS Compositor;
    PKEVENT Wake;
    ULONG_PTR DamageLock;
    BOOLEAN Damaged;
    BOOLEAN FullDamage;
    BOOLEAN Occluded;
    RECTL Damage;
    PW32K_PRESENT_GATE Gate;
    PW32K_PRESENT_GATE PulledGate;
    /* The compositor took a frame with something to draw and has not presented it yet; protected by DamageLock */
    BOOLEAN FramePulled;
    /* The compositor took composition content after a frame that had nothing to draw, and has not presented it yet;
     * protected by the user lock */
    BOOLEAN ContentTaken;
    LIST_ENTRY Redirections;
    PW32K_REDIRECTION Surfaces[DWM_MAX_SURFACES];
    LIST_ENTRY Publications;
    ULONG PublicationCount;
    ULONG NextGeneration;
    ULONGLONG NextUpdateId;
    ULONGLONG NextDxUpdateId;
    ULONG FrameSequence;
    SIZEL FrameScreen;
    ULONG FrameCount;
    ULONG FrameSurfaces[DWM_MAX_WINDOWS];
    ULONG FrameGenerations[DWM_MAX_WINDOWS];
    /* The bitmaps of the last frame stay until the next one: the compositor maps them after a window may be gone */
    PVOID FrameSections[DWM_MAX_WINDOWS];
    ULONG_PTR OutputLock;
    PKTHREAD OutputLockOwner;
    W32K_GPU_OUTPUT Outputs[DWM_MAX_GPU_OUTPUTS];
    ULONGLONG NextOutputGeneration;
    LIST_ENTRY Reads;
    ULONGLONG NextReadRequest;
    /* The last picture a DC read got; it is current while the compositor takes no newer frame */
    PW32K_WINDOW_PICTURE KeptPicture;
    BOOLEAN PictureCurrent;
    LIST_ENTRY ScreenReads;
    ULONG NextScreenRead;
    /* Answers to a request count once: when the compositor stored a copy for it, or gave up */
    ULONG ServedScreenRead;
    volatile LONG StoredScreenRead;
    ULONG MirrorFlags;
    BOOLEAN ScreenMirror;
    BOOLEAN MirrorCurrent;
    /* The copies for screen reads leave out the windows excluded from capture; CopyStamp tells which ones */
    BOOLEAN LeavesOut;
    ULONG CaptureStamp;
    volatile LONG CopyStamp;
    ULONG ClosedCount;
    DWM_CLOSED_WINDOW Closed[DWM_MAX_CLOSED_WINDOWS];
    /* The process that locked the screen updates, which are held until it unlocks them or ends */
    PEPROCESS UpdatesLocker;
    BOOLEAN KernelStarted;
    /* Signalled once the compositor redirects the windows, cleared when it goes */
    PKEVENT RedirectionStarted;
    PKEVENT RemoteOcclusion;
    /* The port the compositor registered for the session and the process that registered it */
    PVOID SessionPort;
    PEPROCESS SessionPortOwner;
    /* The compositor clock: each frame the compositor pulls is a tick, written under the damage lock */
    ULONGLONG ClockCreated;
    ULONGLONG ClockCompleted;
    ULONGLONG ClockLastPresent;
    ULONG ClockPresents;
    W32K_CLOCK_FRAME ClockFrames[W32K_CLOCK_FRAMES];
    PKEVENT ClockTick;
    ULONG ClockTargetDisplay;
    LUID ClockAdapterLuid;
    ULONG ClockSourceId;
    BOOLEAN ClockTargetKnown;
    BOOLEAN MmcssSession;
    W32K_FLIP_STATE Flip;
    /* The foreground window the last damage was added for */
    HWND Foreground;
    /* A frame that GDI may draw over was published once */
    volatile LONG FrameSeen;
    /* Counts the merges: a picture asked for before the last one can still show the merged frame */
    ULONG Merges;
} W32K_COMPOSE_SESSION, *PW32K_COMPOSE_SESSION;

PW32K_COMPOSE_SESSION W32kComposeState(VOID);
PKEVENT W32kComposeEventLocked(_Inout_ PKEVENT *Slot, _In_ BOOLEAN Signalled);
VOID W32kClockFrameStarted(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_PDEV Pdev);
VOID W32kClockFramePresented(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kLockDamage(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kUnlockDamage(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kAddDamageLocked(_Inout_ PW32K_COMPOSE_SESSION State, _In_opt_ const RECTL *Rect, _In_ BOOLEAN Full);
VOID W32kDeleteRedirection(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kParkRedirection(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kAdoptRedirections(_Inout_ PW32K_COMPOSE_SESSION State);
ULONG W32kNextRedirectionGeneration(_Inout_ PW32K_COMPOSE_SESSION State);
PW32K_REDIRECTION W32kGetCompositionEntry(_Inout_ PW32K_WINDOW TopLevel);
PW32K_REDIRECTION W32kGetChildFrameEntry(_Inout_ PW32K_WINDOW Window, _In_ PW32K_WINDOW TopLevel);
VOID W32kUpdateRedirectionParent(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
PW32K_REDIRECTION W32kNextChildFrame(_In_ PW32K_WINDOW TopLevel, _In_opt_ PW32K_REDIRECTION Previous);
BOOLEAN W32kMayAddChildFrame(_In_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW TopLevel);
VOID W32kFillChildFrame(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _In_ const DWM_WIN *Top, _Out_ PDWM_WIN Out);
BOOLEAN W32kFillFrameShown(_Inout_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects, _Inout_ PULONG ShapeCount);
VOID W32kFreeDxSurface(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
BOOLEAN W32kParkDxSurface(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kDrainDxPublications(_Inout_ PW32K_COMPOSE_SESSION State, _In_ BOOLEAN RetiredOnly);
BOOLEAN W32kHasDxContent(_In_ PW32K_REDIRECTION Redirection);
BOOLEAN W32kIsFrameMerged(_In_ const W32K_DX_SURFACE *Dx);
VOID W32kSetDirectPresents(_Inout_ PW32K_REDIRECTION Redirection, _In_ LONG Presents);
VOID W32kForgetMergedFrames(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW Window);
VOID W32kKeepMotionFrame(_Inout_ PW32K_REDIRECTION Redirection);
VOID W32kReleaseMotionFrame(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kFillFrameDx(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out);
NTSTATUS W32kDwmDxSurfaceRequest(_In_ PVOID User);
VOID W32kFreeDwmAttributes(_Inout_ PW32K_REDIRECTION Redirection);
VOID W32kFillFrameBlur(_In_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_BLUR_RECTS) PRECTL BlurRects, _Inout_ PULONG BlurCount);
NTSTATUS W32kDwmSetBlurRequest(_In_ PVOID User);
VOID W32kFillFrameShape(_In_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects, _Inout_ PULONG ShapeCount);
VOID W32kFillFrameAttributes(_In_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out);
BOOLEAN W32kCompositionHeld(_In_ PW32K_WINDOW Desktop);
VOID W32kDxDrawnArea(_In_ PW32K_REDIRECTION Redirection, _In_ PW32K_WINDOW TopLevel, _Out_ PRECTL Area);

/* winread.c */
VOID W32kFillFrameRead(_In_ PW32K_COMPOSE_SESSION State, _Inout_ PDWM_FRAME_HEADER Frame);
VOID W32kFailWindowReads(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kWakeForRead(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kPictureFrameBuilt(_Inout_ PW32K_COMPOSE_SESSION State, _In_ BOOLEAN Dirty);
VOID W32kDropPicture(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW Window);
VOID W32kTakeScreenReadInput(_Inout_ PW32K_COMPOSE_SESSION State, _In_ ULONG MirrorFlags, _In_ ULONG Served);
VOID W32kSetCopyLeavesOut(_Inout_ PW32K_COMPOSE_SESSION State, _In_ BOOLEAN Excluded);
VOID W32kFillFrameScreenRead(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PDWM_FRAME_HEADER Frame);
VOID W32kFailScreenReads(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kDiscardScreenCopy(_Inout_ PW32K_COMPOSE_SESSION State);
NTSTATUS W32kWaitForComposedScreen(_In_opt_ PLARGE_INTEGER Timeout);
NTSTATUS W32kDwmChromeRequest(_In_ PVOID User);
NTSTATUS W32kDwmCloakRequest(_In_ HWND Handle, _In_ BOOLEAN Cloak);
INT W32kDwmIsCloakedRequest(_In_ HWND Handle);
NTSTATUS W32kDwmSetGpuOutputRequest(_In_ PVOID User);
VOID W32kReleaseGpuOutputs(_Inout_ PW32K_COMPOSE_SESSION State);
BOOLEAN W32kHasFrameContent(_In_ PW32K_REDIRECTION Redirection);
VOID W32kWakeForChildFrames(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW Window);
BOOLEAN W32kIsFrameWindow(_In_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW Window);
BOOLEAN W32kIsDxClientPlaced(_In_ PW32K_WINDOW Source, _In_ const W32K_DX_SURFACE *Dx);

/* overlay.c */
BOOLEAN W32kWantsLayer(_In_ PW32K_WINDOW Window);
VOID W32kFinishLayerFrame(_In_ PW32K_REDIRECTION Redirection, _In_ const DWM_WIN *Top, _Inout_ PDWM_WIN Out);
BOOLEAN W32kFillLayerShape(_Inout_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects, _Inout_ PULONG ShapeCount);

/* redirect.c */
VOID W32kFitLayerBitmap(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kDropLayerBitmap(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kReleaseChildFrame(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
PW32K_REDIRECTION W32kEnsureRedirectionBitmap(_Inout_ PW32K_WINDOW TopLevel);
BOOLEAN W32kAwaitsPaint(_In_ const W32K_REDIRECTION *Redirection);
VOID W32kReleaseHeldPicture(_Inout_ PW32K_REDIRECTION Redirection);
BOOLEAN W32kRefreshHeldPicture(_Inout_ PW32K_REDIRECTION Redirection, _In_ ULONGLONG Now);

/* motion.c */
BOOLEAN W32kIsMinimizing(_In_ const W32K_REDIRECTION *Redirection);
BOOLEAN W32kIsMoving(_In_ const W32K_REDIRECTION *Redirection);
VOID W32kMotionPlace(_In_ const W32K_REDIRECTION *Redirection, _Out_ PRECT WindowRect, _Out_ PRECT ClientRect);
VOID W32kEndMotion(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kEndPassedMinimize(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _In_ ULONGLONG Now);
VOID W32kMotionPlacementChanged(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _In_ const RECT *OldWindow, _In_ const RECT *OldClient, _In_ BOOLEAN WasShown);
BOOLEAN W32kFillFrameMotion(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _In_ ULONGLONG Now, _Inout_ PDWM_WIN Out, _Inout_ PRECTL Damage);
ULONG W32kMotionCurve(_In_ ULONG Progress, _In_ ULONG Curve);
LONG W32kMotionBetween(_In_ LONG From, _In_ LONG To, _In_ ULONG Part);

/* directflip.c */
VOID W32kFlipEvent(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kFlipLookChanged(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW Window);
VOID W32kFlipCapture(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kFlipPointerChanged(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kFlipSetOutput(_Inout_ PW32K_COMPOSE_SESSION State, _In_ ULONG Output, _In_opt_ const W32K_GPU_OUTPUT *Slot);
VOID W32kFlipRecheck(_Inout_ PW32K_COMPOSE_SESSION State);
PW32K_WINDOW W32kFlipStays(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PDWM_FRAME_HEADER Frame, _In_reads_(Count) PW32K_WINDOW const *Stack, _In_ ULONG Count);
VOID W32kFlipChoose(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PDWM_FRAME_HEADER Frame, _In_ const DWM_WIN *Windows, _In_reads_(Count) PW32K_WINDOW const *Stack, _In_ ULONG Count);
VOID W32kFlipSnapshot(_Inout_ PW32K_COMPOSE_SESSION State, _In_ const DWM_FRAME_HEADER *Frame, _In_ const DWM_WIN *Windows);
ULONG W32kFlipRetry(_In_ PW32K_COMPOSE_SESSION State);
NTSTATUS W32kFlipNominate(_Inout_ PW32K_COMPOSE_SESSION State, _In_ const DWM_DX_SURFACE_EXCHANGE *Request);
VOID W32kFlipPresented(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kFlipResolveShares(_Inout_ RXGK_PRIMARY_FRAME *Frame, _In_ ULONG Handle, _In_ ULONG Share);
BOOLEAN W32kFlipPublish(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW Source, _Inout_ PW32K_REDIRECTION Redirection, _In_ const DWM_DX_SURFACE_EXCHANGE *Request, _In_ const RXGK_PRIMARY_FRAME *Primary, _Inout_ PNTSTATUS Result);
NTSTATUS W32kFlipQueryStats(_Out_ PVOID User);

FORCEINLINE
ULONG
W32kBgrxColorKey(
    _In_ COLORREF Key)
{
    return ((ULONG)GetRValue(Key) << 16) | ((ULONG)GetGValue(Key) << 8) | (ULONG)GetBValue(Key);
}

FORCEINLINE
BOOLEAN
W32kIntersectRectl(
    _Out_ PRECTL Out,
    _In_ const RECTL *First,
    _In_ const RECTL *Second)
{
    Out->left = max(First->left, Second->left);
    Out->top = max(First->top, Second->top);
    Out->right = min(First->right, Second->right);
    Out->bottom = min(First->bottom, Second->bottom);
    if (Out->left < Out->right && Out->top < Out->bottom)
        return TRUE;
    RtlZeroMemory(Out, sizeof(*Out));
    return FALSE;
}

FORCEINLINE
VOID
W32kUnionRectl(
    _Inout_ PRECTL Target,
    _In_ const RECTL *Rect)
{
    if (Rect->left >= Rect->right || Rect->top >= Rect->bottom)
        return;
    if (Target->left >= Target->right || Target->top >= Target->bottom)
    {
        *Target = *Rect;
        return;
    }
    Target->left = min(Target->left, Rect->left);
    Target->top = min(Target->top, Rect->top);
    Target->right = max(Target->right, Rect->right);
    Target->bottom = max(Target->bottom, Rect->bottom);
}
