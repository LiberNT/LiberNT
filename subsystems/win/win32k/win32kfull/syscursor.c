/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The system cursors and the cursor services of an input queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define OEMRESOURCE
#include "userp.h"

static const USHORT W32kSystemCursorIds[] = {
    OCR_NORMAL, OCR_IBEAM, OCR_WAIT, OCR_CROSS, OCR_UP, OCR_SIZENWSE, OCR_SIZENESW,
    OCR_SIZEWE, OCR_SIZENS, OCR_SIZEALL, OCR_NO, OCR_APPSTARTING, OCR_HELP, OCR_HAND,
};

C_ASSERT(RTL_NUMBER_OF(W32kSystemCursorIds) == W32kSystemCursorCount);

VOID
W32kLoadSystemCursors(VOID)
{
    W32K_LOAD_IMAGE_PARAMS Params;
    PVOID Cursor, Output;
    HANDLE Handle;
    ULONG Index, OutputLength;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* FIXME: a 32-bit process's user32 registers the system cursors under its own module path */
    for (Index = 0; Index < W32kSystemCursorCount; Index++)
    {
        if (W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index) != NULL)
            continue;
        RtlZeroMemory(&Params, sizeof(Params));
        Params.Name = (const WCHAR *)(ULONG_PTR)W32kSystemCursorIds[Index];
        Params.Type = IMAGE_CURSOR;
        Params.Flags = LR_DEFAULTSIZE | LR_SHARED;
        Status = W32kCallClient(W32kCallbackLoadImage, &Params, sizeof(Params), &Output, &OutputLength);
        ASSERT(W32kIsUserLockedExclusive());
        if (!NT_SUCCESS(Status) || Output == NULL || OutputLength < sizeof(HANDLE))
            continue;
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(HANDLE), sizeof(UCHAR));
            Handle = *(volatile HANDLE *)Output;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Handle = NULL;
        }
        _SEH2_END;
        Cursor = W32kValidateUserHandle(Handle, W32kUserCursor);
        if (Cursor == NULL || W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index) != NULL)
            continue;
        if (W32kAdoptSystemCursor(Cursor))
            W32kInstallSystemCursor((W32K_SYSTEM_CURSOR)Index, Cursor);
    }
}

BOOL
APIENTRY
NtUserSetSystemCursor(
    _In_ HCURSOR Handle,
    _In_ DWORD Id)
{
    PVOID System;
    ULONG Index;
    BOOL Result;

    PAGED_CODE();

    for (Index = 0; Index < W32kSystemCursorCount; Index++)
    {
        if (W32kSystemCursorIds[Index] == Id)
            break;
    }
    if (Index == W32kSystemCursorCount)
    {
        /* FIXME: the last error of an unknown cursor identifier stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    System = W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index);
    if (System == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
        return FALSE;
    }
    /* TODO: a change the screen shows at once, once the pointer is drawn */
    Result = W32kReplaceSystemCursor(System, Handle);
    W32kLeaveUser();
    return Result;
}

static
PW32K_INPUT_QUEUE
W32kEnterInputQueue(
    _Out_ PW32K_THREAD *W32Thread)
{
    *W32Thread = W32kGetCurrentThread();
    if (*W32Thread == NULL)
        return NULL;
    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(*W32Thread)))
    {
        W32kLeaveUser();
        return NULL;
    }
    ASSERT(W32kThreadQueue(*W32Thread) != NULL);
    ASSERT(W32kThreadQueue(*W32Thread)->Input != NULL);
    return W32kThreadQueue(*W32Thread)->Input;
}

/* Until a process sets a cursor, GetCursor gives it the wait cursor */
static
VOID
W32kNoteCursorSet(
    _In_opt_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess;

    ASSERT(W32kIsUserLockedExclusive());

    FullProcess = (W32Thread != NULL) ? W32kFullProcess(W32Thread->Process) : NULL;
    if (FullProcess != NULL)
        FullProcess->CursorSet = TRUE;
}

VOID
W32kSetCursorObjectLocked(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PVOID Cursor)
{
    PW32K_USER_OBJECT Previous;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kNoteCursorSet(W32kGetCurrentThread());
    Previous = W32kSetQueueCursor(Input, Cursor);
    ASSERT(Input->Cursor == Cursor);
    if (Previous != NULL)
        W32kDereferenceUserObject(Previous);
}

HCURSOR
APIENTRY
NtUserSetCursor(
    _In_opt_ HCURSOR Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    PW32K_USER_OBJECT Cursor = NULL, Previous;
    HCURSOR Result = NULL;

    Input = W32kEnterInputQueue(&W32Thread);
    if (Input == NULL)
        return NULL;
    W32kNoteCursorSet(W32Thread);
    if (Handle != NULL)
    {
        Cursor = W32kValidateUserHandle(Handle, W32kUserCursor);
        if (Cursor == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_CURSOR_HANDLE);
            return NULL;
        }
    }
    /* TODO: the screen shows the cursor of the queue the pointer is over, once input routes the pointer */
    Previous = W32kSetQueueCursor(Input, Cursor);
    ASSERT(Input->Cursor == Cursor);
    if (Previous != NULL)
    {
        /* a cursor destroyed while the queue held it is returned as NULL */
        if (!(Previous->Flags & W32K_USER_OBJECT_DESTROYED))
            Result = (HCURSOR)Previous->Handle;
        W32kDereferenceUserObject(Previous);
    }
    W32kLeaveUser();
    return Result;
}

HCURSOR
APIENTRY
NtUserGetCursor(VOID)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_USER_OBJECT Wait;
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    HCURSOR Result;

    Input = W32kEnterInputQueue(&W32Thread);
    if (Input == NULL)
        return NULL;
    FullProcess = W32kFullProcess(W32Thread->Process);
    if (FullProcess != NULL && !FullProcess->CursorSet)
    {
        Wait = W32kGetSystemCursor(W32kSystemCursorWait);
        Result = (Wait != NULL) ? (HCURSOR)Wait->Handle : NULL;
    }
    else
    {
        Result = Input->Cursor != NULL ? (HCURSOR)Input->Cursor->Handle : NULL;
    }
    W32kLeaveUser();
    return Result;
}

INT
APIENTRY
NtUserShowCursor(
    _In_ BOOL Show)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    INT Result;

    Input = W32kEnterInputQueue(&W32Thread);
    if (Input == NULL)
        return 0;
    /* TODO: hide or show the pointer when this queue owns it */
    Input->CursorLevel += Show ? 1 : -1;
    Result = Input->CursorLevel;
    W32kLeaveUser();
    return Result;
}

static
BOOLEAN
W32kReadCursorState(
    _Out_ PULONG Flags,
    _Out_ PHANDLE Cursor,
    _Out_ PPOINT Position)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    BOOLEAN Result;

    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserShared();
    Result = W32Thread->Desktop != NULL && W32Thread->Desktop == W32kGetInputDesktop();
    if (Result)
        W32kGetCursorState(Flags, Cursor, Position);
    W32kLeaveUser();
    if (!Result)
        W32kSetLastError(ERROR_ACCESS_DENIED);
    return Result;
}

BOOL
APIENTRY
NtUserGetCursorInfo(
    _Inout_ PCURSORINFO User)
{
    CURSORINFO Info;
    DWORD Size;

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(*User), sizeof(DWORD));
        Size = User->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Size != sizeof(CURSORINFO))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    if (!W32kReadCursorState(&Info.flags, (PHANDLE)&Info.hCursor, &Info.ptScreenPos))
        return FALSE;
    /* Windows 11 writes cbSize back as 0 */
    ASSERT(Info.cbSize == 0);
    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(*User), sizeof(DWORD));
        RtlCopyMemory(User, &Info, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
APIENTRY
NtUserGetCursorPos(
    _Out_ LPPOINT User)
{
    POINT Position;
    HANDLE Cursor;
    ULONG Flags;

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(*User), sizeof(LONG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (!W32kReadCursorState(&Flags, &Cursor, &Position))
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(*User), sizeof(LONG));
        *User = Position;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}
