/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The system cursors and the cursor services of an input queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define OEMRESOURCE
#include "userp.h"
#include "dpivirt.h"
#include <ntstrsafe.h>

static const USHORT W32kSystemCursorIds[] = {
    OCR_NORMAL, OCR_IBEAM, OCR_WAIT, OCR_CROSS, OCR_UP, OCR_SIZENWSE, OCR_SIZENESW,
    OCR_SIZEWE, OCR_SIZENS, OCR_SIZEALL, OCR_NO, OCR_APPSTARTING, OCR_HELP, OCR_HAND,
};

C_ASSERT(RTL_NUMBER_OF(W32kSystemCursorIds) == W32kSystemCursorCount);

/* The Control Panel\Cursors value of each system cursor */
static const PCWSTR W32kSystemCursorSchemeNames[] = {
    L"Arrow", L"IBeam", L"Wait", L"Crosshair", L"UpArrow", L"SizeNWSE", L"SizeNESW",
    L"SizeWE", L"SizeNS", L"SizeAll", L"No", L"AppStarting", L"Help", L"Hand",
};

C_ASSERT(RTL_NUMBER_OF(W32kSystemCursorSchemeNames) == W32kSystemCursorCount);

#define W32K_TAG_CURSOR_SCHEME 'sC3W'

typedef struct _W32K_SYSTEM_ICON_SESSION
{
    PW32K_USER_OBJECT WindowIcon;
} W32K_SYSTEM_ICON_SESSION;

W32K_DEFINE_SESSION_PART(W32kSystemIconSession, W32K_SYSTEM_ICON_SESSION, NULL);

#define W32kSystemIconSessionOf() W32K_FULL_SESSION(W32kSystemIconSession, W32K_SYSTEM_ICON_SESSION)

/* The small icon of a window that has none, owned by the session */
HICON
W32kSystemWindowIcon(VOID)
{
    PW32K_USER_OBJECT Icon;

    ASSERT(W32kIsUserLocked());

    Icon = W32kSystemIconSessionOf()->WindowIcon;
    if (Icon == NULL)
        return NULL;
    ASSERT(Icon->Owner == NULL);
    ASSERT(!(Icon->Flags & W32K_USER_OBJECT_DESTROYED));
    ASSERT(Icon->References > 0);
    return (HICON)Icon->Handle;
}

static
PVOID
W32kLoadSystemImage(
    _In_ const WCHAR *Name,
    _In_ UINT Type)
{
    W32K_LOAD_IMAGE_PARAMS Params;
    PVOID Output;
    HANDLE Handle;
    ULONG OutputLength;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Name = Name;
    Params.Type = Type;
    Params.Flags = LR_DEFAULTSIZE | LR_SHARED;
    Status = W32kCallClient(W32kCallbackLoadImage, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength < sizeof(HANDLE))
        return NULL;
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
    return W32kValidateUserHandle(Handle, W32kUserCursor);
}

/* The session owns one icon of each kind, which every process gets for every size it asks for */
static
VOID
W32kLoadSharedSystemIcons(VOID)
{
    PVOID Icon;
    ULONG_PTR Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Index = (ULONG_PTR)IDI_APPLICATION; Index <= (ULONG_PTR)IDI_SHIELD; Index++)
    {
        Icon = W32kLoadSystemImage((const WCHAR *)Index, IMAGE_ICON);
        if (Icon != NULL)
            W32kAdoptSystemCursor(Icon);
    }
}

VOID
W32kLoadSystemIcons(VOID)
{
    W32K_SYSTEM_ICON_SESSION *Session;
    PW32K_USER_OBJECT Icon;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: reload the system window icon when the small icon size changes */
    if (W32kSystemIconSessionOf()->WindowIcon != NULL)
        return;
    Icon = W32kValidateUserHandle(W32kLoadDefaultWindowIcon(), W32kUserCursor);
    ASSERT(W32kIsUserLockedExclusive());
    Session = W32kSystemIconSessionOf();
    if (Icon == NULL || Session->WindowIcon != NULL)
        return;
    if (!W32kAdoptSystemCursor((struct _W32K_CURSOR *)Icon))
        return;
    ASSERT(Icon->Owner == NULL);
    W32kReferenceUserObject(Icon);
    Session->WindowIcon = Icon;
    /* The small icon belongs to the captions alone */
    W32kForgetSharedImage((struct _W32K_CURSOR *)Icon);
    W32kLoadSharedSystemIcons();
}

VOID
W32kLoadSystemCursors(VOID)
{
    PVOID Cursor;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* FIXME: a 32-bit process's user32 registers the system cursors under its own module path */
    for (Index = 0; Index < W32kSystemCursorCount; Index++)
    {
        if (W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index) != NULL)
            continue;
        Cursor = W32kLoadSystemImage((const WCHAR *)(ULONG_PTR)W32kSystemCursorIds[Index], IMAGE_CURSOR);
        if (Cursor == NULL || W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index) != NULL)
            continue;
        if (W32kAdoptSystemCursor(Cursor))
            W32kInstallSystemCursor((W32K_SYSTEM_CURSOR)Index, Cursor);
    }
}

static
HCURSOR
W32kLoadSchemeCursor(
    _In_ UINT Id,
    _In_reads_(MAX_PATH) PCWSTR Path)
{
    W32K_LOAD_CURSOR_FILE_PARAMS Params;
    PVOID Output;
    HANDLE Handle;
    ULONG OutputLength;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Id = Id;
    RtlStringCchCopyW(Params.Path, MAX_PATH, Path);
    Status = W32kCallClient(W32kCallbackLoadCursorFile, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength < sizeof(HANDLE))
        return NULL;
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
    return (HCURSOR)Handle;
}

/* SPI_SETCURSORS and the logon reload: each system cursor takes the shape of its file in the user's cursor scheme */
VOID
NTAPI
W32kCursorSchemeChanged(
    _In_ BOOLEAN DefaultUser)
{
    PVOID System;
    HCURSOR Handle;
    PWCHAR Paths;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kGetCurrentThread() == NULL)
        return;
    Paths = ExAllocatePoolZero(PagedPool, sizeof(WCHAR) * MAX_PATH * W32kSystemCursorCount, W32K_TAG_CURSOR_SCHEME);
    if (Paths == NULL)
        return;
    W32kQueryCursorScheme(DefaultUser, W32kSystemCursorCount, W32kSystemCursorSchemeNames, Paths);
    for (Index = 0; Index < W32kSystemCursorCount; Index++)
    {
        if (W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index) == NULL)
            continue;
        Handle = W32kLoadSchemeCursor(W32kSystemCursorIds[Index], &Paths[Index * MAX_PATH]);
        if (Handle == NULL)
            continue;
        System = W32kGetSystemCursor((W32K_SYSTEM_CURSOR)Index);
        if (System == NULL || W32kValidateUserHandle(Handle, W32kUserCursor) == NULL)
            continue;
        W32kReplaceSystemCursor(System, Handle);
    }
    ExFreePoolWithTag(Paths, W32K_TAG_CURSOR_SCHEME);
    W32kRefreshScreenPointer(TRUE);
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
    Result = W32kReplaceSystemCursor(System, Handle);
    if (Result)
        W32kRefreshScreenPointer(TRUE);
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

BOOL
APIENTRY
NtUserLoadCursorsAndIcons(VOID)
{
    PW32K_THREAD W32Thread;

    PAGED_CODE();

    if (W32kEnterInputQueue(&W32Thread) == NULL)
        return FALSE;
    W32kLoadSystemCursors();
    W32kLoadSystemIcons();
    W32kLeaveUser();
    return TRUE;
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
    if (W32kGetPointerQueue() == Input)
        W32kRefreshScreenPointer(FALSE);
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
    Previous = W32kSetQueueCursor(Input, Cursor);
    ASSERT(Input->Cursor == Cursor);
    if (Previous != NULL)
    {
        /* a cursor destroyed while the queue held it is returned as NULL */
        if (!(Previous->Flags & W32K_USER_OBJECT_DESTROYED))
            Result = (HCURSOR)Previous->Handle;
        W32kDereferenceUserObject(Previous);
    }
    if (W32kGetPointerQueue() == Input)
        W32kRefreshScreenPointer(FALSE);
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

/* An input queue counts what each of its threads added, and a thread takes its share along when it leaves */
LONG
W32kAddCursorLevel(
    _Inout_ PW32K_QUEUE Queue,
    _In_ LONG Change)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Input != NULL);

    Queue->CursorLevel += Change;
    Queue->Input->CursorLevel += Change;
    return Queue->Input->CursorLevel;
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
    Result = W32kAddCursorLevel(W32kThreadQueue(W32Thread), Show ? 1 : -1);
    if (W32kGetPointerQueue() == Input)
        W32kRefreshScreenPointer(FALSE);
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
    ULONG Dpi;

    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserShared();
    Result = W32kHasWindowStationAccess(WINSTA_READATTRIBUTES) && W32Thread->Desktop != NULL && W32Thread->Desktop == W32kGetInputDesktop();
    if (Result)
    {
        W32kGetCursorState(Flags, Cursor, Position);
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0)
            W32kDpiPointToLogical(Position, Dpi);
    }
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
    _Out_ LPPOINT User,
    _In_ DWORD Mode)
{
    POINT Position;
    HANDLE Cursor;
    ULONG Flags;

    /* FIXME: the values of Mode are not measured; the position is always the one the cursor state keeps */
    UNREFERENCED_PARAMETER(Mode);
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
    /* FIXME: the last error of a refused caller stands in until measured */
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

/* ShowSystemCursor and MagShowSystemCursor: no reference count, the last call decides */
BOOL
APIENTRY
NtUserShowSystemCursor(
    _In_ BOOL Show)
{
    PAGED_CODE();

    if (W32kGetCurrentThread() == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    /* FIXME: the right Windows 11 requires of the caller is not measured; a thread of the input desktop stands in */
    if (!W32kIsOnInputDesktop())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (W32kSetSystemCursorShown(Show != FALSE))
        W32kRefreshScreenPointer(FALSE);
    W32kLeaveUser();
    return TRUE;
}

/* Hide pointer while typing (SPI_SETMOUSEVANISH): the pointer goes until the mouse is used, unless the mouse is captured */
BOOL
APIENTRY
NtUserHideCursorNoCapture(VOID)
{
    PW32K_INPUT_QUEUE Input;
    PW32K_THREAD W32Thread;
    BOOL Hidden = FALSE;

    PAGED_CODE();

    Input = W32kEnterInputQueue(&W32Thread);
    if (Input == NULL)
        return FALSE;
    /* FIXME: a typing thread whose queue is not the foreground queue leaves the pointer shown until measured */
    if (W32kGetSystemParameterLocked(SPI_GETMOUSEVANISH) != 0 && Input->Capture == NULL &&
        W32kGetForegroundInputQueue() == Input)
    {
        Hidden = TRUE;
        if (W32kSetCursorVanished(TRUE))
            W32kRefreshScreenPointer(FALSE);
    }
    W32kLeaveUser();
    return Hidden;
}

BOOL
APIENTRY
NtUserEnableMouseInputForCursorSuppression(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    if (W32kGetCurrentThread() == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    /* FIXME: the right Windows 11 requires of the caller is not measured */
    W32kEnableMouseForCursorSuppression(Enable != FALSE);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserEnableSoftwareCursorForScreenCapture(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    if (W32kGetCurrentThread() == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    /* FIXME: the right Windows 11 requires of the caller is not measured, nor whether the request ends with the process that made it */
    W32kSetSoftwarePointer(Enable != FALSE);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserLockCursor(
    _In_opt_ const RECT *UserRect)
{
    RECT Rect;

    PAGED_CODE();

    if (UserRect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
        if (Rect.left > Rect.right || Rect.top > Rect.bottom)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    W32kEnterUserExclusive();
    /* FIXME: the right Windows 11 requires of the caller is not measured; the ClipCursor right stands in */
    if (!W32kHasWindowStationAccess(WINSTA_WRITEATTRIBUTES))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kLockCursorPosition(UserRect != NULL ? &Rect : NULL);
    W32kLeaveUser();
    return TRUE;
}
