/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Touch pointers: identifiers, frames, pointer messages and mouse promotion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>
#include <windowsx.h>

#define POINTER_FIRST_TOUCH_ID 2
#define POINTER_TOUCH_ID_COUNT MAX_TOUCH_COUNT
#define POINTER_FRAME_HISTORY 128
#define POINTER_TOUCH_EXTRA_INFO 0xFF515780
#define POINTER_TOUCH_EXTRA_ID_MASK 0x7F
#define POINTER_HOLD_TIME 500
#define POINTER_HOLD_TOLERANCE 10
#define POINTER_DOUBLE_TAP_TOLERANCE 17

enum
{
    PointerPromotionPending,
    PointerPromotionLeftDrag,
    PointerPromotionRightDrag,
    PointerPromotionPan,
    PointerPromotionDone,
};
#define POINTER_COORDINATE_MAX 0xFFFF

typedef enum _POINTER_EVENT
{
    PointerEventNone,
    PointerEventDown,
    PointerEventUpdate,
    PointerEventUp
} POINTER_EVENT;

typedef struct _POINTER_TOUCH_SLOT
{
    BOOLEAN Active;
    BOOLEAN Primary;
    BOOLEAN Confidence;
    UCHAR Event;
    ULONG ContactId;
    UINT32 PointerId;
    POINT Pt;
    HWND hwndTopLevel;
} POINTER_TOUCH_SLOT, *PPOINTER_TOUCH_SLOT;

typedef struct _POINTER_TOUCH_SOURCE
{
    ULONG Capacity;
    POINTER_TOUCH_SLOT Slots[ANYSIZE_ARRAY];
} POINTER_TOUCH_SOURCE, *PPOINTER_TOUCH_SOURCE;

typedef struct _POINTER_FRAME
{
    UINT32 FrameId;
    ULONG Count;
    POINTER_TOUCH_INFO Info[ANYSIZE_ARRAY];
} POINTER_FRAME, *PPOINTER_FRAME;

typedef struct _POINTER_ROUTE
{
    HWND hwndTarget;
    USHORT HitTest;
    BOOLEAN Resolved;
    UINT PromotedMessage;
    UINT32 PromotedFrameId;
    UCHAR PromotionState;
    POINT DownPoint;
    DWORD DownTime;
    POINT PanLast;
    LONG PanRemainder;
    BOOLEAN PanVertical;
} POINTER_ROUTE, *PPOINTER_ROUTE;

typedef struct _POINTER_INJECTION
{
    struct _POINTER_TOUCH_SOURCE *Source;
    UINT32 MaxCount;
} POINTER_INJECTION, *PPOINTER_INJECTION;

PWND FASTCALL IntTopLevelWindowFromPoint(INT x, INT y);

static PPOINTER_FRAME gPointerFrames[POINTER_FRAME_HISTORY];
static UINT32 gPointerFrameId;
static BOOLEAN gTouchIdUsed[POINTER_TOUCH_ID_COUNT];
static POINTER_ROUTE gTouchRoutes[POINTER_TOUCH_ID_COUNT];
static ULONG gTouchNextId;
static ULONG gTouchContacts;
static BOOLEAN gTouchPrimaryClaimed;
static HWND gLastTapWindow;
static POINT gLastTapPoint;
static DWORD gLastTapTime;

static
PPOINTER_ROUTE
PointerTouchRoute(
    _In_ UINT32 PointerId)
{
    if (PointerId < POINTER_FIRST_TOUCH_ID || PointerId >= POINTER_FIRST_TOUCH_ID + POINTER_TOUCH_ID_COUNT)
        return NULL;
    return &gTouchRoutes[PointerId - POINTER_FIRST_TOUCH_ID];
}

static
BOOLEAN
PointerAllocateTouchId(
    _Out_ PUINT32 PointerId)
{
    ULONG Step, Index;

    for (Step = 0; Step < POINTER_TOUCH_ID_COUNT; Step++)
    {
        Index = (gTouchNextId + Step) % POINTER_TOUCH_ID_COUNT;
        if (gTouchIdUsed[Index])
            continue;
        gTouchIdUsed[Index] = TRUE;
        gTouchNextId = (Index + 1) % POINTER_TOUCH_ID_COUNT;
        *PointerId = POINTER_FIRST_TOUCH_ID + Index;
        return TRUE;
    }
    return FALSE;
}

static
PPOINTER_FRAME
PointerFindFrame(
    _In_ LONG_PTR FrameId)
{
    PPOINTER_FRAME Frame;

    if (FrameId <= 0 || (ULONG_PTR)FrameId != (UINT32)FrameId)
        return NULL;
    Frame = gPointerFrames[(ULONG)FrameId % POINTER_FRAME_HISTORY];
    return (Frame && Frame->FrameId == (UINT32)FrameId) ? Frame : NULL;
}

static
POINTER_TOUCH_INFO *
PointerFindInFrame(
    _In_ PPOINTER_FRAME Frame,
    _In_ UINT32 PointerId)
{
    ULONG Index;

    for (Index = 0; Index < Frame->Count; Index++)
    {
        if (Frame->Info[Index].pointerInfo.pointerId == PointerId)
            return &Frame->Info[Index];
    }
    return NULL;
}

static
VOID
PointerMapToScreen(
    _In_ const TOUCH_CONTACT *Contact,
    _Out_ PPOINT Pt)
{
    PMONITOR Monitor;
    LONG Width = 1, Height = 1, Left = 0, Top = 0;

    if (Contact->Screen)
    {
        Pt->x = (LONG)Contact->X;
        Pt->y = (LONG)Contact->Y;
        return;
    }

    Monitor = UserGetPrimaryMonitor();
    if (Monitor)
    {
        Left = Monitor->rcMonitor.left;
        Top = Monitor->rcMonitor.top;
        Width = max(Monitor->rcMonitor.right - Monitor->rcMonitor.left, 1);
        Height = max(Monitor->rcMonitor.bottom - Monitor->rcMonitor.top, 1);
    }
    Pt->x = Left + (LONG)(((ULONGLONG)min(Contact->X, POINTER_COORDINATE_MAX) * (ULONG)(Width - 1)) / POINTER_COORDINATE_MAX);
    Pt->y = Top + (LONG)(((ULONGLONG)min(Contact->Y, POINTER_COORDINATE_MAX) * (ULONG)(Height - 1)) / POINTER_COORDINATE_MAX);
}

static
VOID
PointerFillTouchInfo(
    _In_ PPOINTER_TOUCH_SLOT Slot,
    _In_ UINT32 FrameId,
    _In_ BOOLEAN Canceled,
    _In_ DWORD Time,
    _In_ ULONGLONG PerformanceCount,
    _Out_ POINTER_TOUCH_INFO *Info)
{
    POINTER_INFO *Common = &Info->pointerInfo;
    ULONG Dpi = (gpsi && gpsi->dmLogPixels) ? gpsi->dmLogPixels : 96;
    POINTER_FLAGS Flags;

    RtlZeroMemory(Info, sizeof(*Info));
    switch (Slot->Event)
    {
        case PointerEventDown:
            Flags = POINTER_FLAG_NEW | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON | POINTER_FLAG_DOWN;
            Common->ButtonChangeType = POINTER_CHANGE_FIRSTBUTTON_DOWN;
            break;
        case PointerEventUpdate:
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
    if (Slot->Confidence)
        Flags |= POINTER_FLAG_CONFIDENCE;
    if (Canceled)
        Flags |= POINTER_FLAG_CANCELED;

    Common->pointerType = PT_TOUCH;
    Common->pointerId = Slot->PointerId;
    Common->frameId = FrameId;
    Common->pointerFlags = Flags;
    Common->sourceDevice = INVALID_HANDLE_VALUE;
    Common->hwndTarget = Slot->hwndTopLevel;
    Common->ptPixelLocation = Slot->Pt;
    Common->ptPixelLocationRaw = Slot->Pt;
    Common->ptHimetricLocation.x = (LONG)(((LONGLONG)Slot->Pt.x * 2540) / Dpi);
    Common->ptHimetricLocation.y = (LONG)(((LONGLONG)Slot->Pt.y * 2540) / Dpi);
    Common->ptHimetricLocationRaw = Common->ptHimetricLocation;
    Common->dwTime = Time;
    Common->historyCount = 1;
    Common->PerformanceCount = PerformanceCount;
    if (IS_KEY_DOWN(gafAsyncKeyState, VK_SHIFT))
        Common->dwKeyStates |= POINTER_MOD_SHIFT;
    if (IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL))
        Common->dwKeyStates |= POINTER_MOD_CTRL;

    Info->touchFlags = TOUCH_FLAG_NONE;
    Info->touchMask = TOUCH_MASK_NONE;
    Info->rcContact.left = Slot->Pt.x;
    Info->rcContact.top = Slot->Pt.y;
    Info->rcContact.right = Slot->Pt.x + 1;
    Info->rcContact.bottom = Slot->Pt.y + 1;
    Info->rcContactRaw = Info->rcContact;
}

static
VOID
PointerPost(
    _In_ PPOINTER_TOUCH_SLOT Slot,
    _In_ UINT Message,
    _In_ const POINTER_TOUCH_INFO *Info,
    _In_ DWORD Time)
{
    static const INPUT_MESSAGE_SOURCE Source = { IMDT_TOUCH, IMO_HARDWARE };
    PPOINTER_ROUTE Route = PointerTouchRoute(Slot->PointerId);
    HWND hwnd = (Route && Route->Resolved) ? Route->hwndTarget : Slot->hwndTopLevel;
    PWND pwnd = ValidateHwndNoErr(hwnd);
    MSG Msg;

    if (!pwnd || !pwnd->head.pti)
        return;

    Msg.hwnd = hwnd;
    Msg.message = Message;
    Msg.wParam = MAKEWPARAM(Slot->PointerId, LOWORD(Info->pointerInfo.pointerFlags));
    Msg.lParam = MAKELPARAM(Slot->Pt.x, Slot->Pt.y);
    Msg.time = Time;
    Msg.pt = Slot->Pt;
    MsqPostMessageEx(pwnd->head.pti, &Msg, FALSE, QS_POINTER, 0, Info->pointerInfo.frameId, &Source);
}

static
VOID
PointerCommitFrame(
    _Inout_ PPOINTER_TOUCH_SOURCE Source,
    _In_ BOOLEAN Canceled)
{
    PPOINTER_FRAME Frame = NULL, Old;
    PPOINTER_TOUCH_SLOT Slot;
    ULONGLONG PerformanceCount;
    ULONG Count = 0, Index, Entry = 0;
    UINT32 FrameId;
    DWORD Time;

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        if (Source->Slots[Index].Event != PointerEventNone)
            Count++;
    }
    if (!Count)
        return;

    if (++gPointerFrameId == 0)
        gPointerFrameId = 1;
    FrameId = gPointerFrameId;
    Time = EngGetTickCount32();
    PerformanceCount = KeQueryPerformanceCounter(NULL).QuadPart;

    Frame = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(POINTER_FRAME, Info[Count]), USERTAG_HIDDATA);
    if (Frame)
    {
        Frame->FrameId = FrameId;
        Frame->Count = Count;
        for (Index = 0; Index < Source->Capacity; Index++)
        {
            Slot = &Source->Slots[Index];
            if (Slot->Event != PointerEventNone)
                PointerFillTouchInfo(Slot, FrameId, Canceled, Time, PerformanceCount, &Frame->Info[Entry++]);
        }

        Old = gPointerFrames[FrameId % POINTER_FRAME_HISTORY];
        gPointerFrames[FrameId % POINTER_FRAME_HISTORY] = Frame;
        if (Old)
            ExFreePoolWithTag(Old, USERTAG_HIDDATA);

        Entry = 0;
        for (Index = 0; Index < Source->Capacity; Index++)
        {
            Slot = &Source->Slots[Index];
            switch (Slot->Event)
            {
                case PointerEventDown:
                    PointerPost(Slot, WM_POINTERDOWN, &Frame->Info[Entry], Time);
                    PointerPost(Slot, WM_POINTERENTER, &Frame->Info[Entry], Time);
                    break;
                case PointerEventUpdate:
                    PointerPost(Slot, WM_POINTERUPDATE, &Frame->Info[Entry], Time);
                    break;
                case PointerEventUp:
                    PointerPost(Slot, WM_POINTERUP, &Frame->Info[Entry], Time);
                    PointerPost(Slot, WM_POINTERLEAVE, &Frame->Info[Entry], Time);
                    break;
                default:
                    continue;
            }
            Entry++;
        }
    }

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        Slot = &Source->Slots[Index];
        if (Slot->Event == PointerEventUp)
        {
            gTouchIdUsed[Slot->PointerId - POINTER_FIRST_TOUCH_ID] = FALSE;
            Slot->Active = FALSE;
            if (gTouchContacts)
            {
                ASSERT(UserIsEnteredExclusive());
                gTouchContacts--;
            }
            if (!gTouchContacts)
                gTouchPrimaryClaimed = FALSE;
        }
        Slot->Event = PointerEventNone;
    }
}

PPOINTER_TOUCH_SOURCE
NTAPI
PointerCreateTouchSource(
    _In_ ULONG Capacity)
{
    PPOINTER_TOUCH_SOURCE Source;

    if (!Capacity)
        return NULL;
    Source = ExAllocatePoolZero(NonPagedPool, FIELD_OFFSET(POINTER_TOUCH_SOURCE, Slots[Capacity]), USERTAG_HIDDATA);
    if (Source)
        Source->Capacity = Capacity;
    return Source;
}

VOID
NTAPI
PointerDestroyTouchSource(
    _In_ PPOINTER_TOUCH_SOURCE Source)
{
    ULONG Index;

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        if (Source->Slots[Index].Active)
            Source->Slots[Index].Event = PointerEventUp;
    }
    PointerCommitFrame(Source, TRUE);
    ExFreePoolWithTag(Source, USERTAG_HIDDATA);
}

VOID
NTAPI
PointerProcessTouchFrame(
    _Inout_ PPOINTER_TOUCH_SOURCE Source,
    _In_reads_(Count) const TOUCH_CONTACT *Contacts,
    _In_ ULONG Count)
{
    PPOINTER_TOUCH_SLOT Slot, Free;
    PPOINTER_ROUTE Route;
    ULONG Contact, Index;
    PWND pwnd;

    for (Contact = 0; Contact < Count; Contact++)
    {
        Slot = NULL;
        Free = NULL;
        for (Index = 0; Index < Source->Capacity; Index++)
        {
            if (Source->Slots[Index].Active && Source->Slots[Index].ContactId == Contacts[Contact].ContactId)
            {
                Slot = &Source->Slots[Index];
                break;
            }
            if (!Source->Slots[Index].Active && !Free)
                Free = &Source->Slots[Index];
        }

        if (Slot)
        {
            if (Slot->Event != PointerEventNone)
                continue;
            PointerMapToScreen(&Contacts[Contact], &Slot->Pt);
            Slot->Confidence = Contacts[Contact].Confidence;
            Slot->Event = Contacts[Contact].InContact ? PointerEventUpdate : PointerEventUp;
            continue;
        }

        if (!Contacts[Contact].InContact || !Free || !PointerAllocateTouchId(&Free->PointerId))
            continue;

        Free->Active = TRUE;
        Free->ContactId = Contacts[Contact].ContactId;
        Free->Confidence = Contacts[Contact].Confidence;
        Free->Primary = !gTouchPrimaryClaimed;
        Free->Event = PointerEventDown;
        PointerMapToScreen(&Contacts[Contact], &Free->Pt);
        pwnd = IntTopLevelWindowFromPoint(Free->Pt.x, Free->Pt.y);
        Free->hwndTopLevel = pwnd ? UserHMGetHandle(pwnd) : NULL;
        gTouchPrimaryClaimed = TRUE;
        ASSERT(UserIsEnteredExclusive());
        gTouchContacts++;

        Route = PointerTouchRoute(Free->PointerId);
        RtlZeroMemory(Route, sizeof(*Route));
        Route->hwndTarget = Free->hwndTopLevel;
    }

    for (Index = 0; Index < Source->Capacity; Index++)
    {
        Slot = &Source->Slots[Index];
        if (Slot->Active && Slot->Event == PointerEventNone)
        {
            for (Contact = 0; Contact < Count && Contacts[Contact].ContactId != Slot->ContactId; Contact++)
                ;
            if (Contact == Count)
                Slot->Event = PointerEventUp;
        }
    }

    PointerCommitFrame(Source, FALSE);
}

VOID
FASTCALL
co_PointerRouteMessage(
    _In_ PTHREADINFO pti,
    _Inout_ MSG *Msg,
    _In_ LONG_PTR ExtraInfo)
{
    PPOINTER_ROUTE Route;
    USHORT HitTest = HTCLIENT;
    UINT32 PointerId;
    PWND pwnd;
    POINT Pt;

    if (Msg->message < WM_POINTERUPDATE || Msg->message > WM_POINTERLEAVE)
        return;
    PointerId = GET_POINTERID_WPARAM(Msg->wParam);
    Route = PointerTouchRoute(PointerId);
    if (!Route || !PointerFindFrame(ExtraInfo))
        return;

    if (Msg->message == WM_POINTERDOWN && !Route->Resolved)
    {
        Pt.x = GET_X_LPARAM(Msg->lParam);
        Pt.y = GET_Y_LPARAM(Msg->lParam);
        pwnd = co_WinPosWindowFromPoint(NULL, &Pt, &HitTest, FALSE);
        if (!pwnd || pwnd->head.pti->MessageQueue != pti->MessageQueue)
        {
            pwnd = ValidateHwndNoErr(Msg->hwnd);
            HitTest = HTCLIENT;
        }
        Route->hwndTarget = pwnd ? UserHMGetHandle(pwnd) : Msg->hwnd;
        Route->HitTest = HitTest;
        Route->Resolved = TRUE;
    }

    if (Route->Resolved)
    {
        Msg->hwnd = Route->hwndTarget;
        if (Route->HitTest != HTCLIENT)
        {
            switch (Msg->message)
            {
                case WM_POINTERDOWN:
                    Msg->message = WM_NCPOINTERDOWN;
                    Msg->wParam = MAKEWPARAM(PointerId, Route->HitTest);
                    break;
                case WM_POINTERUPDATE:
                    Msg->message = WM_NCPOINTERUPDATE;
                    Msg->wParam = MAKEWPARAM(PointerId, Route->HitTest);
                    break;
                case WM_POINTERUP:
                    Msg->message = WM_NCPOINTERUP;
                    Msg->wParam = MAKEWPARAM(PointerId, Route->HitTest);
                    break;
                default:
                    break;
            }
        }
    }

    pti->MessageQueue->ExtraInfo = ExtraInfo;
    pti->MessageQueue->PointerExtraInfo = ExtraInfo;
}

static
VOID
PointerSendMouse(
    _In_ POINT Pt,
    _In_ DWORD Flags,
    _In_ DWORD Data,
    _In_ UINT32 PointerId)
{
    LONG Width = max(UserGetSystemMetrics(SM_CXSCREEN), 1);
    LONG Height = max(UserGetSystemMetrics(SM_CYSCREEN), 1);
    MOUSEINPUT Input;

    Pt.x = min(max(Pt.x, 0), Width - 1);
    Pt.y = min(max(Pt.y, 0), Height - 1);
    RtlZeroMemory(&Input, sizeof(Input));
    Input.dx = (LONG)((((LONGLONG)Pt.x << 16) + Width - 1) / Width);
    Input.dy = (LONG)((((LONGLONG)Pt.y << 16) + Height - 1) / Height);
    Input.mouseData = Data;
    Input.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | Flags;
    Input.dwExtraInfo = POINTER_TOUCH_EXTRA_INFO | (PointerId & POINTER_TOUCH_EXTRA_ID_MASK);
    UserSendTouchMouseInput(&Input);
}

static
BOOLEAN
PointerCanScroll(
    _In_ PWND Wnd,
    _In_ BOOLEAN Vertical)
{
    PSBDATA Data;

    if (!(Wnd->style & (Vertical ? WS_VSCROLL : WS_HSCROLL)) || !Wnd->pSBInfo)
        return FALSE;
    Data = Vertical ? &Wnd->pSBInfo->Vert : &Wnd->pSBInfo->Horz;
    return (LONGLONG)Data->posMax - Data->posMin + 1 > max(Data->page, 1);
}

static
BOOLEAN
PointerStartPan(
    _In_ PWND Wnd,
    _Inout_ PPOINTER_ROUTE Route,
    _In_ POINT Pt)
{
    BOOLEAN Vertical = abs(Pt.y - Route->DownPoint.y) >= abs(Pt.x - Route->DownPoint.x);

    ASSERT(Route->PromotionState == PointerPromotionPending);

    for (; Wnd; Wnd = Wnd->spwndParent)
    {
        if (PointerCanScroll(Wnd, Vertical))
        {
            Route->PromotionState = PointerPromotionPan;
            Route->PanVertical = Vertical;
            Route->PanLast = Route->DownPoint;
            Route->PanRemainder = 0;
            return TRUE;
        }
        if (!(Wnd->style & WS_CHILD))
            break;
    }
    return FALSE;
}

static
VOID
PointerPan(
    _Inout_ PPOINTER_ROUTE Route,
    _In_ POINT Pt,
    _In_ UINT32 PointerId)
{
    LONG Lines = (gspv.iWheelScrollLines > 0 && gspv.iWheelScrollLines <= 100) ? gspv.iWheelScrollLines : 3;
    LONG Step = Lines * ((gpsi && gpsi->cySysFontChar > 0) ? gpsi->cySysFontChar : 16);

    ASSERT(Route->PromotionState == PointerPromotionPan);
    ASSERT(Step > 0);

    /* A finger moving up or left brings what lies below or to the right into view, like the wheel turned toward the user */
    Route->PanRemainder += Route->PanVertical ? Route->PanLast.y - Pt.y : Route->PanLast.x - Pt.x;
    Route->PanLast = Pt;
    while (Route->PanRemainder >= Step || Route->PanRemainder <= -Step)
    {
        LONG Sign = Route->PanRemainder > 0 ? 1 : -1;

        if (Route->PanVertical)
            PointerSendMouse(Pt, MOUSEEVENTF_WHEEL, (DWORD)(-Sign * WHEEL_DELTA), PointerId);
        else
            PointerSendMouse(Pt, MOUSEEVENTF_HWHEEL, (DWORD)(Sign * WHEEL_DELTA), PointerId);
        Route->PanRemainder -= Sign * Step;
    }
}

static
POINT
PointerTapPoint(
    _In_ PWND Wnd,
    _In_ POINT Pt,
    _In_ DWORD Time)
{
    ULONG Dpi = (gpsi && gpsi->dmLogPixels) ? gpsi->dmLogPixels : 96;
    LONG Tolerance = (LONG)((POINTER_DOUBLE_TAP_TOLERANCE * Dpi + 48) / 96);
    HWND hwnd = UserHMGetHandle(Wnd);

    ASSERT(Tolerance > 0);
    ASSERT(UserIsEnteredExclusive());

    /* A second tap near the first one in the same window lands where the first one did, so it makes a double click */
    if (gLastTapWindow == hwnd && (Time - gLastTapTime) < (ULONG)gspv.iDblClickTime &&
        abs(Pt.x - gLastTapPoint.x) <= Tolerance && abs(Pt.y - gLastTapPoint.y) <= Tolerance)
    {
        Pt = gLastTapPoint;
    }
    gLastTapWindow = hwnd;
    gLastTapPoint = Pt;
    gLastTapTime = Time;
    return Pt;
}

VOID
FASTCALL
PointerDefWindowProc(
    _In_ PWND Wnd,
    _In_ UINT Msg,
    _In_ WPARAM wParam)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    POINTER_TOUCH_INFO *Info;
    PPOINTER_FRAME Frame;
    PPOINTER_ROUTE Route;
    UINT32 PointerId = GET_POINTERID_WPARAM(wParam);
    BOOLEAN Held, Moved;
    POINT Pt;

    Route = PointerTouchRoute(PointerId);
    if (!Route || !pti || !pti->MessageQueue)
        return;
    Frame = PointerFindFrame(pti->MessageQueue->ExtraInfo);
    if (!Frame)
        return;
    Info = PointerFindInFrame(Frame, PointerId);
    if (!Info || !(Info->pointerInfo.pointerFlags & POINTER_FLAG_PRIMARY))
        return;
    if (Route->PromotedFrameId == Frame->FrameId && Route->PromotedMessage == Msg)
        return;
    Route->PromotedFrameId = Frame->FrameId;
    Route->PromotedMessage = Msg;

    Pt = Info->pointerInfo.ptPixelLocation;
    if (Msg == WM_POINTERDOWN || Msg == WM_NCPOINTERDOWN)
    {
        Route->PromotionState = PointerPromotionPending;
        Route->DownPoint = Pt;
        Route->DownTime = Info->pointerInfo.dwTime;
        return;
    }

    Held = (Info->pointerInfo.dwTime - Route->DownTime) >= POINTER_HOLD_TIME;
    Moved = abs(Pt.x - Route->DownPoint.x) > POINTER_HOLD_TOLERANCE ||
            abs(Pt.y - Route->DownPoint.y) > POINTER_HOLD_TOLERANCE;

    if (Msg == WM_POINTERUPDATE || Msg == WM_NCPOINTERUPDATE)
    {
        if (Route->PromotionState == PointerPromotionPending && Moved &&
            (Held || Msg != WM_POINTERUPDATE || !PointerStartPan(Wnd, Route, Pt)))
        {
            Route->PromotionState = Held ? PointerPromotionRightDrag : PointerPromotionLeftDrag;
            PointerSendMouse(Route->DownPoint, Held ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN, 0, PointerId);
        }
        if (Route->PromotionState == PointerPromotionPan)
            PointerPan(Route, Pt, PointerId);
        else if (Route->PromotionState == PointerPromotionLeftDrag || Route->PromotionState == PointerPromotionRightDrag)
            PointerSendMouse(Pt, 0, 0, PointerId);
        return;
    }

    if (Msg != WM_POINTERUP && Msg != WM_NCPOINTERUP)
        return;
    switch (Route->PromotionState)
    {
        case PointerPromotionPending:
            if (Held)
            {
                gLastTapWindow = NULL;
                PointerSendMouse(Route->DownPoint, MOUSEEVENTF_RIGHTDOWN, 0, PointerId);
                PointerSendMouse(Route->DownPoint, MOUSEEVENTF_RIGHTUP, 0, PointerId);
            }
            else
            {
                Pt = PointerTapPoint(Wnd, Route->DownPoint, Route->DownTime);
                PointerSendMouse(Pt, MOUSEEVENTF_LEFTDOWN, 0, PointerId);
                PointerSendMouse(Pt, MOUSEEVENTF_LEFTUP, 0, PointerId);
            }
            break;
        case PointerPromotionLeftDrag:
            PointerSendMouse(Pt, MOUSEEVENTF_LEFTUP, 0, PointerId);
            break;
        case PointerPromotionRightDrag:
            PointerSendMouse(Pt, MOUSEEVENTF_RIGHTUP, 0, PointerId);
            break;
        case PointerPromotionPan:
            PointerPan(Route, Pt, PointerId);
            break;
    }
    Route->PromotionState = PointerPromotionDone;
}

BOOL
FASTCALL
PointerGetTouchInfoList(
    _In_ UINT32 PointerId,
    _In_ ULONG PointerType,
    _In_ SIZE_T EntrySize,
    _Inout_ PULONG EntriesCount,
    _Inout_ PULONG PointerCount,
    _Out_ PVOID PointerInfo)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    POINTER_TOUCH_INFO Entry;
    PPOINTER_FRAME Frame;
    PPOINTER_ROUTE Route;
    ULONG Capacity, Entries, Count, Index, Copied = 0;
    SIZE_T CopySize;

    CopySize = (PointerType == PT_TOUCH || PointerType == PT_TOUCHPAD) ? sizeof(POINTER_TOUCH_INFO) : sizeof(POINTER_INFO);
    CopySize = min(CopySize, EntrySize);

    Frame = (pti && pti->MessageQueue) ? PointerFindFrame(pti->MessageQueue->PointerExtraInfo) : NULL;
    if (!Frame || !PointerFindInFrame(Frame, PointerId))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    _SEH2_TRY
    {
        Capacity = *(volatile ULONG *)PointerCount;
        Entries = *(volatile ULONG *)EntriesCount;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        EngSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    if (!Entries || !Capacity)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Count = (Capacity > 1) ? Frame->Count : 1;
    if (Capacity < Count)
    {
        _SEH2_TRY
        {
            *PointerCount = Count;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
        }
        _SEH2_END;
        EngSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    _SEH2_TRY
    {
        ProbeForWrite(PointerInfo, EntrySize * Count, 1);
        for (Index = 0; Index < Frame->Count && Copied < Count; Index++)
        {
            if (Count == 1 && Frame->Info[Index].pointerInfo.pointerId != PointerId)
                continue;
            Entry = Frame->Info[Index];
            Route = PointerTouchRoute(Entry.pointerInfo.pointerId);
            if (Route && Route->Resolved)
                Entry.pointerInfo.hwndTarget = Route->hwndTarget;
            RtlZeroMemory((PUCHAR)PointerInfo + Copied * EntrySize, EntrySize);
            RtlCopyMemory((PUCHAR)PointerInfo + Copied * EntrySize, &Entry, CopySize);
            Copied++;
        }
        *EntriesCount = 1;
        *PointerCount = Copied;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        EngSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    return TRUE;
}

VOID
FASTCALL
PointerCleanupProcess(
    _In_ PPROCESSINFO ppi)
{
    PPOINTER_INJECTION Injection = ppi->TouchInjection;

    if (!Injection)
        return;
    ASSERT(UserIsEnteredExclusive());
    ppi->TouchInjection = NULL;
    ASSERT(Injection->Source != NULL);
    PointerDestroyTouchSource(Injection->Source);
    ExFreePoolWithTag(Injection, USERTAG_HIDDATA);
}

BOOL
FASTCALL
PointerInitializeTouchInjection(
    _In_ PPROCESSINFO ppi,
    _In_ UINT32 MaxCount,
    _In_ DWORD Mode)
{
    PPOINTER_INJECTION Injection;

    ASSERT(UserIsEnteredExclusive());
    if (MaxCount == 0 || MaxCount > MAX_TOUCH_COUNT ||
        (Mode != TOUCH_FEEDBACK_DEFAULT && Mode != TOUCH_FEEDBACK_INDIRECT && Mode != TOUCH_FEEDBACK_NONE))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Injection = ExAllocatePoolZero(PagedPool, sizeof(*Injection), USERTAG_HIDDATA);
    if (!Injection)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Injection->Source = PointerCreateTouchSource(MaxCount);
    if (!Injection->Source)
    {
        ExFreePoolWithTag(Injection, USERTAG_HIDDATA);
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Injection->MaxCount = MaxCount;

    PointerCleanupProcess(ppi);
    ppi->TouchInjection = Injection;
    return TRUE;
}

static
BOOLEAN
PointerValidInjectedFlags(
    _In_ POINTER_FLAGS Flags)
{
    Flags &= ~(POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE);
    switch (Flags & ~POINTER_FLAG_CANCELED)
    {
        case POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT:
        case POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT:
        case POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE:
        case POINTER_FLAG_UPDATE:
        case POINTER_FLAG_UP | POINTER_FLAG_INRANGE:
        case POINTER_FLAG_UP:
            return !(Flags & POINTER_FLAG_CANCELED) || (Flags & (POINTER_FLAG_UP | POINTER_FLAG_UPDATE));
        default:
            return FALSE;
    }
}

BOOL
FASTCALL
PointerInjectTouchInput(
    _In_ PPROCESSINFO ppi,
    _In_ UINT32 Count,
    _In_reads_(Count) const POINTER_TOUCH_INFO *Contacts)
{
    PPOINTER_INJECTION Injection = ppi->TouchInjection;
    PTOUCH_CONTACT Frame;
    UINT32 Index, Other;

    ASSERT(UserIsEnteredExclusive());
    if (!Injection)
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    ASSERT(Injection->Source != NULL && Injection->MaxCount != 0);
    if (Count == 0 || Count > Injection->MaxCount)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    for (Index = 0; Index < Count; Index++)
    {
        if (Contacts[Index].pointerInfo.pointerType != PT_TOUCH ||
            !PointerValidInjectedFlags(Contacts[Index].pointerInfo.pointerFlags))
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        for (Other = 0; Other < Index; Other++)
        {
            if (Contacts[Other].pointerInfo.pointerId == Contacts[Index].pointerInfo.pointerId)
            {
                EngSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
        }
    }

    Frame = ExAllocatePoolZero(PagedPool, Count * sizeof(*Frame), USERTAG_HIDDATA);
    if (!Frame)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    for (Index = 0; Index < Count; Index++)
    {
        POINTER_FLAGS Flags = Contacts[Index].pointerInfo.pointerFlags;

        Frame[Index].ContactId = Contacts[Index].pointerInfo.pointerId;
        Frame[Index].X = (ULONG)Contacts[Index].pointerInfo.ptPixelLocation.x;
        Frame[Index].Y = (ULONG)Contacts[Index].pointerInfo.ptPixelLocation.y;
        Frame[Index].InContact = (Flags & POINTER_FLAG_INCONTACT) && !(Flags & (POINTER_FLAG_UP | POINTER_FLAG_CANCELED));
        Frame[Index].Confidence = TRUE;
        Frame[Index].Screen = TRUE;
    }
    PointerProcessTouchFrame(Injection->Source, Frame, Count);
    ExFreePoolWithTag(Frame, USERTAG_HIDDATA);
    return TRUE;
}
