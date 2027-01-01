/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Touch pointers: identifiers, frames, pointer messages and mouse promotion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>
#include <windowsx.h>
#include <hidusage.h>
#include "dcomposition.h"

#define POINTER_MOUSE_ID 1
#define POINTER_FIRST_TOUCH_ID 2
#define POINTER_TOUCH_ID_COUNT MAX_TOUCH_COUNT
#define POINTER_FRAME_HISTORY 128
#define POINTER_TOUCH_EXTRA_INFO 0xFF515780
#define POINTER_TOUCH_EXTRA_ID_MASK 0x7F
#define POINTER_HOLD_TIME 500
#define POINTER_HOLD_TOLERANCE 10
#define POINTER_DOUBLE_TAP_TOLERANCE 17

#ifndef HID_USAGE_DIGITIZER_WIDTH
#define HID_USAGE_DIGITIZER_WIDTH 0x48
#define HID_USAGE_DIGITIZER_HEIGHT 0x49
#endif

enum
{
    PointerPromotionPending,
    PointerPromotionLeftDrag,
    PointerPromotionRightDrag,
    PointerPromotionPan,
    PointerPromotionDone,
};
#define POINTER_COORDINATE_MAX 0xFFFF
#define POINTER_ORIENTATION_MAX 359
#define POINTER_FULL_CIRCLE 360
#define POINTER_PRESSURE_MAX 1024
#define POINTER_EXTENT_MAX MAXLONG
#define POINTER_MOUSE_BUTTONS (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)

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
    ULONG TouchMask;
    RECT ContactArea;
    UINT32 Orientation;
    UINT32 Pressure;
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
    PULONG ContactIds;
    struct _POINTER_MOUSE_INPUT *Mouse;
    POINTER_TOUCH_INFO Info[ANYSIZE_ARRAY];
} POINTER_FRAME, *PPOINTER_FRAME;

/* What a frame of the mouse keeps besides its pointer information */
typedef struct _POINTER_MOUSE_INPUT
{
    UINT Message;
    WPARAM wParam;
    LONG_PTR ExtraInfo;
    INPUT_MESSAGE_SOURCE Source;
    BOOLEAN Promoted;
    FLOATL Transform[16];
} POINTER_MOUSE_INPUT, *PPOINTER_MOUSE_INPUT;

/* The input sink that has the mouse */
typedef struct _POINTER_MOUSE_SINK
{
    HWND Window;
    HWND Source;
    BOOLEAN Held;
    BOOLEAN Entered;
    BOOLEAN Promoted;
    UINT32 LastFrameId;
    WORD LastFlags;
    FLOATL Transform[16];
} POINTER_MOUSE_SINK;

typedef struct _POINTER_ROUTE
{
    HWND hwndTarget;
    USHORT HitTest;
    BOOLEAN Resolved;
    BOOLEAN Seen;
    BOOLEAN Clicked;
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
static POINTER_MOUSE_SINK gMouseSink;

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

/* Scales by the rectangle of NtUserGetPointerDeviceRects and rounds to the nearest unit */
static
LONG
PointerToHimetric(
    _In_ LONG Pixels,
    _In_ LONG ScreenPixels,
    _In_ ULONG Dpi)
{
    LONGLONG Device = (LONGLONG)ScreenPixels * 2540 / Dpi;
    LONGLONG Scaled;

    if (ScreenPixels <= 0)
        return 0;
    Scaled = Pixels * Device * 2 + (Pixels < 0 ? -ScreenPixels : ScreenPixels);
    return (LONG)(Scaled / (2 * ScreenPixels));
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
    Common->sourceDevice = TOUCH_INJECTION_DEVICE;
    Common->hwndTarget = Slot->hwndTopLevel;
    Common->ptPixelLocation = Slot->Pt;
    Common->ptPixelLocationRaw = Slot->Pt;
    Common->ptHimetricLocation.x = PointerToHimetric(Slot->Pt.x, UserGetSystemMetrics(SM_CXVIRTUALSCREEN), Dpi);
    Common->ptHimetricLocation.y = PointerToHimetric(Slot->Pt.y, UserGetSystemMetrics(SM_CYVIRTUALSCREEN), Dpi);
    Common->ptHimetricLocationRaw = Common->ptHimetricLocation;
    Common->dwTime = Time;
    Common->historyCount = 1;
    Common->PerformanceCount = PerformanceCount;
    if (IS_KEY_DOWN(gafAsyncKeyState, VK_SHIFT))
        Common->dwKeyStates |= POINTER_MOD_SHIFT;
    if (IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL))
        Common->dwKeyStates |= POINTER_MOD_CTRL;

    Info->touchFlags = TOUCH_FLAG_NONE;
    Info->touchMask = Slot->TouchMask;
    Info->rcContact.left = Slot->Pt.x + Slot->ContactArea.left;
    Info->rcContact.top = Slot->Pt.y + Slot->ContactArea.top;
    Info->rcContact.right = Slot->Pt.x + Slot->ContactArea.right;
    Info->rcContact.bottom = Slot->Pt.y + Slot->ContactArea.bottom;
    Info->rcContactRaw = Info->rcContact;
    Info->orientation = Slot->Orientation;
    Info->pressure = Slot->Pressure;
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

    if (Message == WM_POINTERENTER && Route && !Route->Resolved)
    {
        PWND Input = IntInputWindowFromPoint(pwnd, Slot->Pt.x, Slot->Pt.y);

        if (DelegateWantsPointer(Input) && RECTL_bPointInRect(&Input->rcClient, Slot->Pt.x, Slot->Pt.y))
        {
            pwnd = Input;
            hwnd = UserHMGetHandle(Input);
            Route->hwndTarget = hwnd;
            Route->HitTest = HTCLIENT;
            Route->Resolved = TRUE;
        }
    }

    Msg.hwnd = hwnd;
    Msg.message = Message;
    Msg.wParam = MAKEWPARAM(Slot->PointerId, LOWORD(Info->pointerInfo.pointerFlags));
    Msg.lParam = MAKELPARAM(Slot->Pt.x, Slot->Pt.y);
    Msg.time = Time;
    Msg.pt = gpsi->ptCursor;
    if (Route && Route->Resolved && Route->HitTest == HTCLIENT &&
        DelegatePointer(pwnd, &Msg, Info->pointerInfo.frameId, &Source))
    {
        return;
    }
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

    Frame = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(POINTER_FRAME, Info[Count]) + Count * sizeof(ULONG), USERTAG_HIDDATA);
    if (Frame)
    {
        Frame->FrameId = FrameId;
        Frame->Count = Count;
        Frame->Mouse = NULL;
        Frame->ContactIds = (PULONG)&Frame->Info[Count];
        for (Index = 0; Index < Source->Capacity; Index++)
        {
            Slot = &Source->Slots[Index];
            if (Slot->Event != PointerEventNone)
            {
                Frame->ContactIds[Entry] = Slot->ContactId;
                PointerFillTouchInfo(Slot, FrameId, Canceled, Time, PerformanceCount, &Frame->Info[Entry++]);
            }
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
                    PointerPost(Slot, WM_POINTERENTER, &Frame->Info[Entry], Time);
                    PointerPost(Slot, WM_POINTERDOWN, &Frame->Info[Entry], Time);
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

static
VOID
PointerUpdateSlot(
    _Inout_ PPOINTER_TOUCH_SLOT Slot,
    _In_ const TOUCH_CONTACT *Contact)
{
    PointerMapToScreen(Contact, &Slot->Pt);
    Slot->Confidence = Contact->Confidence;
    Slot->TouchMask = Contact->TouchMask;
    if (Contact->TouchMask & TOUCH_MASK_CONTACTAREA)
        Slot->ContactArea = Contact->ContactArea;
    else
        RECTL_vSetRect(&Slot->ContactArea, 0, 0, 1, 1);
    Slot->Orientation = Contact->Orientation;
    Slot->Pressure = Contact->Pressure;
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
            PointerUpdateSlot(Slot, &Contacts[Contact]);
            Slot->Event = Contacts[Contact].InContact ? PointerEventUpdate : PointerEventUp;
            continue;
        }

        if (!Contacts[Contact].InContact || !Free || !PointerAllocateTouchId(&Free->PointerId))
            continue;

        Free->Active = TRUE;
        Free->ContactId = Contacts[Contact].ContactId;
        Free->Primary = !gTouchPrimaryClaimed;
        Free->Event = PointerEventDown;
        PointerUpdateSlot(Free, &Contacts[Contact]);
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

    if ((Msg->message < WM_POINTERUPDATE || Msg->message > WM_POINTERLEAVE) &&
        Msg->message != WM_POINTERWHEEL && Msg->message != WM_POINTERHWHEEL)
    {
        return;
    }
    PointerId = GET_POINTERID_WPARAM(Msg->wParam);
    if (PointerId == POINTER_MOUSE_ID)
    {
        const POINTER_FRAME *Frame = PointerFindFrame(ExtraInfo);

        if (Frame && Frame->Mouse)
        {
            pti->MessageQueue->ExtraInfo = Frame->Mouse->ExtraInfo;
            pti->MessageQueue->PointerExtraInfo = ExtraInfo;
        }
        return;
    }
    Route = PointerTouchRoute(PointerId);
    if (!Route || !PointerFindFrame(ExtraInfo))
        return;

    if (Msg->message == WM_POINTERENTER && !Route->Resolved)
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

static
VOID
PointerPostSinkMouse(
    _In_ PWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ POINT Pt,
    _In_ DWORD Time,
    _In_ LONG_PTR ExtraInfo,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PTHREADINFO pti = Window->head.pti;
    BOOLEAN Wheel = Message == WM_MOUSEWHEEL || Message == WM_MOUSEHWHEEL;
    PUSER_MESSAGE Last;
    MSG Msg;

    Msg.hwnd = UserHMGetHandle(Window);
    Msg.message = Message;
    Msg.wParam = wParam;
    Msg.lParam = Wheel ? MAKELPARAM(Pt.x, Pt.y)
                       : MAKELPARAM(Pt.x - Window->rcClient.left, Pt.y - Window->rcClient.top);
    Msg.time = Time;
    Msg.pt = Pt;
    Last = Message == WM_MOUSEMOVE ? MsqLastPostedMessage(pti, Msg.hwnd, WM_MOUSEMOVE) : NULL;
    if (Last)
    {
        Last->Msg = Msg;
        Last->ExtraInfo = ExtraInfo;
        Last->Source = *Source;
        return;
    }
    /* TODO: double clicks for a class with CS_DBLCLKS */
    MsqPostMessageEx(pti, &Msg, FALSE, Message == WM_MOUSEMOVE ? QS_MOUSEMOVE : QS_MOUSEBUTTON, 0, ExtraInfo, Source);
}

/* The default handling of a mouse pointer message is the mouse message it stands for */
static
VOID
PointerPromoteMouse(
    _In_ PWND Window)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    const POINTER_INFO *Info;
    PPOINTER_FRAME Frame;

    ASSERT(UserIsEnteredExclusive());
    Frame = (pti && pti->MessageQueue) ? PointerFindFrame(pti->MessageQueue->PointerExtraInfo) : NULL;
    if (!Frame || !Frame->Mouse || Frame->Mouse->Promoted)
        return;
    Info = &Frame->Info[0].pointerInfo;
    if (Info->hwndTarget != UserHMGetHandle(Window))
        return;
    Frame->Mouse->Promoted = TRUE;
    if ((Info->pointerFlags & POINTER_FLAG_DOWN) && gMouseSink.Window == Info->hwndTarget && gMouseSink.Held)
        gMouseSink.Promoted = TRUE;
    PointerPostSinkMouse(Window, Frame->Mouse->Message, Frame->Mouse->wParam, Info->ptPixelLocation, Info->dwTime,
                         Frame->Mouse->ExtraInfo, &Frame->Mouse->Source);
}

static
VOID
PointerMouseButton(
    _In_ const MSG *Msg,
    _Out_ WORD *Button,
    _Out_ BOOLEAN *Down)
{
    *Down = Msg->message == WM_LBUTTONDOWN || Msg->message == WM_RBUTTONDOWN || Msg->message == WM_MBUTTONDOWN ||
            Msg->message == WM_XBUTTONDOWN;
    switch (Msg->message)
    {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            *Button = MK_LBUTTON;
            break;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            *Button = MK_RBUTTON;
            break;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            *Button = MK_MBUTTON;
            break;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            *Button = GET_XBUTTON_WPARAM(Msg->wParam) == XBUTTON1 ? MK_XBUTTON1 : MK_XBUTTON2;
            break;
        default:
            *Button = 0;
            break;
    }
}

static
VOID
PointerPostMouseFrame(
    _In_ PWND Window,
    _In_ const MSG *Msg,
    _In_ WORD Buttons,
    _In_ WORD Button,
    _In_ BOOLEAN Down,
    _In_ LONG_PTR ExtraInfo)
{
    static const struct
    {
        WORD Button;
        POINTER_FLAGS Flag;
        POINTER_BUTTON_CHANGE_TYPE Down;
    } Map[] =
    {
        { MK_LBUTTON, POINTER_FLAG_FIRSTBUTTON, POINTER_CHANGE_FIRSTBUTTON_DOWN },
        { MK_RBUTTON, POINTER_FLAG_SECONDBUTTON, POINTER_CHANGE_SECONDBUTTON_DOWN },
        { MK_MBUTTON, POINTER_FLAG_THIRDBUTTON, POINTER_CHANGE_THIRDBUTTON_DOWN },
        { MK_XBUTTON1, POINTER_FLAG_FOURTHBUTTON, POINTER_CHANGE_FOURTHBUTTON_DOWN },
        { MK_XBUTTON2, POINTER_FLAG_FIFTHBUTTON, POINTER_CHANGE_FIFTHBUTTON_DOWN },
    };
    ULONG Dpi = (gpsi && gpsi->dmLogPixels) ? gpsi->dmLogPixels : 96, Index;
    BOOLEAN Wheel = Msg->message == WM_MOUSEWHEEL || Msg->message == WM_MOUSEHWHEEL;
    POINTER_FLAGS Flags = POINTER_FLAG_INRANGE | POINTER_FLAG_HASTRANSFORM;
    PPOINTER_MOUSE_INPUT Mouse;
    PPOINTER_FRAME Frame, Old;
    PUSER_MESSAGE Last;
    POINTER_INFO *Info;
    MSG Pointer;

    Frame = ExAllocatePoolWithTag(PagedPool, sizeof(*Frame) + sizeof(ULONG) + sizeof(*Mouse), USERTAG_HIDDATA);
    if (!Frame)
        return;
    RtlZeroMemory(Frame, sizeof(*Frame) + sizeof(ULONG) + sizeof(*Mouse));
    C_ASSERT(sizeof(*Frame) % TYPE_ALIGNMENT(POINTER_MOUSE_INPUT) == 0);
    Mouse = (PPOINTER_MOUSE_INPUT)(Frame + 1);
    Frame->Mouse = Mouse;
    Frame->ContactIds = (PULONG)(Mouse + 1);
    Frame->Count = 1;
    if (++gPointerFrameId == 0)
        gPointerFrameId = 1;
    Frame->FrameId = gPointerFrameId;

    Info = &Frame->Info[0].pointerInfo;
    for (Index = 0; Index < RTL_NUMBER_OF(Map); Index++)
    {
        if (Buttons & Map[Index].Button)
            Flags |= Map[Index].Flag;
        if (Button == Map[Index].Button)
            Info->ButtonChangeType = Map[Index].Down + (Down ? 0 : 1);
    }
    if (!gMouseSink.Promoted)
        Flags |= POINTER_FLAG_PRIMARY;
    if (Buttons & POINTER_MOUSE_BUTTONS)
        Flags |= POINTER_FLAG_INCONTACT;

    Pointer.message = WM_POINTERUPDATE;
    if (Wheel)
    {
        Pointer.message = Msg->message == WM_MOUSEWHEEL ? WM_POINTERWHEEL : WM_POINTERHWHEEL;
        Flags |= Msg->message == WM_MOUSEWHEEL ? POINTER_FLAG_WHEEL : POINTER_FLAG_HWHEEL;
        Info->InputData = GET_WHEEL_DELTA_WPARAM(Msg->wParam);
    }
    else if (Button && Down && !(Buttons & POINTER_MOUSE_BUTTONS & ~Button))
    {
        Pointer.message = WM_POINTERDOWN;
        Flags |= POINTER_FLAG_DOWN;
    }
    else if (Button && !Down && !(Buttons & POINTER_MOUSE_BUTTONS))
    {
        Pointer.message = WM_POINTERUP;
        Flags |= POINTER_FLAG_UP;
    }
    else
    {
        Flags |= POINTER_FLAG_UPDATE;
    }

    Info->pointerType = PT_MOUSE;
    Info->pointerId = POINTER_MOUSE_ID;
    Info->frameId = Frame->FrameId;
    Info->pointerFlags = Flags;
    Info->sourceDevice = INVALID_HANDLE_VALUE;
    Info->hwndTarget = UserHMGetHandle(Window);
    Info->ptPixelLocation = Msg->pt;
    Info->ptPixelLocationRaw = Msg->pt;
    Info->ptHimetricLocation.x = PointerToHimetric(Msg->pt.x, UserGetSystemMetrics(SM_CXVIRTUALSCREEN), Dpi);
    Info->ptHimetricLocation.y = PointerToHimetric(Msg->pt.y, UserGetSystemMetrics(SM_CYVIRTUALSCREEN), Dpi);
    Info->ptHimetricLocationRaw = Info->ptHimetricLocation;
    Info->dwTime = Msg->time;
    Info->historyCount = 1;
    Info->dwKeyStates = Buttons;
    Info->PerformanceCount = KeQueryPerformanceCounter(NULL).QuadPart;

    Mouse->Message = Msg->message;
    Mouse->wParam = MAKEWPARAM(Buttons, HIWORD(Msg->wParam));
    Mouse->ExtraInfo = ExtraInfo;
    Mouse->Source = gMouseInputSource;
    RtlCopyMemory(Mouse->Transform, gMouseSink.Transform, sizeof(Mouse->Transform));

    Old = gPointerFrames[Frame->FrameId % POINTER_FRAME_HISTORY];
    gPointerFrames[Frame->FrameId % POINTER_FRAME_HISTORY] = Frame;
    if (Old)
        ExFreePoolWithTag(Old, USERTAG_HIDDATA);

    Pointer.hwnd = Info->hwndTarget;
    Pointer.wParam = MAKEWPARAM(POINTER_MOUSE_ID, Wheel ? HIWORD(Msg->wParam) : LOWORD(Flags));
    Pointer.lParam = MAKELPARAM(Msg->pt.x, Msg->pt.y);
    Pointer.time = Msg->time;
    Pointer.pt = Msg->pt;
    gMouseSink.LastFrameId = Frame->FrameId;
    gMouseSink.LastFlags = LOWORD(Flags);
    if (Msg->message == WM_MOUSEMOVE)
        gMouseSink.Entered = TRUE;

    if (DelegatePointer(Window, &Pointer, Frame->FrameId, &gMouseInputSource))
        return;

    /* TODO: the history of the moves that are merged here */
    Last = (Pointer.message == WM_POINTERUPDATE && !Button)
               ? MsqLastPostedMessage(Window->head.pti, Pointer.hwnd, WM_POINTERUPDATE) : NULL;
    if (Last)
    {
        const POINTER_FRAME *Merged = PointerFindFrame(Last->ExtraInfo);

        if (Merged && Merged->Info[0].pointerInfo.ButtonChangeType == POINTER_CHANGE_NONE)
        {
            Last->Msg = Pointer;
            Last->ExtraInfo = Frame->FrameId;
            Last->Source = gMouseInputSource;
            return;
        }
    }
    MsqPostMessageEx(Window->head.pti, &Pointer, FALSE, QS_POINTER, 0, Frame->FrameId, &gMouseInputSource);
}

static
VOID
PointerLeaveSink(VOID)
{
    PWND Window = gMouseSink.Entered ? ValidateHwndNoErr(gMouseSink.Window) : NULL;
    MSG Msg;

    if (Window)
    {
        Msg.hwnd = gMouseSink.Window;
        Msg.message = WM_POINTERLEAVE;
        Msg.wParam = MAKEWPARAM(POINTER_MOUSE_ID, gMouseSink.LastFlags);
        Msg.lParam = 0;
        Msg.time = EngGetTickCount32();
        Msg.pt = gpsi->ptCursor;
        if (!DelegatePointer(Window, &Msg, gMouseSink.LastFrameId, &gMouseInputSource))
            MsqPostMessageEx(Window->head.pti, &Msg, FALSE, QS_POINTER, 0, gMouseSink.LastFrameId, NULL);
    }
    RtlZeroMemory(&gMouseSink, sizeof(gMouseSink));
}

/* Looks from the window under the mouse up to its top-level window, as a topmost target covers the child windows */
static
HWND
PointerFindSink(
    _In_ PWND TopLevel,
    _In_ PWND Window,
    _In_ POINT Pt,
    _Out_ PWND *Source,
    _Out_writes_(16) FLOATL *Transform)
{
    FLOATL Matrix[16];
    HWND Sink = NULL, Hit;
    PWND Current;
    LONG X, Y;

    *Source = NULL;
    for (Current = Window; Current; Current = Current->spwndParent)
    {
        if (RECTL_bPointInRect(&Current->rcClient, Pt.x, Pt.y))
        {
            X = Pt.x - Current->rcClient.left;
            Y = Pt.y - Current->rcClient.top;
            if (IntDCompositionInputFromPoint(UserHMGetHandle(Current), TRUE, X, Y, &Hit, Matrix) ||
                (Current == Window && IntDCompositionInputFromPoint(UserHMGetHandle(Current), FALSE, X, Y, &Hit, Matrix)))
            {
                Sink = Hit;
                *Source = Current;
                RtlCopyMemory(Transform, Matrix, sizeof(Matrix));
            }
        }
        if (Current == TopLevel)
            break;
    }
    return Sink;
}

/* Adds the place of the client area on the screen to a matrix that ends at the client area */
static
VOID
PointerTransformToScreen(
    _Inout_updates_(16) FLOATL *Matrix,
    _In_ PWND Window)
{
    const LONG Origin[2] = { Window->rcClient.left, Window->rcClient.top };
    FLOATOBJ Value;
    ULONG Row, Column;

    for (Row = 0; Row < 4; Row++)
    {
        for (Column = 0; Column < 2; Column++)
        {
            FLOATOBJ_SetFloat(&Value, Matrix[Row * 4 + 3]);
            FLOATOBJ_MulLong(&Value, Origin[Column]);
            FLOATOBJ_AddFloat(&Value, Matrix[Row * 4 + Column]);
            Matrix[Row * 4 + Column] = FLOATOBJ_GetFloat(&Value);
        }
    }
}

/* Hands mouse input to the input sink of the composition visual at the mouse. Returns FALSE if it is for a window. */
BOOLEAN
FASTCALL
co_PointerMouseToSink(
    _In_opt_ PWND TopLevel,
    _In_opt_ PWND Window,
    _In_ const MSG *Msg,
    _In_ LONG_PTR ExtraInfo)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread(), ptiSink;
    WORD Buttons = LOWORD(IntGetSysCursorInfo()->ButtonsDown), Button;
    PWND Sink = NULL, Source = NULL;
    FLOATL Transform[16];
    USER_REFERENCE_ENTRY Ref;
    BOOLEAN Down;
    HWND hwnd = NULL;

    ASSERT(UserIsEnteredExclusive());
    if (!gMouseSink.Window && !IntDCompositionHasInputRegions())
        return FALSE;

    PointerMouseButton(Msg, &Button, &Down);
    if (!IntGetCaptureWindow())
    {
        if (Window && TopLevel && !(TopLevel->style & WS_DISABLED))
            hwnd = PointerFindSink(TopLevel, Window, Msg->pt, &Source, Transform);
        if (gMouseSink.Held && hwnd != gMouseSink.Window && ValidateHwndNoErr(gMouseSink.Window))
        {
            hwnd = gMouseSink.Window;
            Source = ValidateHwndNoErr(gMouseSink.Source);
        }
        else if (hwnd)
        {
            PointerTransformToScreen(Transform, Source);
        }
        Sink = hwnd ? ValidateHwndNoErr(hwnd) : NULL;
    }
    if (Sink && ((Sink->head.pti->TIF_flags & TIF_INCLEANUP) || (Sink->head.pti->MessageQueue->QF_flags & QF_INDESTROY)))
        Sink = NULL;
    if (gMouseSink.Window && (!Sink || gMouseSink.Window != hwnd))
        PointerLeaveSink();
    if (!Sink)
        return FALSE;

    ptiSink = Sink->head.pti;
    if (gMouseSink.Window != hwnd || !gMouseSink.Held || (Source && UserHMGetHandle(Source) != gMouseSink.Source))
    {
        gMouseSink.Window = hwnd;
        gMouseSink.Source = Source ? UserHMGetHandle(Source) : NULL;
        RtlCopyMemory(gMouseSink.Transform, Transform, sizeof(Transform));
    }
    if (Button && Down)
        gMouseSink.Held = TRUE;

    if (ptiSink->MouseInPointerEnabled || ptiSink->ppi->MouseInPointerEnabled)
    {
        PointerPostMouseFrame(Sink, Msg, Buttons, Button, Down, ExtraInfo);
    }
    else
    {
        PointerPostSinkMouse(Sink, Msg->message, MAKEWPARAM(Buttons, HIWORD(Msg->wParam)), Msg->pt, Msg->time,
                             ExtraInfo, &gMouseInputSource);
    }
    if (!(Buttons & POINTER_MOUSE_BUTTONS))
    {
        gMouseSink.Held = FALSE;
        gMouseSink.Promoted = FALSE;
    }

    if (Button && Down && Source)
    {
        IntSetLastInputProcess(ptiSink->ppi);
        Source = IntGetNonChildAncestor(Source);
        if (Source && !UserIsDesktopWindow(Source))
        {
            pti->TIF_flags |= TIF_ALLOWFOREGROUNDACTIVATE;
            UserRefObjectCo(Source, &Ref);
            co_IntMouseActivateWindow(Source);
            UserDerefObjectCo(Source);
        }
    }
    return TRUE;
}

BOOLEAN
FASTCALL
PointerHasFrame(
    _In_ PTHREADINFO pti,
    _In_ UINT32 PointerId)
{
    PPOINTER_FRAME Frame = pti->MessageQueue ? PointerFindFrame(pti->MessageQueue->PointerExtraInfo) : NULL;

    return Frame && PointerFindInFrame(Frame, PointerId);
}

/*
 * A window that delegates its input gets what the other thread passes on. When the beginning of a contact is not
 * among that, the end of it is a click of the mouse and no pointer message. Returns FALSE for such a message.
 */
BOOLEAN
FASTCALL
PointerSeenByWindow(
    _In_ PTHREADINFO pti,
    _In_ const MSG *Msg,
    _In_ LONG_PTR ExtraInfo,
    _In_ BOOLEAN Remove)
{
    UINT32 PointerId = GET_POINTERID_WPARAM(Msg->wParam);
    PPOINTER_ROUTE Route = PointerTouchRoute(PointerId);
    POINT Pt;

    ASSERT(UserIsEnteredExclusive());
    if (!Route || PointerId == POINTER_MOUSE_ID)
        return TRUE;
    if (Msg->message != WM_POINTERUP && Msg->message != WM_POINTERLEAVE)
    {
        if (Remove)
            Route->Seen = TRUE;
        return TRUE;
    }
    if (Route->Seen)
        return TRUE;

    if (!Remove)
        MsqRemovePassedMessage(pti, Msg, ExtraInfo);
    if (!Route->Clicked)
    {
        Route->Clicked = TRUE;
        Pt.x = GET_X_LPARAM(Msg->lParam);
        Pt.y = GET_Y_LPARAM(Msg->lParam);
        PointerSendMouse(Pt, MOUSEEVENTF_LEFTDOWN, 0, PointerId);
        PointerSendMouse(Pt, MOUSEEVENTF_LEFTUP, 0, PointerId);
    }
    return FALSE;
}

BOOL
FASTCALL
PointerGetInputTransform(
    _In_ UINT32 PointerId,
    _Out_ INPUT_TRANSFORM *Transform)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PPOINTER_FRAME Frame;

    ASSERT(UserIsEntered());
    Frame = (pti && pti->MessageQueue) ? PointerFindFrame(pti->MessageQueue->PointerExtraInfo) : NULL;
    if (!Frame || !PointerFindInFrame(Frame, PointerId))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!Frame->Mouse)
    {
        EngSetLastError(ERROR_NO_DATA);
        return FALSE;
    }
    C_ASSERT(sizeof(*Transform) == sizeof(Frame->Mouse->Transform));
    RtlCopyMemory(Transform, Frame->Mouse->Transform, sizeof(*Transform));
    return TRUE;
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

    if (PointerId == POINTER_MOUSE_ID)
    {
        PointerPromoteMouse(Wnd);
        return;
    }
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

    CopySize = PointerType == PT_TOUCH ? sizeof(POINTER_TOUCH_INFO) : sizeof(POINTER_INFO);
    CopySize = min(CopySize, EntrySize);

    Frame = (pti && pti->MessageQueue) ? PointerFindFrame(pti->MessageQueue->PointerExtraInfo) : NULL;
    if (!Frame || !PointerFindInFrame(Frame, PointerId))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!Frame->Mouse && PointerType != PT_POINTER && PointerType != PT_TOUCH)
    {
        EngSetLastError(ERROR_DATATYPE_MISMATCH);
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

static
LONG
PointerRawValue(
    _In_ const POINTER_TOUCH_INFO *Info,
    _In_ ULONG ContactId,
    _In_ ULONG UsagePage,
    _In_ ULONG Usage)
{
    if (UsagePage == HID_USAGE_PAGE_GENERIC)
    {
        switch (Usage)
        {
            case HID_USAGE_GENERIC_X:
                return Info->pointerInfo.ptPixelLocationRaw.x;
            case HID_USAGE_GENERIC_Y:
                return Info->pointerInfo.ptPixelLocationRaw.y;
        }
    }
    else if (UsagePage == HID_USAGE_PAGE_DIGITIZER)
    {
        switch (Usage)
        {
            case HID_USAGE_DIGITIZER_TIP_PRESSURE:
                return (Info->touchMask & TOUCH_MASK_PRESSURE) ? Info->pressure : 0;
            case HID_USAGE_DIGITIZER_IN_RANGE:
                return (Info->pointerInfo.pointerFlags & POINTER_FLAG_INRANGE) != 0;
            case HID_USAGE_DIGITIZER_AZIMUTH:
                return (Info->touchMask & TOUCH_MASK_ORIENTATION) ? Info->orientation : 0;
            case HID_USAGE_DIGITIZER_TIP_SWITCH:
                return (Info->pointerInfo.pointerFlags & POINTER_FLAG_INCONTACT) != 0;
            case HID_USAGE_DIGITIZER_WIDTH:
                return (Info->touchMask & TOUCH_MASK_CONTACTAREA) ? Info->rcContactRaw.right - Info->rcContactRaw.left : 0;
            case HID_USAGE_DIGITIZER_HEIGHT:
                return (Info->touchMask & TOUCH_MASK_CONTACTAREA) ? Info->rcContactRaw.bottom - Info->rcContactRaw.top : 0;
            case HID_USAGE_DIGITIZER_CONTACT_IDENTIFIER:
                return ContactId;
        }
    }
    return 0;
}

BOOL
FASTCALL
PointerGetRawData(
    _In_ UINT32 PointerId,
    _In_ UINT32 PropertiesCount,
    _In_reads_(PropertiesCount) const POINTER_DEVICE_PROPERTY *Properties,
    _Out_writes_(PropertiesCount) PLONG Values)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    POINTER_TOUCH_INFO *Info = NULL;
    PPOINTER_FRAME Frame;
    BOOL Success = TRUE;
    ULONG ContactId;
    UINT32 Index;

    ASSERT(UserIsEntered());
    Frame = (pti && pti->MessageQueue) ? PointerFindFrame(pti->MessageQueue->PointerExtraInfo) : NULL;
    if (Frame)
        Info = PointerFindInFrame(Frame, PointerId);
    if (!Info)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    ASSERT(Info >= Frame->Info && Info < Frame->Info + Frame->Count);
    ContactId = Frame->ContactIds[Info - Frame->Info];

    _SEH2_TRY
    {
        for (Index = 0; Index < PropertiesCount; Index++)
            Values[Index] = PointerRawValue(Info, ContactId, Properties[Index].usagePageId, Properties[Index].usageId);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        EngSetLastError(ERROR_NOACCESS);
        Success = FALSE;
    }
    _SEH2_END;

    return Success;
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

static
VOID
PointerCenterExtent(
    _In_ LONG First,
    _In_ LONG Last,
    _Out_ PLONG Low,
    _Out_ PLONG High)
{
    LONGLONG Extent = (LONGLONG)Last - First;
    LONG Half;

    if (Extent < 0)
        Extent = -Extent;
    Half = (LONG)(min(Extent, POINTER_EXTENT_MAX) / 2);
    *Low = -Half;
    *High = (Extent == 1) ? 1 : Half;
}

static
ULONG
PointerReportedOrientation(
    _In_ ULONG Orientation)
{
    return (Orientation == POINTER_ORIENTATION_MAX) ? POINTER_FULL_CIRCLE : Orientation;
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
            !PointerValidInjectedFlags(Contacts[Index].pointerInfo.pointerFlags) ||
            ((Contacts[Index].touchMask & TOUCH_MASK_ORIENTATION) &&
             Contacts[Index].orientation > POINTER_ORIENTATION_MAX))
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
        Frame[Index].TouchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION | TOUCH_MASK_PRESSURE;
        if (Contacts[Index].touchMask & TOUCH_MASK_CONTACTAREA)
        {
            const RECT *Area = &Contacts[Index].rcContact;
            PRECT Centered = &Frame[Index].ContactArea;

            PointerCenterExtent(Area->left, Area->right, &Centered->left, &Centered->right);
            PointerCenterExtent(Area->top, Area->bottom, &Centered->top, &Centered->bottom);
        }
        if (Contacts[Index].touchMask & TOUCH_MASK_ORIENTATION)
            Frame[Index].Orientation = PointerReportedOrientation(Contacts[Index].orientation);
        if (Contacts[Index].touchMask & TOUCH_MASK_PRESSURE)
            Frame[Index].Pressure = min(Contacts[Index].pressure, POINTER_PRESSURE_MAX);
    }
    PointerProcessTouchFrame(Injection->Source, Frame, Count);
    ExFreePoolWithTag(Frame, USERTAG_HIDDATA);
    return TRUE;
}
