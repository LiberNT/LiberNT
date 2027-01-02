/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Touch and synthetic pointer injection: the injection contexts of a process and the frames they inject
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* TODO: WM_POINTER input of a pen, which is promoted to the mouse until then, and the contact visualization of the feedback mode */
/* TODO: cancelling the active contacts on a display change */
/* FIXME: the last errors of refused frames, other than those the documentation names, stand in until measured */

#define W32K_TOUCH_NONE 0
#define W32K_TOUCH_HOVER 1
#define W32K_TOUCH_CONTACT 2
#define W32K_TOUCH_INVALID 0xFF

#define W32K_TOUCH_TIME_NONE 0
#define W32K_TOUCH_TIME_TICK 1
#define W32K_TOUCH_TIME_COUNTER 2

#define W32K_TOUCH_STATE_FLAGS \
    (POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_DOWN | POINTER_FLAG_UPDATE | POINTER_FLAG_UP)
#define W32K_TOUCH_ALLOWED_FLAGS \
    (W32K_TOUCH_STATE_FLAGS | POINTER_FLAG_NEW | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE | POINTER_FLAG_CANCELED)
#define W32K_TOUCH_MASKS (TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION | TOUCH_MASK_PRESSURE)
#define W32K_TOUCH_MAX_ORIENTATION 359
#define W32K_TOUCH_MAX_PRESSURE 1024

typedef struct _W32K_TOUCH_POINT
{
    UCHAR State;
    POINT Location;
} W32K_TOUCH_POINT;

typedef struct _W32K_TOUCH_INJECTION
{
    POINTER_INPUT_TYPE Type;
    ULONG MaxCount;
    ULONG Mode;
    ULONG ActiveCount;
    UCHAR TimeKind;
    BOOLEAN PrimaryDown;
    UINT32 PrimaryId;
    ULONGLONG LastTime;
    /* The contacts of touch input and room for one frame of them; a pen has neither */
    PW32K_TOUCH_SOURCE Source;
    PW32K_TOUCH_CONTACT Frame;
    W32K_TOUCH_POINT Points[ANYSIZE_ARRAY];
} W32K_TOUCH_INJECTION, *PW32K_TOUCH_INJECTION;

/* A device of CreateSyntheticPointerDevice: an injection context of its own, found by its handle in the process */
typedef struct _W32K_SYNTHETIC_POINTER
{
    struct _W32K_SYNTHETIC_POINTER *Next;
    HSYNTHETICPOINTERDEVICE Handle;
    ULONG Options;
    HMONITOR Monitor;
    ULONG DeviceWidth;
    ULONG DeviceHeight;
    PW32K_TOUCH_INJECTION Injection;
} W32K_SYNTHETIC_POINTER, *PW32K_SYNTHETIC_POINTER;

#define W32K_SYNTHETIC_OPTIONS (SDCO_PHYSICAL_SIZE | SDCO_TOUCHPAD_GESTURE_ONLY)
#define W32K_PEN_FLAGS (PEN_FLAG_BARREL | PEN_FLAG_INVERTED | PEN_FLAG_ERASER)
#define W32K_PEN_MASKS (PEN_MASK_PRESSURE | PEN_MASK_ROTATION | PEN_MASK_TILT_X | PEN_MASK_TILT_Y)
#define W32K_PEN_MAX_TILT 90

typedef struct _W32K_TOUCH_PROMOTION
{
    POINT Location;
    BOOLEAN Move;
    DWORD Buttons;
} W32K_TOUCH_PROMOTION;

#define W32K_TOUCH_MAX_PROMOTIONS 2

C_ASSERT(MAX_TOUCH_COUNT <= MAXUSHORT);

static
UCHAR
W32kNextTouchState(
    _In_ UCHAR State,
    _In_ POINTER_FLAGS Flags)
{
    ASSERT(State == W32K_TOUCH_NONE || State == W32K_TOUCH_HOVER || State == W32K_TOUCH_CONTACT);

    if (Flags & POINTER_FLAG_CANCELED)
    {
        if ((Flags & (POINTER_FLAG_UP | POINTER_FLAG_UPDATE)) == 0 || State == W32K_TOUCH_NONE)
            return W32K_TOUCH_INVALID;
        return W32K_TOUCH_NONE;
    }

    switch (Flags & W32K_TOUCH_STATE_FLAGS)
    {
        case POINTER_FLAG_INRANGE | POINTER_FLAG_UPDATE:
            return State != W32K_TOUCH_CONTACT ? W32K_TOUCH_HOVER : W32K_TOUCH_INVALID;
        case POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_DOWN:
            return State != W32K_TOUCH_CONTACT ? W32K_TOUCH_CONTACT : W32K_TOUCH_INVALID;
        case POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_UPDATE:
            return State == W32K_TOUCH_CONTACT ? W32K_TOUCH_CONTACT : W32K_TOUCH_INVALID;
        case POINTER_FLAG_INRANGE | POINTER_FLAG_UP:
            return State == W32K_TOUCH_CONTACT ? W32K_TOUCH_HOVER : W32K_TOUCH_INVALID;
        case POINTER_FLAG_UPDATE:
            return State == W32K_TOUCH_HOVER ? W32K_TOUCH_NONE : W32K_TOUCH_INVALID;
        case POINTER_FLAG_UP:
            return State == W32K_TOUCH_CONTACT ? W32K_TOUCH_NONE : W32K_TOUCH_INVALID;
        default:
            return W32K_TOUCH_INVALID;
    }
}

/* Low-level hooks run while promoted input is delivered, so nothing of the injection is read after it */
static
VOID
W32kCancelTouchInjection(
    _Inout_ PW32K_TOUCH_INJECTION Injection)
{
    BOOLEAN PrimaryDown = Injection->PrimaryDown;
    POINT Location = { 0, 0 };
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    if (PrimaryDown)
    {
        ASSERT(Injection->PrimaryId < Injection->MaxCount);
        Location = Injection->Points[Injection->PrimaryId].Location;
    }
    for (Index = 0; Index < Injection->MaxCount; Index++)
        Injection->Points[Index].State = W32K_TOUCH_NONE;
    Injection->ActiveCount = 0;
    Injection->PrimaryDown = FALSE;
    Injection->TimeKind = W32K_TOUCH_TIME_NONE;

    if (PrimaryDown)
        W32kPromotedTouchEvent(Location, FALSE, MOUSEEVENTF_LEFTUP, 0, W32kGetTickCount(), W32K_TOUCH_PROMOTED_EXTRA_INFO);
    else if (Injection->Source != NULL)
        W32kEndTouchContacts(Injection->Source);
}

static
VOID
W32kFreeInjection(
    _In_ _Post_invalid_ PW32K_TOUCH_INJECTION Injection)
{
    ASSERT(W32kIsUserLockedExclusive());

    ASSERT((Injection->Source != NULL) == (Injection->Frame != NULL));
    if (Injection->Source != NULL)
    {
        W32kDestroyTouchSource(Injection->Source);
        ExFreePoolWithTag(Injection->Frame, W32K_TAG_FULL);
    }
    ExFreePoolWithTag(Injection, W32K_TAG_FULL);
}

/* FIXME: a promoted button still down when the process exits stays down */
VOID
W32kFreeTouchInjection(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    PW32K_SYNTHETIC_POINTER Device;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    while (FullProcess->SyntheticPointers != NULL)
    {
        Device = FullProcess->SyntheticPointers;
        FullProcess->SyntheticPointers = Device->Next;
        W32kFreeInjection(Device->Injection);
        ExFreePoolWithTag(Device, W32K_TAG_FULL);
    }
    if (FullProcess->TouchInjection == NULL)
        return;
    W32kFreeInjection(FullProcess->TouchInjection);
    FullProcess->TouchInjection = NULL;
}

static
BOOLEAN
W32kValidFeedbackMode(
    _In_ ULONG Mode)
{
    C_ASSERT(TOUCH_FEEDBACK_DEFAULT == POINTER_FEEDBACK_DEFAULT);
    C_ASSERT(TOUCH_FEEDBACK_INDIRECT == POINTER_FEEDBACK_INDIRECT);
    C_ASSERT(TOUCH_FEEDBACK_NONE == POINTER_FEEDBACK_NONE);

    return Mode == POINTER_FEEDBACK_DEFAULT || Mode == POINTER_FEEDBACK_INDIRECT || Mode == POINTER_FEEDBACK_NONE;
}

static
PW32K_TOUCH_INJECTION
W32kAllocTouchInjection(
    _In_ POINTER_INPUT_TYPE Type,
    _In_ ULONG MaxCount,
    _In_ ULONG Mode)
{
    PW32K_TOUCH_INJECTION Injection;

    ASSERT(MaxCount != 0 && MaxCount <= MAX_TOUCH_COUNT);
    ASSERT(W32kValidFeedbackMode(Mode));

    Injection = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(W32K_TOUCH_INJECTION, Points[MaxCount]), W32K_TAG_FULL);
    if (Injection == NULL)
        return NULL;
    Injection->Type = Type;
    Injection->MaxCount = MaxCount;
    Injection->Mode = Mode;
    if (Type != PT_TOUCH)
        return Injection;
    Injection->Source = W32kCreateTouchSource(MaxCount, IMO_INJECTED);
    Injection->Frame = ExAllocatePoolZero(PagedPool, MaxCount * sizeof(*Injection->Frame), W32K_TAG_FULL);
    if (Injection->Source == NULL || Injection->Frame == NULL)
    {
        if (Injection->Frame != NULL)
            ExFreePoolWithTag(Injection->Frame, W32K_TAG_FULL);
        if (Injection->Source != NULL)
            ExFreePoolWithTag(Injection->Source, W32K_TAG_FULL);
        ExFreePoolWithTag(Injection, W32K_TAG_FULL);
        return NULL;
    }
    return Injection;
}

/* FIXME: whether initializing again keeps the active contacts stands in until measured; they are cancelled */
BOOL
NTAPI
NtUserInitializeTouchInjection(
    _In_ UINT32 MaxCount,
    _In_ DWORD Mode)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_TOUCH_INJECTION Injection;
    PW32K_TOUCH_INJECTION Previous;

    PAGED_CODE();

    if (MaxCount == 0 || MaxCount > MAX_TOUCH_COUNT || !W32kValidFeedbackMode(Mode))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Injection = W32kAllocTouchInjection(PT_TOUCH, MaxCount, Mode);
    if (Injection == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    if (FullProcess == NULL)
    {
        W32kFreeInjection(Injection);
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Previous = FullProcess->TouchInjection;
    FullProcess->TouchInjection = Injection;
    if (Previous != NULL)
    {
        W32kCancelTouchInjection(Previous);
        W32kFreeInjection(Previous);
    }
    W32kLeaveUser();
    return TRUE;
}

static
ULONG
W32kCheckTouchTime(
    _In_ PW32K_TOUCH_INJECTION Injection,
    _In_ const POINTER_INFO *First,
    _Out_ PUCHAR TimeKind,
    _Out_ PULONGLONG Time)
{
    LARGE_INTEGER Frequency;
    LARGE_INTEGER Counter;
    ULONGLONG Elapsed;

    *TimeKind = W32K_TOUCH_TIME_NONE;
    *Time = 0;

    if (First->dwTime != 0 && First->PerformanceCount != 0)
        return ERROR_INVALID_PARAMETER;

    if (First->dwTime != 0)
    {
        *TimeKind = W32K_TOUCH_TIME_TICK;
        *Time = First->dwTime;
    }
    else if (First->PerformanceCount != 0)
    {
        *TimeKind = W32K_TOUCH_TIME_COUNTER;
        *Time = First->PerformanceCount;
    }

    if (Injection->ActiveCount != 0 && Injection->TimeKind != W32K_TOUCH_TIME_NONE && *TimeKind != Injection->TimeKind)
        return ERROR_INVALID_PARAMETER;

    if (*TimeKind == W32K_TOUCH_TIME_TICK)
    {
        if ((LONG)(First->dwTime - W32kGetTickCount()) > 0)
            return ERROR_INVALID_PARAMETER;
        if (Injection->TimeKind == W32K_TOUCH_TIME_TICK && (LONG)(First->dwTime - (DWORD)Injection->LastTime) < 1)
            return ERROR_NOT_READY;
    }
    else if (*TimeKind == W32K_TOUCH_TIME_COUNTER)
    {
        Counter = KeQueryPerformanceCounter(&Frequency);
        ASSERT(Frequency.QuadPart > 0);
        if (First->PerformanceCount > (ULONGLONG)Counter.QuadPart)
            return ERROR_INVALID_PARAMETER;
        if (Injection->TimeKind == W32K_TOUCH_TIME_COUNTER)
        {
            if (First->PerformanceCount <= Injection->LastTime)
                return ERROR_NOT_READY;
            Elapsed = First->PerformanceCount - Injection->LastTime;
            if (Elapsed < (ULONGLONG)Frequency.QuadPart / 10000)
                return ERROR_NOT_READY;
        }
    }
    return ERROR_SUCCESS;
}

static
ULONG
W32kCheckTouchFrame(
    _In_ PW32K_TOUCH_INJECTION Injection,
    _In_reads_(Count) const POINTER_TOUCH_INFO *Contacts,
    _In_ UINT32 Count,
    _Out_writes_(Count) PUCHAR NextStates)
{
    const POINTER_INFO *Info;
    RECT Desktop;
    UINT32 Index;
    UINT32 Other;

    ASSERT(Count != 0);
    ASSERT(Count <= Injection->MaxCount);

    Desktop.left = W32kGetSystemMetric(SM_XVIRTUALSCREEN);
    Desktop.top = W32kGetSystemMetric(SM_YVIRTUALSCREEN);
    Desktop.right = Desktop.left + W32kGetSystemMetric(SM_CXVIRTUALSCREEN);
    Desktop.bottom = Desktop.top + W32kGetSystemMetric(SM_CYVIRTUALSCREEN);

    for (Index = 0; Index < Count; Index++)
    {
        Info = &Contacts[Index].pointerInfo;
        if (Info->pointerType != Injection->Type || Info->pointerId >= Injection->MaxCount ||
            (Info->pointerFlags & ~W32K_TOUCH_ALLOWED_FLAGS) != 0)
            return ERROR_INVALID_PARAMETER;
        if (Info->ptPixelLocation.x < Desktop.left || Info->ptPixelLocation.x >= Desktop.right ||
            Info->ptPixelLocation.y < Desktop.top || Info->ptPixelLocation.y >= Desktop.bottom)
            return ERROR_INVALID_PARAMETER;
        if ((Contacts[Index].touchMask & ~W32K_TOUCH_MASKS) != 0 ||
            ((Contacts[Index].touchMask & TOUCH_MASK_ORIENTATION) && Contacts[Index].orientation > W32K_TOUCH_MAX_ORIENTATION))
            return ERROR_INVALID_PARAMETER;
        for (Other = 0; Other < Index; Other++)
        {
            if (Contacts[Other].pointerInfo.pointerId == Info->pointerId)
                return ERROR_INVALID_PARAMETER;
        }

        NextStates[Index] = W32kNextTouchState(Injection->Points[Info->pointerId].State, Info->pointerFlags);
        if (NextStates[Index] == W32K_TOUCH_INVALID)
            return ERROR_INVALID_PARAMETER;
    }
    return ERROR_SUCCESS;
}

static
BOOLEAN
W32kTouchUpMoved(
    _In_ PW32K_TOUCH_INJECTION Injection,
    _In_reads_(Count) const POINTER_TOUCH_INFO *Contacts,
    _In_ UINT32 Count)
{
    const POINTER_INFO *Info;
    UINT32 Index;

    for (Index = 0; Index < Count; Index++)
    {
        Info = &Contacts[Index].pointerInfo;
        ASSERT(Info->pointerId < Injection->MaxCount);
        if ((Info->pointerFlags & (POINTER_FLAG_UP | POINTER_FLAG_CANCELED)) == POINTER_FLAG_UP &&
            (Info->ptPixelLocation.x != Injection->Points[Info->pointerId].Location.x ||
             Info->ptPixelLocation.y != Injection->Points[Info->pointerId].Location.y))
            return TRUE;
    }
    return FALSE;
}

static
VOID
W32kAddTouchPromotion(
    _Inout_updates_(W32K_TOUCH_MAX_PROMOTIONS) W32K_TOUCH_PROMOTION *Promotions,
    _Inout_ PULONG PromotionCount,
    _In_ POINT Location,
    _In_ BOOLEAN Move,
    _In_ DWORD Buttons)
{
    ASSERT(*PromotionCount < W32K_TOUCH_MAX_PROMOTIONS);

    Promotions[*PromotionCount].Location = Location;
    Promotions[*PromotionCount].Move = Move;
    Promotions[*PromotionCount].Buttons = Buttons;
    (*PromotionCount)++;
}

static
VOID
W32kApplyTouchFrame(
    _Inout_ PW32K_TOUCH_INJECTION Injection,
    _In_reads_(Count) const POINTER_TOUCH_INFO *Contacts,
    _In_ UINT32 Count,
    _In_reads_(Count) const UCHAR *NextStates,
    _Out_writes_(W32K_TOUCH_MAX_PROMOTIONS) W32K_TOUCH_PROMOTION *Promotions,
    _Out_ PULONG PromotionCount)
{
    const POINTER_INFO *Info;
    W32K_TOUCH_POINT *Point;
    BOOLEAN WasDown = Injection->PrimaryDown;
    UINT32 Index;

    ASSERT(W32kIsUserLockedExclusive());

    *PromotionCount = 0;

    for (Index = 0; Index < Count; Index++)
    {
        Info = &Contacts[Index].pointerInfo;
        Point = &Injection->Points[Info->pointerId];
        ASSERT(NextStates[Index] != W32K_TOUCH_INVALID);

        if (Point->State == W32K_TOUCH_NONE && NextStates[Index] != W32K_TOUCH_NONE)
            Injection->ActiveCount++;
        else if (Point->State != W32K_TOUCH_NONE && NextStates[Index] == W32K_TOUCH_NONE)
        {
            ASSERT(Injection->ActiveCount > 0);
            Injection->ActiveCount--;
        }
        ASSERT(Injection->ActiveCount <= Injection->MaxCount);

        if (WasDown && Injection->PrimaryDown && Injection->PrimaryId == Info->pointerId)
        {
            if (NextStates[Index] == W32K_TOUCH_CONTACT)
            {
                W32kAddTouchPromotion(Promotions, PromotionCount, Info->ptPixelLocation, TRUE, 0);
            }
            else
            {
                W32kAddTouchPromotion(Promotions, PromotionCount, Point->Location, FALSE, MOUSEEVENTF_LEFTUP);
                Injection->PrimaryDown = FALSE;
            }
        }
    }

    for (Index = 0; Index < Count; Index++)
    {
        Info = &Contacts[Index].pointerInfo;
        Point = &Injection->Points[Info->pointerId];

        if (!Injection->PrimaryDown && (Info->pointerFlags & POINTER_FLAG_PRIMARY) &&
            Point->State != W32K_TOUCH_CONTACT && NextStates[Index] == W32K_TOUCH_CONTACT)
        {
            W32kAddTouchPromotion(Promotions, PromotionCount, Info->ptPixelLocation, TRUE, MOUSEEVENTF_LEFTDOWN);
            Injection->PrimaryDown = TRUE;
            Injection->PrimaryId = Info->pointerId;
        }
    }

    for (Index = 0; Index < Count; Index++)
    {
        Info = &Contacts[Index].pointerInfo;
        Point = &Injection->Points[Info->pointerId];

        Point->State = NextStates[Index];
        if (!(Info->pointerFlags & POINTER_FLAG_UP))
            Point->Location = Info->ptPixelLocation;
    }
}

/* A contact that a frame leaves out has ended */
static
VOID
W32kApplyTouchContacts(
    _Inout_ PW32K_TOUCH_INJECTION Injection,
    _In_reads_(Count) const POINTER_TOUCH_INFO *Contacts,
    _In_ UINT32 Count,
    _In_reads_(Count) const UCHAR *NextStates)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_TOUCH_CONTACT Frame = Injection->Frame;
    const POINTER_TOUCH_INFO *Info;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Injection->Source != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Count <= Injection->MaxCount);

    for (Index = 0; Index < Injection->MaxCount; Index++)
        Injection->Points[Index].State = W32K_TOUCH_NONE;
    Injection->ActiveCount = 0;
    for (Index = 0; Index < Count; Index++)
    {
        Info = &Contacts[Index];
        ASSERT(Info->pointerInfo.pointerId < Injection->MaxCount);
        ASSERT(NextStates[Index] != W32K_TOUCH_INVALID);
        Injection->Points[Info->pointerInfo.pointerId].State = NextStates[Index];
        Injection->Points[Info->pointerInfo.pointerId].Location = Info->pointerInfo.ptPixelLocation;
        if (NextStates[Index] != W32K_TOUCH_NONE)
            Injection->ActiveCount++;

        Frame[Index].ContactId = Info->pointerInfo.pointerId;
        Frame[Index].Point = Info->pointerInfo.ptPixelLocation;
        Frame[Index].InContact = NextStates[Index] == W32K_TOUCH_CONTACT;
        Frame[Index].Confidence = TRUE;
        Frame[Index].Mask = Info->touchMask;
        Frame[Index].Area = Info->rcContact;
        Frame[Index].Orientation = Info->orientation;
        Frame[Index].Pressure = Info->pressure;
    }
    W32kProcessTouchFrame(Injection->Source, W32Thread != NULL ? W32Thread->Desktop : W32kGetInputDesktop(), Frame, Count);
}

/* One frame of an injection context: checked whole, then applied and promoted; a refused frame changes nothing */
static
ULONG
W32kInjectTouchFrame(
    _Inout_ PW32K_TOUCH_INJECTION Injection,
    _In_reads_(Count) const POINTER_TOUCH_INFO *Contacts,
    _In_ UINT32 Count)
{
    UCHAR NextStates[MAX_TOUCH_COUNT];
    W32K_TOUCH_PROMOTION Promotions[W32K_TOUCH_MAX_PROMOTIONS];
    ULONG PromotionCount = 0;
    ULONGLONG FrameTime;
    UCHAR TimeKind;
    ULONG Index;
    ULONG Error;
    DWORD Time;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Count != 0 && Count <= Injection->MaxCount);

    Error = W32kCheckTouchTime(Injection, &Contacts[0].pointerInfo, &TimeKind, &FrameTime);
    if (Error == ERROR_SUCCESS)
        Error = W32kCheckTouchFrame(Injection, Contacts, Count, NextStates);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (W32kTouchUpMoved(Injection, Contacts, Count))
    {
        W32kCancelTouchInjection(Injection);
        return ERROR_INVALID_PARAMETER;
    }

    W32kSetCursorSuppressed(TRUE);
    W32kRefreshScreenPointer(FALSE);
    if (Injection->Source != NULL)
        W32kApplyTouchContacts(Injection, Contacts, Count, NextStates);
    else
        W32kApplyTouchFrame(Injection, Contacts, Count, NextStates, Promotions, &PromotionCount);
    if (Injection->ActiveCount == 0)
    {
        Injection->TimeKind = W32K_TOUCH_TIME_NONE;
    }
    else if (TimeKind != W32K_TOUCH_TIME_NONE)
    {
        Injection->TimeKind = TimeKind;
        Injection->LastTime = FrameTime;
    }

    Time = TimeKind == W32K_TOUCH_TIME_TICK ? (DWORD)FrameTime : W32kGetTickCount();
    for (Index = 0; Index < PromotionCount; Index++)
        W32kPromotedTouchEvent(Promotions[Index].Location, Promotions[Index].Move, Promotions[Index].Buttons, 0, Time,
                               W32K_TOUCH_PROMOTED_EXTRA_INFO);
    return ERROR_SUCCESS;
}

BOOL
NTAPI
NtUserInjectTouchInput(
    _In_ UINT32 Count,
    _In_reads_(Count) const POINTER_TOUCH_INFO *UserContacts)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_TOUCH_INJECTION Injection;
    POINTER_TOUCH_INFO *Contacts;
    ULONG Error;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Count == 0 || Count > MAX_TOUCH_COUNT || UserContacts == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Contacts = ExAllocatePoolZero(PagedPool, (SIZE_T)Count * sizeof(*Contacts), W32K_TAG_FULL);
    if (Contacts == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserContacts, (SIZE_T)Count * sizeof(*UserContacts), sizeof(ULONG));
        RtlCopyMemory(Contacts, UserContacts, (SIZE_T)Count * sizeof(*Contacts));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Contacts, W32K_TAG_FULL);
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();

    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    Injection = FullProcess != NULL ? FullProcess->TouchInjection : NULL;
    if (Injection == NULL)
    {
        Error = ERROR_ACCESS_DENIED;
    }
    else if (Count > Injection->MaxCount)
    {
        Error = ERROR_INVALID_PARAMETER;
    }
    else
    {
        Error = W32kInjectTouchFrame(Injection, Contacts, Count);
    }

    W32kLeaveUser();
    ExFreePoolWithTag(Contacts, W32K_TAG_FULL);

    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

static
PW32K_SYNTHETIC_POINTER
W32kFindSyntheticPointer(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_opt_ HSYNTHETICPOINTERDEVICE Handle,
    _Out_opt_ PW32K_SYNTHETIC_POINTER **Slot)
{
    PW32K_SYNTHETIC_POINTER *Link;

    ASSERT(W32kIsUserLocked());

    for (Link = &FullProcess->SyntheticPointers; *Link != NULL; Link = &(*Link)->Next)
    {
        ASSERT((*Link)->Injection != NULL);
        if ((*Link)->Handle != Handle || Handle == NULL)
            continue;
        if (Slot != NULL)
            *Slot = Link;
        return *Link;
    }
    return NULL;
}

/* FIXME: the last errors of refused devices stand in until measured */
static
ULONG
W32kCheckSyntheticParams(
    _In_ const SYNTHETIC_DEVICE_CREATION_PARAMS *Params)
{
    if ((Params->options & ~W32K_SYNTHETIC_OPTIONS) != 0 || !W32kValidFeedbackMode(Params->feedbackMode))
        return ERROR_INVALID_PARAMETER;
    if ((Params->options & SDCO_PHYSICAL_SIZE) && (Params->deviceWidth == 0 || Params->deviceHeight == 0))
        return ERROR_INVALID_PARAMETER;
    switch (Params->pointerType)
    {
        case PT_TOUCH:
            if (Params->maxCount == 0 || Params->maxCount > MAX_TOUCH_COUNT || (Params->options & SDCO_TOUCHPAD_GESTURE_ONLY))
                return ERROR_INVALID_PARAMETER;
            return ERROR_SUCCESS;
        case PT_PEN:
            if (Params->maxCount != 1 || (Params->options & SDCO_TOUCHPAD_GESTURE_ONLY))
                return ERROR_INVALID_PARAMETER;
            return ERROR_SUCCESS;
        case PT_TOUCHPAD:
            /* TODO: touchpad contacts; a touchpad device takes the actions of InjectTouchpadAction only */
            if (!(Params->options & SDCO_TOUCHPAD_GESTURE_ONLY) || Params->maxCount > MAX_TOUCH_COUNT)
                return ERROR_INVALID_PARAMETER;
            return ERROR_SUCCESS;
        default:
            return ERROR_INVALID_PARAMETER;
    }
}

/* CreateSyntheticPointerDevice and CreateSyntheticPointerDevice2: a device of the calling process */
HSYNTHETICPOINTERDEVICE
APIENTRY
NtUserCreateSyntheticPointerDevice2(
    _In_ const SYNTHETIC_DEVICE_CREATION_PARAMS *UserParams,
    _In_opt_ PVOID Reserved)
{
    SYNTHETIC_DEVICE_CREATION_PARAMS Params;
    PW32K_SYNTHETIC_POINTER Device;
    PW32K_FULL_PROCESS FullProcess;
    HSYNTHETICPOINTERDEVICE Handle = NULL;
    ULONG Error;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Reserved);
    if (UserParams == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserParams, sizeof(*UserParams), sizeof(ULONG));
        Params = *UserParams;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return NULL);
    }
    _SEH2_END;
    Error = W32kCheckSyntheticParams(&Params);
    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return NULL;
    }

    Device = ExAllocatePoolZero(PagedPool, sizeof(*Device), W32K_TAG_FULL);
    if (Device != NULL)
        Device->Injection = W32kAllocTouchInjection(Params.pointerType, max(Params.maxCount, 1), Params.feedbackMode);
    if (Device == NULL || Device->Injection == NULL)
    {
        if (Device != NULL)
            ExFreePoolWithTag(Device, W32K_TAG_FULL);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Device->Options = Params.options;
    Device->Monitor = Params.hMonitor;
    Device->DeviceWidth = Params.deviceWidth;
    Device->DeviceHeight = Params.deviceHeight;

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    if (FullProcess == NULL)
        Error = ERROR_ACCESS_DENIED;
    else if (Params.hMonitor != NULL && W32kValidateUserHandle(Params.hMonitor, W32kUserMonitor) == NULL)
        Error = ERROR_INVALID_MONITOR_HANDLE;
    if (Error == ERROR_SUCCESS)
    {
        /* TODO: points relative to the monitor of the device and to its physical size */
        do
        {
            FullProcess->SyntheticPointerSerial++;
            Handle = (HSYNTHETICPOINTERDEVICE)(ULONG_PTR)(FullProcess->SyntheticPointerSerial << 2);
        } while (Handle == NULL || W32kFindSyntheticPointer(FullProcess, Handle, NULL) != NULL);
        Device->Handle = Handle;
        Device->Next = FullProcess->SyntheticPointers;
        FullProcess->SyntheticPointers = Device;
        Device = NULL;
    }
    W32kLeaveUser();
    if (Device != NULL)
    {
        ExFreePoolWithTag(Device->Injection, W32K_TAG_FULL);
        ExFreePoolWithTag(Device, W32K_TAG_FULL);
        W32kSetLastError(Error);
        return NULL;
    }
    return Handle;
}

/* RemoveInjectionDevice and DestroySyntheticPointerDevice: the contacts of the device end with it */
BOOL
APIENTRY
NtUserRemoveInjectionDevice(
    _In_ HSYNTHETICPOINTERDEVICE Handle)
{
    PW32K_SYNTHETIC_POINTER *Slot;
    PW32K_SYNTHETIC_POINTER Device;
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    Device = FullProcess != NULL ? W32kFindSyntheticPointer(FullProcess, Handle, &Slot) : NULL;
    if (Device == NULL)
    {
        /* The same service removes the HID collections of the injection services */
        if (W32kRemoveRawInjection(Handle))
        {
            W32kLeaveUser();
            return TRUE;
        }
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    *Slot = Device->Next;
    W32kCancelTouchInjection(Device->Injection);
    W32kFreeInjection(Device->Injection);
    W32kLeaveUser();
    ExFreePoolWithTag(Device, W32K_TAG_FULL);
    return TRUE;
}

/* A pen contact goes through the touch state machine: same flags, same promotion of its contact to the left button */
static
ULONG
W32kPenToContact(
    _In_ const POINTER_PEN_INFO *Pen,
    _Out_ POINTER_TOUCH_INFO *Contact)
{
    if ((Pen->penFlags & ~W32K_PEN_FLAGS) != 0 || (Pen->penMask & ~W32K_PEN_MASKS) != 0)
        return ERROR_INVALID_PARAMETER;
    if (((Pen->penMask & PEN_MASK_PRESSURE) && Pen->pressure > W32K_TOUCH_MAX_PRESSURE) ||
        ((Pen->penMask & PEN_MASK_ROTATION) && Pen->rotation > W32K_TOUCH_MAX_ORIENTATION) ||
        ((Pen->penMask & PEN_MASK_TILT_X) && (Pen->tiltX < -W32K_PEN_MAX_TILT || Pen->tiltX > W32K_PEN_MAX_TILT)) ||
        ((Pen->penMask & PEN_MASK_TILT_Y) && (Pen->tiltY < -W32K_PEN_MAX_TILT || Pen->tiltY > W32K_PEN_MAX_TILT)))
        return ERROR_INVALID_PARAMETER;
    RtlZeroMemory(Contact, sizeof(*Contact));
    Contact->pointerInfo = Pen->pointerInfo;
    /* FIXME: the barrel and eraser buttons are not promoted to the mouse until measured */
    return ERROR_SUCCESS;
}

/* InjectSyntheticPointerInput and InjectPointerInput */
BOOL
APIENTRY
NtUserInjectPointerInput(
    _In_ HSYNTHETICPOINTERDEVICE Handle,
    _In_reads_(Count) const POINTER_TYPE_INFO *UserInfo,
    _In_ UINT32 Count)
{
    PW32K_SYNTHETIC_POINTER Device;
    PW32K_FULL_PROCESS FullProcess;
    POINTER_TOUCH_INFO *Contacts;
    POINTER_TYPE_INFO *Info;
    POINTER_INPUT_TYPE Type;
    ULONG Error = ERROR_SUCCESS;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT32 Index;

    PAGED_CODE();

    if (Count == 0 || Count > MAX_TOUCH_COUNT || UserInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Info = ExAllocatePoolZero(PagedPool, (SIZE_T)Count * (sizeof(*Info) + sizeof(*Contacts)), W32K_TAG_FULL);
    if (Info == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Contacts = (POINTER_TOUCH_INFO *)(Info + Count);
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserInfo, (SIZE_T)Count * sizeof(*UserInfo), sizeof(ULONG));
        RtlCopyMemory(Info, UserInfo, (SIZE_T)Count * sizeof(*Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Info, W32K_TAG_FULL);
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Type = Info[0].type;
    for (Index = 0; Index < Count && Error == ERROR_SUCCESS; Index++)
    {
        if (Info[Index].type != Type)
            Error = ERROR_INVALID_PARAMETER;
        else if (Type == PT_TOUCH)
            Contacts[Index] = Info[Index].touchInfo;
        else if (Type == PT_PEN)
            Error = W32kPenToContact(&Info[Index].penInfo, &Contacts[Index]);
        else
            Error = ERROR_INVALID_PARAMETER;
    }

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    Device = FullProcess != NULL ? W32kFindSyntheticPointer(FullProcess, Handle, NULL) : NULL;
    if (Device == NULL)
        Error = ERROR_INVALID_HANDLE;
    else if (Error == ERROR_SUCCESS &&
             (Device->Injection->Type != Type || (Device->Options & SDCO_TOUCHPAD_GESTURE_ONLY) || Count > Device->Injection->MaxCount))
        Error = ERROR_INVALID_PARAMETER;
    if (Error == ERROR_SUCCESS)
        Error = W32kInjectTouchFrame(Device->Injection, Contacts, Count);
    W32kLeaveUser();
    ExFreePoolWithTag(Info, W32K_TAG_FULL);

    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

BOOL
APIENTRY
NtUserInjectTouchpadAction(
    _In_ HSYNTHETICPOINTERDEVICE Handle,
    _In_ TOUCHPAD_ACTION Action)
{
    PW32K_SYNTHETIC_POINTER Device;
    PW32K_FULL_PROCESS FullProcess;
    ULONG Error = ERROR_SUCCESS;

    PAGED_CODE();

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    Device = FullProcess != NULL ? W32kFindSyntheticPointer(FullProcess, Handle, NULL) : NULL;
    if (Device == NULL)
        Error = ERROR_INVALID_HANDLE;
    else if (!(Device->Options & SDCO_TOUCHPAD_GESTURE_ONLY) || (ULONG)Action > TA_INERTIA_END)
        Error = ERROR_INVALID_PARAMETER;
    /* TODO: the shell gestures of the touchpad actions; an accepted action changes nothing until they are written */
    W32kLeaveUser();
    if (Error != ERROR_SUCCESS)
    {
        W32kSetLastError(Error);
        return FALSE;
    }
    return TRUE;
}
