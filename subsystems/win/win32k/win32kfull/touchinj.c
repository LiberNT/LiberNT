/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Touch injection: the injection context of a process and the frames it injects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* TODO: WM_POINTER input and the contact visualization of the feedback mode; the primary contact is promoted to the mouse until then */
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
    ULONG MaxCount;
    ULONG Mode;
    ULONG ActiveCount;
    UCHAR TimeKind;
    BOOLEAN PrimaryDown;
    UINT32 PrimaryId;
    ULONGLONG LastTime;
    W32K_TOUCH_POINT Points[ANYSIZE_ARRAY];
} W32K_TOUCH_INJECTION, *PW32K_TOUCH_INJECTION;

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
        W32kPromotedTouchEvent(Location, FALSE, MOUSEEVENTF_LEFTUP, W32kGetTickCount());
}

/* FIXME: a promoted button still down when the process exits stays down */
VOID
W32kFreeTouchInjection(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (FullProcess->TouchInjection == NULL)
        return;
    ExFreePoolWithTag(FullProcess->TouchInjection, W32K_TAG_FULL);
    FullProcess->TouchInjection = NULL;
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
    SIZE_T Size;

    PAGED_CODE();

    if (MaxCount == 0 || MaxCount > MAX_TOUCH_COUNT ||
        (Mode != TOUCH_FEEDBACK_DEFAULT && Mode != TOUCH_FEEDBACK_INDIRECT && Mode != TOUCH_FEEDBACK_NONE))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Size = FIELD_OFFSET(W32K_TOUCH_INJECTION, Points[MaxCount]);
    Injection = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_FULL);
    if (Injection == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Injection->MaxCount = MaxCount;
    Injection->Mode = Mode;

    W32kEnterUserExclusive();
    FullProcess = W32kFullProcess(W32kGetCurrentProcess());
    if (FullProcess == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Injection, W32K_TAG_FULL);
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Previous = FullProcess->TouchInjection;
    FullProcess->TouchInjection = Injection;
    if (Previous != NULL)
    {
        W32kCancelTouchInjection(Previous);
        ExFreePoolWithTag(Previous, W32K_TAG_FULL);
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
        if (Info->pointerType != PT_TOUCH || Info->pointerId >= Injection->MaxCount ||
            (Info->pointerFlags & ~W32K_TOUCH_ALLOWED_FLAGS) != 0)
            return ERROR_INVALID_PARAMETER;
        if (Info->ptPixelLocation.x < Desktop.left || Info->ptPixelLocation.x >= Desktop.right ||
            Info->ptPixelLocation.y < Desktop.top || Info->ptPixelLocation.y >= Desktop.bottom)
            return ERROR_INVALID_PARAMETER;
        if ((Contacts[Index].touchMask & ~W32K_TOUCH_MASKS) != 0 ||
            ((Contacts[Index].touchMask & TOUCH_MASK_ORIENTATION) && Contacts[Index].orientation > W32K_TOUCH_MAX_ORIENTATION) ||
            ((Contacts[Index].touchMask & TOUCH_MASK_PRESSURE) && Contacts[Index].pressure > W32K_TOUCH_MAX_PRESSURE))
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

BOOL
NTAPI
NtUserInjectTouchInput(
    _In_ UINT32 Count,
    _In_reads_(Count) const POINTER_TOUCH_INFO *UserContacts)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_TOUCH_INJECTION Injection;
    POINTER_TOUCH_INFO *Contacts;
    UCHAR NextStates[MAX_TOUCH_COUNT];
    W32K_TOUCH_PROMOTION Promotions[W32K_TOUCH_MAX_PROMOTIONS];
    ULONG PromotionCount = 0;
    ULONG Index;
    DWORD Time;
    ULONGLONG FrameTime;
    UCHAR TimeKind;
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
    if (Injection == NULL || Count > Injection->MaxCount)
    {
        Error = ERROR_INVALID_PARAMETER;
    }
    else
    {
        Error = W32kCheckTouchTime(Injection, &Contacts[0].pointerInfo, &TimeKind, &FrameTime);
        if (Error == ERROR_SUCCESS)
            Error = W32kCheckTouchFrame(Injection, Contacts, Count, NextStates);
        if (Error == ERROR_SUCCESS && W32kTouchUpMoved(Injection, Contacts, Count))
        {
            W32kCancelTouchInjection(Injection);
            Error = ERROR_INVALID_PARAMETER;
        }
        else if (Error == ERROR_SUCCESS)
        {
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
                W32kPromotedTouchEvent(Promotions[Index].Location, Promotions[Index].Move, Promotions[Index].Buttons, Time);
        }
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
