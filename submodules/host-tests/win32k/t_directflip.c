/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Full-screen windows shown without the compositor: nomination, grant, direct frames and what ends them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#undef KeQueryInterruptTime
static unsigned long long InterruptTime;
#define KeQueryInterruptTime() InterruptTime
#include "subsystems/win/win32k/win32kfull/directflip.c"
#include <hostrt.h>
#include <string.h>

#define GAME_SURFACE 3
#define SMALL_SURFACE 4
#define MS 10000ULL

static W32K_COMPOSE_SESSION State;
static W32K_WINDOW Desktop, Game, Small, Child;
static W32K_REDIRECTION GameEntry, SmallEntry;
static W32K_DX_PUBLICATION Publication;
static W32K_THREAD Thread;
static W32K_PROCESS Process;
static int GameProcess, DwmProcess, OtherProcess, DesktopObject, CursorObject;
static PEPROCESS Caller;
static PW32K_WINDOW Foreground;
static PW32K_WINDOW Target;
static PW32K_WINDOW Dead;
static KEVENT Wake;
static LONG LockDepth, DamageLocks;
static BOOLEAN PointerComposed, SmallEmpty, DamageFull;
static HANDLE PointerCursor;
static POINT PointerPosition;
static RECTL Damage;
static ULONG Damages;
static ULONG Calls[RXGK_FLIP_SUBMIT + 1];
static NTSTATUS Answers[RXGK_FLIP_SUBMIT + 1];
static RXGK_FLIP_REQUEST Asked;
static DWM_FRAME_HEADER Frame;
static DWM_WIN Windows[2];
static DWM_DX_SURFACE_EXCHANGE Nomination;
static ULONG Nominations;
static VOID (*DuringSubmit)(VOID);

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }
PEPROCESS PsGetCurrentProcess(VOID) { return Caller; }
PW32K_WINDOW W32kGetForegroundWindow(VOID) { return Foreground; }
PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return (PW32K_DESKTOP)&DesktopObject; }
PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Object) { HOST_CHECK(Object == (PW32K_DESKTOP)&DesktopObject); return &Desktop; }
BOOLEAN W32kWindowAlive(PW32K_WINDOW Window) { return Window != NULL && Window != Dead; }
BOOLEAN W32kIsFrameWindow(PW32K_COMPOSE_SESSION Session, PW32K_WINDOW Window) { return Session == &State && (Window->Style & WS_VISIBLE) != 0; }
BOOLEAN W32kIsMinimizing(const W32K_REDIRECTION *Redirection) { (VOID)Redirection; return FALSE; }
BOOLEAN W32kIsMoving(const W32K_REDIRECTION *Redirection) { (VOID)Redirection; return FALSE; }
BOOLEAN W32kIsPointerComposed(VOID) { return PointerComposed; }
VOID NTAPI W32kGetCursorPosition(PPOINT Position) { *Position = PointerPosition; }
ULONG NTAPI W32kDCompositionQueryWindowTargets(HWND Window) { return Target != NULL && Window == W32kWindowHandle(Target); }
BOOLEAN W32kIsDxClientPlaced(PW32K_WINDOW Source, const W32K_DX_SURFACE *Dx) { return Source == &Game && Dx == &GameEntry.Dx; }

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

VOID W32kGetComposedPointer(PHANDLE Cursor, PULONG Step)
{
    *Cursor = PointerCursor;
    *Step = 0;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    PW32K_WINDOW All[] = { &Desktop, &Game, &Small, &Child };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(All); Index++)
    {
        if (Handle == W32kWindowHandle(All[Index]))
            return All[Index];
    }
    return NULL;
}

BOOLEAN W32kHasFrameContent(PW32K_REDIRECTION Redirection)
{
    return Redirection != &SmallEntry || !SmallEmpty;
}

VOID W32kLockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State && DamageLocks == 0);
    DamageLocks++;
}

VOID W32kUnlockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State && DamageLocks == 1);
    DamageLocks--;
}

VOID W32kAddDamageLocked(PW32K_COMPOSE_SESSION Session, const RECTL *Rect, BOOLEAN Full)
{
    HOST_CHECK(Session == &State && DamageLocks == 1);
    Damages++;
    DamageFull |= Full || Rect == NULL;
    if (Rect != NULL)
        Damage = *Rect;
}

NTSTATUS NTAPI W32kResolveDxShare(HANDLE Handle, PULONG GlobalShare)
{
    if (Handle == NULL)
        return STATUS_INVALID_HANDLE;
    *GlobalShare = HandleToULong(Handle) + 0x1000;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI W32kSendFlipRequest(RXGK_FLIP_REQUEST *Request)
{
    HOST_CHECK(Request->Action >= RXGK_FLIP_GRANT && Request->Action <= RXGK_FLIP_SUBMIT);
    HOST_CHECK_MSG((LockDepth == 0) == (Request->Action == RXGK_FLIP_SUBMIT),
                   "action %u with the user lock at %d", (unsigned)Request->Action, (int)LockDepth);
    Asked = *Request;
    Calls[Request->Action]++;
    if (Request->Action == RXGK_FLIP_SUBMIT && DuringSubmit != NULL)
        DuringSubmit();
    return Answers[Request->Action];
}

static DWORD_PTR Nominate(DWORD_PTR Request)
{
    Nomination = *(DWM_DX_SURFACE_EXCHANGE *)Request;
    HOST_CHECK(Nomination.Action == DWM_DX_SURFACE_NOMINATE);
    Nominations++;
    return W32kFlipNominate(&State, &Nomination);
}

static ULONG Refusals;
static PCSTR Reason;

static ULONG __cdecl Refused(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    va_list Args;

    UNREFERENCED_PARAMETER(Component);
    UNREFERENCED_PARAMETER(Level);
    va_start(Args, Format);
    Reason = va_arg(Args, PCSTR);
    va_end(Args);
    Refusals++;
    return 0;
}

#undef DbgPrintEx
#define DbgPrintEx Refused
#define DwmKmDxSurface Nominate
#include "base/system/dwm/flipobserve.h"

static VOID PlaceRect(PRECT Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static VOID SetHandle(PW32K_WINDOW Window, ULONG_PTR Value)
{
    Window->Header.Handle = (HANDLE)Value;
    InitializeListHead(&Window->Children);
}

static VOID PlaceSmall(LONG X)
{
    PlaceRect(&Small.WindowRect, X, 0, X + 10, 10);
    Small.ClientRect = Small.WindowRect;
}

static VOID PutAbove(PW32K_WINDOW First, PW32K_WINDOW Second)
{
    InitializeListHead(&Desktop.Children);
    InsertTailList(&Desktop.Children, &First->SiblingLink);
    InsertTailList(&Desktop.Children, &Second->SiblingLink);
}

/* A game covers one of two monitors; a small window lies above it on the other one */
static VOID Reset(ULONG Output)
{
    ULONG Index;

    LockDepth = 1;
    RtlZeroMemory(&State, sizeof(State));
    RtlZeroMemory(&Game, sizeof(Game));
    RtlZeroMemory(&Small, sizeof(Small));
    RtlZeroMemory(&Child, sizeof(Child));
    RtlZeroMemory(&GameEntry, sizeof(GameEntry));
    RtlZeroMemory(&SmallEntry, sizeof(SmallEntry));
    RtlZeroMemory(&Publication, sizeof(Publication));
    RtlZeroMemory(Answers, sizeof(Answers));
    RtlZeroMemory(Windows, sizeof(Windows));
    InitializeListHead(&State.ScreenReads);
    InitializeListHead(&State.Reads);
    State.Compositor = Caller = (PEPROCESS)&DwmProcess;
    State.Wake = &Wake;
    SetHandle(&Desktop, 20);
    SetHandle(&Game, 23);
    SetHandle(&Small, 24);
    SetHandle(&Child, 25);
    PutAbove(&Small, &Game);
    Process.Process = (PEPROCESS)&GameProcess;
    Thread.Process = &Process;
    Foreground = &Game;
    Target = Dead = NULL;
    PointerComposed = SmallEmpty = DamageFull = FALSE;
    PointerCursor = NULL;
    DuringSubmit = NULL;
    Damages = 0;
    InterruptTime = 1000 * MS;

    Game.Parent = Small.Parent = &Desktop;
    Game.Thread = Small.Thread = &Thread;
    Game.Style = WS_POPUP | WS_VISIBLE;
    Small.Style = WS_POPUP | WS_VISIBLE;
    PlaceRect(&Game.WindowRect, Output * 640, 0, Output * 640 + 640, 480);
    Game.ClientRect = Game.WindowRect;
    PlaceSmall(!Output * 640 + 20);
    Game.Redirection = &GameEntry;
    Small.Redirection = &SmallEntry;
    GameEntry.Window = &Game;
    GameEntry.SurfaceId = GAME_SURFACE;
    SmallEntry.Window = &Small;
    SmallEntry.SurfaceId = SMALL_SURFACE;
    State.Surfaces[GAME_SURFACE] = &GameEntry;
    State.Surfaces[SMALL_SURFACE] = &SmallEntry;

    GameEntry.Dx.Window = 23;
    GameEntry.Dx.Producer = (PEPROCESS)&GameProcess;
    GameEntry.Dx.Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    GameEntry.Dx.Generation = 42;
    GameEntry.Dx.PublishedUpdateId = 87;
    GameEntry.Dx.Publication = &Publication;
    Publication.Generation = 42;
    Publication.UpdateId = 87;
    Publication.Retained = Publication.Delivered = Publication.Idle = TRUE;
    Publication.Primaries.Count = 2;
    Publication.Primaries.Device = 1;
    Publication.Primaries.Shares[0] = 5;
    Publication.Primaries.Shares[1] = 6;
    Publication.Primaries.Allocations[0] = 7;
    Publication.Primaries.Allocations[1] = 8;

    for (Index = 0; Index < 2; Index++)
    {
        /* The window of each output is the compositor's; only its corner counts */
        State.Flip.Outputs[Index].Width = 640;
        State.Flip.Outputs[Index].Height = 480;
        State.Flip.Outputs[Index].Owner.Generation = 100 + Index;
        State.Flip.Outputs[Index].Owner.VidPnSourceId = !Index;
    }
    State.Flip.Outputs[0].Window = 20;
    State.Flip.Outputs[1].Window = 25;
    PlaceRect(&Desktop.WindowRect, 0, 0, 1280, 480);
    PlaceRect(&Child.WindowRect, 640, 0, 1280, 480);
}

static BOOLEAN Build(VOID)
{
    PW32K_WINDOW Stack[2];
    PW32K_WINDOW Direct;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    RtlZeroMemory(&Frame, sizeof(Frame));
    W32kFlipRecheck(&State);
    for (Entry = Desktop.Children.Flink; Entry != &Desktop.Children; Entry = Entry->Flink)
        Stack[Count++] = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
    Direct = W32kFlipStays(&State, &Frame, Stack, Count);
    HOST_CHECK(Direct == NULL || Direct == &Game);
    State.FrameSequence++;
    if (Direct == NULL)
    {
        DWM_WIN *Top = &Windows[0];

        Frame.Count = 1;
        Top->WindowHandle = 23;
        Top->SurfaceId = GAME_SURFACE;
        Top->DxGeneration = GameEntry.Dx.Generation;
        Top->DxUpdateId = GameEntry.Dx.PublishedUpdateId;
        Top->DxGlobalShare = 5;
        Top->DxFormat = DWM_DX_FORMAT_B8G8R8A8_UNORM;
        Top->LayerFlags = DWM_WINDOW_ACTIVE | DWM_WINDOW_DX_RETAINED;
        Top->Alpha = 255;
        Top->x = Game.WindowRect.left;
        Top->y = Game.WindowRect.top;
        Top->cx = Top->ClientWidth = Top->DxWidth = Top->DxDrawWidth = Top->DxSourceWidth = 640;
        Top->cy = Top->ClientHeight = Top->DxHeight = Top->DxDrawHeight = Top->DxSourceHeight = 480;
        Publication.Delivered = TRUE;
        W32kFlipChoose(&State, &Frame, Windows, Stack, Count);
    }
    W32kFlipSnapshot(&State, &Frame, Windows);
    return Direct != NULL;
}

static VOID Compose(VOID)
{
    Build();
    DwmObserveFlip(&Frame, Windows, NULL, FALSE);
    W32kFlipPresented(&State);
}

static VOID Start(ULONG Output)
{
    ULONG Grants = Calls[RXGK_FLIP_GRANT];

    Reset(Output);
    Compose();
    HOST_CHECK_MSG(State.Flip.Stats.Scanout && Calls[RXGK_FLIP_GRANT] == Grants + 1, "no grant on output %u", Output);
    HOST_CHECK(Asked.Source == !Output && Asked.Generation == 100 + Output && Asked.Window == 23 && Asked.Update == 87);
    HOST_CHECK(Asked.Process == (ULONG_PTR)&GameProcess && Asked.Wake == (ULONG_PTR)&Wake);
    HOST_CHECK(State.Flip.Grant.Process == 0 && State.Flip.Grant.Wake == 0);
    Damages = 0;
}

static VOID Ended(ULONG Output, PCSTR What)
{
    HOST_CHECK_MSG(!State.Flip.Stats.Scanout && State.Flip.Stats.Window == 0, "%s does not end the direct display", What);
    HOST_CHECK_MSG(State.Flip.Stats.EventRevocations == 1 && Asked.Action == RXGK_FLIP_WITHDRAW, "%s: no withdrawal", What);
    HOST_CHECK_MSG(Damages == 1 && !DamageFull && Damage.left == (LONG)Output * 640 && Damage.top == 0 &&
                   Damage.right == (LONG)Output * 640 + 640 && Damage.bottom == 480, "%s redraws the wrong monitor", What);
    HOST_CHECK(GameEntry.WholeDamaged);
}

static VOID Continues(PCSTR What)
{
    HOST_CHECK_MSG(State.Flip.Stats.Scanout && State.Flip.Stats.EventRevocations == 0, "%s ends the direct display", What);
}

/* The game delivers a picture the compositor has not read yet */
static VOID Deliver(ULONGLONG Update)
{
    GameEntry.Dx.PublishedUpdateId = Publication.UpdateId = Update;
    GameEntry.Dx.Generation++;
    Publication.Generation++;
    Publication.Delivered = Publication.Idle = FALSE;
    Publication.Published = InterruptTime;
}

static BOOLEAN Publish(ULONGLONG Update, PNTSTATUS Result)
{
    DWM_DX_SURFACE_EXCHANGE Request = { 0 };
    RXGK_PRIMARY_FRAME Primary = { 0 };

    Deliver(Update);
    *Result = STATUS_SUCCESS;
    Request.Window = 23;
    Request.SurfaceId = GAME_SURFACE;
    Request.Generation = GameEntry.Dx.Generation;
    Request.UpdateId = Update;
    Request.GlobalShare = 5;
    Request.ReadyEvent = 0x10;
    Request.Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    Primary.Set = Publication.Primaries;
    Primary.Released = 0x14;
    return W32kFlipPublish(&State, &Game, &GameEntry, &Request, &Primary, Result);
}

static VOID TestBetween(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 14; Case++)
    {
        Reset(0);
        Build();
        HOST_CHECK(Frame.FlipWindow == 1 && Frame.FlipL == 0 && Frame.FlipR == 640 && Frame.FlipB == 480);
        DwmObserveFlip(&Frame, Windows, NULL, FALSE);
        HOST_CHECK(State.Flip.Phase == W32kFlipCandidate && State.Flip.Stats.Window == 0);
        HOST_CHECK_MSG(W32kFlipNominate(&State, &Nomination) == STATUS_INVALID_PARAMETER, "one frame is nominated twice");
        switch (Case)
        {
            case 0: W32kFlipCapture(&State); break;
            case 1: Game.Style |= WS_CAPTION; W32kFlipWindowChanged(&Game); break;
            case 2: GameEntry.Dx.Generation++; break;
            case 3: GameEntry.Dx.PublishedUpdateId--; break;
            case 4: GameEntry.SurfaceId++; break;
            case 5: Publication.Delivered = FALSE; break;
            case 6: Foreground = NULL; break;
            case 7: GameEntry.Dx.Flags |= DWM_DX_PUBLISH_SOURCE_REGION; break;
            case 8: Publication.Retained = FALSE; break;
            case 9: W32kFlipEvent(&State); break;
            case 10: Child.Style = WS_VISIBLE; Child.Parent = &Game; InsertTailList(&Game.Children, &Child.SiblingLink); break;
            case 11: Dead = &Game; break;
            case 12: PlaceSmall(20); W32kFlipWindowChanged(&Small); break;
            case 13: Game.ExStyle |= WS_EX_LAYERED; break;
        }
        W32kFlipPresented(&State);
        HOST_CHECK_MSG(State.Flip.Stats.Grants == 0 && State.Flip.Stats.Window == 0 && !State.Flip.Stats.Scanout,
                       "case %u between the nomination and the present is granted", (unsigned)Case);
        HOST_CHECK(State.Flip.Phase == W32kFlipComposed);
        HOST_CHECK(W32kFlipNominate(&State, &Nomination) == STATUS_INVALID_PARAMETER);
    }

    Reset(0);
    Build();
    Caller = (PEPROCESS)&OtherProcess;
    DwmObserveFlip(&Frame, Windows, NULL, FALSE);
    HOST_CHECK(W32kFlipNominate(&State, &Nomination) == STATUS_ACCESS_DENIED && !State.Flip.Nominated);
    Caller = (PEPROCESS)&DwmProcess;
    State.FrameSequence++;
    HOST_CHECK_MSG(W32kFlipNominate(&State, &Nomination) == STATUS_INVALID_PARAMETER, "an older frame is nominated");
}

static VOID TestNoOffer(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 8; Case++)
    {
        Reset(0);
        switch (Case)
        {
            case 0: PlaceSmall(20); break;
            case 1: Foreground = &Small; break;
            case 2: PlaceRect(&Child.WindowRect, 0, 0, 640, 480); break;
            case 3: State.Flip.Outputs[0].Window = 0; break;
            case 4: State.Flip.Outputs[0].Owner.Generation = 0; break;
            case 5: Publication.Primaries.Count = 0; break;
            case 6: State.Flip.Refused = Publication.Primaries; break;
            case 7: State.Flip.Outputs[0].Owner.AdapterLuid.LowPart = 9; break;
        }
        Compose();
        HOST_CHECK_MSG(!State.Flip.Stats.Scanout, "case %u gets the display", (unsigned)Case);
        HOST_CHECK((Case < 5) == (Frame.FlipWindow == 0));
    }
    Reset(0);
    PlaceSmall(20);
    SmallEmpty = TRUE;
    Compose();
    HOST_CHECK_MSG(State.Flip.Stats.Scanout, "a window without a picture keeps the game composed");
    Reset(0);
    PlaceSmall(20);
    Small.Flags |= W32K_WINDOW_CLOAKED;
    Compose();
    HOST_CHECK_MSG(State.Flip.Stats.Scanout, "a cloaked window keeps the game composed");
}

/* A turned monitor takes no direct picture, and covers the turned size of its mode */
static VOID TestTurnedMonitor(VOID)
{
    ULONG Turn, Output;

    for (Turn = DMDO_DEFAULT; Turn <= DMDO_270; Turn++)
    {
        const LONG Width = Turn % 2 ? 480 : 640;
        const LONG Height = Turn % 2 ? 640 : 480;

        for (Output = 0; Output < 2; Output++)
        {
            Reset(Output);
            State.Flip.Outputs[0].Turn = Turn;
            Small.Style &= ~WS_VISIBLE;
            PlaceRect(&Desktop.WindowRect, 0, 0, Width + 640, 640);
            PlaceRect(&Child.WindowRect, Width, 0, Width + 640, 480);
            if (Output == 0)
                PlaceRect(&Game.WindowRect, 0, 0, Width, Height);
            else
                PlaceRect(&Game.WindowRect, Width, 0, Width + 640, 480);
            Game.ClientRect = Game.WindowRect;
            Build();
            HOST_CHECK_MSG((Frame.FlipWindow == 1) == (Output == 1 || Turn == DMDO_DEFAULT), "turn %u, monitor %u: window %u is offered",
                           (unsigned)Turn, (unsigned)Output, (unsigned)Frame.FlipWindow);
            HOST_CHECK(!Frame.FlipWindow || (Frame.FlipL == Game.WindowRect.left && Frame.FlipR == Game.WindowRect.right));
        }
    }
}

static VOID TestEnds(VOID)
{
    W32K_WINDOW_READ Read;
    ULONG Output;

    for (Output = 0; Output < 2; Output++)
    {
        ULONGLONG Drawn;

        Start(Output);
        Drawn = State.Flip.Stats.Presented;
        W32kFlipWindowChanged(&Small);
        HOST_CHECK(Build() && Frame.FlipDirect && Frame.FlipWindow == 0 && Frame.FlipL == (LONG)Output * 640);
        W32kFlipPresented(&State);
        HOST_CHECK(Build());
        W32kFlipPresented(&State);
        Continues("a change on the other monitor");
        HOST_CHECK_MSG(State.Flip.Stats.Presented == Drawn, "a frame of the other monitor counts for the game");

        PlaceSmall(Output * 640 + 20);
        W32kFlipWindowChanged(&Small);
        Ended(Output, "a window moved over the game");

        Start(Output);
        PlaceSmall(Output * 640 + 20);
        PutAbove(&Game, &Small);
        W32kFlipWindowChanged(&Small);
        HOST_CHECK(Build());
        Continues("a window behind the game");

        Start(Output);
        PlaceSmall(Output * 640 + 20);
        SmallEmpty = TRUE;
        W32kFlipWindowChanged(&Small);
        Ended(Output, "a window that appears without a picture");

        Start(Output);
        PlaceSmall(Output * 640 + 20);
        HOST_CHECK(!Build() && !Frame.FlipDirect);
        Ended(Output, "a window found over the game");

        Start(Output);
        Foreground = &Small;
        HOST_CHECK(!Build());
        Ended(Output, "another active window");

        Start(Output);
        Target = &Game;
        HOST_CHECK(!Build());
        Ended(Output, "a composition target");

        Start(Output);
        Dead = &Game;
        W32kFlipWindowChanged(&Game);
        Ended(Output, "the end of the window");

        Start(Output);
        W32kFlipCapture(&State);
        Ended(Output, "a screenshot");
        HOST_CHECK(State.Flip.Stats.Captures == 1);

        Start(Output);
        RtlZeroMemory(&Read, sizeof(Read));
        InsertTailList(&State.ScreenReads, &Read.Link);
        HOST_CHECK(!Build());
        Ended(Output, "a waiting screenshot");

        Start(Output);
        Answers[RXGK_FLIP_CHECK] = STATUS_GRAPHICS_PRESENT_OCCLUDED;
        HOST_CHECK(!Build());
        Ended(Output, "a grant the graphics kernel took back");

        Start(Output);
        W32kFlipLookChanged(&State, &Small);
        Continues("the look of another window");
        W32kFlipLookChanged(&State, &Game);
        Ended(Output, "the look of the game");

        Start(Output);
        LockDepth = 0;
        W32kFlipSetOutput(&State, Output, NULL);
        HOST_CHECK(LockDepth == 0 && State.Flip.Outputs[Output].Window == 0);
        LockDepth = 1;
        Ended(Output, "the end of the output");

        Start(Output);
        State.Flip.Refused.Count = 2;
        W32kFlipDisplayChanged();
        Ended(Output, "a display change");
        HOST_CHECK_MSG(State.Flip.Refused.Count == 0, "refused buffers stay refused on a new display");
    }
}

static VOID TestPointer(VOID)
{
    ULONG Over;

    for (Over = 0; Over < 2; Over++)
    {
        Start(0);
        PointerCursor = (HANDLE)&CursorObject;
        PointerPosition.x = Over ? 300 : 1200;
        PointerPosition.y = 300;
        W32kFlipPointerChanged(&State);
        Continues("a pointer of the hardware");
        PointerComposed = TRUE;
        W32kFlipPointerChanged(&State);
        HOST_CHECK(State.Flip.Stats.Pointers == 2);
        if (Over)
            Ended(0, "a drawn pointer over the game");
        else
            Continues("a drawn pointer on the other monitor");
    }
}

static VOID GameLeaves(VOID)
{
    LockDepth = 1;
    W32kFlipEvent(&State);
    LockDepth = 0;
}

static VOID TestFrames(VOID)
{
    NTSTATUS Result;
    ULONG Grants;

    Start(0);
    HOST_CHECK(Publish(88, &Result) && Result == DWM_PRIMARY_LATCHED && LockDepth == 1);
    HOST_CHECK(Asked.Action == RXGK_FLIP_SUBMIT && Asked.Update == 88 && Asked.Frame.Released == 0x14);
    HOST_CHECK(State.Flip.Stats.Latches == 1 && GameEntry.Dx.ConsumedUpdateId == 88);
    Continues("a direct frame");
    HOST_CHECK(Build());
    Continues("the frame after a direct one");

    DuringSubmit = GameLeaves;
    HOST_CHECK_MSG(Publish(89, &Result) && Result == STATUS_SUCCESS, "a frame counts as shown after the display was taken back");
    HOST_CHECK(!State.Flip.Stats.Scanout && State.Flip.Stats.EventRevocations == 1);
    DuringSubmit = NULL;
    HOST_CHECK_MSG(!Publish(90, &Result) && Result == STATUS_SUCCESS, "a composed frame goes to the display");

    Start(0);
    Answers[RXGK_FLIP_SUBMIT] = STATUS_NOT_SUPPORTED;
    HOST_CHECK(Publish(88, &Result) && Result == STATUS_SUCCESS);
    Ended(0, "a refused frame");
    HOST_CHECK(State.Flip.Stats.Fallbacks == 1 && State.Flip.Refused.Count == 2);
    Grants = Calls[RXGK_FLIP_GRANT];
    Publication.Idle = TRUE;
    Compose();
    HOST_CHECK_MSG(Calls[RXGK_FLIP_GRANT] == Grants, "refused buffers are offered again");

    Start(0);
    Publication.Primaries.Allocations[1] = 9;
    HOST_CHECK(!Publish(88, &Result));
    Ended(0, "another set of buffers");
}

static VOID TestFastGame(VOID)
{
    NTSTATUS Result;
    ULONG Case;

    for (Case = 0; Case < 2; Case++)
    {
        Reset(0);
        Build();
        if (Case == 0)
            Deliver(88);
        DwmObserveFlip(&Frame, Windows, NULL, FALSE);
        if (Case == 1)
            Deliver(88);
        W32kFlipPresented(&State);
        HOST_CHECK_MSG(State.Flip.Stats.Scanout && Asked.Update == 87, "a fast game stays composed");
        HOST_CHECK(Build() && W32kFlipRetry(&State) == 100);
        InterruptTime += 60 * MS;
        HOST_CHECK(Build() && W32kFlipRetry(&State) == 40);
        InterruptTime += 39 * MS;
        W32kFlipRecheck(&State);
        InterruptTime += 10 * MS;
        HOST_CHECK(State.Flip.Stats.Scanout && W32kFlipRetry(&State) == 1);
        Damages = 0;
        if (Case == 0)
        {
            HOST_CHECK(Publish(89, &Result) && Result == DWM_PRIMARY_LATCHED);
            InterruptTime += 1000 * MS;
            HOST_CHECK(Build() && W32kFlipRetry(&State) == 0);
            Continues("a game that goes on");
        }
        else
        {
            W32kFlipRecheck(&State);
            Ended(0, "a game that stopped with a picture waiting");
            HOST_CHECK(W32kFlipRetry(&State) == 0);
        }
    }
}

/* A picture that waits is on the screen 100 ms after its delivery at the latest, or the compositor draws it first */
static VOID TestStoppedGame(VOID)
{
    static const ULONG Ages[] = { 0, 1, 60, 99, 100, 101, 1000 };
    ULONG Case, Index, Age;

    for (Case = 0; Case < 2; Case++)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Ages); Index++)
        {
            Age = Ages[Index];
            Reset(0);
            Build();
            if (Case == 0)
                Deliver(88);
            DwmObserveFlip(&Frame, Windows, NULL, FALSE);
            if (Case == 1)
                Deliver(88);
            InterruptTime += Age * MS;
            W32kFlipPresented(&State);
            HOST_CHECK_MSG(State.Flip.Stats.Scanout == (Age < 100), "a picture that waited %u ms: direct %u", Age,
                           State.Flip.Stats.Scanout);
            if (Age < 100)
            {
                HOST_CHECK_MSG(W32kFlipRetry(&State) == 100 - Age, "a picture that waited %u ms: asked again after %u", Age,
                               W32kFlipRetry(&State));
                Damages = 0;
                InterruptTime += (99 - Age) * MS;
                W32kFlipRecheck(&State);
                HOST_CHECK(State.Flip.Stats.Scanout && W32kFlipRetry(&State) == 1);
                InterruptTime += MS;
                W32kFlipRecheck(&State);
                Ended(0, "a picture that waited 100 ms");
                continue;
            }
            HOST_CHECK(W32kFlipRetry(&State) == 0);
            Build();
            DwmObserveFlip(&Frame, Windows, NULL, FALSE);
            Publication.Idle = TRUE;
            W32kFlipPresented(&State);
            HOST_CHECK_MSG(State.Flip.Stats.Scanout && Asked.Update == 88 && W32kFlipRetry(&State) == 0,
                           "the picture that waited is not shown directly once it was composed");
        }
    }
}

static VOID TestPrimaries(VOID)
{
    DWM_DX_SURFACE_EXCHANGE Request = { 0 };
    RXGK_PRIMARY_FRAME Good = { 0 };
    ULONG Case;

    Reset(0);
    Request.Window = 23;
    Request.SurfaceId = GAME_SURFACE;
    Request.Generation = 42;
    Request.UpdateId = 87;
    Request.GlobalShare = 5;
    Request.ReadyEvent = 0x10;
    Request.Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP;
    Good.Set = Publication.Primaries;
    Good.Released = 0x14;
    for (Case = 0; Case < 11; Case++)
    {
        RXGK_PRIMARY_FRAME Primary = Good;
        DWM_DX_SURFACE_EXCHANGE Asks = Request;
        NTSTATUS Result = STATUS_SUCCESS;

        switch (Case)
        {
            case 1: Primary.Set.Count = 1; break;
            case 2: Primary.Set.Count = RTL_NUMBER_OF(Primary.Set.Shares) + 1; break;
            case 3: Primary.Slot = 2; break;
            case 4: Primary.Set.Device = 0; break;
            case 5: Primary.Released = 0; break;
            case 6: Primary.Released = 0x10; break;
            case 7: Primary.Slot = 1; break;
            case 8: Asks.Flags = DWM_DX_PUBLISH_RETAINED; break;
            case 9: Primary.Set.Shares[1] = 5; break;
            case 10: Primary.Set.Allocations[1] = 0; break;
        }
        Publication.Primaries.Count = 0;
        HOST_CHECK(!W32kFlipPublish(&State, &Game, &GameEntry, &Asks, &Primary, &Result) && Result == STATUS_SUCCESS);
        HOST_CHECK_MSG((Publication.Primaries.Count == 2) == (Case == 0), "buffers of case %u", (unsigned)Case);
    }

    LockDepth = 0;
    Good.Slot = 1;
    W32kFlipResolveShares(&Good, 6, 0x1234);
    HOST_CHECK(Good.Set.Count == 2 && Good.Set.Shares[0] == 0x1005 && Good.Set.Shares[1] == 0x1234);
    W32kFlipResolveShares(&Good, 6, 0x1234);
    HOST_CHECK_MSG(Good.Set.Count == 0, "a set without the published buffer is kept");
    LockDepth = 1;
}

/* What the compositor sees of the window decides whether it nominates it */
static VOID TestRefusals(VOID)
{
    static const ULONG Excluded[] = { DWM_WINDOW_DX_CLIPPED, DWM_WINDOW_DX_UNSCALED, DWM_WINDOW_SHAPED,
                                      DWM_WINDOW_DX_PREMULTIPLIED_ALPHA, DWM_WINDOW_NC_SHADOW };
    static const RECT Pointers[] = { { 639, 479, 671, 511 }, { 640, 0, 672, 32 }, { 0, 480, 32, 512 } };
    DWM_WIN *Top = &Windows[0];
    ULONG Asked;
    ULONG Case;

    for (Case = 0; Case < RTL_NUMBER_OF(Excluded); Case++)
    {
        Reset(0);
        Build();
        Asked = Nominations;
        Top->LayerFlags |= Excluded[Case];
        DwmObserveFlip(&Frame, Windows, NULL, FALSE);
        HOST_CHECK_MSG(Nominations == Asked, "layer flag %08x is nominated", (unsigned)Excluded[Case]);
    }
    for (Case = 0; Case < RTL_NUMBER_OF(Pointers); Case++)
    {
        Reset(0);
        Build();
        Asked = Nominations;
        DwmObserveFlip(&Frame, Windows, &Pointers[Case], FALSE);
        HOST_CHECK_MSG(Nominations == Asked + (Case != 0), "a drawn pointer at place %u", (unsigned)Case);
    }
    for (Case = 0; Case < 11; Case++)
    {
        BOOLEAN Busy = FALSE;
        BOOLEAN Fits = Case == 0 || Case == 1 || Case == 2;

        Reset(0);
        Build();
        Asked = Nominations;
        switch (Case)
        {
            case 1: Top->DxFormat = DWM_DX_FORMAT_R8G8B8A8_UNORM; break;
            case 2:
                Top->BackdropType = DWM_BACKDROP_TRANSIENT;
                Top->BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
                break;
            case 3:
                Top->BackdropType = DWM_BACKDROP_TRANSIENT;
                Top->BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
                break;
            case 4:
                Top->BackdropType = DWM_BACKDROP_TRANSIENT;
                Top->BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
                Top->BackdropNcExtend = 1;
                break;
            case 5: Top->DxSourceWidth--; break;
            case 6: Top->DxFormat = DWM_DX_FORMAT_R16G16B16A16_FLOAT; break;
            case 7: Top->DxColorSpace = 12; break;
            case 8: Top->x = -2; break;
            case 9: Top->ClientHeight--; break;
            case 10: Busy = TRUE; break;
        }
        DwmObserveFlip(&Frame, Windows, NULL, Busy);
        HOST_CHECK_MSG(Nominations == Asked + Fits, "look %u of the window", (unsigned)Case);
    }

    Reset(0);
    Build();
    Top->WindowHandle = 77;
    Top->x = -2;
    Asked = Refusals;
    DwmObserveFlip(&Frame, Windows, NULL, FALSE);
    DwmObserveFlip(&Frame, Windows, NULL, FALSE);
    HOST_CHECK_MSG(Refusals == Asked + 1 && !strcmp(Reason, "window bounds"), "one reason is logged %u times",
                   (unsigned)(Refusals - Asked));
}

static VOID TestStats(VOID)
{
    DWM_FLIP_STATS Stats;

    Start(1);
    LockDepth = 0;
    HOST_CHECK(W32kFlipQueryStats(&Stats) == STATUS_SUCCESS);
    HOST_CHECK(Stats.Window == 23 && Stats.Scanout == 1 && Stats.Grants == 1 && Stats.Nominations == 1);
}

int main(void)
{
    TestBetween();
    TestNoOffer();
    TestTurnedMonitor();
    TestEnds();
    TestPointer();
    TestFrames();
    TestFastGame();
    TestStoppedGame();
    TestPrimaries();
    TestRefusals();
    TestStats();
    return HOST_CHECK_DONE();
}
