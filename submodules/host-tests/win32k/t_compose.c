/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor channel: attach, the frames it pulls, the bitmaps it opens, DwmFlush and its exit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/gdip.h"
#undef KeQueryInterruptTime
#define KeQueryInterruptTime() Clock
static unsigned long long Clock = 1;
#include "subsystems/win/win32k/win32kfull/compose.c"
#include <hostrt.h>
#include "unscaled.h"
#include "session.h"
#include <stdlib.h>
#include <string.h>
#include "flipcalls.h"

#define MAX_REFS 16
#define MAX_EVENTS 4

typedef struct _REF
{
    PVOID Object;
    LONG References;
} REF, *PREF;

typedef VOID (*PWAIT_HOOK)(PVOID Object);

typedef struct _PROP
{
    PW32K_WINDOW Window;
    PCWSTR Name;
    ULONG_PTR Value;
} PROP;

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kComposeSessionPart };

static int SectionTypeObject, EventTypeObject;
POBJECT_TYPE MmSectionObjectType = (POBJECT_TYPE)&SectionTypeObject;
static POBJECT_TYPE EventType = (POBJECT_TYPE)&EventTypeObject;
POBJECT_TYPE *ExEventObjectType = &EventType;

static REF Refs[MAX_REFS];
static PROP Props[8];
static ULONG TickNow;
static ULONG Animations = 1;
static LNTWINDOWSHADOW ThemeShadow;
static ULONG RefCount;
static KEVENT Events[MAX_EVENTS];
static ULONG EventCount;
static ULONG ClosedHandles;
static HANDLE LastClosed;

static BOOLEAN AwaitsPaint;
static ULONG BitmapCalls;
static LONG LockDepth;
static BOOLEAN Exclusive;
static LONG CriticalDepth;
static LONG ModeLockDepth;
static PEPROCESS CurrentProcess;
static int AppProcessObject, DwmProcessObject, OtherProcessObject;
static W32K_PROCESS AppProcess, DwmProcess;
static W32K_THREAD AppThread, DwmThread;
static W32K_DESKTOP Desktop;
static W32K_WINDOW DesktopWindow, A, B;
static W32K_PDEV Pdev;
static W32K_SURFACE Primary;
static W32K_REDIRECTION RA, RB;
static int SectionA, SectionB, RetiredB;

static BOOLEAN ComposedFrame;
static W32K_SURFACE UndrawnSurface;

static PEPROCESS SetCompositorProcess;
static ULONG SetCompositorCalls;
static ULONG ScreenCopyDrops;
static ULONG InvalidateCalls;
static ULONG RedrawCalls;
static PW32K_WINDOW RedrawnWindow;
static ULONG RedrawFlags;
static ULONG DeleteCalls;
static ULONG AdoptCalls;
static ULONG Snapshots;
static ULONG ChangePosts;
static W32K_QUEUE AppQueue;
static ULONG WaitCalls;
static PWAIT_HOOK WaitHook;
static PVOID DCompParam;
static BOOLEAN DCompUnderUserLock;
static PVOID DxParam;
static BOOLEAN DxUnderUserLock;
static ULONG DrainCalls;
static ULONG RetiredDrains;
static ULONG DxFills;
static ULONG BlurFills;
static ULONG ShapeFills;
static ULONG AttributeFills;
static ULONG FrameReadFills;
static ULONG ReadFails;
static ULONG ScreenInputs;
static BOOLEAN ScreenInputMirror;
static ULONG ScreenInputServed;
static ULONG ScreenFills;
static ULONG ScreenFillDirty;
static ULONG ScreenFillHeld;
static ULONG ScreenFails;
static ULONG PullMirror;
static ULONG PullServed;
static ULONG PullPointer;
static ULONG PointerReports;
static BOOLEAN PointerComposed;
static ULONG PointerReads;
static ULONG PointerOffs;
static PVOID ChromeParam;
static BOOLEAN ChromeUnderUserLock;
static PVOID OutputParam;
static BOOLEAN OutputUnderUserLock;
static ULONG OutputReleases;
static BOOLEAN OutputReleaseUnderUserLock;
static W32K_RGN ShapeB;
static PVOID BlurParam;
static BOOLEAN BlurUnderUserLock;
static PVOID OpenedObject;
static ACCESS_MASK OpenedAccess;
static KPROCESSOR_MODE OpenedMode;
static POBJECT_TYPE OpenedType;

static union
{
    DWM_FRAME_HEADER Header;
    ULONGLONG Align;
    UCHAR Bytes[DWM_FRAME_BYTES];
} Frame;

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

    HOST_CHECK_MSG(Ref->References > 0, "an object is dereferenced once too often");
    return --Ref->References;
}

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
    LockDepth++;
    Exclusive = TRUE;
}

VOID NTAPI W32kEnterUserShared(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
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
VOID KeEnterCriticalRegion(VOID) { CriticalDepth++; }
VOID KeLeaveCriticalRegion(VOID)
{
    HOST_CHECK(CriticalDepth > 0);
    CriticalDepth--;
}
BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return CriticalDepth > 0; }
PEPROCESS PsGetCurrentProcess(VOID) { return CurrentProcess; }

static BOOLEAN DwmIsWow64;
static int DwmPeb32;

PVOID NTAPI PsGetProcessWow64Process(PEPROCESS Process)
{
    return DwmIsWow64 && Process == (PEPROCESS)&DwmProcessObject ? (PVOID)&DwmPeb32 : NULL;
}

NTSTATUS NTAPI ZwQueryInformationProcess(HANDLE ProcessHandle, PROCESSINFOCLASS ProcessInformationClass,
                                         PVOID ProcessInformation, ULONG ProcessInformationLength, PULONG ReturnLength)
{
    static const WCHAR DwmImage[] = L"c:\\windows\\system32\\DWM.EXE";
    static const WCHAR OtherImage[] = L"C:\\Windows\\System32\\dwm.exe";
    static const WCHAR AppImage[] = L"C:\\Users\\Public\\dwm.exe";
    const WCHAR *Image;
    SIZE_T Bytes;
    PUNICODE_STRING Name;
    ULONG Needed;

    HOST_CHECK(ProcessHandle == NtCurrentProcess());
    HOST_CHECK(ProcessInformationClass == ProcessImageFileNameWin32);
    if (CurrentProcess == (PEPROCESS)&DwmProcessObject)
    {
        Image = DwmImage;
        Bytes = sizeof(DwmImage) - sizeof(WCHAR);
    }
    else if (CurrentProcess == (PEPROCESS)&OtherProcessObject)
    {
        Image = OtherImage;
        Bytes = sizeof(OtherImage) - sizeof(WCHAR);
    }
    else
    {
        Image = AppImage;
        Bytes = sizeof(AppImage) - sizeof(WCHAR);
    }
    Needed = (ULONG)(sizeof(UNICODE_STRING) + Bytes);
    *ReturnLength = Needed;
    if (ProcessInformationLength < Needed)
        return STATUS_INFO_LENGTH_MISMATCH;
    Name = ProcessInformation;
    Name->Buffer = (PWCH)(Name + 1);
    Name->Length = Name->MaximumLength = (USHORT)Bytes;
    RtlCopyMemory(Name->Buffer, Image, Bytes);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateEvent(PHANDLE EventHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                             EVENT_TYPE EventType, BOOLEAN InitialState)
{
    (VOID)DesiredAccess;
    (VOID)ObjectAttributes;
    HOST_CHECK_MSG(EventType == SynchronizationEvent && !InitialState, "the wake event is not an unsignalled auto-reset event");
    HOST_CHECK(EventCount < MAX_EVENTS);
    KeInitializeEvent(&Events[EventCount], EventType, InitialState);
    FindRef(&Events[EventCount])->References = 1;
    *EventHandle = (HANDLE)(ULONG_PTR)(0x40 + EventCount * 4);
    EventCount++;
    return STATUS_SUCCESS;
}

static PKEVENT EventOfHandle(HANDLE Handle)
{
    ULONG_PTR Index = ((ULONG_PTR)Handle - 0x40) / 4;

    HOST_CHECK(Index < EventCount);
    return &Events[Index];
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    (VOID)DesiredAccess;
    HOST_CHECK(ObjectType == EventType);
    HOST_CHECK(AccessMode == KernelMode);
    HOST_CHECK(HandleInformation == NULL);
    *Object = EventOfHandle(Handle);
    ObfReferenceObject(*Object);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    ClosedHandles++;
    LastClosed = Handle;
    ObfDereferenceObject(EventOfHandle(Handle));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObOpenObjectByPointer(PVOID Object, ULONG HandleAttributes, PACCESS_STATE PassedAccessState,
                                     ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType, KPROCESSOR_MODE AccessMode,
                                     PHANDLE Handle)
{
    (VOID)HandleAttributes;
    HOST_CHECK(PassedAccessState == NULL);
    HOST_CHECK_MSG(References(Object) > 0, "a section is opened without a reference");
    OpenedObject = Object;
    OpenedAccess = DesiredAccess;
    OpenedType = ObjectType;
    OpenedMode = AccessMode;
    *Handle = (HANDLE)Object;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObCloseHandle(HANDLE Handle, KPROCESSOR_MODE PreviousMode)
{
    (VOID)Handle;
    (VOID)PreviousMode;
    HOST_CHECK_MSG(FALSE, "an opened section handle is closed");
    return STATUS_SUCCESS;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                               PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(WaitReason == WrUserRequest);
    HOST_CHECK_MSG(WaitMode == UserMode, "a DwmFlush wait cannot be interrupted by its thread's termination");
    HOST_CHECK(!Alertable && Timeout == NULL);
    HOST_CHECK_MSG(LockDepth == 0, "DwmFlush waits holding the user lock");
    HOST_CHECK_MSG(CriticalDepth == 0, "DwmFlush waits holding the damage lock");
    WaitCalls++;
    HOST_CHECK_MSG(Header->SignalState == 0, "the present gate is open before the frame is presented");
    if (WaitHook != NULL)
        WaitHook(Object);
    HOST_CHECK_MSG(Header->SignalState != 0, "DwmFlush would wait forever");
    return STATUS_WAIT_0;
}

VOID NTAPI W32kSetCompositor(PEPROCESS Process)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    SetCompositorCalls++;
    SetCompositorProcess = Process;
}

VOID W32kDropScreenCopy(VOID)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(W32kComposeState()->Compositor == NULL, "the compositor can still send a copy of the screen");
    HOST_CHECK_MSG(RedrawCalls == 0, "the desktop is painted before the display driver leaves the copy");
    ScreenCopyDrops++;
}

VOID W32kInvalidateDces(VOID)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    InvalidateCalls++;
}

PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return &Desktop; }
PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Object)
{
    HOST_CHECK(Object == &Desktop);
    return &DesktopWindow;
}

VOID W32kRedrawWindow(PW32K_WINDOW Window, const W32K_RGN *Region, ULONG Flags)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK(Region == NULL);
    RedrawCalls++;
    RedrawnWindow = Window;
    RedrawFlags = Flags;
}

PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID) { return &Pdev; }
static RECT VirtualScreen = { 0, 0, 640, 480 };
VOID NTAPI W32kGetVirtualScreenLocked(PRECT Rect) { *Rect = VirtualScreen; }
VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID) { ModeLockDepth++; }
VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID)
{
    HOST_CHECK(ModeLockDepth > 0);
    ModeLockDepth--;
}
static BOOLEAN CommitPending;
static PW32K_WINDOW ChangedWindow;
VOID W32kCompositionWindowChanged(PW32K_WINDOW Window) { ChangedWindow = Window; }
BOOLEAN NTAPI W32kDCompositionHasPending(VOID) { return CommitPending; }
ULONG NTAPI W32kDCompositionQueryWindowTargets(HWND TopLevel) { (VOID)TopLevel; return 0; }
ULONG NTAPI W32kGetDisplayTurnsLocked(PULONG Turns)
{
    *Turns = DMDO_90 << 2;
    return 2;
}

VOID NTAPI W32kGetCursorPosition(PPOINT Position)
{
    Position->x = 5;
    Position->y = 6;
}

NTSTATUS NTAPI W32kDCompositionCall(PVOID Request)
{
    DCompParam = Request;
    DCompUnderUserLock = W32kIsUserLocked();
    return STATUS_SUCCESS;
}

static BOOLEAN LayerHidden, LayerShapeChanged;

VOID W32kUpdateLayersBelow(PW32K_WINDOW Root) { HOST_CHECK(Root != NULL); }
VOID W32kFitLayerBitmap(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection) { (VOID)State; HOST_CHECK(Redirection->Child); }

VOID W32kFinishLayerFrame(PW32K_REDIRECTION Redirection, const DWM_WIN *Top, PDWM_WIN Out)
{
    HOST_CHECK(Redirection->Child && Out > Top);
}

BOOLEAN W32kFillLayerShape(PW32K_REDIRECTION Redirection, PDWM_WIN Out, PRECTL ShapeRects, PULONG ShapeCount)
{
    BOOLEAN Changed = LayerShapeChanged;

    HOST_CHECK(Redirection->Child);
    Out->LayerFlags |= DWM_WINDOW_SHAPED;
    Out->ShapeRectBase = *ShapeCount;
    Out->ShapeRectCount = LayerHidden ? 0 : 1;
    if (!LayerHidden)
    {
        ShapeRects[*ShapeCount].left = 0;
        ShapeRects[*ShapeCount].top = 0;
        ShapeRects[*ShapeCount].right = Out->cx;
        ShapeRects[*ShapeCount].bottom = Out->cy;
        (*ShapeCount)++;
    }
    LayerShapeChanged = FALSE;
    return Changed;
}

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window)
{
    while (Window->Parent != NULL && Window->Parent != &DesktopWindow)
        Window = Window->Parent;
    return Window->Parent != NULL ? Window : NULL;
}

BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW TopLevel)
{
    return W32kComposeState()->Compositor != NULL && !(TopLevel->Flags & W32K_WINDOW_KERNEL_DESTROYED);
}

VOID W32kUpdateRedirectionParent(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Redirection->Window);

    if (TopLevel == NULL || !W32kIsComposedTopLevel(TopLevel))
        W32kDeleteRedirection(State, Redirection);
    else
        HOST_CHECK(Redirection->Child == (TopLevel != Redirection->Window));
}

BOOLEAN W32kGetWindowFrameRegion(PW32K_WINDOW Window, PW32K_RGN Region)
{
    PW32K_WINDOW Above;

    W32kRgnInitialize(Region);
    W32kRgnSetRect(Region, Window->ClientRect.left, Window->ClientRect.top, Window->ClientRect.right,
                   Window->ClientRect.bottom);
    if (Window->SiblingLink.Blink != &Window->Parent->Children)
    {
        Above = CONTAINING_RECORD(Window->SiblingLink.Blink, W32K_WINDOW, SiblingLink);
        HOST_CHECK(W32kRgnCombineRect(Region, Region, &Above->WindowRect, RGN_DIFF));
    }
    return TRUE;
}

HWND NTAPI W32kDCompositionNextTargetWindow(HWND TopLevel, PULONG BindingId)
{
    (VOID)TopLevel;
    (VOID)BindingId;
    return NULL;
}

BOOLEAN W32kIsRedirectedTopLevel(PW32K_WINDOW TopLevel)
{
    return W32kIsComposedTopLevel(TopLevel) && !(TopLevel->ExStyle & WS_EX_NOREDIRECTIONBITMAP);
}

static BOOLEAN SameName(PCWSTR Left, PCWSTR Right)
{
    while (*Left != 0 && *Left == *Right)
    {
        Left++;
        Right++;
    }
    return *Left == *Right;
}

static PROP *FindProp(PW32K_WINDOW Window, PCWSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Props); Index++)
    {
        if (Props[Index].Window == Window && SameName(Props[Index].Name, Name))
            return &Props[Index];
    }
    return NULL;
}

static VOID SetWindowProp(PW32K_WINDOW Window, PCWSTR Name, ULONG_PTR Value)
{
    PROP *Prop = FindProp(Window, Name);
    ULONG Index;

    for (Index = 0; Prop == NULL && Index < ARRAYSIZE(Props); Index++)
    {
        if (Props[Index].Window == NULL)
            Prop = &Props[Index];
    }
    HOST_CHECK(Prop != NULL);
    if (Prop == NULL)
        return;
    Prop->Window = Value != 0 ? Window : NULL;
    Prop->Name = Name;
    Prop->Value = Value;
}

HANDLE W32kGetPropertyByName(PW32K_WINDOW Window, PCWSTR Name)
{
    PROP *Prop = FindProp(Window, Name);

    HOST_CHECK_MSG(LockDepth > 0, "a window property is read without the user lock");
    return Prop != NULL ? (HANDLE)Prop->Value : NULL;
}

const LNTWINDOWSHADOW *W32kLntWindowShadow(VOID)
{
    HOST_CHECK(LockDepth > 0);
    return &ThemeShadow;
}

ULONG W32kGetTickCount(VOID)
{
    return TickNow;
}

ULONG NTAPI W32kGetSystemParameterLocked(UINT Action)
{
    HOST_CHECK(Action == SPI_GETCLIENTAREAANIMATION && LockDepth > 0 && Exclusive);
    return Animations;
}

NTSTATUS W32kDwmDxSurfaceRequest(PVOID User)
{
    DxParam = User;
    DxUnderUserLock = W32kIsUserLocked();
    return STATUS_PENDING;
}

VOID W32kDrainDxPublications(PW32K_COMPOSE_SESSION State, BOOLEAN RetiredOnly)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK(State == W32kComposeState());
    DrainCalls++;
    if (RetiredOnly)
    {
        RetiredDrains++;
        return;
    }
    HOST_CHECK_MSG(IsListEmpty(&State->Redirections), "client surfaces are drained before every entry released its own");
}

BOOLEAN W32kHasDxContent(PW32K_REDIRECTION Redirection)
{
    return Redirection->Dx.GlobalShare != 0 && Redirection->Dx.PublishedUpdateId != 0;
}

VOID W32kFillFrameDx(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection, PDWM_WIN Out)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK(State == W32kComposeState());
    HOST_CHECK_MSG(Out->SurfaceId == Redirection->SurfaceId && (Out->WindowHandle != 0) == !Redirection->Child,
                   "the client surface fields are filled before the window's own");
    DxFills++;
    if (W32kHasDxContent(Redirection))
    {
        Out->DxGlobalShare = Redirection->Dx.GlobalShare;
        Out->DxUpdateId = Redirection->Dx.PublishedUpdateId;
        Out->DxClip.left = Redirection->Window->ClientRect.left - Out->x;
        Out->DxClip.top = Redirection->Window->ClientRect.top - Out->y;
        Out->DxClip.right = Redirection->Window->ClientRect.right - Out->x;
        Out->DxClip.bottom = Redirection->Window->ClientRect.bottom - Out->y;
    }
}

VOID W32kFillFrameBlur(PW32K_REDIRECTION Redirection, PDWM_WIN Out, PRECTL BlurRects, PULONG BlurCount)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(Out->SurfaceId == Redirection->SurfaceId, "the blur fields are filled before the window's own");
    HOST_CHECK(*BlurCount <= DWM_MAX_BLUR_RECTS);
    BlurFills++;
    Out->BlurRectBase = *BlurCount;
    Out->BlurRectCount = 0;
    if (!(Redirection->Blur.Flags & DWM_BLUR_ENABLE))
        return;
    Out->BlurFlags = DWM_BLUR_ENABLE;
    BlurRects[*BlurCount].left = (LONG)Redirection->SurfaceId;
    BlurRects[*BlurCount].top = 1;
    BlurRects[*BlurCount].right = 2;
    BlurRects[*BlurCount].bottom = 3;
    (*BlurCount)++;
    Out->BlurRectCount = 1;
}

VOID W32kFillFrameAttributes(PW32K_REDIRECTION Redirection, PDWM_WIN Out)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(Out->SurfaceId == Redirection->SurfaceId, "the frame attributes are filled before the window's own");
    AttributeFills++;
    HOST_CHECK_MSG(ShapeFills == AttributeFills, "the frame attributes are filled before the window's shape");
    Out->CornerRadius = Redirection->SurfaceId + 7;
}

VOID W32kFillFrameShape(PW32K_REDIRECTION Redirection, PDWM_WIN Out, PRECTL ShapeRects, PULONG ShapeCount)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(Out->SurfaceId == Redirection->SurfaceId, "the shape fields are filled before the window's own");
    HOST_CHECK(*ShapeCount <= DWM_MAX_SHAPE_RECTS);
    ShapeFills++;
    Out->ShapeRectBase = *ShapeCount;
    Out->ShapeRectCount = 0;
    if (Redirection->Window->WindowRegion == NULL)
        return;
    Out->LayerFlags |= DWM_WINDOW_SHAPED;
    ShapeRects[*ShapeCount].left = (LONG)Redirection->SurfaceId;
    ShapeRects[*ShapeCount].top = 4;
    ShapeRects[*ShapeCount].right = 5;
    ShapeRects[*ShapeCount].bottom = 6;
    (*ShapeCount)++;
    Out->ShapeRectCount = 1;
}

VOID W32kFillFrameRead(PW32K_COMPOSE_SESSION State, PDWM_FRAME_HEADER Frame)
{
    HOST_CHECK(State == W32kComposeState() && W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(Frame->Magic == DWM_FRAME_MAGIC, "the pending read is filled before the frame header");
    FrameReadFills++;
    Frame->ChromeRequest = 0x5150 + FrameReadFills;
    Frame->ChromeWindow = 0x1234;
}

VOID W32kPictureFrameBuilt(PW32K_COMPOSE_SESSION State, BOOLEAN Dirty)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Dirty);
}

VOID W32kFailWindowReads(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == W32kComposeState() && W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(State->Compositor != NULL, "the pending reads fail after the compositor is gone");
    ReadFails++;
}

VOID W32kTakeScreenReadInput(PW32K_COMPOSE_SESSION State, ULONG MirrorFlags, ULONG Served)
{
    HOST_CHECK(State == W32kComposeState() && W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(State->Compositor == PsGetCurrentProcess(), "another process reports the screen mirror");
    ScreenInputs++;
    ScreenInputMirror = MirrorFlags == DWM_MIRROR_POSSIBLE;
    ScreenInputServed = Served;
}

VOID W32kSetCopyLeavesOut(PW32K_COMPOSE_SESSION State, BOOLEAN Excluded)
{
    HOST_CHECK(State == W32kComposeState() && W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(ScreenFills < ScreenInputs, "the excluded windows are counted after the screen read is asked");
    HOST_CHECK(!Excluded);
}

BOOLEAN W32kAnnounceSoftwarePointer(VOID)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    return FALSE;
}

VOID W32kFillFrameScreenRead(PW32K_COMPOSE_SESSION State, PDWM_FRAME_HEADER Frame)
{
    HOST_CHECK(State == W32kComposeState() && W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(ScreenFills < ScreenInputs, "the screen read is asked before the compositor's report is taken");
    ScreenFills++;
    ScreenFillDirty = Frame->Dirty;
    ScreenFillHeld = Frame->Held;
    Frame->ScreenReadRequest = 0x70 + ScreenFills;
}

VOID W32kFailScreenReads(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == W32kComposeState() && W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(State->Compositor != NULL, "the screen reads fail after the compositor is gone");
    ScreenFails++;
}

VOID W32kSetPointerComposed(BOOLEAN Composed)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK_MSG(W32kComposeState()->Compositor != NULL, "the pointer is given back after the compositor is gone");
    if (Composed)
    {
        HOST_CHECK_MSG(W32kComposeState()->Compositor == PsGetCurrentProcess(), "another process takes the pointer");
        PointerReports++;
    }
    else
    {
        PointerOffs++;
    }
    PointerComposed = Composed;
}

VOID W32kGetComposedPointer(PHANDLE Cursor, PULONG Step)
{
    HOST_CHECK(W32kIsUserLocked());
    HOST_CHECK_MSG(PointerReads < ScreenInputs, "the pointer is read before the compositor's report is taken");
    PointerReads++;
    *Cursor = (HANDLE)(ULONG_PTR)0x10005;
    *Step = 3;
}

NTSTATUS W32kDwmChromeRequest(PVOID User)
{
    ChromeParam = User;
    ChromeUnderUserLock = W32kIsUserLocked();
    return STATUS_PENDING;
}

NTSTATUS W32kDwmSetGpuOutputRequest(PVOID User)
{
    OutputParam = User;
    OutputUnderUserLock = W32kIsUserLocked();
    return STATUS_PENDING;
}

VOID W32kReleaseGpuOutputs(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == W32kComposeState());
    OutputReleaseUnderUserLock |= W32kIsUserLocked();
    OutputReleases++;
}

NTSTATUS W32kDwmSetBlurRequest(PVOID User)
{
    BlurParam = User;
    BlurUnderUserLock = W32kIsUserLocked();
    return STATUS_PENDING;
}

VOID W32kDeleteRedirection(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK(State == W32kComposeState());
    HOST_CHECK(Redirection->Window->Redirection == Redirection);
    HOST_CHECK(State->Surfaces[Redirection->SurfaceId] == Redirection);
    RemoveEntryList(&Redirection->Link);
    Redirection->Window->Redirection = NULL;
    State->Surfaces[Redirection->SurfaceId] = NULL;
    DeleteCalls++;
}

VOID W32kParkRedirection(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection)
{
    W32kDeleteRedirection(State, Redirection);
}

VOID W32kAdoptRedirections(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    HOST_CHECK(State == W32kComposeState());
    HOST_CHECK_MSG(State->Compositor != NULL, "kept pictures are taken up without a compositor");
    HOST_CHECK_MSG(ChangePosts == 0, "the windows hear of the compositor before their pictures are back");
    AdoptCalls++;
}

ULONG W32kSnapshotTopLevel(PW32K_DESKTOP Object, HWND **Handles, PW32K_POOL_LOCK Lock)
{
    static HWND List[3];

    HOST_CHECK(W32kIsUserLockedExclusive() && Object == &Desktop);
    (VOID)Lock;
    List[0] = A.Header.Handle;
    List[1] = (HWND)(ULONG_PTR)0x1770;
    List[2] = B.Header.Handle;
    *Handles = List;
    Snapshots++;
    return 3;
}

VOID W32kFreeSnapshot(HWND *Handles, PW32K_POOL_LOCK Lock)
{
    HOST_CHECK(Handles != NULL && Snapshots == 1);
    (VOID)Lock;
    Snapshots--;
}

PW32K_QUEUE W32kWindowQueue(PW32K_WINDOW Window)
{
    HOST_CHECK(Window == &A || Window == &B);
    return &AppQueue;
}

BOOLEAN W32kPostMessage(PW32K_QUEUE Queue, HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    HOST_CHECK(W32kIsUserLockedExclusive() && Queue == &AppQueue);
    HOST_CHECK(Window == A.Header.Handle || Window == B.Header.Handle);
    HOST_CHECK(Message == WM_DWMCOMPOSITIONCHANGED && WParam == 0 && LParam == 0);
    ChangePosts++;
    return TRUE;
}

VOID W32kClockFrameStarted(PW32K_COMPOSE_SESSION State, PW32K_PDEV Pdev)
{
    HOST_CHECK(W32kIsUserLockedExclusive() && State == W32kComposeState() && Pdev != NULL);
}

VOID W32kClockFramePresented(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(State == W32kComposeState());
}

static INT DwmEscape(ULONG Routine, ULONG_PTR Param)
{
    W32K_DWM_CALL Call;

    Call.Routine = Routine;
    Call.Reserved = 0;
    Call.Param = Param;
    return W32kDwmEscape((INT)sizeof(Call), (const char *)&Call);
}

static NTSTATUS PullUnpresented(VOID)
{
    PEPROCESS Saved = CurrentProcess;
    NTSTATUS Status;

    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Header.Magic = DWM_FRAME_MAGIC;
    Frame.Header.BufBytes = DWM_FRAME_BYTES;
    Frame.Header.ScreenMirror = PullMirror;
    Frame.Header.ScreenReadServed = PullServed;
    Frame.Header.PointerComposed = PullPointer;
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    Status = DwmEscape(W32kDwmGetFrame, (ULONG_PTR)&Frame);
    CurrentProcess = Saved;
    return Status;
}

/* The compositor presents a frame before it takes the next one */
static NTSTATUS Pull(VOID)
{
    PEPROCESS Saved = CurrentProcess;

    if (W32kComposeState()->FramePulled && W32kComposeState()->Compositor == (PEPROCESS)&DwmProcessObject)
    {
        CurrentProcess = (PEPROCESS)&DwmProcessObject;
        HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
        CurrentProcess = Saved;
    }
    return PullUnpresented();
}

static PDWM_WIN Win(ULONG Index)
{
    return (PDWM_WIN)(Frame.Bytes + DWM_WINARRAY_BASE) + Index;
}

static PRECTL BlurRect(ULONG Index)
{
    return (PRECTL)(Frame.Bytes + DWM_BLURRECTARRAY_BASE) + Index;
}

static PRECTL ShapeRect(ULONG Index)
{
    return (PRECTL)(Frame.Bytes + DWM_SHAPERECTARRAY_BASE) + Index;
}

static BOOLEAN DamageIs(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Frame.Header.DmgL == Left && Frame.Header.DmgT == Top && Frame.Header.DmgR == Right && Frame.Header.DmgB == Bottom;
}

static VOID SetRect4(PRECT Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static VOID SetDirty(PW32K_REDIRECTION Redirection, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Redirection->Dirty.left = Left;
    Redirection->Dirty.top = Top;
    Redirection->Dirty.right = Right;
    Redirection->Dirty.bottom = Bottom;
}

static VOID AddRedirection(PW32K_REDIRECTION Redirection, PW32K_WINDOW Window, ULONG SurfaceId, ULONG Generation,
                           PVOID Section)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    RtlZeroMemory(Redirection, sizeof(*Redirection));
    Redirection->Window = Window;
    Redirection->SurfaceId = SurfaceId;
    Redirection->Generation = Generation;
    Redirection->Section = Section;
    Redirection->Width = Window->WindowRect.right - Window->WindowRect.left;
    Redirection->Height = Window->WindowRect.bottom - Window->WindowRect.top;
    Redirection->Stride = (ULONG)Redirection->Width * 4;
    InsertTailList(&State->Redirections, &Redirection->Link);
    State->Surfaces[SurfaceId] = Redirection;
    Window->Redirection = Redirection;
}

static VOID TestEscapeShape(VOID)
{
    W32K_DWM_CALL Call;

    RtlZeroMemory(&Call, sizeof(Call));
    Call.Routine = W32kDwmIsEnabled;
    HOST_CHECK(W32kDwmEscape(8, (const char *)&Call) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(W32kDwmEscape((INT)sizeof(Call), NULL) == STATUS_INVALID_PARAMETER);
    Call.Reserved = 1;
    HOST_CHECK_MSG(W32kDwmEscape((INT)sizeof(Call), (const char *)&Call) == STATUS_INVALID_PARAMETER,
                   "a request with its reserved field set is taken");
    HOST_CHECK(DwmEscape(0, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DwmEscape(W32kDwmRoutineMax, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DwmEscape(W32kDwmDxSurface, 0x5678) == STATUS_PENDING);
    HOST_CHECK(DxParam == (PVOID)0x5678);
    HOST_CHECK_MSG(!DxUnderUserLock, "the client surface exchange is entered under the user lock");
    HOST_CHECK(DwmEscape(W32kDwmSetBlur, 0x9ABC) == STATUS_PENDING);
    HOST_CHECK(BlurParam == (PVOID)0x9ABC);
    HOST_CHECK_MSG(!BlurUnderUserLock, "the blur exchange is entered under the user lock");
    HOST_CHECK(DwmEscape(W32kDwmSetGpuOutput, 0xDEF0) == STATUS_PENDING);
    HOST_CHECK(OutputParam == (PVOID)0xDEF0);
    HOST_CHECK_MSG(!OutputUnderUserLock, "the output exchange is entered under the user lock");
    HOST_CHECK(DwmEscape(W32kDwmChrome, 0x7654) == STATUS_PENDING);
    HOST_CHECK(ChromeParam == (PVOID)0x7654);
    HOST_CHECK_MSG(!ChromeUnderUserLock, "the window read answer is entered under the user lock");
    HOST_CHECK(DwmEscape(W32kDwmDComposition, 0x1234) == STATUS_SUCCESS);
    HOST_CHECK(DCompParam == (PVOID)0x1234);
    HOST_CHECK_MSG(!DCompUnderUserLock, "the DirectComposition exchange runs under the user lock");
    HOST_CHECK(DwmEscape(W32kDwmIsEnabled, 0) == 0);
    HOST_CHECK_MSG(Pull() == STATUS_ACCESS_DENIED, "a frame is served without a compositor");
}

static VOID TestAttach(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    DWM_ATTACH Request;

    CurrentProcess = (PEPROCESS)&AppProcessObject;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Attach = 2;
    HOST_CHECK(DwmEscape(W32kDwmAttach, (ULONG_PTR)&Request) == STATUS_INVALID_PARAMETER);
    HOST_CHECK_MSG(OutputReleases == 0, "a malformed attach releases the caller's outputs");
    Request.Attach = 1;
    HOST_CHECK_MSG(DwmEscape(W32kDwmAttach, (ULONG_PTR)&Request) == STATUS_ACCESS_DENIED,
                   "a dwm.exe outside the system directory attaches");
    HOST_CHECK(State->Compositor == NULL && EventCount == 0 && SetCompositorCalls == 0);

    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    DwmIsWow64 = TRUE;
    HOST_CHECK_MSG(DwmEscape(W32kDwmAttach, (ULONG_PTR)&Request) == STATUS_ACCESS_DENIED, "a 32-bit compositor attaches");
    HOST_CHECK(State->Compositor == NULL && EventCount == 0 && SetCompositorCalls == 0);
    HOST_CHECK_MSG(ChangePosts == 0 && AdoptCalls == 0, "a refused compositor is announced");
    DwmIsWow64 = FALSE;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Attach = 1;
    Request.hVblank = (HANDLE)0x99;
    HOST_CHECK(DwmEscape(W32kDwmAttach, (ULONG_PTR)&Request) == STATUS_SUCCESS);
    HOST_CHECK(State->Compositor == (PEPROCESS)&DwmProcessObject);
    HOST_CHECK(References(&DwmProcessObject) == 1);
    HOST_CHECK(EventCount == 1 && Request.hWake == (HANDLE)0x40 && State->Wake == &Events[0]);
    HOST_CHECK_MSG(References(&Events[0]) == 2, "the wake event is held by %ld references", (long)References(&Events[0]));
    HOST_CHECK(Request.hVblank == NULL);
    HOST_CHECK(SetCompositorCalls == 1 && SetCompositorProcess == (PEPROCESS)&DwmProcessObject);
    HOST_CHECK_MSG(AdoptCalls == 1, "the pictures kept for the compositor are not taken up");
    HOST_CHECK_MSG(ChangePosts == 2 && Snapshots == 0, "%lu of 2 windows hear that composition started", (unsigned long)ChangePosts);
    HOST_CHECK_MSG(State->FullDamage && State->Damaged, "the first frame of a compositor is not a full frame");
    HOST_CHECK_MSG(Events[0].Header.SignalState != 0, "the compositor is not woken for its first frame");
    HOST_CHECK(InvalidateCalls == 1);
    HOST_CHECK_MSG(RedrawCalls == 1 && RedrawnWindow == &DesktopWindow &&
                       RedrawFlags == (RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN),
                   "the desktop is not repainted into redirection bitmaps");
    HOST_CHECK(DwmEscape(W32kDwmIsEnabled, 0) == 1);
    HOST_CHECK(LockDepth == 0 && CriticalDepth == 0);
    HOST_CHECK_MSG(OutputReleases == 3 && !OutputReleaseUnderUserLock,
                   "an attach does not release the caller's outputs outside the user lock");

    CurrentProcess = (PEPROCESS)&OtherProcessObject;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Attach = 1;
    HOST_CHECK_MSG(DwmEscape(W32kDwmAttach, (ULONG_PTR)&Request) == STATUS_ACCESS_DENIED, "a second compositor attaches");
    HOST_CHECK(State->Compositor == (PEPROCESS)&DwmProcessObject && SetCompositorCalls == 1);
    HOST_CHECK_MSG(ChangePosts == 2 && AdoptCalls == 1, "a refused second compositor is announced");
    HOST_CHECK(EventCount == 2 && ClosedHandles == 1 && LastClosed == (HANDLE)0x44);
    HOST_CHECK_MSG(References(&Events[1]) == 0, "the refused compositor's wake event leaks");
    HOST_CHECK(References(&OtherProcessObject) == 0);

    CurrentProcess = (PEPROCESS)&AppProcessObject;
    PullMirror = 1;
    PullServed = 0x73;
    PullPointer = 1;
    ScreenInputs = 0;
    ScreenFills = 0;
    PointerReports = 0;
    PointerReads = 0;
    HOST_CHECK_MSG(Pull() == STATUS_SUCCESS, "the compositor cannot pull its frame");
    HOST_CHECK_MSG(PointerReports == 1 && PointerComposed, "the compositor's report that it draws the pointer is not taken");
    HOST_CHECK_MSG(PointerReads == 1 && Frame.Header.PointerHandle == 0x10005 && Frame.Header.PointerStep == 3,
                   "the compositor is not given the cursor to draw");
    HOST_CHECK_MSG(ScreenInputs == 1 && ScreenInputMirror && ScreenInputServed == 0x73,
                   "the compositor's screen mirror report is not taken");
    HOST_CHECK_MSG(ScreenFills == 1 && ScreenFillDirty == Frame.Header.Dirty && ScreenFillHeld == 0,
                   "the screen read is asked before the frame knows its changes");
    HOST_CHECK_MSG(Frame.Header.ScreenReadRequest == 0x71, "the waiting screen read is not copied to the compositor");
    PullMirror = 0;
    PullServed = 0;
    PullPointer = 0;
    HOST_CHECK(DwmEscape(W32kDwmGetFrame, (ULONG_PTR)&Frame) == STATUS_ACCESS_DENIED);
    HOST_CHECK_MSG(ScreenInputs == 1, "another process's frame request reports the screen mirror");
    HOST_CHECK_MSG(PointerReports == 1 && PointerComposed, "another process's frame request reports the pointer");
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    Frame.Header.Magic = 0;
    HOST_CHECK(DwmEscape(W32kDwmGetFrame, (ULONG_PTR)&Frame) == STATUS_INVALID_PARAMETER);
    Frame.Header.Magic = DWM_FRAME_MAGIC;
    Frame.Header.BufBytes = DWM_FRAME_BYTES - 1;
    HOST_CHECK(DwmEscape(W32kDwmGetFrame, (ULONG_PTR)&Frame) == STATUS_BUFFER_TOO_SMALL);
    State->FullDamage = TRUE;
    State->FrameCount = 0;
    RtlZeroMemory(&State->FrameScreen, sizeof(State->FrameScreen));
    CurrentProcess = (PEPROCESS)&AppProcessObject;
}

/* A child without a picture of its own that moves above or beneath the frames of others changes what they show */
static VOID TestPlainChildWakes(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    static W32K_WINDOW Plain, Other;
    RECT Rect;

    Plain.Parent = &A;
    Other.Parent = &B;
    Plain.Style = Other.Style = WS_CHILD | WS_VISIBLE;
    SetRect4(&Plain.WindowRect, 140, 140, 180, 180);
    Plain.ClientRect = Rect = Plain.WindowRect;
    LockDepth++;
    HOST_CHECK(!State->Damaged);
    W32kCompositionPlacementChanged(&Other, &Rect, &Rect, TRUE);
    HOST_CHECK_MSG(!State->Damaged, "a child of a window without child frames wakes the compositor");
    W32kCompositionPlacementChanged(&Plain, &Rect, &Rect, TRUE);
    HOST_CHECK_MSG(State->Damaged && !State->FullDamage, "a child that changes the order of child frames asks for no frame");
    LockDepth--;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(!State->Damaged);
}

static VOID TestChildFrames(VOID)
{
    static W32K_WINDOW Low, High;
    static W32K_REDIRECTION RLow, RHigh;

    Low.Header.Handle = (HANDLE)0x1010;
    High.Header.Handle = (HANDLE)0x1012;
    Low.Parent = High.Parent = &A;
    Low.Style = High.Style = WS_CHILD | WS_VISIBLE;
    InitializeListHead(&Low.Children);
    InitializeListHead(&High.Children);
    InsertHeadList(&A.Children, &Low.SiblingLink);
    InsertHeadList(&A.Children, &High.SiblingLink);
    SetRect4(&Low.WindowRect, 140, 140, 180, 180);
    Low.ClientRect = Low.WindowRect;
    SetRect4(&High.WindowRect, 160, 140, 200, 180);
    High.ClientRect = High.WindowRect;
    AddRedirection(&RLow, &Low, 20, 0, NULL);
    AddRedirection(&RHigh, &High, 21, 0, NULL);
    RLow.Child = RHigh.Child = TRUE;
    RLow.Dx.GlobalShare = 0x50;
    RHigh.Dx.GlobalShare = 0x51;
    RLow.Dx.PublishedUpdateId = RHigh.Dx.PublishedUpdateId = 1;

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 3 && Win(0)->SurfaceId == 3 && Win(1)->SurfaceId == 20 && Win(2)->SurfaceId == 21,
                   "the frames of two children are not listed after their window");
    HOST_CHECK((Win(0)->LayerFlags & DWM_WINDOW_HAS_CHILD_LAYERS) && !(Win(1)->LayerFlags & DWM_WINDOW_LAST_CHILD_LAYER) &&
               (Win(2)->LayerFlags & DWM_WINDOW_LAST_CHILD_LAYER) && Win(2)->WindowHandle == Win(0)->WindowHandle);
    HOST_CHECK(Win(1)->Damaged && Win(2)->Damaged);

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Frame.Header.Dirty && !Win(1)->Damaged, "unchanged child frames are dirty");
    RHigh.WholeDamaged = TRUE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(DamageIs(160, 140, 200, 180) && Win(2)->Damaged && !Win(1)->Damaged,
                   "a frame of one child damages %ld,%ld,%ld,%ld", (long)Frame.Header.DmgL, (long)Frame.Header.DmgT,
                   (long)Frame.Header.DmgR, (long)Frame.Header.DmgB);

    SetRect4(&Low.WindowRect, 130, 140, 170, 180);
    Low.ClientRect = Low.WindowRect;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(DamageIs(130, 140, 180, 180), "a moved child damages %ld,%ld,%ld,%ld", (long)Frame.Header.DmgL,
                   (long)Frame.Header.DmgT, (long)Frame.Header.DmgR, (long)Frame.Header.DmgB);
    TestPlainChildWakes();
    Low.Style |= WS_CLIPSIBLINGS;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG((Win(1)->LayerFlags & DWM_WINDOW_DX_CLIPPED) && Win(1)->DxShownCount == 1 && Win(1)->Damaged &&
                   DamageIs(130, 140, 170, 180),
                   "a child frame that gets covered is not drawn again");

    LockDepth++;
    W32kDeleteRedirection(W32kComposeState(), &RLow);
    W32kDeleteRedirection(W32kComposeState(), &RHigh);
    LockDepth--;
    DeleteCalls = 0;
    RemoveEntryList(&Low.SiblingLink);
    RemoveEntryList(&High.SiblingLink);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(Frame.Header.Count == 1 && !(Win(0)->LayerFlags & DWM_WINDOW_HAS_CHILD_LAYERS));
}

/* The main display keeps its size and its place, and the displays beside it come, move and go */
static VOID TestDesktopSize(VOID)
{
    static const RECT Desktops[] =
    {
        { 0, 0, 1280, 480 }, { 0, -480, 640, 480 }, { -640, 0, 640, 480 }, { 0, 0, 640, 960 }, { 0, 0, 640, 480 },
    };
    const RECT *Desktop;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Desktops); Index++)
    {
        Desktop = &Desktops[Index];
        HOST_CHECK(Pull() == STATUS_SUCCESS);
        HOST_CHECK(!Frame.Header.FullDamage);
        VirtualScreen = *Desktop;
        HOST_CHECK(Pull() == STATUS_SUCCESS);
        HOST_CHECK_MSG(Frame.Header.ScreenW == (ULONG)(Desktop->right - Desktop->left) &&
                       Frame.Header.ScreenH == (ULONG)(Desktop->bottom - Desktop->top),
                       "the frame of desktop %lu is %lux%lu", (unsigned long)Index, (unsigned long)Frame.Header.ScreenW,
                       (unsigned long)Frame.Header.ScreenH);
        HOST_CHECK_MSG(Frame.Header.FullDamage && DamageIs(Desktop->left, Desktop->top, Desktop->right, Desktop->bottom),
                       "the resized desktop %lu is not drawn whole", (unsigned long)Index);
    }
}

static VOID TestFrames(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    AddRedirection(&RA, &A, 3, 7, &SectionA);
    AddRedirection(&RB, &B, 5, 9, &SectionB);
    SetDirty(&RA, 0, 0, 10, 10);

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(Frame.Header.Magic == DWM_FRAME_MAGIC && Frame.Header.BufBytes == DWM_FRAME_BYTES);
    HOST_CHECK(Frame.Header.WinArrayBase == DWM_WINARRAY_BASE);
    HOST_CHECK(Frame.Header.ScreenW == 640 && Frame.Header.ScreenH == 480);
    HOST_CHECK_MSG(Frame.Header.Displays == 2 && Frame.Header.Turns == DMDO_90 << 2, "the frame does not say how the displays are turned");
    HOST_CHECK(Frame.Header.PointerX == 5 && Frame.Header.PointerY == 6);
    HOST_CHECK_MSG(Frame.Header.Count == 1, "a backing never drawn is published (%lu windows)", (unsigned long)Frame.Header.Count);
    HOST_CHECK(Frame.Header.FullDamage && Frame.Header.Dirty && DamageIs(0, 0, 640, 480));
    HOST_CHECK(Win(0)->SurfaceId == 3 && Win(0)->Generation == 7);
    HOST_CHECK(Win(0)->x == 100 && Win(0)->y == 100 && Win(0)->cx == 200 && Win(0)->cy == 150);
    HOST_CHECK(Win(0)->BaseWidth == 200 && Win(0)->BaseHeight == 150 && Win(0)->BasePitch == 800 && Win(0)->Stride == 800);
    HOST_CHECK(Win(0)->BaseFormat == DWM_DX_FORMAT_B8G8R8A8_UNORM && Win(0)->BaseGlobalShare == 0);
    HOST_CHECK_MSG(Win(0)->BaseUpdateId == 1 && Win(0)->BasePreviousUpdateId == 0, "update ids %llu after %llu",
                   (unsigned long long)Win(0)->BaseUpdateId, (unsigned long long)Win(0)->BasePreviousUpdateId);
    HOST_CHECK(Win(0)->BaseDirtyRect.right == 10 && Win(0)->BaseDirtyRect.bottom == 10);
    HOST_CHECK(Win(0)->Damaged && Win(0)->Alpha == 255 && Win(0)->LayerFlags == 0);
    HOST_CHECK(Win(0)->WindowHandle == (ULONGLONG)(ULONG_PTR)A.Header.Handle);
    HOST_CHECK(Win(0)->ClientX == 4 && Win(0)->ClientY == 30 && Win(0)->ClientWidth == 192 && Win(0)->ClientHeight == 116);
    HOST_CHECK_MSG(RA.Dirty.right <= RA.Dirty.left, "a pulled dirty rectangle stays pending");
    HOST_CHECK(!State->Damaged && !State->FullDamage);
    HOST_CHECK(LockDepth == 0 && CriticalDepth == 0 && ModeLockDepth == 0);

    SetDirty(&RB, 5, 5, 20, 20);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(Frame.Header.Count == 2 && !Frame.Header.FullDamage && Frame.Header.Dirty);
    HOST_CHECK_MSG(Win(0)->SurfaceId == 5 && Win(1)->SurfaceId == 3, "the frame does not list the windows bottom first");
    HOST_CHECK(Win(0)->BaseUpdateId == 2 && Win(0)->Damaged);
    HOST_CHECK_MSG(Win(1)->BaseUpdateId == 1 && !Win(1)->Damaged, "an unchanged window is republished");
    HOST_CHECK_MSG(DamageIs(50, 50, 300, 250), "a window appearing damages %ld,%ld,%ld,%ld", (long)Frame.Header.DmgL,
                   (long)Frame.Header.DmgT, (long)Frame.Header.DmgR, (long)Frame.Header.DmgB);

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Frame.Header.Dirty && Frame.Header.Count == 2, "an unchanged frame is dirty");
    HOST_CHECK(!Win(0)->Damaged && !Win(1)->Damaged && Win(0)->BaseUpdateId == 2 && Win(1)->BaseUpdateId == 1);

    SetRect4(&A.WindowRect, 130, 100, 330, 250);
    SetRect4(&A.ClientRect, 134, 130, 326, 246);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Win(1)->Damaged && Win(1)->BaseUpdateId == 1, "a move without a draw changes the bitmap's update id");
    HOST_CHECK_MSG(DamageIs(100, 100, 330, 250), "a move damages %ld,%ld,%ld,%ld", (long)Frame.Header.DmgL,
                   (long)Frame.Header.DmgT, (long)Frame.Header.DmgR, (long)Frame.Header.DmgB);

    RemoveEntryList(&B.SiblingLink);
    InsertHeadList(&DesktopWindow.Children, &B.SiblingLink);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Win(0)->SurfaceId == 3 && Win(1)->SurfaceId == 5, "raising a window does not reorder the frame");
    HOST_CHECK(!Win(0)->Damaged && !Win(1)->Damaged);
    HOST_CHECK_MSG(DamageIs(50, 50, 330, 250), "a z-order change does not damage the windows it reorders");

    A.Style &= ~WS_VISIBLE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(Frame.Header.Count == 1 && Win(0)->SurfaceId == 5);
    HOST_CHECK_MSG(DamageIs(50, 50, 330, 250) && !RA.Shown, "the screen under a hidden window is not damaged");
    A.Style |= WS_VISIBLE;

    B.ExStyle |= WS_EX_LAYERED;
    B.LayeredFlags = LWA_ALPHA | LWA_COLORKEY;
    B.LayeredAlpha = 128;
    B.LayeredKey = RGB(1, 2, 3);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1, "a layered window without a picture is in the frame");
    B.LayeredKeepsPicture = TRUE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2, "a window that became layered on the screen left the frame");
    B.LayeredKeepsPicture = FALSE;
    B.Flags |= W32K_WINDOW_LAYERED_INFO;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(Win(1)->SurfaceId == 5);
    HOST_CHECK(Win(1)->Alpha == 128 && Win(1)->LayerFlags == (DWM_LWA_ALPHA | DWM_LWA_COLORKEY));
    HOST_CHECK_MSG(Win(1)->ColorKey == 0x010203, "color key %08lx", (unsigned long)Win(1)->ColorKey);
    B.ExStyle &= ~WS_EX_LAYERED;
    B.Flags &= ~W32K_WINDOW_LAYERED_INFO;

    B.Thread = &DwmThread;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1 && Win(0)->SurfaceId == 3, "a window of the compositor is in its frame");
    B.Thread = &AppThread;

    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 2);
    RetiredDrains = 0;
    DxFills = 0;
    RB.WholeDamaged = TRUE;
    RB.Dx.GlobalShare = 0x40000002;
    RB.Dx.PublishedUpdateId = 77;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(RetiredDrains == 1, "a frame pull does not release the retired client frames");
    HOST_CHECK(Frame.Header.Count == 2 && Win(1)->SurfaceId == 5 && DxFills == 2);
    HOST_CHECK(Win(1)->DxGlobalShare == 0x40000002 && Win(1)->DxUpdateId == 77);
    HOST_CHECK_MSG(Win(1)->Damaged && !RB.WholeDamaged && DamageIs(50, 50, 250, 200),
                   "a client surface update does not damage its window (%ld,%ld,%ld,%ld)", (long)Frame.Header.DmgL,
                   (long)Frame.Header.DmgT, (long)Frame.Header.DmgR, (long)Frame.Header.DmgB);
    HOST_CHECK(!Win(0)->Damaged);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Frame.Header.Dirty && !Win(1)->Damaged, "a client surface damages a frame twice");

    BlurFills = 0;
    RA.Blur.Flags = DWM_BLUR_ENABLE;
    RB.Blur.Flags = DWM_BLUR_ENABLE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(BlurFills == 2 && Frame.Header.BlurRectCount == 2, "the frame carries %lu blur rectangles",
                   (unsigned long)Frame.Header.BlurRectCount);
    HOST_CHECK(Frame.Header.BlurRectArrayBase == DWM_BLURRECTARRAY_BASE);
    HOST_CHECK(Win(0)->BlurRectBase == 0 && Win(0)->BlurRectCount == 1);
    HOST_CHECK(Win(1)->BlurRectBase == 1 && Win(1)->BlurRectCount == 1);
    HOST_CHECK_MSG(BlurRect(0)->left == 3 && BlurRect(1)->left == 5 && BlurRect(1)->bottom == 3,
                   "the blur rectangles are not copied to the compositor");
    RA.Blur.Flags = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK(Frame.Header.BlurRectCount == 1 && Win(0)->BlurRectCount == 0);
    HOST_CHECK(Win(1)->BlurRectBase == 0 && Win(1)->BlurRectCount == 1 && BlurRect(0)->left == 5);
    RB.Blur.Flags = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.BlurRectCount == 0);

    ShapeFills = 0;
    AttributeFills = 0;
    B.WindowRegion = &ShapeB;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.ChromeRequest == 0x5150 + FrameReadFills && Frame.Header.ChromeWindow == 0x1234,
                   "the pending window read is not copied to the compositor");
    HOST_CHECK_MSG(AttributeFills == 2 && Win(0)->CornerRadius == Win(0)->SurfaceId + 7 &&
                       Win(1)->CornerRadius == Win(1)->SurfaceId + 7,
                   "the frame attributes are not copied to the compositor");
    HOST_CHECK_MSG(ShapeFills == 2 && Frame.Header.ShapeRectCount == 1, "the frame carries %lu shape rectangles",
                   (unsigned long)Frame.Header.ShapeRectCount);
    HOST_CHECK(Frame.Header.ShapeRectArrayBase == DWM_SHAPERECTARRAY_BASE);
    HOST_CHECK(!(Win(0)->LayerFlags & DWM_WINDOW_SHAPED) && Win(0)->ShapeRectCount == 0);
    HOST_CHECK(Win(1)->ShapeRectBase == 0 && Win(1)->ShapeRectCount == 1 && (Win(1)->LayerFlags & DWM_WINDOW_SHAPED));
    HOST_CHECK_MSG(ShapeRect(0)->left == 5 && ShapeRect(0)->bottom == 6, "the shape rectangles are not copied to the compositor");
    B.WindowRegion = NULL;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.ShapeRectCount == 0);

    RB.Generation = 0;
    RB.Section = NULL;
    RB.UpdateId = 0;
    RB.Stride = 0;
    RB.Width = 0;
    RB.Height = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2 && Win(1)->SurfaceId == 5 && Win(1)->Generation == 0 && Win(1)->Stride == 0,
                   "a window shown only by its client surface is missing from the frame");
    RtlZeroMemory(&RB.Dx, sizeof(RB.Dx));
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1 && Win(0)->SurfaceId == 3, "a window without any content is in the frame");
    B.ExStyle |= WS_EX_NOREDIRECTIONBITMAP;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(DeleteCalls == 0 && B.Redirection == &RB, "a WS_EX_NOREDIRECTIONBITMAP window loses its entry");
    HOST_CHECK_MSG(Frame.Header.Count == 2 && Win(1)->SurfaceId == 5,
                   "a WS_EX_NOREDIRECTIONBITMAP window is missing from the frame");

    B.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(DeleteCalls == 1 && B.Redirection == NULL, "a destroyed window keeps its entry");
    HOST_CHECK(Frame.Header.Count == 1 && Win(0)->SurfaceId == 3);
    B.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;
    B.ExStyle &= ~WS_EX_NOREDIRECTIONBITMAP;
    DeleteCalls = 0;
    TestChildFrames();
}

VOID W32kDiscardScreenCopy(PW32K_COMPOSE_SESSION State)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    State->MirrorCurrent = FALSE;
}

BOOLEAN W32kIsMinimizing(const W32K_REDIRECTION *Redirection) { (VOID)Redirection; return FALSE; }
VOID W32kEndPassedMinimize(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection, ULONGLONG Now) { (VOID)State; (VOID)Redirection; (VOID)Now; }
BOOLEAN W32kFillFrameMotion(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection, ULONGLONG Now, PDWM_WIN Out, PRECTL Damage)
{
    (VOID)State; (VOID)Redirection; (VOID)Now; (VOID)Out; (VOID)Damage;
    return FALSE;
}
VOID W32kMotionPlacementChanged(PW32K_COMPOSE_SESSION State, PW32K_REDIRECTION Redirection, const RECT *OldWindow,
                                const RECT *OldClient, BOOLEAN WasShown)
{
    (VOID)State; (VOID)Redirection; (VOID)OldWindow; (VOID)OldClient; (VOID)WasShown;
}
VOID W32kMotionPlace(const W32K_REDIRECTION *Redirection, PRECT WindowRect, PRECT ClientRect)
{
    *WindowRect = Redirection->Window->WindowRect;
    *ClientRect = Redirection->Window->ClientRect;
}
static PW32K_THREAD FlushThread;
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return FlushThread; }
BOOLEAN W32kIsComposableTopLevel(PW32K_WINDOW TopLevel) { return TopLevel != NULL; }
BOOLEAN W32kAwaitsPaint(const W32K_REDIRECTION *Redirection)
{
    HOST_CHECK(W32kIsUserLockedExclusive() && Redirection != NULL);
    return AwaitsPaint;
}
BOOLEAN W32kRefreshHeldPicture(PW32K_REDIRECTION Redirection, ULONGLONG Now) { (VOID)Now; return Redirection->Held.Section != NULL; }
PW32K_REDIRECTION W32kEnsureRedirectionBitmap(PW32K_WINDOW TopLevel)
{
    HOST_CHECK(W32kIsUserLockedExclusive());
    BitmapCalls++;
    TopLevel->Redirection->Width = TopLevel->WindowRect.right - TopLevel->WindowRect.left;
    TopLevel->Redirection->Height = TopLevel->WindowRect.bottom - TopLevel->WindowRect.top;
    return TopLevel->Redirection;
}

BOOLEAN W32kHasComposedFrame(PW32K_WINDOW Window)
{
    HOST_CHECK(W32kIsUserLocked() && Window != NULL);
    return ComposedFrame;
}

/* A program that shows a window and then draws nothing */
static VOID TestUndrawn(VOID)
{
    AddRedirection(&RB, &B, 5, 9, &SectionB);
    RB.Surface = &UndrawnSurface;

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1 && Frame.Header.IdleRetryMs == 0, "an undrawn window without a frame is waited for");

    ComposedFrame = TRUE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1 && Frame.Header.IdleRetryMs == W32K_HOLD_RETRY_MS, "an undrawn window is not waited for");
    Clock += W32K_FIRST_DRAW_MS * 10000ULL - 1;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 1);
    Clock++;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2 && Frame.Header.IdleRetryMs == 0, "an undrawn window never appears");
    HOST_CHECK(Win(1)->SurfaceId == 5 && Win(1)->BaseUpdateId != 0 && Win(1)->Damaged);
    HOST_CHECK(Win(1)->BaseDirtyRect.right == RB.Width && Win(1)->BaseDirtyRect.bottom == RB.Height);
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 2 && !Frame.Header.Dirty);

    RB.UpdateId = 0;
    RB.UndrawnSince = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 1);
    SetDirty(&RB, 1, 2, 3, 4);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2 && Win(1)->BaseDirtyRect.left == 1 && Win(1)->BaseDirtyRect.bottom == 4,
                   "the first drawing does not show the window");

    RB.UpdateId = 0;
    RB.UndrawnSince = 0;
    RB.Revealed = TRUE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2, "a window whose frame a program reads is waited for");

    RB.UpdateId = 0;
    RB.Revealed = FALSE;
    B.ExStyle |= WS_EX_LAYERED;
    Clock += W32K_FIRST_DRAW_MS * 10000ULL;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1, "a layered window appears before it has a picture");
    B.ExStyle &= ~WS_EX_LAYERED;

    ComposedFrame = FALSE;
    RemoveEntryList(&RB.Link);
    W32kComposeState()->Surfaces[5] = NULL;
    B.Redirection = NULL;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 1);
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    return Handle == A.Header.Handle ? &A : Handle == B.Header.Handle ? &B : NULL;
}

/* What a program draws through DirectComposition changes the screen without damage to a window */
/* A window whose child windows have not painted, one between BeginPaint and EndPaint, and one without its new bitmap */
static VOID TestUnfinished(VOID)
{
    ULONGLONG Shown;

    AddRedirection(&RB, &B, 5, 9, &SectionB);
    RB.Surface = &UndrawnSurface;
    RB.UpdateId = 0;
    RB.UndrawnSince = 0;
    RB.Revealed = FALSE;

    AwaitsPaint = TRUE;
    SetDirty(&RB, 0, 0, 10, 10);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 1 && Frame.Header.IdleRetryMs == W32K_HOLD_RETRY_MS,
                   "a window comes to the screen before its child windows have painted");
    AwaitsPaint = FALSE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2 && Win(1)->BaseDirtyRect.right == 10, "a painted window does not appear");

    AwaitsPaint = TRUE;
    RB.UpdateId = 0;
    RB.UndrawnSince = 0;
    SetDirty(&RB, 0, 0, 10, 10);
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 1);
    Clock += W32K_HELD_PICTURE_TIME - 1;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 1);
    Clock++;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2, "a window whose child never paints stays away from the screen");

    RB.UpdateId = 0;
    RB.UndrawnSince = 0;
    RB.Revealed = TRUE;
    SetDirty(&RB, 0, 0, 10, 10);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2, "a window a program reads is waited for");
    RB.Revealed = FALSE;
    AwaitsPaint = FALSE;

    /* Only the thread that waits for the screen has its drawn windows shown early */
    AwaitsPaint = TRUE;
    RB.UpdateId = 0;
    RB.UndrawnSince = 0;
    SetDirty(&RB, 0, 0, 10, 10);
    FlushThread = &DwmThread;
    W32kRevealThreadWindows();
    HOST_CHECK_MSG(!RB.Revealed, "a flush shows a window of another thread");
    FlushThread = &AppThread;
    W32kRevealThreadWindows();
    HOST_CHECK(RB.Revealed && Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Count == 2, "a program that waits for the screen does not see what it drew");
    RB.Revealed = FALSE;
    RB.UpdateId = 0;
    RtlZeroMemory(&RB.Dirty, sizeof(RB.Dirty));
    W32kRevealThreadWindows();
    HOST_CHECK_MSG(!RB.Revealed, "a flush shows a window nothing was drawn in");
    SetDirty(&RB, 0, 0, 10, 10);
    AwaitsPaint = FALSE;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 2);
    FlushThread = NULL;

    Shown = RB.UpdateId;
    RB.OpenPaints = 1;
    RB.PaintSince = Clock;
    SetDirty(&RB, 0, 0, 20, 20);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Win(1)->BaseUpdateId == Shown && RB.Dirty.right == 20 && Frame.Header.IdleRetryMs == W32K_HOLD_RETRY_MS,
                   "half of a WM_PAINT comes to the screen");
    RB.OpenPaints = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Win(1)->BaseUpdateId > Shown && Win(1)->BaseDirtyRect.right == 20, "a finished WM_PAINT does not come to the screen");
    Shown = RB.UpdateId;
    RB.OpenPaints = 1;
    RB.PaintSince = Clock;
    SetDirty(&RB, 0, 0, 20, 20);
    Clock += W32K_HELD_PICTURE_TIME;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Win(1)->BaseUpdateId > Shown, "a WM_PAINT that never ends stops the window");
    RB.OpenPaints = 0;

    BitmapCalls = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS && BitmapCalls == 0);
    B.WindowRect.right += 40;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(BitmapCalls == 1 && Win(1)->cx == (LONG)Win(1)->BaseWidth,
                   "a frame has a window of %ld pixels with a bitmap of %lu", (long)Win(1)->cx, (unsigned long)Win(1)->BaseWidth);
    B.WindowRect.right -= 40;
    HOST_CHECK(Pull() == STATUS_SUCCESS && BitmapCalls == 2);

    RemoveEntryList(&RB.Link);
    W32kComposeState()->Surfaces[5] = NULL;
    B.Redirection = NULL;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Count == 1);
}

static VOID TestCompositionContent(VOID)
{
    HOST_CHECK(Pull() == STATUS_SUCCESS && !Frame.Header.Dirty);
    CommitPending = TRUE;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Dirty && Frame.Header.DCompPending, "a frame with a waiting commit counts as unchanged");
    CommitPending = FALSE;
    HOST_CHECK(Pull() == STATUS_SUCCESS && !Frame.Header.Dirty);

    W32kEnterUserExclusive();
    W32kCompositionTargetChanged(NULL);
    W32kLeaveUser();
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.FullDamage, "the area of a target that went is not drawn again");
    W32kEnterUserExclusive();
    W32kCompositionTargetChanged(A.Header.Handle);
    W32kLeaveUser();
    HOST_CHECK_MSG(ChangedWindow == &A, "a new target does not draw its window");
    ChangedWindow = NULL;
    HOST_CHECK(Pull() == STATUS_SUCCESS && !Frame.Header.Dirty);
}

static VOID TestOpenSurface(VOID)
{
    DWM_OPEN_SURFACE Request;

    AddRedirection(&RB, &B, 5, 9, &SectionB);
    W32kEnterUserExclusive();
    W32kReleaseFrameSections(W32kComposeState());
    W32kLeaveUser();
    W32kComposeState()->FrameCount = 1;
    W32kComposeState()->FrameSurfaces[0] = 5;
    W32kComposeState()->FrameGenerations[0] = 8;
    W32kComposeState()->FrameSections[0] = &RetiredB;
    FindRef(&SectionA)->References = 1;
    FindRef(&SectionB)->References = 1;
    FindRef(&RetiredB)->References = 1;

    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.SurfaceId = 3;
    Request.Generation = 7;
    HOST_CHECK(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_SUCCESS);
    HOST_CHECK(Request.hSection == (HANDLE)&SectionA && OpenedObject == &SectionA);
    HOST_CHECK_MSG(OpenedAccess == SECTION_MAP_READ && OpenedMode == UserMode && OpenedType == MmSectionObjectType,
                   "the compositor gets more than read access to a window's pixels");
    HOST_CHECK(References(&SectionA) == 1);

    Request.SurfaceId = 5;
    Request.Generation = 8;
    Request.hSection = NULL;
    HOST_CHECK_MSG(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_SUCCESS && Request.hSection == (HANDLE)&RetiredB,
                   "the bitmap of the last frame cannot be opened");
    Request.Generation = 9;
    HOST_CHECK(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_SUCCESS && Request.hSection == (HANDLE)&SectionB);
    Request.Generation = 6;
    HOST_CHECK(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_INVALID_PARAMETER);
    Request.Generation = 0;
    HOST_CHECK(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_INVALID_PARAMETER);
    Request.SurfaceId = DWM_MAX_SURFACES;
    Request.Generation = 9;
    HOST_CHECK(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_INVALID_PARAMETER);
    Request.SurfaceId = 4;
    HOST_CHECK(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(References(&SectionB) == 1 && References(&RetiredB) == 1);

    CurrentProcess = (PEPROCESS)&AppProcessObject;
    Request.SurfaceId = 3;
    Request.Generation = 7;
    HOST_CHECK_MSG(DwmEscape(W32kDwmOpenSurface, (ULONG_PTR)&Request) == STATUS_ACCESS_DENIED,
                   "another process opens a window's pixels");
    HOST_CHECK(LockDepth == 0);
}

static VOID Hide(PW32K_WINDOW Window)
{
    W32kEnterUserExclusive();
    W32kCompositionWindowHiding(Window);
    W32kLeaveUser();
}

static VOID TestClosed(VOID)
{
    static const struct
    {
        ULONG Style;
        ULONG ExStyle;
    } Styles[] =
    {
        { WS_CAPTION, 0 },
        { WS_VISIBLE | WS_CAPTION | WS_MINIMIZE, 0 },
        { WS_VISIBLE | WS_CAPTION | WS_CHILD, 0 },
        { WS_VISIBLE | WS_BORDER, 0 },
        { WS_VISIBLE | WS_DLGFRAME, 0 },
        { WS_VISIBLE | WS_CAPTION, WS_EX_TOOLWINDOW },
        { WS_VISIBLE | WS_CAPTION, WS_EX_NOREDIRECTIONBITMAP },
    };
    static const ULONG Invalid[] =
    {
        DWM_OPEN_TRANSITION_PACK(0, 200), DWM_OPEN_TRANSITION_PACK(1001, 200), DWM_OPEN_TRANSITION_PACK(900, 0),
    };
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    const ULONG Close = DWM_OPEN_TRANSITION_PACK(900, 200);
    PW32K_REDIRECTION Saved;
    PEPROCESS Compositor;
    ULONG Index;

    A.Style = WS_VISIBLE | WS_CAPTION;
    B.Style = WS_VISIBLE | WS_CAPTION;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 0 && !State->Damaged, "a window closes with a transition the theme does not set");

    SetWindowProp(&DesktopWindow, DWM_PROP_CLOSE_TRANSITION, Close);
    SetWindowProp(&DesktopWindow, DWM_PROP_CLOSE_TRANSITION_CURVE, 3);
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 1 && State->Damaged && !State->FullDamage, "a closing window does not wake the compositor");
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.ClosedCount == 1 && Frame.Header.Dirty, "the closed window is not in the next frame");
    HOST_CHECK(Frame.Header.Closed[0].SurfaceId == 3 && Frame.Header.Closed[0].Generation == 7);
    HOST_CHECK_MSG(Frame.Header.Closed[0].Transition == Close && Frame.Header.Closed[0].Curve == 3,
                   "the closed window plays transition %#lx curve %lu", (unsigned long)Frame.Header.Closed[0].Transition,
                   (unsigned long)Frame.Header.Closed[0].Curve);
    HOST_CHECK(State->ClosedCount == 0);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.ClosedCount == 0, "a closed window is delivered twice");

    SetWindowProp(&DesktopWindow, DWM_PROP_ANIMATION_SCALE, 50);
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 1 && State->Closed[0].Transition == DWM_OPEN_TRANSITION_PACK(900, 100),
                   "the close transition does not follow the animation speed");
    SetWindowProp(&DesktopWindow, DWM_PROP_ANIMATION_SCALE, 0);
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.ClosedCount == 1);

    for (Index = 0; Index < ARRAYSIZE(Styles); Index++)
    {
        A.Style = Styles[Index].Style;
        A.ExStyle = Styles[Index].ExStyle;
        Hide(&A);
        HOST_CHECK_MSG(State->ClosedCount == 0, "a window of style %#lx/%#lx plays the close transition",
                       (unsigned long)Styles[Index].Style, (unsigned long)Styles[Index].ExStyle);
    }
    A.Style = WS_VISIBLE | WS_CAPTION;
    A.ExStyle = 0;

    SetWindowProp(&A, DWM_PROP_TRANSITIONS_DISABLED, TRUE);
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 0, "a window with its transitions disabled plays the close transition");
    SetWindowProp(&A, DWM_PROP_TRANSITIONS_DISABLED, FALSE);
    Animations = 0;
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 0, "a window plays the close transition with animations off");
    Animations = 1;
    Hide(&B);
    HOST_CHECK_MSG(State->ClosedCount == 0, "a window that never drew leaves a closed window");
    A.Parent = &B;
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 0, "a window below another window plays the close transition");
    A.Parent = &DesktopWindow;
    Saved = A.Redirection;
    A.Redirection = NULL;
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 0, "a window outside the composition plays the close transition");
    A.Redirection = Saved;
    Compositor = State->Compositor;
    State->Compositor = NULL;
    Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == 0, "a window closes with no compositor");
    State->Compositor = Compositor;
    for (Index = 0; Index < ARRAYSIZE(Invalid); Index++)
    {
        SetWindowProp(&DesktopWindow, DWM_PROP_CLOSE_TRANSITION, Invalid[Index]);
        Hide(&A);
        HOST_CHECK_MSG(State->ClosedCount == 0, "the close transition %#lx is played", (unsigned long)Invalid[Index]);
    }
    SetWindowProp(&DesktopWindow, DWM_PROP_CLOSE_TRANSITION, Close);

    for (Index = 0; Index <= DWM_MAX_CLOSED_WINDOWS; Index++)
        Hide(&A);
    HOST_CHECK_MSG(State->ClosedCount == DWM_MAX_CLOSED_WINDOWS, "%lu closed windows wait", (unsigned long)State->ClosedCount);
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.ClosedCount == DWM_MAX_CLOSED_WINDOWS);
    HOST_CHECK(State->ClosedCount == 0);
    B.Style = WS_VISIBLE;
    HOST_CHECK(LockDepth == 0);
}

static VOID TestDesktopSettings(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    TickNow = 100000;
    SetWindowProp(&DesktopWindow, DWM_PROP_COMPOSITION_HOLD, TickNow | 1);
    SetDirty(&RA, 0, 0, 5, 5);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Held == 1 && Frame.Header.IdleRetryMs != 0, "a held composition is presented");
    HOST_CHECK_MSG(ScreenFillHeld == 1 && Frame.Header.ScreenReadRequest == 0x70 + ScreenFills,
                   "a held composition does not ask for the screen read");
    HOST_CHECK(Frame.Header.Magic == DWM_FRAME_MAGIC && Frame.Header.WinArrayBase == DWM_WINARRAY_BASE);
    HOST_CHECK(Frame.Header.Count == 0 && Frame.Header.Dirty == 0);
    HOST_CHECK_MSG(RA.Dirty.right > RA.Dirty.left, "a held frame takes the drawing it does not present");
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    WaitCalls = 0;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 0 && State->Gate == NULL, "DwmFlush waits on a held composition");

    SetWindowProp(&DesktopWindow, DWM_PROP_COMPOSITION_HOLD, (TickNow + 1) | 1);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Held == 1, "a hold started on a clock one tick ahead is not held");
    TickNow = ((100000 + 1) | 1) + DWM_COMPOSITION_HOLD_MS;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Held == 0 && Frame.Header.Count != 0, "an expired hold keeps the composition held");
    HOST_CHECK(RA.Dirty.right <= RA.Dirty.left);
    SetWindowProp(&DesktopWindow, DWM_PROP_COMPOSITION_HOLD, 0);
    SetWindowProp(&DesktopWindow, DWM_PROP_SHELL_HOLD, TickNow | 1);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Held == 1, "the taskbar's hold is not held");
    SetWindowProp(&DesktopWindow, DWM_PROP_SHELL_HOLD, 0);
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Held == 0);

    SetWindowProp(&DesktopWindow, DWM_PROP_GLASS_CLIP, 1);
    SetWindowProp(&DesktopWindow, DWM_PROP_CLOSE_TRANSITION_PROGRESS, 500);
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.GlassClip == 1, "the glass clip of the theme is not in the frame");
    HOST_CHECK_MSG(Frame.Header.CloseProgress == 500, "the close transition progress is not in the frame");
    SetWindowProp(&DesktopWindow, DWM_PROP_GLASS_CLIP, 0);
    SetWindowProp(&DesktopWindow, DWM_PROP_CLOSE_TRANSITION_PROGRESS, 0);
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.GlassClip == 0 && Frame.Header.CloseProgress == 0);

    W32kEnterUserExclusive();
    W32kCompositionDesktopChanged();
    W32kLeaveUser();
    HOST_CHECK_MSG(State->Damaged && State->FullDamage, "a desktop composition setting does not redraw the whole screen");
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.FullDamage);

    HOST_CHECK_MSG(Frame.Header.Shadow[0].Blur == 0 && Frame.Header.Shadow[3].Alpha == 0,
                   "the frame asks for a theme shadow the theme did not set");
    ThemeShadow.Active[0].iOffsetY = 36;
    ThemeShadow.Active[0].uBlur = 90;
    ThemeShadow.Active[0].uAlpha = 0x4D;
    ThemeShadow.Active[1].iOffsetY = -10;
    ThemeShadow.Active[1].uBlur = 26;
    ThemeShadow.Active[1].uAlpha = 0x24;
    ThemeShadow.Inactive[0].iOffsetY = 14;
    ThemeShadow.Inactive[0].uBlur = 36;
    ThemeShadow.Inactive[0].uAlpha = 0x29;
    ThemeShadow.Inactive[1].iOffsetY = 3;
    ThemeShadow.Inactive[1].uBlur = 8;
    ThemeShadow.Inactive[1].uAlpha = 0x14;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Shadow[0].OffsetY == 36 && Frame.Header.Shadow[0].Blur == 90 && Frame.Header.Shadow[0].Alpha == 0x4D &&
                   Frame.Header.Shadow[1].OffsetY == -10 && Frame.Header.Shadow[1].Blur == 26 && Frame.Header.Shadow[1].Alpha == 0x24,
                   "the active shadow layers of the theme are not in the frame");
    HOST_CHECK_MSG(Frame.Header.Shadow[2].OffsetY == 14 && Frame.Header.Shadow[2].Blur == 36 && Frame.Header.Shadow[2].Alpha == 0x29 &&
                   Frame.Header.Shadow[3].OffsetY == 3 && Frame.Header.Shadow[3].Blur == 8 && Frame.Header.Shadow[3].Alpha == 0x14,
                   "the inactive shadow layers of the theme are not in the frame");
    RtlZeroMemory(&ThemeShadow, sizeof(ThemeShadow));
    HOST_CHECK(LockDepth == 0);
}

static VOID PresentTakenWhileWaiting(PVOID Object)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(Header->SignalState == 0);
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK(Header->SignalState != 0);
}

static VOID PresentWhileWaiting(PVOID Object)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(Pull() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Header->SignalState == 0, "the frame pull releases DwmFlush before the frame is presented");
    HOST_CHECK(W32kComposeState()->PulledGate != NULL && W32kComposeState()->Gate == NULL);
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, 2) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
}

static VOID PresentCommitWhileWaiting(PVOID Object)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.DCompPending);
    CommitPending = FALSE;
    HOST_CHECK_MSG(Header->SignalState == 0, "the frame pull releases DwmFlush before the commit is presented");
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
}

static VOID PresentContentWhileWaiting(PVOID Object)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(Header->SignalState == 0);
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK(!W32kComposeState()->ContentTaken);
    HOST_CHECK(Pull() == STATUS_SUCCESS && !Frame.Header.Dirty);
}

/* The compositor lost the frame it took, and takes another one that has nothing new to draw */
static VOID LoseWhileWaiting(PVOID Object)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(Header->SignalState == 0);
    HOST_CHECK(PullUnpresented() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Header->SignalState == 0, "a frame that was never presented releases DwmFlush");
    HOST_CHECK_MSG(Frame.Header.Dirty && Frame.Header.FullDamage, "the next frame does not draw what the lost one had");
    HOST_CHECK(W32kComposeState()->FramePulled);
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK(Header->SignalState != 0);
    HOST_CHECK(PullUnpresented() == STATUS_SUCCESS && !Frame.Header.Dirty);
}

static PDISPATCHER_HEADER FirstWaiter;

static VOID LoseWhileTwoWait(PVOID Object)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK(Header != FirstWaiter);
    HOST_CHECK(PullUnpresented() == STATUS_SUCCESS && Frame.Header.Dirty && Frame.Header.FullDamage);
    HOST_CHECK_MSG(FirstWaiter->SignalState == 0 && Header->SignalState == 0, "a lost frame releases one of two waiters");
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK_MSG(FirstWaiter->SignalState != 0 && Header->SignalState != 0, "one of two waiters is left behind");
}

static VOID DrawWhileWaiting(PVOID Object)
{
    FirstWaiter = Object;
    SetDirty(&RA, 0, 0, 1, 1);
    WaitHook = LoseWhileTwoWait;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
}

static VOID ExitWhileWaiting(PVOID Object)
{
    (VOID)Object;
    W32kEnterUserExclusive();
    W32kComposeProcessExit((PEPROCESS)&AppProcessObject);
    HOST_CHECK_MSG(W32kComposeState()->Compositor == (PEPROCESS)&DwmProcessObject, "another process's exit detaches the compositor");
    W32kComposeProcessExit((PEPROCESS)&DwmProcessObject);
    W32kLeaveUser();
}

static VOID TestFlushAndExit(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    ULONG Outstanding;

    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK(Pull() == STATUS_SUCCESS);
    WaitCalls = 0;
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_NOT_FOUND);
    HOST_CHECK_MSG(WaitCalls == 0, "DwmFlush waits with nothing drawn");

    SetDirty(&RA, 0, 0, 1, 1);
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 0, "the compositor waits on its own frame");

    CurrentProcess = (PEPROCESS)&AppProcessObject;
    Outstanding = HostPoolAllocations - HostPoolFrees;
    WaitHook = PresentWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush returns before the frame that takes its drawing is presented");
    HOST_CHECK(State->Gate == NULL && State->PulledGate == NULL);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "the present gate leaks");

    WaitCalls = 0;
    W32kEnterUserExclusive();
    W32kCompositionDesktopChanged();
    W32kLeaveUser();
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush returns before a change without drawing is presented");

    SetDirty(&RA, 0, 0, 1, 1);
    WaitCalls = 0;
    CurrentProcess = (PEPROCESS)&OtherProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush returns before the drawing of another process is presented");
    CurrentProcess = (PEPROCESS)&AppProcessObject;

    SetDirty(&RA, 0, 0, 1, 1);
    WaitCalls = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Dirty != 0 && State->FramePulled);
    WaitHook = PresentTakenWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    WaitHook = PresentWhileWaiting;
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush returns while the compositor still draws the last frame");
    HOST_CHECK(!State->FramePulled && State->PulledGate == NULL);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);

    CommitPending = TRUE;
    WaitCalls = 0;
    WaitHook = PresentCommitWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush returns before a queued commit is presented");
    CommitPending = FALSE;
    HOST_CHECK(State->Gate == NULL && State->PulledGate == NULL);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);

    HOST_CHECK(Pull() == STATUS_SUCCESS && !Frame.Header.Dirty && !State->FramePulled);
    W32kEnterUserExclusive();
    State->ContentTaken = TRUE;
    W32kLeaveUser();
    WaitCalls = 0;
    WaitHook = PresentContentWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush returns before a commit the compositor took into an unchanged frame is presented");
    WaitCalls = 0;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_NOT_FOUND && WaitCalls == 0);
    HOST_CHECK(State->Gate == NULL && State->PulledGate == NULL);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);

    SetDirty(&RA, 0, 0, 1, 1);
    WaitCalls = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Dirty != 0 && State->FramePulled);
    WaitHook = LoseWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS && WaitCalls == 1);
    HOST_CHECK(State->Gate == NULL && State->PulledGate == NULL);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);

    HOST_CHECK(Pull() == STATUS_SUCCESS && !Frame.Header.Dirty);
    W32kEnterUserExclusive();
    State->ContentTaken = TRUE;
    W32kLeaveUser();
    HOST_CHECK(PullUnpresented() == STATUS_SUCCESS);
    HOST_CHECK_MSG(Frame.Header.Dirty && Frame.Header.FullDamage, "the next frame does not draw the lost commit");
    WaitHook = PresentTakenWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);

    SetDirty(&RA, 0, 0, 1, 1);
    WaitCalls = 0;
    HOST_CHECK(Pull() == STATUS_SUCCESS && Frame.Header.Dirty != 0);
    WaitHook = DrawWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS && WaitCalls == 2);
    HOST_CHECK(State->Gate == NULL && State->PulledGate == NULL);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "the gates of a lost frame leak");
    WaitHook = PresentWhileWaiting;

    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_OCCLUDED) == STATUS_SUCCESS);
    CurrentProcess = (PEPROCESS)&AppProcessObject;
    SetDirty(&RA, 0, 0, 1, 1);
    WaitCalls = 0;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_NOT_FOUND && WaitCalls == 0);
    W32kEnterUserExclusive();
    W32kCompositionDisplayChanged();
    W32kLeaveUser();
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(WaitCalls == 1, "DwmFlush does not wait for the changed display because the one before was occluded");
    HOST_CHECK(State->Gate == NULL && State->PulledGate == NULL);

    SetDirty(&RA, 0, 0, 1, 1);
    WaitCalls = 0;
    DeleteCalls = 0;
    DrainCalls = 0;
    RetiredDrains = 0;
    SetCompositorCalls = 0;
    ScreenCopyDrops = 0;
    InvalidateCalls = 0;
    RedrawCalls = 0;
    ReadFails = 0;
    ScreenFails = 0;
    ChangePosts = 0;
    PointerComposed = TRUE;
    PointerOffs = 0;
    Hide(&A);
    HOST_CHECK(State->ClosedCount == 1);
    WaitHook = ExitWhileWaiting;
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_SUCCESS);
    WaitHook = NULL;
    HOST_CHECK(WaitCalls == 1);
    HOST_CHECK(State->Compositor == NULL && State->Wake == NULL && State->Gate == NULL && State->PulledGate == NULL);
    HOST_CHECK_MSG(DeleteCalls == 2 && IsListEmpty(&State->Redirections), "the compositor's exit keeps %lu backings",
                   (unsigned long)(2 - DeleteCalls));
    HOST_CHECK_MSG(ChangePosts == 2 && Snapshots == 0, "%lu of 2 windows hear that composition stopped", (unsigned long)ChangePosts);
    HOST_CHECK_MSG(DrainCalls == 1 && RetiredDrains == 0, "the compositor's exit keeps the client frames it held");
    HOST_CHECK_MSG(ReadFails == 1, "the compositor's exit leaves the window reads waiting");
    HOST_CHECK_MSG(ScreenFails == 1, "the compositor's exit leaves the screen reads waiting");
    HOST_CHECK_MSG(PointerOffs == 1 && !PointerComposed, "the compositor's exit leaves the screen without a pointer");
    HOST_CHECK_MSG(State->ClosedCount == 0, "the compositor's exit keeps the closed windows for the next one");
    HOST_CHECK(SetCompositorCalls == 1 && SetCompositorProcess == NULL);
    HOST_CHECK_MSG(ScreenCopyDrops == 1, "programs keep reading the exited compositor's copy of the screen");
    HOST_CHECK_MSG(InvalidateCalls == 1 && RedrawCalls == 1 && RedrawnWindow == &DesktopWindow,
                   "the desktop is not repainted on the primary surface");
    HOST_CHECK_MSG(References(&DwmProcessObject) == 0, "the exited compositor stays referenced");
    HOST_CHECK_MSG(References(&Events[0]) == 1, "the wake event is not released (%ld references)", (long)References(&Events[0]));
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);

    HOST_CHECK(DwmEscape(W32kDwmIsEnabled, 0) == 0);
    HOST_CHECK(Pull() == STATUS_ACCESS_DENIED);
    SetDirty(&RA, 0, 0, 1, 1);
    HOST_CHECK(DwmEscape(W32kDwmFlush, 0) == STATUS_DEVICE_NOT_READY && WaitCalls == 1);
    CurrentProcess = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK(DwmEscape(W32kDwmPresented, DWM_PRESENTED_FRAME) == STATUS_ACCESS_DENIED);
    HOST_CHECK(LockDepth == 0 && CriticalDepth == 0);
}

int main(void)
{
    static const WCHAR SystemRoot[] = L"C:\\Windows";

    RtlCopyMemory(SharedUserData->NtSystemRoot, SystemRoot, sizeof(SystemRoot));
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);

    AppProcess.Process = (PEPROCESS)&AppProcessObject;
    DwmProcess.Process = (PEPROCESS)&DwmProcessObject;
    AppThread.Process = &AppProcess;
    DwmThread.Process = &DwmProcess;

    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    InitializeListHead(&DesktopWindow.Children);
    InitializeListHead(&A.Children);
    InitializeListHead(&B.Children);
    A.Header.Handle = (HANDLE)0x1002;
    A.Parent = &DesktopWindow;
    A.Thread = &AppThread;
    A.Style = WS_VISIBLE;
    SetRect4(&A.WindowRect, 100, 100, 300, 250);
    SetRect4(&A.ClientRect, 104, 130, 296, 246);
    B.Header.Handle = (HANDLE)0x1004;
    B.Parent = &DesktopWindow;
    B.Thread = &AppThread;
    B.Style = WS_VISIBLE;
    SetRect4(&B.WindowRect, 50, 50, 250, 200);
    B.ClientRect = B.WindowRect;
    InsertTailList(&DesktopWindow.Children, &A.SiblingLink);
    InsertTailList(&DesktopWindow.Children, &B.SiblingLink);

    Pdev.PrimarySurface = &Primary;
    Primary.Pdev = &Pdev;
    Primary.SurfObj.sizlBitmap.cx = 640;
    Primary.SurfObj.sizlBitmap.cy = 480;

    TestEscapeShape();
    TestAttach();
    TestFrames();
    TestUndrawn();
    TestUnfinished();
    TestCompositionContent();
    TestDesktopSize();
    TestOpenSurface();
    TestClosed();
    TestDesktopSettings();
    TestFlushAndExit();
    return HOST_CHECK_DONE();
}
