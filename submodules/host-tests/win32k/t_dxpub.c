/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Client surfaces published for windows: validation, retained and copied frames, linear surfaces, teardown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/dxpub.c"
#include <hostrt.h>
#include "unscaled.h"
#include <stdlib.h>
#include <string.h>
#include "flipcalls.h"

#define MAX_REFS 8
#define SURFACE_SLOT 7
#define CHILD_SLOT 8
#define SHARE 0x40000010u
#define EVENT_A ((ULONGLONG)0x10)
#define EVENT_B ((ULONGLONG)0x14)
#define EVENT_SYNC ((ULONGLONG)0x18)

typedef struct _REF
{
    PVOID Object;
    LONG References;
} REF, *PREF;

static int EventTypeObject;
static POBJECT_TYPE EventType = (POBJECT_TYPE)&EventTypeObject;
POBJECT_TYPE *ExEventObjectType = &EventType;

static REF Refs[MAX_REFS];
static ULONG RefCount;
static KEVENT EventA, EventB, EventSync;

static W32K_COMPOSE_SESSION State;
static LONG LockDepth;
static LONG DamageLocks;
static ULONG Wakes;
static PEPROCESS CurrentProcess;
static int AppProcessObject, DwmProcessObject, OtherProcessObject;
static W32K_PROCESS AppProcess, DwmProcess, OtherProcess;
static W32K_THREAD AppThread, DwmThread, OtherThread;
static W32K_WINDOW DesktopWindow, Top, Child, Foreign, DwmWindow;
static PW32K_WINDOW AllWindows[] = { &DesktopWindow, &Top, &Child, &Foreign, &DwmWindow };
static W32K_REDIRECTION RTop, RChild;
static ULONG NextGeneration = 40;
static ULONG EntryCalls;
static BOOLEAN ChildEntriesFull;
static ULONG AckSlot = SURFACE_SLOT;
static ULONG OwnerCalls;
static NTSTATUS OwnerStatus;
static LUID OwnerLuid;
static ULONG OwnerShare;
static BOOLEAN OwnerUnderUserLock;
static BOOLEAN EventUnderUserLock;
static PW32K_THREAD CurrentThread;
static BOOLEAN LowerIntegrity;
static ULONG ResolveCalls;
static NTSTATUS ResolveStatus;
static BOOLEAN ResolveUnderUserLock;

static PREF FindRef(PVOID Object)
{
    ULONG Index;

    for (Index = 0; Index < RefCount; Index++)
    {
        if (Refs[Index].Object == Object)
            return &Refs[Index];
    }
    HOST_CHECK(RefCount < MAX_REFS);
    Refs[RefCount].Object = Object;
    Refs[RefCount].References = 0;
    return &Refs[RefCount++];
}

static LONG References(PVOID Object)
{
    return FindRef(Object)->References;
}

LONG_PTR ObfReferenceObject(PVOID Object)
{
    return ++FindRef(Object)->References;
}

LONG_PTR ObfDereferenceObject(PVOID Object)
{
    PREF Ref = FindRef(Object);

    HOST_CHECK_MSG(Ref->References > 0, "an event is dereferenced once too often");
    return --Ref->References;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    PKEVENT Event = NULL;

    HOST_CHECK(HandleInformation == NULL);
    HOST_CHECK_MSG(DesiredAccess == EVENT_MODIFY_STATE && ObjectType == *ExEventObjectType && AccessMode == UserMode,
                   "a ready event is referenced with access %08lx in mode %d", (unsigned long)DesiredAccess,
                   (int)AccessMode);
    EventUnderUserLock |= LockDepth != 0;
    if (Handle == (HANDLE)(ULONG_PTR)EVENT_A)
        Event = &EventA;
    else if (Handle == (HANDLE)(ULONG_PTR)EVENT_B)
        Event = &EventB;
    else if (Handle == (HANDLE)(ULONG_PTR)EVENT_SYNC)
        Event = &EventSync;
    if (Event == NULL)
        return STATUS_INVALID_HANDLE;
    ObfReferenceObject(Event);
    *Object = Event;
    return STATUS_SUCCESS;
}

PEPROCESS PsGetCurrentProcess(VOID) { return CurrentProcess; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
    LockDepth++;
}

VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth == 1, "the user lock is released while not held");
    LockDepth--;
}

VOID W32kLockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State);
    HOST_CHECK(LockDepth == 1 && DamageLocks == 0);
    DamageLocks++;
}

VOID W32kUnlockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State);
    HOST_CHECK(DamageLocks == 1);
    DamageLocks--;
}

VOID W32kAddDamageLocked(PW32K_COMPOSE_SESSION Session, const RECTL *Rect, BOOLEAN Full)
{
    HOST_CHECK(Session == &State);
    HOST_CHECK_MSG(DamageLocks == 1, "the compositor is woken without the damage lock");
    HOST_CHECK_MSG(Rect == NULL && !Full, "a client surface damages the screen itself");
    Wakes++;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    ULONG Index;

    HOST_CHECK(LockDepth == 1);
    for (Index = 0; Index < ARRAYSIZE(AllWindows); Index++)
    {
        if (AllWindows[Index]->Header.Handle == (HANDLE)Handle)
            return (AllWindows[Index]->Flags & W32K_WINDOW_KERNEL_DESTROYED) ? NULL : AllWindows[Index];
    }
    return NULL;
}

BOOLEAN W32kHasLayer(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }

VOID W32kReleaseChildFrame(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(Redirection->Child && Redirection->Surface == NULL);
    W32kDeleteRedirection(State, Redirection);
}

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return NULL;
    for (Current = Window; Current->Parent != NULL; Current = Current->Parent)
    {
        if (Current->Parent->Flags & W32K_WINDOW_DESKTOP)
            return Current;
    }
    return NULL;
}

BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW TopLevel)
{
    return State.Compositor != NULL && !(TopLevel->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
           TopLevel->Thread->Process->Process != State.Compositor;
}

BOOLEAN W32kIsComposableTopLevel(PW32K_WINDOW TopLevel)
{
    return !(TopLevel->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
           (State.Compositor == NULL || TopLevel->Thread->Process->Process != State.Compositor);
}

PW32K_REDIRECTION W32kGetCompositionEntry(PW32K_WINDOW TopLevel)
{
    HOST_CHECK(LockDepth == 1);
    HOST_CHECK_MSG(TopLevel == &Top && W32kIsComposableTopLevel(TopLevel), "an entry is made for a window not composed");
    EntryCalls++;
    if (Top.Redirection == NULL)
    {
        RtlZeroMemory(&RTop, sizeof(RTop));
        RTop.Window = &Top;
        RTop.SurfaceId = SURFACE_SLOT;
        InsertTailList(&State.Redirections, &RTop.Link);
        State.Surfaces[SURFACE_SLOT] = &RTop;
        Top.Redirection = &RTop;
    }
    return Top.Redirection;
}

PW32K_REDIRECTION W32kGetChildFrameEntry(PW32K_WINDOW Window, PW32K_WINDOW TopLevel)
{
    HOST_CHECK(LockDepth == 1);
    HOST_CHECK(Window == &Child && TopLevel == &Top);
    if (Child.Redirection == NULL && !ChildEntriesFull)
    {
        RtlZeroMemory(&RChild, sizeof(RChild));
        RChild.Window = &Child;
        RChild.SurfaceId = CHILD_SLOT;
        RChild.Child = TRUE;
        InsertTailList(&State.Redirections, &RChild.Link);
        State.Surfaces[CHILD_SLOT] = &RChild;
        Child.Redirection = &RChild;
    }
    return Child.Redirection;
}

VOID W32kDeleteRedirection(PW32K_COMPOSE_SESSION Session, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(Session == &State && LockDepth == 1);
    HOST_CHECK_MSG(Redirection == &RChild, "the entry of a top-level window is deleted with its frame");
    W32kFreeDxSurface(Session, Redirection);
    RemoveEntryList(&Redirection->Link);
    State.Surfaces[Redirection->SurfaceId] = NULL;
    Child.Redirection = NULL;
}

ULONG W32kNextRedirectionGeneration(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State);
    return ++NextGeneration;
}

NTSTATUS NTAPI W32kValidateDxShareOwner(const LUID *AdapterLuid, ULONG GlobalShare)
{
    OwnerCalls++;
    OwnerLuid = *AdapterLuid;
    OwnerShare = GlobalShare;
    OwnerUnderUserLock = LockDepth != 0;
    return OwnerStatus;
}

NTSTATUS NTAPI W32kResolveDxShare(HANDLE Handle, PULONG GlobalShare)
{
    ResolveCalls++;
    ResolveUnderUserLock |= LockDepth != 0;
    *GlobalShare = 0;
    if (!NT_SUCCESS(ResolveStatus))
        return ResolveStatus;
    HOST_CHECK(Handle == (HANDLE)0x24);
    *GlobalShare = SHARE;
    return STATUS_SUCCESS;
}

BOOLEAN W32kIsMinimizing(const W32K_REDIRECTION *Redirection) { (VOID)Redirection; return FALSE; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return CurrentThread; }

BOOLEAN W32kIsLowerIntegrity(PW32K_THREAD W32Thread, PW32K_THREAD Other)
{
    HOST_CHECK(W32Thread == CurrentThread && Other != CurrentThread);
    return LowerIntegrity;
}

static HANDLE Mark;
static ULONG Marks;

HANDLE W32kGetPropertyByName(PW32K_WINDOW Window, PCWSTR Name)
{
    HOST_CHECK(Window == &Top && Name[0] == L'L' && LockDepth == 1);
    return Mark;
}

BOOLEAN W32kSetPropertyByName(PW32K_WINDOW Window, PCWSTR Name, HANDLE Data)
{
    HOST_CHECK(Window == &Top && Name[0] == L'L' && LockDepth == 1);
    HOST_CHECK_MSG(Data != Mark, "the mark is written again");
    Marks++;
    Mark = Data;
    return TRUE;
}

static VOID SetRect4(PRECT Rect, LONG Left, LONG TopEdge, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = TopEdge;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static BOOLEAN RectIs(const RECTL *Rect, LONG Left, LONG TopEdge, LONG Right, LONG Bottom)
{
    return Rect->left == Left && Rect->top == TopEdge && Rect->right == Right && Rect->bottom == Bottom;
}

static DWM_DX_SURFACE_EXCHANGE Gpu(PW32K_WINDOW Window, ULONG Width, ULONG Height, ULONG Flags, ULONGLONG Event)
{
    DWM_DX_SURFACE_EXCHANGE Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Action = DWM_DX_SURFACE_PUBLISH;
    Request.Window = (ULONGLONG)(ULONG_PTR)Window->Header.Handle;
    Request.AdapterLuid.LowPart = 0x11;
    Request.GlobalShare = SHARE;
    Request.Flags = Flags;
    Request.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Request.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Request.Info.Width = Width;
    Request.Info.Height = Height;
    Request.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Request.ReadyEvent = Event;
    Request.UpdateRect.right = (LONG)Width;
    Request.UpdateRect.bottom = (LONG)Height;
    return Request;
}

static DWM_DX_SURFACE_EXCHANGE Ack(ULONG Action, ULONG Generation, ULONGLONG UpdateId)
{
    DWM_DX_SURFACE_EXCHANGE Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Action = Action;
    Request.SurfaceId = AckSlot;
    Request.Generation = Generation;
    Request.UpdateId = UpdateId;
    return Request;
}

static NTSTATUS Exchange(PEPROCESS Process, PDWM_DX_SURFACE_EXCHANGE Request)
{
    NTSTATUS Status;

    CurrentProcess = Process;
    CurrentThread = Process == (PEPROCESS)&AppProcessObject ? &AppThread :
                    Process == (PEPROCESS)&OtherProcessObject ? &OtherThread : &DwmThread;
    Status = W32kDwmDxSurfaceRequest(Request);
    HOST_CHECK_MSG(LockDepth == 0 && DamageLocks == 0, "an exchange returns with a lock held");
    return Status;
}

static NTSTATUS AppExchange(PDWM_DX_SURFACE_EXCHANGE Request)
{
    return Exchange((PEPROCESS)&AppProcessObject, Request);
}

static NTSTATUS DwmExchange(ULONG Action, ULONG Generation, ULONGLONG UpdateId)
{
    DWM_DX_SURFACE_EXCHANGE Request = Ack(Action, Generation, UpdateId);

    return Exchange((PEPROCESS)&DwmProcessObject, &Request);
}

static VOID Fill(PDWM_WIN Out)
{
    RtlZeroMemory(Out, sizeof(*Out));
    Out->SurfaceId = SURFACE_SLOT;
    Out->cx = Top.WindowRect.right - Top.WindowRect.left;
    Out->cy = Top.WindowRect.bottom - Top.WindowRect.top;
    LockDepth++;
    W32kFillFrameDx(&State, &RTop, Out);
    LockDepth--;
}

static VOID FillChild(PDWM_WIN Out)
{
    RtlZeroMemory(Out, sizeof(*Out));
    Out->SurfaceId = CHILD_SLOT;
    Out->cx = Top.WindowRect.right - Top.WindowRect.left;
    Out->cy = Top.WindowRect.bottom - Top.WindowRect.top;
    LockDepth++;
    W32kFillFrameDx(&State, &RChild, Out);
    LockDepth--;
}

static VOID Unpublish(VOID)
{
    LockDepth++;
    W32kFreeDxSurface(&State, &RTop);
    W32kDrainDxPublications(&State, FALSE);
    LockDepth--;
    KeSetEvent(&EventA, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&EventB, IO_NO_INCREMENT, FALSE);
}

static VOID CheckRefused(PDWM_DX_SURFACE_EXCHANGE Request, NTSTATUS Expected, const char *What)
{
    DWM_DX_SURFACE_EXCHANGE Before = *Request;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Publications = State.PublicationCount;
    ULONG Owners = OwnerCalls;
    LONG RefsA = References(&EventA);
    LONG RefsB = References(&EventB);
    LONG RefsSync = References(&EventSync);
    W32K_DX_SURFACE Dx = RTop.Dx;
    NTSTATUS Status = AppExchange(Request);

    HOST_CHECK_MSG(Status == Expected, "%s: %08lx instead of %08lx", What, (unsigned long)Status, (unsigned long)Expected);
    HOST_CHECK_MSG(References(&EventA) == RefsA && References(&EventB) == RefsB && References(&EventSync) == RefsSync,
                   "%s: a refused exchange keeps its ready event", What);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "%s: a refused exchange leaks its record", What);
    HOST_CHECK_MSG(State.PublicationCount == Publications, "%s: a refused exchange is published", What);
    HOST_CHECK_MSG(RtlEqualMemory(&Dx, &RTop.Dx, sizeof(Dx)), "%s: a refused exchange changes the window's surface", What);
    HOST_CHECK_MSG(RtlEqualMemory(&Before, Request, sizeof(Before)), "%s: a refused exchange writes its output", What);
    if (Expected == STATUS_INVALID_PARAMETER)
        HOST_CHECK_MSG(OwnerCalls == Owners, "%s: the share owner is asked about a request already refused", What);
}

static VOID TestShape(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request = Gpu(&Top, 284, 161, 0, EVENT_A);

    Request.StructSize--;
    HOST_CHECK(AppExchange(&Request) == STATUS_INFO_LENGTH_MISMATCH);
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Action = 0;
    HOST_CHECK(AppExchange(&Request) == STATUS_INVALID_PARAMETER);
    Request.Action = 18;
    HOST_CHECK(AppExchange(&Request) == STATUS_INVALID_PARAMETER);
    Request.Action = DWM_DX_SURFACE_NOMINATE;
    HOST_CHECK(AppExchange(&Request) == STATUS_INVALID_PARAMETER);
    Request.Action = DWM_DX_SURFACE_FLIP_STATS;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Request.Action = DWM_DX_SURFACE_ISSUE_GDI;
    HOST_CHECK(AppExchange(&Request) == STATUS_NOT_SUPPORTED);
    Request.Action = DWM_DX_SURFACE_CANCEL_GDI;
    HOST_CHECK(AppExchange(&Request) == STATUS_NOT_SUPPORTED);
    Request.Action = DWM_DX_SURFACE_UPDATE_GDI;
    HOST_CHECK(AppExchange(&Request) == STATUS_NOT_SUPPORTED);

    State.Compositor = NULL;
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    CheckRefused(&Request, STATUS_DEVICE_NOT_READY, "a publication without a compositor");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, 1, 1) == STATUS_ACCESS_DENIED);
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK_MSG(DwmExchange(DWM_DX_SURFACE_RELEASE, 1, 1) == STATUS_NOT_FOUND, "an unknown frame is released");
    Request = Ack(DWM_DX_SURFACE_CONSUMED, 1, 1);
    HOST_CHECK_MSG(AppExchange(&Request) == STATUS_ACCESS_DENIED, "a producer acknowledges frames for the compositor");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, 1, 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(EntryCalls == 0 && Top.Redirection == NULL);
}

static VOID TestValidation(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;

    OwnerCalls = 0;
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.GlobalShare = 0;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no share");
    Request = Gpu(&Top, 284, 161, 0, 0);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no ready event");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Info.Magic++;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a bad magic");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Info.Version = DWM_DX_SURFACE_INFO_VERSION;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a linear surface published as a texture");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Info.Pitch = 284 * 4;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a texture with a pitch");
    Request = Gpu(&Top, 0, 161, 0, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "an empty texture");
    Request = Gpu(&Top, 284, 161, 0x100, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "an unknown flag");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_SCANOUT, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a scanout frame that is not retained");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_SOURCE_REGION, EVENT_A);
    Request.SourceWidth = 10;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a source region without height");
    Request.SourceHeight = 10;
    Request.SourceX = 284;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a source region outside the texture");
    Request.SourceX = 275;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a source region past the texture");
    Request.SourceX = 0;
    Request.Flags |= DWM_DX_PUBLISH_LAYER;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a source region on a layer");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Info.Format = 99;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "an unknown format");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.UpdateRect.right--;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a partial publication");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_LAYER, EVENT_A);
    Request.LayerClip.left = 5;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "an inverted layer clip");
    Request = Gpu(&Top, W32K_DX_LAYER_DIMENSION_LIMIT + 1, 16, DWM_DX_PUBLISH_LAYER, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a layer over the size limit");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_LAYER, EVENT_A);
    Request.LayerOffsetX = W32K_DX_LAYER_COORDINATE_LIMIT + 1;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a layer offset over the limit");

    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_FLIP, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a flip frame that is not retained");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_FLIP | DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_LAYER, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a flip frame that is a layer");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Rotation = DWM_DX_ROTATION_270 + 1;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "an unknown rotation");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_SCANOUT, EVENT_A);
    Request.Rotation = DWM_DX_ROTATION_270;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a rotated scanout frame");
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_UNSCALED, EVENT_A);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a layer that keeps its texel size");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.ColorSpace = 1;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a linear color space for an 8-bit format");
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Dirty.Count = DWM_MAX_DX_DIRTY_RECTS + 1;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "too many changed rectangles");
    Request.Dirty.Count = 1;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "an empty changed rectangle");
    Request.Dirty.Rects[0].right = 285;
    Request.Dirty.Rects[0].bottom = 10;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a changed rectangle outside the texture");
    Request.Dirty.Rects[0].right = 10;
    Request.Dirty.Rects[0].left = -1;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a changed rectangle left of the texture");

    ResolveStatus = STATUS_INVALID_HANDLE;
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_NT_HANDLE, EVENT_A);
    Request.GlobalShare = 0;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no NT handle");
    HOST_CHECK(ResolveCalls == 0);
    Request.GlobalShare = 0x24;
    CheckRefused(&Request, STATUS_INVALID_HANDLE, "a bad NT handle");
    Request.Action = DWM_DX_SURFACE_REGISTER;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a linear surface with an NT handle");
    HOST_CHECK(ResolveCalls == 1);
    ResolveStatus = STATUS_SUCCESS;

    OwnerStatus = STATUS_ACCESS_DENIED;
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "a share owned by another process");
    HOST_CHECK(OwnerCalls == 1 && OwnerShare == SHARE && OwnerLuid.LowPart == 0x11 && OwnerLuid.HighPart == 0);
    HOST_CHECK_MSG(!OwnerUnderUserLock, "the share owner is asked under the user lock");
    OwnerStatus = STATUS_SUCCESS;

    Request = Gpu(&Top, 284, 161, 0, EVENT_SYNC);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a synchronization event");
    Request = Gpu(&Top, 284, 161, 0, 0x99);
    CheckRefused(&Request, STATUS_INVALID_HANDLE, "a bad event handle");
    HOST_CHECK_MSG(!EventUnderUserLock, "the ready event is referenced under the user lock");

    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Window = 0;
    CheckRefused(&Request, STATUS_INVALID_HANDLE, "no window");
    Request.Window = 0x7777;
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "a window that does not exist");
    Foreign.Thread->Desktop = (PW32K_DESKTOP)&OtherProcessObject;
    Request = Gpu(&Foreign, 284, 161, 0, EVENT_A);
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "a window of another desktop");
    Foreign.Thread->Desktop = AppThread.Desktop;
    LowerIntegrity = TRUE;
    Request = Gpu(&Foreign, 284, 161, DWM_DX_PUBLISH_FLIP | DWM_DX_PUBLISH_RETAINED, EVENT_A);
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "a flip frame for a window of higher integrity");
    LowerIntegrity = FALSE;
    Request.Action = DWM_DX_SURFACE_PLACE;
    CheckRefused(&Request, STATUS_ACCESS_DENIED, "a surface placed in a window of another process");
    Request = Gpu(&DesktopWindow, 284, 161, 0, EVENT_A);
    CheckRefused(&Request, STATUS_NOT_FOUND, "the desktop window");
    Request = Gpu(&DwmWindow, 284, 161, 0, EVENT_A);
    HOST_CHECK_MSG(Exchange((PEPROCESS)&DwmProcessObject, &Request) == STATUS_NOT_FOUND,
                   "a window of the compositor publishes to itself");
    HOST_CHECK(References(&EventA) == 0);
    HOST_CHECK(EntryCalls == 0 && Top.Redirection == NULL);
}

static VOID TestRetained(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    DWM_DX_SURFACE_EXCHANGE Second;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Generation;
    DWM_WIN Out;

    AckSlot = CHILD_SLOT;
    KeSetEvent(&EventA, IO_NO_INCREMENT, FALSE);
    Wakes = 0;
    Request = Gpu(&Child, 400, 200, DWM_DX_PUBLISH_RETAINED, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Child.Redirection == &RChild && Top.Redirection == NULL && EntryCalls == 0,
                   "a child's publication goes to its top-level window");
    HOST_CHECK(Request.SurfaceId == CHILD_SLOT && Request.Generation == 41 && Request.UpdateId == 1);
    Generation = Request.Generation;
    HOST_CHECK_MSG(EventA.Header.SignalState == 0, "a published frame's ready event stays set");
    HOST_CHECK_MSG(References(&EventA) == 2, "the ready event is held by %ld references", (long)References(&EventA));
    HOST_CHECK(State.PublicationCount == 1 && RChild.Dx.Publication != NULL);
    HOST_CHECK(RChild.Dx.IssuedUpdateId == 1 && RChild.Dx.PublishedUpdateId == 1 && RChild.Dx.ConsumedUpdateId == 0);
    HOST_CHECK_MSG(Wakes == 1 && RChild.LayerDamaged && !RChild.WholeDamaged, "a publication does not wake the compositor");

    FillChild(&Out);
    HOST_CHECK(Out.DxGlobalShare == SHARE && Out.DxGeneration == Generation && Out.DxUpdateId == 1);
    HOST_CHECK(Out.DxAdapterLuid.LowPart == 0x11 && Out.DxFormat == DWM_DX_FORMAT_B8G8R8A8_UNORM && Out.DxPitch == 0);
    HOST_CHECK_MSG(Out.DxClientX == 20 && Out.DxClientY == 50, "the child client is placed at %ld,%ld", (long)Out.DxClientX,
                   (long)Out.DxClientY);
    HOST_CHECK(RectIs(&Out.DxClip, 20, 50, 220, 150));
    HOST_CHECK_MSG(Out.DxDrawWidth == 200 && Out.DxDrawHeight == 100 && Out.DxWidth == 400 && Out.DxHeight == 200,
                   "a texture is not stretched over the client (%lux%lu)", (unsigned long)Out.DxDrawWidth,
                   (unsigned long)Out.DxDrawHeight);
    HOST_CHECK(Out.DxSourceX == 0 && Out.DxSourceWidth == 400 && Out.DxSourceHeight == 200);
    HOST_CHECK(Out.LayerFlags == DWM_WINDOW_DX_RETAINED);
    HOST_CHECK(RChild.Dx.Publication->Delivered);

    Second = Gpu(&Child, 400, 200, DWM_DX_PUBLISH_RETAINED, EVENT_B);
    HOST_CHECK_MSG(AppExchange(&Second) == STATUS_SUCCESS, "a retained frame does not supersede the shown one");
    HOST_CHECK_MSG(Second.Generation == Generation && Second.UpdateId == 2, "the same texture changes generation");
    HOST_CHECK_MSG(State.PublicationCount == 2 && EventA.Header.SignalState == 0 && References(&EventA) == 1,
                   "a frame the compositor may still read is released by the next one");
    HOST_CHECK(References(&EventB) == 2);
    HOST_CHECK_MSG(DwmExchange(DWM_DX_SURFACE_IDLE, Generation, 1) == STATUS_SUCCESS && EventA.Header.SignalState != 0,
                   "an idle replaced frame is not released");
    HOST_CHECK(References(&EventA) == 0 && State.PublicationCount == 1);
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_RELEASE, Generation, 1) == STATUS_NOT_FOUND);

    Request = Gpu(&Child, 400, 200, DWM_DX_PUBLISH_RETAINED, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS && Request.UpdateId == 3);
    HOST_CHECK_MSG(EventB.Header.SignalState != 0 && References(&EventB) == 0 && State.PublicationCount == 1,
                   "a frame no compositor saw is kept when a newer one arrives");

    FillChild(&Out);
    HOST_CHECK(Out.DxUpdateId == 3);
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Generation, 3) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RChild.Dx.ConsumedUpdateId == 3 && EventA.Header.SignalState == 0 && State.PublicationCount == 1,
                   "acknowledging a retained frame releases it");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_IDLE, Generation, 3) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RChild.Dx.Publication->Idle && EventA.Header.SignalState == 0, "an idle shown frame is released");
    FillChild(&Out);
    HOST_CHECK_MSG(!RChild.Dx.Publication->Idle, "a frame reported again stays idle");

    Request.Action = DWM_DX_SURFACE_UNREGISTER;
    Request.Generation = Generation;
    HOST_CHECK(Exchange((PEPROCESS)&OtherProcessObject, &Request) == STATUS_ACCESS_DENIED);
    Request.Generation = Generation + 1;
    HOST_CHECK(AppExchange(&Request) == STATUS_NOT_FOUND);
    Request.Generation = Generation;
    Wakes = 0;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    HOST_CHECK_MSG(EventA.Header.SignalState == 0 && References(&EventA) == 1 && State.PublicationCount == 1,
                   "unregistering releases a frame the compositor still reads");
    HOST_CHECK(RChild.Dx.GlobalShare == 0 && RChild.Dx.Publication == NULL && RChild.Dx.ReadyEvent == NULL);
    HOST_CHECK_MSG(Child.Redirection == NULL, "a child without a frame keeps its entry");
    HOST_CHECK(Wakes == 1);
    HOST_CHECK(CONTAINING_RECORD(State.Publications.Flink, W32K_DX_PUBLICATION, Link)->Retired);
    HOST_CHECK(AppExchange(&Request) == STATUS_NOT_FOUND);
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_RELEASE, Generation, 3) == STATUS_SUCCESS);
    HOST_CHECK(EventA.Header.SignalState != 0 && References(&EventA) == 0 && State.PublicationCount == 0);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    AckSlot = SURFACE_SLOT;
}

/* The display controller can read a scanout surface after the compositor's GPU is done with it */
static VOID TestRetiredScanout(VOID)
{
    const ULONG Scanout = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_SCANOUT;
    DWM_DX_SURFACE_EXCHANGE Request;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Index;
    DWM_WIN Out;

    AckSlot = CHILD_SLOT;
    for (Index = 0; Index < 5; Index++)
    {
        BOOLEAN Displayed = Index != 1 && Index != 4;

        Request = Gpu(&Child, 400, 200, Index != 1 ? Scanout : DWM_DX_PUBLISH_RETAINED, EVENT_A);
        HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
        FillChild(&Out);
        HOST_CHECK(RChild.Dx.Publication != NULL && RChild.Dx.Publication->Scanout == (Index != 1));
        if (Index == 4)
        {
            HOST_CHECK(DwmExchange(DWM_DX_SURFACE_IDLE, Request.Generation, Request.UpdateId) == STATUS_SUCCESS);
            HOST_CHECK_MSG(EventA.Header.SignalState == 0, "the newest frame is released while its window shows it");
        }
        LockDepth = 1;
        W32kFreeDxSurface(&State, &RChild);
        HOST_CHECK(EventA.Header.SignalState == 0 && State.PublicationCount == 1);
        W32kDrainDxPublications(&State, TRUE);
        LockDepth = 0;
        HOST_CHECK_MSG((EventA.Header.SignalState == 0) == Displayed,
                       Displayed ? "a surface on the display is released with its window" :
                                    "a surface only the compositor read is kept after its window");
        if (Index == 0)
            HOST_CHECK(DwmExchange(DWM_DX_SURFACE_IDLE, Request.Generation, Request.UpdateId) == STATUS_SUCCESS);
        else if (Index == 2)
            HOST_CHECK(DwmExchange(DWM_DX_SURFACE_RELEASE, Request.Generation, Request.UpdateId) == STATUS_SUCCESS);
        else if (Index == 3)
        {
            LockDepth = 1;
            W32kDrainDxPublications(&State, FALSE);
            LockDepth = 0;
        }
        else
            HOST_CHECK(DwmExchange(DWM_DX_SURFACE_IDLE, Request.Generation, Request.UpdateId) == STATUS_NOT_FOUND);
        HOST_CHECK(EventA.Header.SignalState != 0 && References(&EventA) == 0 && State.PublicationCount == 0);
    }
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    AckSlot = SURFACE_SLOT;
}

static VOID TestCopied(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    DWM_DX_SURFACE_EXCHANGE Second;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    DWM_WIN Out;

    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_PREMULTIPLIED, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS && Request.Generation == 42 && Request.UpdateId == 4);
    Second = Gpu(&Top, 284, 161, 0, EVENT_B);
    CheckRefused(&Second, STATUS_DEVICE_BUSY, "a frame before the compositor copied the previous one");
    Request.Action = DWM_DX_SURFACE_UNREGISTER;
    HOST_CHECK_MSG(AppExchange(&Request) == STATUS_DEVICE_BUSY, "a frame being copied is unregistered");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_IDLE, 42, 4) == STATUS_INVALID_PARAMETER);

    Fill(&Out);
    HOST_CHECK(Out.LayerFlags == DWM_WINDOW_DX_PREMULTIPLIED_ALPHA && Out.DxDrawWidth == 284 && Out.DxClientX == 8);
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, 42, 4) == STATUS_SUCCESS);
    HOST_CHECK_MSG(EventA.Header.SignalState != 0 && State.PublicationCount == 0 && References(&EventA) == 1,
                   "a copied frame is not released once the compositor took it");
    HOST_CHECK(RTop.Dx.ConsumedUpdateId == 4 && RTop.Dx.Publication == NULL);
    Fill(&Out);
    HOST_CHECK_MSG(Out.DxUpdateId == 4, "a copied frame leaves the window");

    Second = Gpu(&Top, 284, 161, 0, EVENT_B);
    HOST_CHECK(AppExchange(&Second) == STATUS_SUCCESS && Second.Generation == 42 && Second.UpdateId == 5);
    HOST_CHECK_MSG(References(&EventA) == 0, "the previous ready event stays referenced");
    LockDepth++;
    W32kFreeDxSurface(&State, &RTop);
    LockDepth--;
    HOST_CHECK_MSG(EventB.Header.SignalState != 0 && References(&EventB) == 0 && State.PublicationCount == 0,
                   "a frame no compositor saw is kept by a destroyed window");
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID TestDirect(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    DWM_DX_SURFACE_EXCHANGE Direct;
    ULONGLONG UpdateId;
    DWM_WIN Out;

    State.FrameSeen = FALSE;
    Marks = 0;
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    UpdateId = Request.UpdateId;
    HOST_CHECK_MSG(State.FrameSeen, "a frame that GDI may draw over is not noted");
    Direct = Gpu(&Top, 284, 161, 0, 0);
    Direct.Action = DWM_DX_SURFACE_DIRECT;
    HOST_CHECK_MSG(AppExchange(&Direct) == STATUS_NOT_SUPPORTED, "a frame nobody drew over is presented with GDI");
    Fill(&Out);
    HOST_CHECK(Out.DxUpdateId == UpdateId);

    LockDepth++;
    RTop.Dx.MergedUpdateId = UpdateId;
    W32kSetDirectPresents(&RTop, 3);
    LockDepth--;
    HOST_CHECK(Marks == 1 && Mark != NULL);
    Fill(&Out);
    HOST_CHECK_MSG(Out.DxUpdateId == 0, "a merged frame is still a layer of its own");
    HOST_CHECK_MSG(DwmExchange(DWM_DX_SURFACE_CONSUMED, Request.Generation, UpdateId) == STATUS_SUCCESS,
                   "the compositor cannot give back a frame that was merged while it had it");
    HOST_CHECK(AppExchange(&Direct) == STATUS_SUCCESS && RTop.Dx.DirectPresents == 2);
    HOST_CHECK(RTop.Dx.DirectWriter == KeGetCurrentThread());
    HOST_CHECK(AppExchange(&Direct) == STATUS_SUCCESS && RTop.Dx.DirectPresents == 1);
    HOST_CHECK_MSG(AppExchange(&Direct) == STATUS_NOT_SUPPORTED && RTop.Dx.DirectPresents == 0 && Mark == NULL,
                   "the last present that GDI draws leaves the mark");

    LockDepth++;
    W32kSetDirectPresents(&RTop, 8);
    LockDepth--;
    Top.DisplayAffinity = WDA_MONITOR;
    HOST_CHECK_MSG(AppExchange(&Direct) == STATUS_NOT_SUPPORTED && Mark == NULL, "a protected window is drawn with GDI");
    Top.DisplayAffinity = WDA_NONE;

    LockDepth++;
    W32kSetDirectPresents(&RTop, 8);
    W32kForgetMergedFrames(&State, &Foreign);
    HOST_CHECK_MSG(RTop.Dx.MergedUpdateId != 0, "a frame of another window is forgotten");
    W32kForgetMergedFrames(&State, &Top);
    LockDepth--;
    HOST_CHECK(RTop.Dx.MergedUpdateId == 0 && RTop.Dx.DirectPresents == 0 && RTop.Dx.DirectLinger == 0 && Mark == NULL);
    Fill(&Out);
    HOST_CHECK_MSG(Out.DxUpdateId == UpdateId, "a frame is lost with the bitmap it was merged into");
    LockDepth++;
    W32kFreeDxSurface(&State, &RTop);
    LockDepth--;
}

static VOID TestSourceGone(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    DWM_WIN Out;

    AckSlot = CHILD_SLOT;
    Request = Gpu(&Child, 200, 100, DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_LAYER, EVENT_A);
    Request.LayerOffsetX = 4;
    Request.LayerOffsetY = 6;
    Request.LayerClip.right = 50;
    Request.LayerClip.bottom = 40;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    FillChild(&Out);
    HOST_CHECK(Out.DxClientX == 24 && Out.DxClientY == 56 && Out.DxDrawWidth == 200 && Out.DxDrawHeight == 100);
    HOST_CHECK_MSG(RectIs(&Out.DxClip, 20, 50, 70, 90), "a layer is clipped to %ld,%ld,%ld,%ld", (long)Out.DxClip.left,
                   (long)Out.DxClip.top, (long)Out.DxClip.right, (long)Out.DxClip.bottom);

    Request.Action = DWM_DX_SURFACE_PLACE;
    Request.Flags = DWM_DX_PUBLISH_LAYER;
    Request.LayerOffsetX = -2;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    FillChild(&Out);
    HOST_CHECK(Out.DxClientX == 18);
    Request.Flags = DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_RETAINED;
    HOST_CHECK(AppExchange(&Request) == STATUS_INVALID_PARAMETER);

    Child.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    LockDepth++;
    W32kDeleteRedirection(&State, &RChild);
    LockDepth--;
    HOST_CHECK_MSG(RChild.Dx.GlobalShare == 0, "a destroyed child keeps its frame");
    HOST_CHECK_MSG(State.PublicationCount == 1 && References(&EventA) == 1, "a frame the compositor read is released at once");
    Child.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
    LockDepth++;
    W32kDrainDxPublications(&State, TRUE);
    LockDepth--;
    HOST_CHECK_MSG(State.PublicationCount == 0 && References(&EventA) == 0 && EventA.Header.SignalState != 0,
                   "the next frame keeps a retired frame");
    AckSlot = SURFACE_SLOT;
}

static VOID TestChildEntry(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request = Gpu(&Child, 200, 100, DWM_DX_PUBLISH_RETAINED, EVENT_A);
    DWM_WIN Out;

    AckSlot = CHILD_SLOT;
    Request.Action = DWM_DX_SURFACE_RESERVE;
    HOST_CHECK_MSG(AppExchange(&Request) == STATUS_SUCCESS && Child.Redirection == &RChild && RChild.Dx.GlobalShare == 0,
                   "a surface for a child is not reserved");
    LockDepth++;
    W32kDeleteRedirection(&State, &RChild);
    LockDepth--;

    ChildEntriesFull = TRUE;
    HOST_CHECK_MSG(AppExchange(&Request) == STATUS_INSUFFICIENT_RESOURCES, "a child gets a surface when none is left");
    Request.Action = DWM_DX_SURFACE_PUBLISH;
    HOST_CHECK(AppExchange(&Request) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(References(&EventA) == 0 && Child.Redirection == NULL);
    ChildEntriesFull = FALSE;

    State.PublicationCount = W32K_DX_MAX_PUBLICATIONS;
    HOST_CHECK(AppExchange(&Request) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(Child.Redirection == NULL, "a refused first frame leaves an entry behind");
    State.PublicationCount = 0;

    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    FillChild(&Out);
    HOST_CHECK(RectIs(&Out.DxClip, 20, 50, 220, 150));
    SetRect4(&Top.ClientRect, 150, 160, 300, 220);
    FillChild(&Out);
    HOST_CHECK_MSG(RectIs(&Out.DxClip, 50, 60, 200, 120), "a child frame reaches out of its parent's client: %ld,%ld,%ld,%ld",
                   (long)Out.DxClip.left, (long)Out.DxClip.top, (long)Out.DxClip.right, (long)Out.DxClip.bottom);
    SetRect4(&Top.ClientRect, 108, 131, 392, 292);
    Child.Style &= ~WS_VISIBLE;
    FillChild(&Out);
    HOST_CHECK_MSG(Out.DxClip.left >= Out.DxClip.right || Out.DxClip.top >= Out.DxClip.bottom, "a hidden child shows its frame");
    HOST_CHECK(Out.DxUpdateId != 0);
    Child.Style |= WS_VISIBLE;

    LockDepth++;
    W32kDeleteRedirection(&State, &RChild);
    W32kDrainDxPublications(&State, FALSE);
    LockDepth--;
    HOST_CHECK(References(&EventA) == 0);
    AckSlot = SURFACE_SLOT;
}

static VOID TestLinear(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    DWM_DX_SURFACE_EXCHANGE Update;
    ULONGLONG First;
    ULONG Generation;
    DWM_WIN Out;

    KeSetEvent(&EventA, IO_NO_INCREMENT, FALSE);
    Request = Gpu(&Top, 284, 161, 0, EVENT_A);
    Request.Action = DWM_DX_SURFACE_REGISTER;
    Request.Info.Version = DWM_DX_SURFACE_INFO_VERSION;
    Request.Info.Pitch = 1152;
    Request.Info.Width = 283;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a linear surface of another size than the client");
    Request.Info.Width = 284;
    Request.Info.Pitch = 1000;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a pitch shorter than a row");
    Request.Info.Pitch = 1152;
    Request.Info.Format = DWM_DX_FORMAT_R8G8B8A8_UNORM;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "a linear surface that is not BGRA");
    Request.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS && Request.SurfaceId == SURFACE_SLOT && Request.UpdateId == 0);
    Generation = Request.Generation;
    HOST_CHECK_MSG(OwnerCalls == 0, "a linear surface asks for the share owner");
    HOST_CHECK(References(&EventA) == 1 && State.PublicationCount == 0 && EventA.Header.SignalState != 0);
    Fill(&Out);
    HOST_CHECK_MSG(Out.DxGlobalShare == 0, "a registered surface is shown before its first update");

    Request.Action = DWM_DX_SURFACE_ISSUE;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS && Request.Generation == Generation && Request.UpdateId == 7);
    First = Request.UpdateId;
    HOST_CHECK(EventA.Header.SignalState == 0);
    HOST_CHECK_MSG(AppExchange(&Request) == STATUS_DEVICE_BUSY, "an update is issued over one not yet sent");

    Update = Request;
    Update.Action = DWM_DX_SURFACE_UPDATE;
    Update.UpdateId = First + 1;
    HOST_CHECK(AppExchange(&Update) == STATUS_INVALID_PARAMETER);
    Update.UpdateId = First;
    Update.Flags = 0x40;
    HOST_CHECK(AppExchange(&Update) == STATUS_INVALID_PARAMETER);
    Update.Flags = DWM_DX_UPDATE_PREMULTIPLIED;
    Wakes = 0;
    HOST_CHECK(AppExchange(&Update) == STATUS_SUCCESS && RTop.Dx.PublishedUpdateId == First && Wakes == 1);
    Fill(&Out);
    HOST_CHECK(Out.DxUpdateId == First && Out.DxPitch == 1152 && Out.DxDrawWidth == 284 && Out.DxDrawHeight == 161);
    HOST_CHECK(Out.LayerFlags == DWM_WINDOW_DX_PREMULTIPLIED_ALPHA);

    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS && Request.UpdateId == First + 1);
    Update.UpdateId = Request.UpdateId;
    Update.Flags = DWM_DX_UPDATE_CANCEL;
    HOST_CHECK(AppExchange(&Update) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RTop.Dx.ConsumedUpdateId == First + 1 && EventA.Header.SignalState != 0 && RTop.Dx.PublishedUpdateId == First,
                   "a cancelled update is not given back");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Generation, First) == STATUS_SUCCESS);
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Generation + 1, First) == STATUS_INVALID_PARAMETER);

    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    SetRect4(&Top.ClientRect, 108, 131, 390, 292);
    Update.UpdateId = Request.UpdateId;
    Update.Flags = 0;
    HOST_CHECK_MSG(AppExchange(&Update) == STATUS_NOT_FOUND && RTop.Dx.ConsumedUpdateId == Request.UpdateId &&
                       EventA.Header.SignalState != 0,
                   "an update for a client of another size is shown");
    HOST_CHECK(AppExchange(&Request) == STATUS_INVALID_PARAMETER);
    SetRect4(&Top.ClientRect, 108, 131, 392, 292);

    Request.Action = DWM_DX_SURFACE_UNREGISTER;
    KeClearEvent(&EventA);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    HOST_CHECK(References(&EventA) == 0 && EventA.Header.SignalState != 0 && RTop.Dx.GlobalShare == 0);
}

static BOOLEAN DirtyIs(const DWM_WIN *Out, ULONGLONG Previous, ULONG Count)
{
    return Out->DxPreviousUpdateId == Previous && Out->DxDirty.Count == Count;
}

static VOID TestFlip(VOID)
{
    const ULONG Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    DWM_DX_SURFACE_EXCHANGE Request;
    ULONGLONG First, Second, Third;
    DWM_WIN Out;

    Request = Gpu(&Top, 284, 161, Flags | DWM_DX_PUBLISH_UNSCALED | DWM_DX_PUBLISH_NT_HANDLE, EVENT_A);
    Request.GlobalShare = 0x24;
    Request.Rotation = DWM_DX_ROTATION_270;
    Request.ColorSpace = 12;
    ResolveCalls = 0;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ResolveCalls == 1 && !ResolveUnderUserLock, "an NT handle is resolved under the user lock");
    HOST_CHECK_MSG(Request.GlobalShare == 0x24 && (Request.Flags & DWM_DX_PUBLISH_NT_HANDLE),
                   "a producer learns the global share of its NT handle");
    HOST_CHECK(OwnerShare == SHARE);
    Fill(&Out);
    HOST_CHECK(Out.DxGlobalShare == SHARE && Out.DxRotation == DWM_DX_ROTATION_270 && Out.DxColorSpace == 12);
    HOST_CHECK(Out.LayerFlags == (DWM_WINDOW_DX_RETAINED | DWM_WINDOW_DX_FLIP | DWM_WINDOW_DX_UNSCALED));
    HOST_CHECK(DirtyIs(&Out, 0, 0));
    Unpublish();

    Request = Gpu(&Top, 284, 161, Flags, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    First = Request.UpdateId;
    Fill(&Out);
    HOST_CHECK_MSG(DirtyIs(&Out, 0, 0), "a first frame says what changed");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Request.Generation, First) == STATUS_SUCCESS);

    Request = Gpu(&Top, 284, 161, Flags, EVENT_B);
    Request.GlobalShare = SHARE + 0x40;
    Request.UpdateId = First;
    Request.Dirty.Count = 1;
    Request.Dirty.Rects[0].right = 10;
    Request.Dirty.Rects[0].bottom = 10;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Second = Request.UpdateId;
    Fill(&Out);
    HOST_CHECK_MSG(DirtyIs(&Out, First, 1) && RectIs(&Out.DxDirty.Rects[0], 0, 0, 10, 10),
                   "a changed rectangle does not reach the compositor");

    /* The compositor did not acknowledge the second frame, so the third reports the changes of both */
    Request = Gpu(&Top, 284, 161, Flags, EVENT_A);
    Request.UpdateId = Second;
    Request.Dirty.Count = 1;
    Request.Dirty.Rects[0].left = 200;
    Request.Dirty.Rects[0].top = 100;
    Request.Dirty.Rects[0].right = 210;
    Request.Dirty.Rects[0].bottom = 110;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Third = Request.UpdateId;
    Fill(&Out);
    HOST_CHECK_MSG(DirtyIs(&Out, First, 2), "a frame that was not acknowledged loses its changes");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Request.Generation, Third) == STATUS_SUCCESS);
    Fill(&Out);
    HOST_CHECK_MSG(DirtyIs(&Out, Third, 0), "an acknowledged frame keeps its changes");

    /* Another publication came between, so the changes are not relative to the shown frame */
    Request = Gpu(&Top, 284, 161, Flags, EVENT_B);
    Request.UpdateId = Second;
    Request.Dirty.Count = 1;
    Request.Dirty.Rects[0].right = 10;
    Request.Dirty.Rects[0].bottom = 10;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Fill(&Out);
    HOST_CHECK_MSG(DirtyIs(&Out, 0, 0), "changes against an older frame are taken as exact");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Request.Generation, Request.UpdateId) == STATUS_SUCCESS);

    /* A stretched frame refreshes the whole layer */
    First = Request.UpdateId;
    Request = Gpu(&Top, 284, 161, Flags, EVENT_A);
    Request.UpdateId = First;
    Request.Dirty.Count = 1;
    Request.Dirty.Rects[0].right = 10;
    Request.Dirty.Rects[0].bottom = 10;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Top.ClientRect.right += 8;
    Fill(&Out);
    HOST_CHECK_MSG(DirtyIs(&Out, 0, 0), "the changes of a stretched frame are not mapped");
    Top.ClientRect.right -= 8;
    Unpublish();
}

/* The compositor ends and the next one starts */
static VOID TestCompositorRestart(VOID)
{
    const ULONG Flip = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    PEPROCESS Compositor = State.Compositor;
    DWM_DX_SURFACE_EXCHANGE Request, Held;
    ULONG Outstanding;
    BOOLEAN Kept;
    DWM_WIN Out;

    KeSetEvent(&EventA, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&EventB, IO_NO_INCREMENT, FALSE);
    Outstanding = HostPoolAllocations - HostPoolFrees;

    /* A frame that was not presented with a flip model is drawn again by the program */
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_RETAINED, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Fill(&Out);
    State.Compositor = NULL;
    LockDepth++;
    Kept = W32kParkDxSurface(&State, &RTop);
    W32kDrainDxPublications(&State, FALSE);
    LockDepth--;
    HOST_CHECK_MSG(!Kept && State.PublicationCount == 0 && References(&EventA) == 0, "a frame that is not a flip frame is kept");
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    State.Compositor = Compositor;
    KeSetEvent(&EventA, IO_NO_INCREMENT, FALSE);

    /* The compositor held an older frame and the last one of a flip chain */
    Held = Gpu(&Top, 284, 161, Flip, EVENT_A);
    HOST_CHECK(AppExchange(&Held) == STATUS_SUCCESS);
    Fill(&Out);
    Request = Gpu(&Top, 284, 161, Flip, EVENT_B);
    Request.GlobalShare = SHARE + 0x40;
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    Fill(&Out);
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Request.Generation, Request.UpdateId) == STATUS_SUCCESS);
    State.Compositor = NULL;
    LockDepth++;
    Kept = W32kParkDxSurface(&State, &RTop);
    W32kDrainDxPublications(&State, FALSE);
    LockDepth--;
    HOST_CHECK_MSG(Kept && RTop.Dx.Publication != NULL && State.PublicationCount == 1, "the last flip frame ends with the compositor");
    HOST_CHECK_MSG(References(&EventA) == 0 && EventA.Header.SignalState != 0, "a frame the ended compositor held is never released");

    /* Flip frames go on without a compositor, others do not */
    Held = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_RETAINED, EVENT_A);
    HOST_CHECK_MSG(AppExchange(&Held) == STATUS_DEVICE_NOT_READY, "a frame nobody can show is taken");
    Held = Gpu(&Top, 284, 161, Flip, EVENT_A);
    HOST_CHECK_MSG(AppExchange(&Held) == STATUS_SUCCESS, "a flip frame is refused without a compositor");
    HOST_CHECK_MSG(State.PublicationCount == 1 && References(&EventB) == 0 && EventB.Header.SignalState != 0,
                   "a frame no compositor read is not released by the next one (%lu held)", (unsigned long)State.PublicationCount);

    State.Compositor = Compositor;
    Fill(&Out);
    HOST_CHECK_MSG(Out.DxGlobalShare == SHARE && Out.DxUpdateId == Held.UpdateId && DirtyIs(&Out, 0, 0),
                   "the next compositor does not get the last frame as a whole");
    HOST_CHECK(DwmExchange(DWM_DX_SURFACE_CONSUMED, Held.Generation, Held.UpdateId) == STATUS_SUCCESS);
    Unpublish();
    HOST_CHECK(State.PublicationCount == 0 && HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID TestOtherProcess(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    ULONG Generation;

    OtherThread.Desktop = AppThread.Desktop;
    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP, EVENT_A);
    HOST_CHECK_MSG(Exchange((PEPROCESS)&OtherProcessObject, &Request) == STATUS_SUCCESS,
                   "a process cannot present to a window of another process");
    Generation = Request.Generation;
    Request.Action = DWM_DX_SURFACE_UNREGISTER;
    HOST_CHECK_MSG(Exchange((PEPROCESS)&OtherProcessObject, &Request) == STATUS_SUCCESS && RTop.Dx.GlobalShare == 0,
                   "a process cannot take its frame off a window of another process");

    Request = Gpu(&Top, 284, 161, DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP, EVENT_A);
    HOST_CHECK(AppExchange(&Request) == STATUS_SUCCESS);
    HOST_CHECK(Request.Generation != Generation);
    Request.Action = DWM_DX_SURFACE_UNREGISTER;
    HOST_CHECK_MSG(Exchange((PEPROCESS)&OtherProcessObject, &Request) == STATUS_ACCESS_DENIED && RTop.Dx.GlobalShare != 0,
                   "a process takes a frame of the window's owner off");
    Unpublish();
}

int main(void)
{
    InitializeListHead(&State.Redirections);
    InitializeListHead(&State.Publications);
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    KeInitializeEvent(&EventA, NotificationEvent, TRUE);
    KeInitializeEvent(&EventB, NotificationEvent, TRUE);
    KeInitializeEvent(&EventSync, SynchronizationEvent, FALSE);

    AppProcess.Process = (PEPROCESS)&AppProcessObject;
    DwmProcess.Process = (PEPROCESS)&DwmProcessObject;
    OtherProcess.Process = (PEPROCESS)&OtherProcessObject;
    AppThread.Process = &AppProcess;
    DwmThread.Process = &DwmProcess;
    OtherThread.Process = &OtherProcess;

    DesktopWindow.Header.Handle = (HANDLE)0x1000;
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    DesktopWindow.Thread = &DwmThread;
    Top.Header.Handle = (HANDLE)0x1002;
    Top.Parent = &DesktopWindow;
    Top.Thread = &AppThread;
    SetRect4(&Top.WindowRect, 100, 100, 400, 300);
    SetRect4(&Top.ClientRect, 108, 131, 392, 292);
    Child.Header.Handle = (HANDLE)0x1004;
    Child.Parent = &Top;
    Child.Thread = &AppThread;
    Child.Style = WS_CHILD | WS_VISIBLE;
    SetRect4(&Child.ClientRect, 120, 150, 320, 250);
    Child.WindowRect = Child.ClientRect;
    Foreign.Header.Handle = (HANDLE)0x1006;
    Foreign.Parent = &DesktopWindow;
    Foreign.Thread = &OtherThread;
    DwmWindow.Header.Handle = (HANDLE)0x1008;
    DwmWindow.Parent = &DesktopWindow;
    DwmWindow.Thread = &DwmThread;

    TestShape();
    TestValidation();
    OwnerCalls = 0;
    TestRetained();
    HOST_CHECK(OwnerCalls == 3);
    TestCopied();
    TestSourceGone();
    OwnerCalls = 0;
    TestLinear();
    Unpublish();
    TestFlip();
    TestCompositorRestart();
    TestOtherProcess();
    HOST_CHECK(State.PublicationCount == 0 && References(&EventA) == 0 && References(&EventB) == 0);
    HOST_CHECK(LockDepth == 0 && DamageLocks == 0);
    TestRetiredScanout();
    TestChildEntry();
    TestDirect();
    return HOST_CHECK_DONE();
}
