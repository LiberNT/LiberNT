/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The redirection bitmaps of top-level windows and the attached compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "gdi/gdip.h"
#include <libernt/dwmframe.h>
#include "../include/w32kdwm.h"

#define W32K_DX_LAYER_COORDINATE_LIMIT 0x1000000
#define W32K_DX_LAYER_DIMENSION_LIMIT 16384
#define W32K_DX_MAX_PUBLICATIONS (2 * DWM_MAX_SURFACES)
#define W32K_HOLD_RETRY_MS 4
#define W32K_MAX_CHILD_FRAMES (DWM_MAX_WINDOWS - DWM_MAX_TOP_LEVEL_WINDOWS)

C_ASSERT(W32K_MAX_CHILD_FRAMES + 2 * DWM_MAX_TOP_LEVEL_WINDOWS <= DWM_MAX_SURFACES);

typedef struct _W32K_DX_PUBLICATION
{
    LIST_ENTRY Link;
    PKEVENT ReadyEvent;
    ULONG SurfaceId;
    ULONG Generation;
    ULONGLONG UpdateId;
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
} W32K_DX_SURFACE, *PW32K_DX_SURFACE;

typedef struct _W32K_DWM_BLUR
{
    ULONG Flags;
    BOOLEAN Region;
    ULONG Count;
    PRECT Rects;
    RECT Bounds;
} W32K_DWM_BLUR, *PW32K_DWM_BLUR;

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
    PVOID RetiredSection;
    ULONG RetiredGeneration;
    RECTL Dirty;
    ULONGLONG UpdateId;
    ULONGLONG PreviousUpdateId;
    RECTL PublishedDirty;
    ULONG FrameSequence;
    BOOLEAN Shown;
    RECT ShownRect;
    W32K_DX_SURFACE Dx;
    W32K_DWM_BLUR Blur;
    /* What the windows above the frame hide of it, 0 when they hide nothing */
    ULONGLONG ShownStamp;
    BOOLEAN WholeDamaged;
    /* The entry holds the frame of a child window and never a bitmap */
    BOOLEAN Child;
};

typedef struct _W32K_PRESENT_GATE
{
    LONG References;
    KEVENT Event;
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
    W32K_GPU_OUTPUT_OWNER Owner;
} W32K_GPU_OUTPUT, *PW32K_GPU_OUTPUT;

typedef struct _W32K_WINDOW_READ
{
    LIST_ENTRY Link;
    KEVENT Done;
    ULONGLONG Request;
    HWND Window;
    PVOID Bits;
    ULONG Pitch;
    ULONG Width;
    ULONG Height;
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
    ULONG_PTR OutputLock;
    PKTHREAD OutputLockOwner;
    W32K_GPU_OUTPUT Outputs[DWM_MAX_GPU_OUTPUTS];
    ULONGLONG NextOutputGeneration;
    LIST_ENTRY Reads;
    ULONGLONG NextReadRequest;
    LIST_ENTRY ScreenReads;
    ULONG NextScreenRead;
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
    PVOID ClockTargetPdev;
    LUID ClockAdapterLuid;
    ULONG ClockSourceId;
    BOOLEAN ClockTargetKnown;
    BOOLEAN MmcssSession;
} W32K_COMPOSE_SESSION, *PW32K_COMPOSE_SESSION;

PW32K_COMPOSE_SESSION W32kComposeState(VOID);
PKEVENT W32kComposeEventLocked(_Inout_ PKEVENT *Slot, _In_ BOOLEAN Signalled);
VOID W32kClockFrameStarted(_Inout_ PW32K_COMPOSE_SESSION State, _In_ PW32K_PDEV Pdev);
VOID W32kClockFramePresented(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kLockDamage(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kUnlockDamage(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kAddDamageLocked(_Inout_ PW32K_COMPOSE_SESSION State, _In_opt_ const RECTL *Rect, _In_ BOOLEAN Full);
VOID W32kDeleteRedirection(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
ULONG W32kNextRedirectionGeneration(_Inout_ PW32K_COMPOSE_SESSION State);
PW32K_REDIRECTION W32kGetCompositionEntry(_Inout_ PW32K_WINDOW TopLevel);
PW32K_REDIRECTION W32kGetChildFrameEntry(_Inout_ PW32K_WINDOW Window, _In_ PW32K_WINDOW TopLevel);
VOID W32kUpdateRedirectionParent(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
PW32K_REDIRECTION W32kNextChildFrame(_In_ PW32K_WINDOW TopLevel, _In_opt_ PW32K_REDIRECTION Previous);
BOOLEAN W32kMayAddChildFrame(_In_ PW32K_COMPOSE_SESSION State, _In_ PW32K_WINDOW TopLevel);
VOID W32kFillChildFrame(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _In_ const DWM_WIN *Top, _Out_ PDWM_WIN Out);
BOOLEAN W32kFillFrameShown(_Inout_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects, _Inout_ PULONG ShapeCount);
VOID W32kFreeDxSurface(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection);
VOID W32kDrainDxPublications(_Inout_ PW32K_COMPOSE_SESSION State, _In_ BOOLEAN RetiredOnly);
BOOLEAN W32kHasDxContent(_In_ PW32K_REDIRECTION Redirection);
VOID W32kFillFrameDx(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out);
NTSTATUS W32kDwmDxSurfaceRequest(_In_ PVOID User);
VOID W32kFreeDwmAttributes(_Inout_ PW32K_REDIRECTION Redirection);
VOID W32kFillFrameBlur(_In_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_BLUR_RECTS) PRECTL BlurRects, _Inout_ PULONG BlurCount);
NTSTATUS W32kDwmSetBlurRequest(_In_ PVOID User);
VOID W32kFillFrameShape(_In_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out, _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects, _Inout_ PULONG ShapeCount);
VOID W32kFillFrameAttributes(_In_ PW32K_REDIRECTION Redirection, _Inout_ PDWM_WIN Out);
VOID W32kFillFrameRead(_In_ PW32K_COMPOSE_SESSION State, _Inout_ PDWM_FRAME_HEADER Frame);
VOID W32kFailWindowReads(_Inout_ PW32K_COMPOSE_SESSION State);
VOID W32kTakeScreenReadInput(_Inout_ PW32K_COMPOSE_SESSION State, _In_ ULONG MirrorFlags, _In_ ULONG Served);
VOID W32kSetCopyLeavesOut(_Inout_ PW32K_COMPOSE_SESSION State, _In_ BOOLEAN Excluded);
VOID W32kFillFrameScreenRead(_Inout_ PW32K_COMPOSE_SESSION State, _Inout_ PDWM_FRAME_HEADER Frame);
VOID W32kFailScreenReads(_Inout_ PW32K_COMPOSE_SESSION State);
NTSTATUS W32kWaitForComposedScreen(_In_opt_ PLARGE_INTEGER Timeout);
NTSTATUS W32kDwmChromeRequest(_In_ PVOID User);
NTSTATUS W32kDwmCloakRequest(_In_ HWND Handle, _In_ BOOLEAN Cloak);
INT W32kDwmIsCloakedRequest(_In_ HWND Handle);
NTSTATUS W32kDwmSetGpuOutputRequest(_In_ PVOID User);
VOID W32kReleaseGpuOutputs(_Inout_ PW32K_COMPOSE_SESSION State);

FORCEINLINE
ULONG
W32kBgrxColorKey(
    _In_ COLORREF Key)
{
    return ((ULONG)GetRValue(Key) << 16) | ((ULONG)GetGValue(Key) << 8) | (ULONG)GetBValue(Key);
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
