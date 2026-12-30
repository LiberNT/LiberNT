/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Touch pointers: identifiers, frames, pointer messages and the mouse input made from them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <hidusage.h>

#define W32K_POINTER_FIRST_TOUCH_ID 2
#define W32K_POINTER_FRAME_HISTORY 128
#define W32K_POINTER_EXTRA_ID_MASK 0x7F
#define W32K_POINTER_HOLD_TIME 500
#define W32K_POINTER_HOLD_TOLERANCE 10
#define W32K_POINTER_DOUBLE_TAP_TOLERANCE 17
#define W32K_POINTER_FONT_HEIGHT 16

#define W32K_USAGE_DIGITIZER_TIP_PRESSURE 0x30
#define W32K_USAGE_DIGITIZER_IN_RANGE 0x32
#define W32K_USAGE_DIGITIZER_AZIMUTH 0x3F
#define W32K_USAGE_DIGITIZER_TIP_SWITCH 0x42
#define W32K_USAGE_DIGITIZER_WIDTH 0x48
#define W32K_USAGE_DIGITIZER_HEIGHT 0x49
#define W32K_USAGE_DIGITIZER_CONTACT_ID 0x51

typedef enum _W32K_POINTER_EVENT
{
    W32kPointerNone,
    W32kPointerDown,
    W32kPointerUpdate,
    W32kPointerUp
} W32K_POINTER_EVENT;

typedef enum _W32K_POINTER_PROMOTION
{
    W32kPromotionNone,
    W32kPromotionPending,
    W32kPromotionLeftDrag,
    W32kPromotionRightDrag,
    W32kPromotionPan,
    W32kPromotionDone
} W32K_POINTER_PROMOTION;

typedef struct _W32K_TOUCH_SLOT
{
    BOOLEAN Active;
    BOOLEAN Primary;
    W32K_POINTER_EVENT Event;
    UINT32 PointerId;
    W32K_TOUCH_CONTACT Contact;
    HWND TopLevel;
} W32K_TOUCH_SLOT, *PW32K_TOUCH_SLOT;

/* The contacts of one touch device or injection context */
typedef struct _W32K_TOUCH_SOURCE
{
    ULONG Capacity;
    INPUT_MESSAGE_SOURCE Source;
    W32K_TOUCH_SLOT Slots[ANYSIZE_ARRAY];
} W32K_TOUCH_SOURCE;

typedef struct _W32K_POINTER_ENTRY
{
    ULONG ContactId;
    POINTER_TOUCH_INFO Info;
} W32K_POINTER_ENTRY, *PW32K_POINTER_ENTRY;

typedef struct _W32K_POINTER_FRAME
{
    UINT32 FrameId;
    ULONG Count;
    BOOLEAN FromMouse;
    BOOLEAN Promoted;
    W32K_MOUSE_FRAME Mouse;
    W32K_POINTER_ENTRY Entries[ANYSIZE_ARRAY];
} W32K_POINTER_FRAME, *PW32K_POINTER_FRAME;

/* Where the messages of a contact go from its beginning to its end, and what mouse input it became */
typedef struct _W32K_POINTER_ROUTE
{
    HWND Target;
    USHORT HitTest;
    BOOLEAN Resolved;
    /* What the window has had of a contact that it delegates */
    BOOLEAN Seen;
    BOOLEAN Clicked;
    W32K_POINTER_PROMOTION Promotion;
    UINT PromotedMessage;
    UINT32 PromotedFrameId;
    POINT DownPoint;
    DWORD DownTime;
    POINT PanLast;
    LONG PanRemainder;
    BOOLEAN PanVertical;
} W32K_POINTER_ROUTE, *PW32K_POINTER_ROUTE;

typedef struct _W32K_POINTER_SESSION
{
    PW32K_POINTER_FRAME Frames[W32K_POINTER_FRAME_HISTORY];
    W32K_POINTER_ROUTE Routes[MAX_TOUCH_COUNT];
    BOOLEAN IdUsed[MAX_TOUCH_COUNT];
    UINT32 FrameId;
    ULONG NextId;
    ULONG Contacts;
    BOOLEAN PrimaryClaimed;
    HWND LastTapWindow;
    POINT LastTapPoint;
    DWORD LastTapTime;
} W32K_POINTER_SESSION, *PW32K_POINTER_SESSION;

W32K_DEFINE_SESSION_PART(W32kPointerSession, W32K_POINTER_SESSION, NULL);

#define W32kPointerSessionOf() W32K_FULL_SESSION(W32kPointerSession, W32K_POINTER_SESSION)

static
ULONG
W32kDistance(
    _In_ LONG Difference)
{
    return Difference < 0 ? 0UL - (ULONG)Difference : (ULONG)Difference;
}

static
PW32K_POINTER_ROUTE
W32kPointerRoute(
    _In_ UINT32 PointerId)
{
    if (PointerId < W32K_POINTER_FIRST_TOUCH_ID || PointerId >= W32K_POINTER_FIRST_TOUCH_ID + MAX_TOUCH_COUNT)
        return NULL;
    return &W32kPointerSessionOf()->Routes[PointerId - W32K_POINTER_FIRST_TOUCH_ID];
}

static
BOOLEAN
W32kAllocatePointerId(
    _Out_ PUINT32 PointerId)
{
    PW32K_POINTER_SESSION Session = W32kPointerSessionOf();
    ULONG Step;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    *PointerId = 0;
    for (Step = 0; Step < MAX_TOUCH_COUNT; Step++)
    {
        Index = (Session->NextId + Step) % MAX_TOUCH_COUNT;
        if (Session->IdUsed[Index])
            continue;
        Session->IdUsed[Index] = TRUE;
        Session->NextId = (Index + 1) % MAX_TOUCH_COUNT;
        *PointerId = W32K_POINTER_FIRST_TOUCH_ID + Index;
        return TRUE;
    }
    return FALSE;
}

static
PW32K_POINTER_FRAME
W32kFindPointerFrame(
    _In_ LPARAM FrameId)
{
    PW32K_POINTER_FRAME Frame;

    ASSERT(W32kIsUserLocked());

    if (FrameId <= 0 || (ULONG_PTR)FrameId != (UINT32)FrameId)
        return NULL;
    Frame = W32kPointerSessionOf()->Frames[(UINT32)FrameId % W32K_POINTER_FRAME_HISTORY];
    return (Frame != NULL && Frame->FrameId == (UINT32)FrameId) ? Frame : NULL;
}

static
PW32K_POINTER_ENTRY
W32kFindPointerEntry(
    _In_ PW32K_POINTER_FRAME Frame,
    _In_ UINT32 PointerId)
{
    ULONG Index;

    for (Index = 0; Index < Frame->Count; Index++)
    {
        if (Frame->Entries[Index].Info.pointerInfo.pointerId == PointerId)
            return &Frame->Entries[Index];
    }
    return NULL;
}

/* The frame of the last pointer message that the calling thread retrieved */
static
PW32K_POINTER_FRAME
W32kCurrentPointerFrame(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = W32Thread != NULL ? W32kThreadQueue(W32Thread) : NULL;

    return Queue != NULL ? W32kFindPointerFrame(Queue->PointerFrameId) : NULL;
}

/* Scales by the rectangle of GetPointerDeviceRects and rounds to the nearest unit */
static
LONG
W32kPointerToHimetric(
    _In_ LONG Pixels,
    _In_ LONG ScreenPixels,
    _In_ ULONG Dpi)
{
    LONGLONG Device = (LONGLONG)ScreenPixels * W32K_HIMETRIC_PER_INCH / Dpi;
    LONGLONG Scaled;

    ASSERT(Dpi != 0);

    if (ScreenPixels <= 0)
        return 0;
    Scaled = Pixels * Device * 2 + (Pixels < 0 ? -ScreenPixels : ScreenPixels);
    return (LONG)(Scaled / (2 * ScreenPixels));
}

static
VOID
W32kFillPointerInfo(
    _In_ const W32K_TOUCH_SLOT *Slot,
    _In_ UINT32 FrameId,
    _In_ BOOLEAN Canceled,
    _In_ DWORD Time,
    _In_ ULONGLONG PerformanceCount,
    _Out_ POINTER_TOUCH_INFO *Info)
{
    const W32K_TOUCH_CONTACT *Contact = &Slot->Contact;
    POINTER_INFO *Common = &Info->pointerInfo;
    ULONG Dpi = W32kGetMonitorDpiLocked(NULL);
    POINTER_FLAGS Flags;

    ASSERT(Slot->Active);
    ASSERT(Slot->Event != W32kPointerNone);

    RtlZeroMemory(Info, sizeof(*Info));
    switch (Slot->Event)
    {
        case W32kPointerDown:
            Flags = POINTER_FLAG_NEW | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON | POINTER_FLAG_DOWN;
            Common->ButtonChangeType = POINTER_CHANGE_FIRSTBUTTON_DOWN;
            break;
        case W32kPointerUpdate:
            Flags = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON | POINTER_FLAG_UPDATE;
            Common->ButtonChangeType = POINTER_CHANGE_NONE;
            break;
        default:
            Flags = POINTER_FLAG_UP;
            Common->ButtonChangeType = POINTER_CHANGE_FIRSTBUTTON_UP;
            break;
    }
    if (Slot->Primary)
        Flags |= POINTER_FLAG_PRIMARY;
    if (Contact->Confidence)
        Flags |= POINTER_FLAG_CONFIDENCE;
    if (Canceled)
        Flags |= POINTER_FLAG_CANCELED;

    Common->pointerType = PT_TOUCH;
    Common->pointerId = Slot->PointerId;
    Common->frameId = FrameId;
    Common->pointerFlags = Flags;
    Common->sourceDevice = W32K_TOUCH_INJECTION_DEVICE;
    Common->hwndTarget = Slot->TopLevel;
    Common->ptPixelLocation = Contact->Point;
    Common->ptPixelLocationRaw = Contact->Point;
    Common->ptHimetricLocation.x = W32kPointerToHimetric(Contact->Point.x, W32kGetSystemMetric(SM_CXVIRTUALSCREEN), Dpi);
    Common->ptHimetricLocation.y = W32kPointerToHimetric(Contact->Point.y, W32kGetSystemMetric(SM_CYVIRTUALSCREEN), Dpi);
    Common->ptHimetricLocationRaw = Common->ptHimetricLocation;
    Common->dwTime = Time;
    Common->historyCount = 1;
    Common->PerformanceCount = PerformanceCount;
    if (W32kIsAsyncKeyDown(VK_SHIFT))
        Common->dwKeyStates |= POINTER_MOD_SHIFT;
    if (W32kIsAsyncKeyDown(VK_CONTROL))
        Common->dwKeyStates |= POINTER_MOD_CTRL;

    Info->touchFlags = TOUCH_FLAG_NONE;
    Info->touchMask = Contact->Mask;
    if (Contact->Mask & TOUCH_MASK_CONTACTAREA)
        Info->rcContact = Contact->Area;
    else
    {
        Info->rcContact.left = Contact->Point.x;
        Info->rcContact.top = Contact->Point.y;
        Info->rcContact.right = Contact->Point.x + 1;
        Info->rcContact.bottom = Contact->Point.y + 1;
    }
    Info->rcContactRaw = Info->rcContact;
    if (Contact->Mask & TOUCH_MASK_ORIENTATION)
        Info->orientation = Contact->Orientation;
    if (Contact->Mask & TOUCH_MASK_PRESSURE)
        Info->pressure = Contact->Pressure;
}

static
VOID
W32kPostPointer(
    _In_ const W32K_TOUCH_SOURCE *Source,
    _In_ const W32K_TOUCH_SLOT *Slot,
    _In_ UINT Message,
    _In_ const POINTER_INFO *Info)
{
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(Slot->PointerId);
    PW32K_WINDOW Window;
    PW32K_WINDOW Input;
    MSG Msg;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Route != NULL);

    Window = W32kValidateWindow(Route->Resolved ? Route->Target : Slot->TopLevel);
    if (Window == NULL || Window->Thread == NULL || W32kWindowInput(Window) == NULL)
        return;
    if (Message == WM_POINTERENTER && !Route->Resolved)
    {
        Input = W32kWindowFromScreenPoint(Window->Desktop, Slot->Contact.Point);
        if (Input != NULL && W32kRootWindow(Input) == Window && W32kDelegatesPointer(Input) &&
            Slot->Contact.Point.x >= Input->ClientRect.left && Slot->Contact.Point.x < Input->ClientRect.right &&
            Slot->Contact.Point.y >= Input->ClientRect.top && Slot->Contact.Point.y < Input->ClientRect.bottom)
        {
            Window = Input;
            Route->Target = W32kWindowHandle(Input);
            Route->HitTest = HTCLIENT;
            Route->Resolved = TRUE;
        }
    }
    W32kGetCursorPosition(&Msg.pt);
    Msg.hwnd = W32kWindowHandle(Window);
    Msg.message = Message;
    Msg.wParam = MAKEWPARAM(Slot->PointerId, LOWORD(Info->pointerFlags));
    Msg.lParam = MAKELPARAM((WORD)Slot->Contact.Point.x, (WORD)Slot->Contact.Point.y);
    Msg.time = Info->dwTime;
    if (Route->Resolved && Route->HitTest == HTCLIENT && W32kDelegatePointer(Window, &Msg, Info->frameId, &Source->Source))
        return;
    W32kPostInputMessage(Window, Message, Msg.wParam, Msg.lParam, Msg.time, Msg.pt, Info->frameId, 0, QS_POINTER,
                         &Source->Source);
}

static
VOID
W32kEndPointerSlot(
    _Inout_ PW32K_TOUCH_SLOT Slot)
{
    PW32K_POINTER_SESSION Session = W32kPointerSessionOf();
    ULONG Index = Slot->PointerId - W32K_POINTER_FIRST_TOUCH_ID;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Slot->Active);
    ASSERT(Index < MAX_TOUCH_COUNT);
    ASSERT(Session->IdUsed[Index]);
    ASSERT(Session->Contacts > 0);

    Session->IdUsed[Index] = FALSE;
    Slot->Active = FALSE;
    Session->Contacts--;
    if (Session->Contacts == 0)
        Session->PrimaryClaimed = FALSE;
}

static
UINT32
W32kNextPointerFrameId(
    _Inout_ PW32K_POINTER_SESSION Session)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (++Session->FrameId == 0)
        Session->FrameId = 1;
    return Session->FrameId;
}

static
VOID
W32kKeepPointerFrame(
    _Inout_ PW32K_POINTER_SESSION Session,
    _In_ PW32K_POINTER_FRAME Frame)
{
    PW32K_POINTER_FRAME *Place = &Session->Frames[Frame->FrameId % W32K_POINTER_FRAME_HISTORY];

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Frame->FrameId != 0);
    ASSERT(Frame->Count != 0);

    if (*Place != NULL)
        ExFreePoolWithTag(*Place, W32K_TAG_FULL);
    *Place = Frame;
}

/* The frame of one mouse event for an input sink; 0 when there is no memory for it */
LPARAM
W32kMakeMouseFrame(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_MOUSE_FRAME *Mouse,
    _In_ POINTER_FLAGS Flags,
    _In_ POINTER_BUTTON_CHANGE_TYPE Change,
    _In_ WORD Buttons)
{
    PW32K_POINTER_SESSION Session = W32kPointerSessionOf();
    ULONG Dpi = W32kGetMonitorDpiLocked(NULL);
    PW32K_POINTER_FRAME Frame;
    POINTER_INFO *Info;

    ASSERT(W32kIsUserLockedExclusive());

    Frame = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_POINTER_FRAME, Entries[1]), W32K_TAG_FULL);
    if (Frame == NULL)
        return 0;
    Frame->FrameId = W32kNextPointerFrameId(Session);
    Frame->Count = 1;
    Frame->FromMouse = TRUE;
    Frame->Mouse = *Mouse;
    Info = &Frame->Entries[0].Info.pointerInfo;
    Info->pointerType = PT_MOUSE;
    Info->pointerId = W32K_POINTER_MOUSE_ID;
    Info->frameId = Frame->FrameId;
    Info->pointerFlags = Flags;
    Info->sourceDevice = INVALID_HANDLE_VALUE;
    Info->hwndTarget = W32kWindowHandle(Window);
    Info->ptPixelLocation = Mouse->Point;
    Info->ptPixelLocationRaw = Mouse->Point;
    Info->ptHimetricLocation.x = W32kPointerToHimetric(Mouse->Point.x, W32kGetSystemMetric(SM_CXVIRTUALSCREEN), Dpi);
    Info->ptHimetricLocation.y = W32kPointerToHimetric(Mouse->Point.y, W32kGetSystemMetric(SM_CYVIRTUALSCREEN), Dpi);
    Info->ptHimetricLocationRaw = Info->ptHimetricLocation;
    Info->dwTime = Mouse->Time;
    Info->historyCount = 1;
    if (Mouse->Message == WM_MOUSEWHEEL || Mouse->Message == WM_MOUSEHWHEEL)
        Info->InputData = (SHORT)HIWORD(Mouse->WParam);
    Info->dwKeyStates = Buttons;
    Info->PerformanceCount = KeQueryPerformanceCounter(NULL).QuadPart;
    Info->ButtonChangeType = Change;
    W32kKeepPointerFrame(Session, Frame);
    return Frame->FrameId;
}

BOOLEAN
W32kIsMouseFrameMove(
    _In_ LPARAM FrameId)
{
    PW32K_POINTER_FRAME Frame = W32kFindPointerFrame(FrameId);

    return Frame != NULL && Frame->FromMouse && Frame->Entries[0].Info.pointerInfo.ButtonChangeType == POINTER_CHANGE_NONE;
}

/* What GetMessageExtraInfo returns for a pointer message: the value of the program that made the mouse input */
LPARAM
W32kPointerExtraInfo(
    _In_ LPARAM FrameId)
{
    PW32K_POINTER_FRAME Frame = W32kFindPointerFrame(FrameId);

    return (Frame != NULL && Frame->FromMouse) ? Frame->Mouse.ExtraInfo : FrameId;
}

/* The default handling of a pointer message of the mouse is the mouse message it stands for */
static
VOID
W32kPromoteMouseFrame(
    _In_ PW32K_WINDOW Window)
{
    PW32K_POINTER_FRAME Frame = W32kCurrentPointerFrame();
    const POINTER_INFO *Info;

    ASSERT(W32kIsUserLockedExclusive());

    if (Frame == NULL || !Frame->FromMouse || Frame->Promoted || Window->Thread == NULL)
        return;
    ASSERT(Frame->Count == 1);
    Info = &Frame->Entries[0].Info.pointerInfo;
    if (Info->hwndTarget != W32kWindowHandle(Window))
        return;
    Frame->Promoted = TRUE;
    if (Info->pointerFlags & POINTER_FLAG_DOWN)
        W32kSinkPressPromoted(Info->hwndTarget);
    W32kPostSinkMouse(Window, Frame->Mouse.Message, Frame->Mouse.WParam, Frame->Mouse.Point, Frame->Mouse.Time,
                      Frame->Mouse.ExtraInfo, &Frame->Mouse.Source);
}

/* Makes a frame of the slots that changed and posts its messages */
static
VOID
W32kCommitPointerFrame(
    _Inout_ PW32K_TOUCH_SOURCE Source,
    _In_ BOOLEAN Canceled)
{
    PW32K_POINTER_SESSION Session = W32kPointerSessionOf();
    PW32K_POINTER_FRAME Frame;
    PW32K_TOUCH_SLOT Slot;
    const POINTER_INFO *Info;
    ULONGLONG PerformanceCount;
    ULONG Count = 0;
    ULONG Entry = 0;
    ULONG Index;
    DWORD Time;

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        if (Source->Slots[Index].Event != W32kPointerNone)
            Count++;
    }
    if (Count == 0)
        return;

    (VOID)W32kNextPointerFrameId(Session);
    Time = W32kGetTickCount();
    PerformanceCount = KeQueryPerformanceCounter(NULL).QuadPart;

    Frame = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_POINTER_FRAME, Entries[Count]), W32K_TAG_FULL);
    if (Frame != NULL)
    {
        Frame->FrameId = Session->FrameId;
        Frame->Count = Count;
        for (Index = 0; Index < Source->Capacity; Index++)
        {
            Slot = &Source->Slots[Index];
            if (Slot->Event == W32kPointerNone)
                continue;
            ASSERT(Entry < Count);
            Frame->Entries[Entry].ContactId = Slot->Contact.ContactId;
            W32kFillPointerInfo(Slot, Frame->FrameId, Canceled, Time, PerformanceCount, &Frame->Entries[Entry].Info);
            Entry++;
        }
        ASSERT(Entry == Count);

        W32kKeepPointerFrame(Session, Frame);

        Entry = 0;
        for (Index = 0; Index < Source->Capacity; Index++)
        {
            Slot = &Source->Slots[Index];
            if (Slot->Event == W32kPointerNone)
                continue;
            Info = &Frame->Entries[Entry].Info.pointerInfo;
            Entry++;
            switch (Slot->Event)
            {
                case W32kPointerDown:
                    W32kPostPointer(Source, Slot, WM_POINTERENTER, Info);
                    W32kPostPointer(Source, Slot, WM_POINTERDOWN, Info);
                    break;
                case W32kPointerUpdate:
                    W32kPostPointer(Source, Slot, WM_POINTERUPDATE, Info);
                    break;
                default:
                    ASSERT(Slot->Event == W32kPointerUp);
                    W32kPostPointer(Source, Slot, WM_POINTERUP, Info);
                    W32kPostPointer(Source, Slot, WM_POINTERLEAVE, Info);
                    break;
            }
        }
    }

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        Slot = &Source->Slots[Index];
        if (Slot->Event == W32kPointerUp)
            W32kEndPointerSlot(Slot);
        Slot->Event = W32kPointerNone;
    }
}

PW32K_TOUCH_SOURCE
W32kCreateTouchSource(
    _In_ ULONG Capacity,
    _In_ INPUT_MESSAGE_ORIGIN_ID Origin)
{
    PW32K_TOUCH_SOURCE Source;

    PAGED_CODE();
    ASSERT(Capacity != 0);
    ASSERT(Capacity <= MAX_TOUCH_COUNT);

    Source = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_TOUCH_SOURCE, Slots[Capacity]), W32K_TAG_FULL);
    if (Source == NULL)
        return NULL;
    Source->Capacity = Capacity;
    Source->Source.deviceType = IMDT_TOUCH;
    Source->Source.originId = Origin;
    return Source;
}

VOID
W32kEndTouchContacts(
    _Inout_ PW32K_TOUCH_SOURCE Source)
{
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        if (Source->Slots[Index].Active)
            Source->Slots[Index].Event = W32kPointerUp;
    }
    W32kCommitPointerFrame(Source, TRUE);
}

VOID
W32kDestroyTouchSource(
    _Inout_ PW32K_TOUCH_SOURCE Source)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kEndTouchContacts(Source);
    ExFreePoolWithTag(Source, W32K_TAG_FULL);
}

static
VOID
W32kBeginPointerSlot(
    _Inout_ PW32K_TOUCH_SLOT Slot,
    _In_opt_ PW32K_DESKTOP Desktop)
{
    PW32K_POINTER_SESSION Session = W32kPointerSessionOf();
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(Slot->PointerId);
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Slot->Active);
    ASSERT(Route != NULL);

    Window = W32kWindowFromScreenPoint(Desktop, Slot->Contact.Point);
    if (Window != NULL)
        Window = W32kRootWindow(Window);
    Slot->Active = TRUE;
    Slot->Primary = !Session->PrimaryClaimed;
    Slot->Event = W32kPointerDown;
    Slot->TopLevel = Window != NULL ? W32kWindowHandle(Window) : NULL;
    Session->PrimaryClaimed = TRUE;
    Session->Contacts++;
    ASSERT(Session->Contacts <= MAX_TOUCH_COUNT);

    RtlZeroMemory(Route, sizeof(*Route));
    Route->Target = Slot->TopLevel;
}

/* The contacts of a source as they are now; a contact that is not among them has ended */
VOID
W32kProcessTouchFrame(
    _Inout_ PW32K_TOUCH_SOURCE Source,
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_reads_(Count) const W32K_TOUCH_CONTACT *Contacts,
    _In_ ULONG Count)
{
    PW32K_TOUCH_SLOT Slot;
    PW32K_TOUCH_SLOT Free;
    ULONG Contact;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    for (Contact = 0; Contact < Count; Contact++)
    {
        Slot = NULL;
        Free = NULL;
        for (Index = 0; Index < Source->Capacity && Slot == NULL; Index++)
        {
            if (!Source->Slots[Index].Active)
            {
                if (Free == NULL)
                    Free = &Source->Slots[Index];
            }
            else if (Source->Slots[Index].Contact.ContactId == Contacts[Contact].ContactId)
            {
                Slot = &Source->Slots[Index];
            }
        }

        if (Slot != NULL)
        {
            if (Slot->Event != W32kPointerNone)
                continue;
            Slot->Contact = Contacts[Contact];
            Slot->Event = Contacts[Contact].InContact ? W32kPointerUpdate : W32kPointerUp;
        }
        else if (Contacts[Contact].InContact && Free != NULL && W32kAllocatePointerId(&Free->PointerId))
        {
            Free->Contact = Contacts[Contact];
            W32kBeginPointerSlot(Free, Desktop);
        }
    }

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        Slot = &Source->Slots[Index];
        if (Slot->Active && Slot->Event == W32kPointerNone)
            Slot->Event = W32kPointerUp;
    }
    W32kCommitPointerFrame(Source, FALSE);
}

/* The messages of a contact follow it to the thread of the window that it began on, in their order */
static
VOID
W32kMovePointerMessages(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_WINDOW Window,
    _In_ UINT32 PointerId)
{
    PW32K_QUEUE Target = W32kThreadQueue(Window->Thread);
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;
    PLIST_ENTRY Last;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Target != NULL);
    ASSERT(Target != Queue);

    Last = Queue->Input->Messages.Blink;
    for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Next)
    {
        Next = Link == Last ? &Queue->Input->Messages : Link->Flink;
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread != Queue->Thread || Entry->WakeBit != QS_POINTER || Entry->Busy || Entry->Dead ||
            GET_POINTERID_WPARAM(Entry->Message.wParam) != PointerId)
            continue;
        ASSERT(!Entry->Translated);
        RemoveEntryList(&Entry->Link);
        Entry->Thread = Window->Thread;
        InsertTailList(&Target->Input->Messages, &Entry->Link);
    }
    W32kRefreshQueueBits(Queue);
    W32kWakeQueue(Target, QS_POINTER);
}

static
VOID
NTAPI
W32kReleaseRoutingInput(
    _In_ PVOID Object)
{
    PW32K_INPUT_MESSAGE Entry = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Busy);

    Entry->Busy = FALSE;
}

/* The window under the beginning of a contact takes it, as the windows answer WM_NCHITTEST. FALSE when the message is gone */
static
BOOLEAN
W32kResolvePointerRoute(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry,
    _In_ UINT32 PointerId)
{
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(PointerId);
    PW32K_WINDOW Top = W32kValidateWindow(Entry->Message.hwnd);
    W32K_POOL_LOCK InputLock;
    W32K_POOL_LOCK BusyLock;
    PW32K_WINDOW Window;
    LONG HitTest = HTCLIENT;
    LPARAM FrameId = Entry->ExtraInfo;
    BOOLEAN Dead;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Route != NULL);
    ASSERT(!Route->Resolved);
    ASSERT(!Entry->Busy);

    if (Top == NULL || Top->Desktop == NULL)
        return TRUE;
    Point.x = (SHORT)LOWORD(Entry->Message.lParam);
    Point.y = (SHORT)HIWORD(Entry->Message.lParam);
    W32kLockInputQueue(Queue->Input, &InputLock);
    Entry->Busy = TRUE;
    W32kPushReleaseLock(Entry, W32kReleaseRoutingInput, &BusyLock);
    Window = W32kValidateWindow(W32kWindowFromPointLocked(W32kGetDesktopWindow(Top->Desktop), Point, &HitTest, TRUE));
    W32kPopAndFreePoolLock(&BusyLock);
    W32kUnlockInputQueue(&InputLock);
    ASSERT(!Entry->Busy);

    Dead = Entry->Dead;
    if (Dead)
        W32kFreeInputMessage(Entry);
    /* The contact may have ended, and its identifier may have gone to another one, while the windows were asked */
    if (Route->Resolved || W32kFindPointerFrame(FrameId) == NULL)
        return !Dead;
    if (Window == NULL || !W32kWindowAlive(Window) || Window->Thread == NULL || W32kWindowInput(Window) == NULL)
    {
        Route->HitTest = HTCLIENT;
        Route->Resolved = TRUE;
        return !Dead;
    }
    Route->Target = W32kWindowHandle(Window);
    Route->HitTest = (USHORT)HitTest;
    Route->Resolved = TRUE;
    if (Window->Thread == Queue->Thread)
        return !Dead;
    W32kMovePointerMessages(Queue, Window, PointerId);
    return FALSE;
}

/* Gives a pointer message its window and hit test when its thread looks at it. FALSE when the message has left the queue */
BOOLEAN
W32kTranslatePointerInput(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    UINT32 PointerId = GET_POINTERID_WPARAM(Entry->Message.wParam);
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(PointerId);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->WakeBit == QS_POINTER);
    ASSERT(Entry->Thread == Queue->Thread);
    ASSERT(!Entry->Translated);
    ASSERT(!Entry->Dead);

    if (Route == NULL || W32kFindPointerFrame(Entry->ExtraInfo) == NULL)
    {
        Entry->Translated = TRUE;
        return TRUE;
    }
    if (Entry->Message.message == WM_POINTERENTER && !Route->Resolved && !W32kResolvePointerRoute(Queue, Entry, PointerId))
        return FALSE;
    Entry->Translated = TRUE;
    if (!Route->Resolved)
        return TRUE;

    Entry->Message.hwnd = Route->Target;
    if (Route->HitTest == HTCLIENT)
        return TRUE;
    switch (Entry->Message.message)
    {
        case WM_POINTERDOWN:
            Entry->Message.message = WM_NCPOINTERDOWN;
            break;
        case WM_POINTERUPDATE:
            Entry->Message.message = WM_NCPOINTERUPDATE;
            break;
        case WM_POINTERUP:
            Entry->Message.message = WM_NCPOINTERUP;
            break;
        default:
            return TRUE;
    }
    Entry->Message.wParam = MAKEWPARAM(PointerId, Route->HitTest);
    return TRUE;
}

static
VOID
W32kPointerMouse(
    _In_ POINT Point,
    _In_ DWORD Flags,
    _In_ LONG Data,
    _In_ UINT32 PointerId)
{
    W32kPromotedTouchEvent(Point, TRUE, Flags, Data, W32kGetTickCount(),
                           W32K_TOUCH_PROMOTED_EXTRA_INFO | (PointerId & W32K_POINTER_EXTRA_ID_MASK));
}

/*
 * A window that delegates its input gets what the other thread passes on. When the beginning of a contact is not
 * among that, the end of it is a click of the mouse and no pointer message. FALSE for such a message.
 */
BOOLEAN
W32kPointerSeenByWindow(
    _In_ const W32K_INPUT_MESSAGE *Entry,
    _In_ BOOLEAN Remove)
{
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(GET_POINTERID_WPARAM(Entry->Message.wParam));

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Delegated == W32kInputPassed);

    if (Route == NULL)
        return TRUE;
    if (Entry->Message.message != WM_POINTERUP && Entry->Message.message != WM_POINTERLEAVE)
    {
        if (Remove)
            Route->Seen = TRUE;
        return TRUE;
    }
    return Route->Seen;
}

VOID
W32kClickForLostPointer(
    _In_ const MSG *Message)
{
    UINT32 PointerId = GET_POINTERID_WPARAM(Message->wParam);
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(PointerId);
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Route != NULL);

    if (Route->Clicked)
        return;
    Route->Clicked = TRUE;
    Point.x = (SHORT)LOWORD(Message->lParam);
    Point.y = (SHORT)HIWORD(Message->lParam);
    W32kPointerMouse(Point, MOUSEEVENTF_LEFTDOWN, 0, PointerId);
    W32kPointerMouse(Point, MOUSEEVENTF_LEFTUP, 0, PointerId);
}

static
BOOLEAN
W32kPointerCanScroll(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Vertical)
{
    const W32K_SCROLL_INFO *Info;

    if (!(Window->Style & (Vertical ? WS_VSCROLL : WS_HSCROLL)) || Window->Scroll == NULL)
        return FALSE;
    Info = Vertical ? &Window->Scroll->Vertical : &Window->Scroll->Horizontal;
    return (LONGLONG)Info->Maximum - Info->Minimum + 1 > max(Info->Page, 1);
}

static
BOOLEAN
W32kStartPan(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_POINTER_ROUTE Route,
    _In_ POINT Point)
{
    BOOLEAN Vertical = W32kDistance(Point.y - Route->DownPoint.y) >= W32kDistance(Point.x - Route->DownPoint.x);

    ASSERT(Route->Promotion == W32kPromotionPending);

    for (; Window != NULL; Window = Window->Parent)
    {
        if (W32kPointerCanScroll(Window, Vertical))
        {
            Route->Promotion = W32kPromotionPan;
            Route->PanVertical = Vertical;
            Route->PanLast = Route->DownPoint;
            Route->PanRemainder = 0;
            return TRUE;
        }
        if (!(Window->Style & WS_CHILD))
            break;
    }
    return FALSE;
}

/* A finger moving up or left brings what lies below or to the right into view, like the wheel turned toward the user */
static
VOID
W32kPan(
    _Inout_ PW32K_POINTER_ROUTE Route,
    _In_ POINT Point,
    _In_ UINT32 PointerId)
{
    BOOLEAN Vertical = Route->PanVertical;
    ULONG Lines = W32kGetSystemParameterLocked(SPI_GETWHEELSCROLLLINES);
    LONG Step = (LONG)((Lines > 0 && Lines <= 100) ? Lines : 3) * W32K_POINTER_FONT_HEIGHT;
    LONG Steps;
    LONG Sign;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Route->Promotion == W32kPromotionPan);
    ASSERT(Step > 0);

    Route->PanRemainder += Vertical ? Route->PanLast.y - Point.y : Route->PanLast.x - Point.x;
    Route->PanLast = Point;
    Steps = Route->PanRemainder / Step;
    Route->PanRemainder %= Step;
    Sign = Steps > 0 ? 1 : -1;
    for (; Steps != 0; Steps -= Sign)
    {
        if (Vertical)
            W32kPointerMouse(Point, MOUSEEVENTF_WHEEL, -Sign * WHEEL_DELTA, PointerId);
        else
            W32kPointerMouse(Point, MOUSEEVENTF_HWHEEL, Sign * WHEEL_DELTA, PointerId);
    }
}

/* A second tap near the first one in the same window lands where the first one did, so it makes a double click */
static
POINT
W32kTapPoint(
    _In_ HWND Window,
    _In_ POINT Point,
    _In_ DWORD Time)
{
    PW32K_POINTER_SESSION Session = W32kPointerSessionOf();
    ULONG Tolerance = (W32K_POINTER_DOUBLE_TAP_TOLERANCE * W32kGetMonitorDpiLocked(NULL) + 48) / 96;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Tolerance != 0);

    if (Session->LastTapWindow == Window && Time - Session->LastTapTime < W32kGetDoubleClickTime() &&
        W32kDistance(Point.x - Session->LastTapPoint.x) <= Tolerance && W32kDistance(Point.y - Session->LastTapPoint.y) <= Tolerance)
    {
        Point = Session->LastTapPoint;
    }
    Session->LastTapWindow = Window;
    Session->LastTapPoint = Point;
    Session->LastTapTime = Time;
    return Point;
}

static
VOID
W32kPromotePointerUp(
    _In_ HWND Window,
    _Inout_ PW32K_POINTER_ROUTE Route,
    _In_ POINT Point,
    _In_ BOOLEAN Held,
    _In_ UINT32 PointerId)
{
    W32K_POINTER_PROMOTION Promotion = Route->Promotion;
    POINT Down = Route->DownPoint;

    ASSERT(W32kIsUserLockedExclusive());

    if (Promotion == W32kPromotionPan)
        W32kPan(Route, Point, PointerId);
    /* Mouse hooks run while the input is made, and a new contact may take the route then */
    if (Promotion != W32kPromotionPan || Route->Promotion == W32kPromotionPan)
        Route->Promotion = W32kPromotionDone;
    switch (Promotion)
    {
        case W32kPromotionPending:
            if (Held)
            {
                W32kPointerSessionOf()->LastTapWindow = NULL;
                W32kPointerMouse(Down, MOUSEEVENTF_RIGHTDOWN, 0, PointerId);
                W32kPointerMouse(Down, MOUSEEVENTF_RIGHTUP, 0, PointerId);
                break;
            }
            Point = W32kTapPoint(Window, Down, Route->DownTime);
            W32kPointerMouse(Point, MOUSEEVENTF_LEFTDOWN, 0, PointerId);
            W32kPointerMouse(Point, MOUSEEVENTF_LEFTUP, 0, PointerId);
            break;
        case W32kPromotionLeftDrag:
            W32kPointerMouse(Point, MOUSEEVENTF_LEFTUP, 0, PointerId);
            break;
        case W32kPromotionRightDrag:
            W32kPointerMouse(Point, MOUSEEVENTF_RIGHTUP, 0, PointerId);
            break;
        default:
            break;
    }
}

/* The default handling of the primary contact makes mouse input of it: a tap clicks, a hold right-clicks, a slide pans or drags */
VOID
W32kDefPointerMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = W32Thread != NULL ? W32kThreadQueue(W32Thread) : NULL;
    UINT32 PointerId = GET_POINTERID_WPARAM(WParam);
    PW32K_POINTER_ROUTE Route = W32kPointerRoute(PointerId);
    PW32K_POINTER_ENTRY Entry;
    PW32K_POINTER_FRAME Frame;
    BOOLEAN Held;
    BOOLEAN Moved;
    POINT Point;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message >= WM_NCPOINTERUPDATE);
    ASSERT(Message <= WM_POINTERUP || Message == WM_POINTERWHEEL || Message == WM_POINTERHWHEEL);

    if (PointerId == W32K_POINTER_MOUSE_ID)
    {
        W32kPromoteMouseFrame(Window);
        return;
    }
    if (Route == NULL || Queue == NULL)
        return;
    Frame = W32kFindPointerFrame(Queue->MessageExtra);
    Entry = Frame != NULL ? W32kFindPointerEntry(Frame, PointerId) : NULL;
    if (Entry == NULL || !(Entry->Info.pointerInfo.pointerFlags & POINTER_FLAG_PRIMARY))
        return;
    if (Route->PromotedFrameId == Frame->FrameId && Route->PromotedMessage == Message)
        return;
    Route->PromotedFrameId = Frame->FrameId;
    Route->PromotedMessage = Message;

    Point = Entry->Info.pointerInfo.ptPixelLocation;
    if (Message == WM_POINTERDOWN || Message == WM_NCPOINTERDOWN)
    {
        Route->Promotion = W32kPromotionPending;
        Route->DownPoint = Point;
        Route->DownTime = Entry->Info.pointerInfo.dwTime;
        return;
    }

    Held = Entry->Info.pointerInfo.dwTime - Route->DownTime >= W32K_POINTER_HOLD_TIME;
    Moved = W32kDistance(Point.x - Route->DownPoint.x) > W32K_POINTER_HOLD_TOLERANCE ||
            W32kDistance(Point.y - Route->DownPoint.y) > W32K_POINTER_HOLD_TOLERANCE;
    if (Message == WM_POINTERUP || Message == WM_NCPOINTERUP)
    {
        W32kPromotePointerUp(W32kWindowHandle(Window), Route, Point, Held, PointerId);
        return;
    }
    if (Message != WM_POINTERUPDATE && Message != WM_NCPOINTERUPDATE)
        return;

    if (Route->Promotion == W32kPromotionPending && Moved &&
        (Held || Message != WM_POINTERUPDATE || !W32kStartPan(Window, Route, Point)))
    {
        Route->Promotion = Held ? W32kPromotionRightDrag : W32kPromotionLeftDrag;
        W32kPointerMouse(Route->DownPoint, Held ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN, 0, PointerId);
    }
    if (Route->Promotion == W32kPromotionPan)
        W32kPan(Route, Point, PointerId);
    else if (Route->Promotion == W32kPromotionLeftDrag || Route->Promotion == W32kPromotionRightDrag)
        W32kPointerMouse(Point, 0, 0, PointerId);
}

/* The pointers of the frame the thread retrieved last: the one asked for, with room for more all of them, without room their count */
ULONG
W32kQueryPointerFrame(
    _In_ UINT32 PointerId,
    _In_ POINTER_INPUT_TYPE Type,
    _In_ ULONG Capacity,
    _Out_writes_to_opt_(MAX_TOUCH_COUNT, *Count) POINTER_TOUCH_INFO *Pointers,
    _Out_ PULONG Count)
{
    PW32K_POINTER_FRAME Frame = W32kCurrentPointerFrame();
    PW32K_POINTER_ROUTE Route;
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    *Count = 0;
    if (Frame == NULL || W32kFindPointerEntry(Frame, PointerId) == NULL)
        return ERROR_INVALID_PARAMETER;
    ASSERT(Frame->Count <= MAX_TOUCH_COUNT);
    if (Type != PT_POINTER && Type != PT_TOUCH && !Frame->FromMouse)
        return ERROR_DATATYPE_MISMATCH;
    if (Pointers == NULL)
    {
        *Count = Frame->Count;
        return ERROR_SUCCESS;
    }
    ASSERT(Capacity != 0);
    if (Capacity > 1 && Capacity < Frame->Count)
    {
        *Count = Frame->Count;
        return ERROR_INSUFFICIENT_BUFFER;
    }
    for (Index = 0; Index < Frame->Count; Index++)
    {
        if (Capacity == 1 && Frame->Entries[Index].Info.pointerInfo.pointerId != PointerId)
            continue;
        Pointers[*Count] = Frame->Entries[Index].Info;
        Route = W32kPointerRoute(Pointers[*Count].pointerInfo.pointerId);
        if (Route != NULL && Route->Resolved)
            Pointers[*Count].pointerInfo.hwndTarget = Route->Target;
        (*Count)++;
    }
    ASSERT(*Count != 0);
    return ERROR_SUCCESS;
}

static
LONG
W32kPointerRawValue(
    _In_ const W32K_POINTER_ENTRY *Entry,
    _In_ USHORT UsagePage,
    _In_ USHORT Usage)
{
    const POINTER_TOUCH_INFO *Info = &Entry->Info;

    if (UsagePage == HID_USAGE_PAGE_GENERIC && Usage == HID_USAGE_GENERIC_X)
        return Info->pointerInfo.ptPixelLocationRaw.x;
    if (UsagePage == HID_USAGE_PAGE_GENERIC && Usage == HID_USAGE_GENERIC_Y)
        return Info->pointerInfo.ptPixelLocationRaw.y;
    if (UsagePage != HID_USAGE_PAGE_DIGITIZER)
        return 0;
    switch (Usage)
    {
        case W32K_USAGE_DIGITIZER_TIP_PRESSURE:
            return (LONG)Info->pressure;
        case W32K_USAGE_DIGITIZER_IN_RANGE:
            return (Info->pointerInfo.pointerFlags & POINTER_FLAG_INRANGE) != 0;
        case W32K_USAGE_DIGITIZER_AZIMUTH:
            return (LONG)Info->orientation;
        case W32K_USAGE_DIGITIZER_TIP_SWITCH:
            return (Info->pointerInfo.pointerFlags & POINTER_FLAG_INCONTACT) != 0;
        case W32K_USAGE_DIGITIZER_WIDTH:
            return (Info->touchMask & TOUCH_MASK_CONTACTAREA) ? Info->rcContactRaw.right - Info->rcContactRaw.left : 0;
        case W32K_USAGE_DIGITIZER_HEIGHT:
            return (Info->touchMask & TOUCH_MASK_CONTACTAREA) ? Info->rcContactRaw.bottom - Info->rcContactRaw.top : 0;
        case W32K_USAGE_DIGITIZER_CONTACT_ID:
            return (LONG)Entry->ContactId;
        default:
            return 0;
    }
}

/* The value of each property of the pointer in the frame the thread retrieved last; both arrays are in kernel memory */
ULONG
W32kQueryPointerRawData(
    _In_ UINT32 PointerId,
    _In_reads_(Count) const POINTER_DEVICE_PROPERTY *Properties,
    _Out_writes_(Count) PLONG Values,
    _In_ ULONG Count)
{
    PW32K_POINTER_FRAME Frame = W32kCurrentPointerFrame();
    PW32K_POINTER_ENTRY Entry = Frame != NULL ? W32kFindPointerEntry(Frame, PointerId) : NULL;
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    if (Entry == NULL)
        return ERROR_INVALID_PARAMETER;
    for (Index = 0; Index < Count; Index++)
        Values[Index] = W32kPointerRawValue(Entry, Properties[Index].usagePageId, Properties[Index].usageId);
    return ERROR_SUCCESS;
}

ULONG
W32kQueryPointerType(
    _In_ UINT32 PointerId,
    _Out_ POINTER_INPUT_TYPE *Type)
{
    PW32K_POINTER_FRAME Frame = W32kCurrentPointerFrame();
    PW32K_POINTER_ENTRY Entry = Frame != NULL ? W32kFindPointerEntry(Frame, PointerId) : NULL;

    ASSERT(W32kIsUserLocked());

    *Type = Entry != NULL ? Entry->Info.pointerInfo.pointerType : PT_MOUSE;
    return (Entry != NULL || PointerId == W32K_POINTER_MOUSE_ID) ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
}

ULONG
W32kQueryPointerTransform(
    _In_ UINT32 PointerId,
    _Out_ INPUT_TRANSFORM *Transform)
{
    PW32K_POINTER_FRAME Frame = W32kCurrentPointerFrame();

    C_ASSERT(sizeof(*Transform) == sizeof(Frame->Mouse.Transform));
    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Transform, sizeof(*Transform));
    if (Frame == NULL || W32kFindPointerEntry(Frame, PointerId) == NULL)
        return ERROR_INVALID_PARAMETER;
    if (!Frame->FromMouse)
        return ERROR_NO_DATA;
    RtlCopyMemory(Transform, Frame->Mouse.Transform, sizeof(*Transform));
    return ERROR_SUCCESS;
}

/* Drops the other messages of the frame that the thread retrieved last. FALSE when the pointer is not in that frame */
BOOLEAN
W32kDiscardPointerFrame(
    _In_ UINT32 PointerId)
{
    PW32K_POINTER_FRAME Frame = W32kCurrentPointerFrame();
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_MESSAGE Entry;
    PW32K_QUEUE Queue;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (Frame == NULL || W32kFindPointerEntry(Frame, PointerId) == NULL)
        return FALSE;
    Queue = W32kThreadQueue(W32Thread);
    ASSERT(Queue != NULL);
    ASSERT(Queue->Input != NULL);
    for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Next)
    {
        Next = Link->Flink;
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread == W32Thread && Entry->WakeBit == QS_POINTER && Entry->ExtraInfo == (LPARAM)Frame->FrameId &&
            !Entry->Busy && !Entry->Dead && Entry->Delegated == W32kInputOwn && Entry->Message.message != WM_POINTERLEAVE)
        {
            W32kFreeInputMessage(Entry);
        }
    }
    W32kRefreshQueueBits(Queue);
    return TRUE;
}
