/*
 * Input Context implementation
 *
 * Copyright 1998 Patrik Stridvall
 * Copyright 2002, 2003, 2007 CodeWeavers, Aric Stewart
 * Copyright 2022 Jacek Caban for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "userp.h"
#include "placement.h"

/* What NtUserQueryInputContext tells: InputContextInfoClass, and the data of imm32 for the process it belongs to */
#define W32K_INPUT_CONTEXT_PROCESS_ID 0
#define W32K_INPUT_CONTEXT_THREAD_ID 1
#define W32K_INPUT_CONTEXT_IME_WINDOW 2
#define W32K_INPUT_CONTEXT_DEFAULT 3
#define W32K_INPUT_CONTEXT_CLIENT_PTR 0x10000

/* What NtUserUpdateInputContext sets */
#define W32K_INPUT_CONTEXT_SET_CLIENT_PTR 0
#define W32K_INPUT_CONTEXT_SET_IME_WINDOW 1

/* IACE_CHILDREN, IACE_DEFAULT and IACE_IGNORENOCONTEXT of imm.h */
#define W32K_IACE_CHILDREN 0x0001
#define W32K_IACE_DEFAULT 0x0010
#define W32K_IACE_IGNORENOCONTEXT 0x0020

/* Wine's AICR_* results of NtUserAssociateInputContext */
#define W32K_AICR_OK 0
#define W32K_AICR_FOCUS_CHANGED 1
#define W32K_AICR_FAILED 2

typedef struct _W32K_INPUT_CONTEXT
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    PW32K_THREAD Thread;
    ULONG_PTR ClientPtr;
} W32K_INPUT_CONTEXT, *PW32K_INPUT_CONTEXT;

static
VOID
NTAPI
W32kInputContextCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_INPUT_CONTEXT Context = (PW32K_INPUT_CONTEXT)Object;

    ASSERT(IsListEmpty(&Context->Link));
}

VOID
W32kInitializeInputContexts(VOID)
{
    W32kRegisterUserCleanup(W32kUserInputContext, W32kInputContextCleanup);
}

static
PW32K_INPUT_CONTEXT
W32kValidateInputContext(
    _In_opt_ HANDLE Handle)
{
    PW32K_INPUT_CONTEXT Context;

    ASSERT(W32kIsUserLocked());

    Context = W32kValidateUserHandle(Handle, W32kUserInputContext);
    if (Context == NULL || IsListEmpty(&Context->Link) || Context->Thread->Process != W32kGetCurrentProcess())
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    return Context;
}

static
HANDLE
W32kCreateInputContextLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_ ULONG_PTR ClientPtr)
{
    PW32K_INPUT_CONTEXT Context;
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    HANDLE Handle;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);

    Context = W32kCreateUserObject(W32kUserInputContext, sizeof(*Context), W32Thread, &Handle);
    if (Context == NULL)
        return NULL;
    Context->Thread = W32Thread;
    Context->ClientPtr = ClientPtr;
    InsertTailList(&Queue->InputContexts, &Context->Link);
    return (HANDLE)Handle;
}

static
VOID
W32kDestroyInputContextLocked(
    _Inout_ PW32K_INPUT_CONTEXT Context)
{
    PW32K_QUEUE Queue = W32kThreadQueue(Context->Thread);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!IsListEmpty(&Context->Link));

    RemoveEntryList(&Context->Link);
    InitializeListHead(&Context->Link);
    if (Queue != NULL && Queue->DefaultInputContext == (HANDLE)Context->Header.Handle)
        Queue->DefaultInputContext = NULL;
    W32kDestroyUserObject(Context);
}

VOID
W32kFreeThreadInputContexts(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL)
        return;
    while (!IsListEmpty(&Queue->InputContexts))
        W32kDestroyInputContextLocked(CONTAINING_RECORD(Queue->InputContexts.Flink, W32K_INPUT_CONTEXT, Link));
    ASSERT(Queue->DefaultInputContext == NULL);
}

static
PW32K_THREAD_INFO
W32kCurrentClientInfo(VOID)
{
    PTEB Teb = PsGetCurrentThreadTeb();

    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return NULL;
    return (PW32K_THREAD_INFO)Teb->Win32ClientInfo;
}

/* The default input context of the current thread, shared with imm32 through the client info; a thread gets one try for it */
HANDLE
W32kDefaultInputContext(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_THREAD_INFO Info = W32kCurrentClientInfo();
    PW32K_INPUT_CONTEXT Context;
    HANDLE Handle = NULL;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());

    if (Queue == NULL)
        return NULL;
    if (Queue->DefaultInputContext != NULL || Queue->DefaultInputContextTried)
        return Queue->DefaultInputContext;
    Queue->DefaultInputContextTried = TRUE;

    if (Info != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(Info, sizeof(*Info), sizeof(ULONG));
            Handle = ULongToHandle(((volatile W32K_THREAD_INFO *)Info)->DefaultImc);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Handle = NULL;
        }
        _SEH2_END;
    }
    Context = (Handle != NULL) ? W32kValidateUserHandle(Handle, W32kUserInputContext) : NULL;
    if (Context == NULL || Context->Thread != W32Thread || IsListEmpty(&Context->Link))
    {
        Handle = W32kCreateInputContextLocked(W32Thread, 0);
        if (Handle == NULL)
            return NULL;
        if (Info != NULL)
        {
            _SEH2_TRY
            {
                ProbeForWrite(Info, sizeof(*Info), sizeof(ULONG));
                Info->DefaultImc = HandleToULong(Handle);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                NOTHING;
            }
            _SEH2_END;
        }
    }
    Queue->DefaultInputContext = Handle;
    return Handle;
}

HANDLE
NTAPI
NtUserCreateInputContext(
    _In_ ULONG_PTR ClientPtr)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    if (ClientPtr == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return NULL;
    }
    Handle = W32kCreateInputContextLocked(W32Thread, ClientPtr);
    W32kLeaveUser();
    return Handle;
}

BOOL
NTAPI
NtUserDestroyInputContext(
    _In_ HANDLE Handle)
{
    PW32K_INPUT_CONTEXT Context;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Context = W32kValidateInputContext(Handle);
    if (Context == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kDestroyInputContextLocked(Context);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserUpdateInputContext(
    _In_ HANDLE Handle,
    _In_ UINT Attribute,
    _In_ ULONG_PTR Value)
{
    PW32K_INPUT_CONTEXT Context;
    BOOL Result = TRUE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Context = W32kValidateInputContext(Handle);
    if (Context == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    switch (Attribute)
    {
        case W32K_INPUT_CONTEXT_SET_CLIENT_PTR:
            if (Context->ClientPtr != 0)
            {
                W32kSetLastError(ERROR_ALREADY_INITIALIZED);
                Result = FALSE;
                break;
            }
            Context->ClientPtr = Value;
            break;
        case W32K_INPUT_CONTEXT_SET_IME_WINDOW:
            /* TODO: the IME window in use, which nothing reads yet */
            break;
        default:
            Result = FALSE;
            break;
    }
    W32kLeaveUser();
    return Result;
}

ULONG_PTR
NTAPI
NtUserQueryInputContext(
    _In_ HANDLE Handle,
    _In_ UINT Attribute)
{
    PW32K_INPUT_CONTEXT Context;
    PW32K_QUEUE Queue;
    ULONG_PTR Result = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    Context = W32kValidateInputContext(Handle);
    if (Context != NULL)
    {
        switch (Attribute)
        {
            case W32K_INPUT_CONTEXT_CLIENT_PTR:
                Result = Context->ClientPtr;
                break;
            case W32K_INPUT_CONTEXT_THREAD_ID:
                Result = HandleToULong(PsGetThreadId(Context->Thread->Thread));
                break;
            case W32K_INPUT_CONTEXT_PROCESS_ID:
                Result = HandleToULong(PsGetThreadProcessId(Context->Thread->Thread));
                break;
            case W32K_INPUT_CONTEXT_IME_WINDOW:
                Result = (ULONG_PTR)W32kDefaultImeWindow(Context->Thread);
                break;
            case W32K_INPUT_CONTEXT_DEFAULT:
                Queue = W32kThreadQueue(Context->Thread);
                Result = Queue != NULL ? (ULONG_PTR)Queue->DefaultInputContext : 0;
                break;
            default:
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                break;
        }
    }
    W32kLeaveUser();
    return Result;
}

/* The window after Window in a depth-first walk of Root's descendants, the order of EnumChildWindows */
static
PW32K_WINDOW
W32kNextDescendant(
    _In_ PW32K_WINDOW Root,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if (!IsListEmpty(&Window->Children))
        return CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink);
    while (Window != Root)
    {
        ASSERT(Window->Parent != NULL);
        if (Window->SiblingLink.Flink != &Window->Parent->Children)
            return CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink);
        Window = Window->Parent;
    }
    return NULL;
}

static
BOOLEAN
W32kAssociateWindowContext(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HANDLE Handle,
    _In_ PW32K_QUEUE Queue)
{
    BOOLEAN FocusChanged;

    ASSERT(W32kIsUserLockedExclusive());

    FocusChanged = Window->InputContext != Handle && Queue->Input != NULL && Queue->Input->Focus == (PVOID)Window;
    Window->InputContext = Handle;
    W32kUpdateWindowView(Window);
    return FocusChanged;
}

UINT
NTAPI
NtUserAssociateInputContext(
    _In_ HWND WindowHandle,
    _In_opt_ HANDLE Handle,
    _In_ ULONG Flags)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_CONTEXT Context;
    PW32K_WINDOW Window, Child;
    PW32K_QUEUE Queue;
    UINT Result = W32K_AICR_OK;

    PAGED_CODE();

    if (W32Thread == NULL)
        return W32K_AICR_FAILED;

    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
    {
        W32kLeaveUser();
        return W32K_AICR_FAILED;
    }
    Queue = W32kThreadQueue(W32Thread);
    if (Flags & W32K_IACE_DEFAULT)
    {
        Handle = W32kDefaultInputContext(W32Thread);
        if (Handle == NULL)
        {
            W32kLeaveUser();
            return W32K_AICR_FAILED;
        }
    }
    else if (Handle != NULL)
    {
        Context = W32kValidateInputContext(Handle);
        if (Context == NULL || Context->Thread != W32Thread)
        {
            W32kLeaveUser();
            return W32K_AICR_FAILED;
        }
    }

    Window = W32kValidateWindow(WindowHandle);
    if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) ||
        (Handle != NULL && Window->Thread != W32Thread) ||
        (Window->Thread != NULL && Window->Thread->Process != W32Thread->Process))
    {
        W32kLeaveUser();
        return W32K_AICR_FAILED;
    }

    for (Child = Window; Child != NULL; Child = (Flags & W32K_IACE_CHILDREN) ? W32kNextDescendant(Window, Child) : NULL)
    {
        /* The descendants of other threads keep their context */
        if (Child != Window && Child->Thread != W32Thread)
            continue;
        if ((Flags & W32K_IACE_IGNORENOCONTEXT) && Child->InputContext == NULL)
            continue;
        if (W32kAssociateWindowContext(Child, Handle, Queue))
            Result = W32K_AICR_FOCUS_CHANGED;
    }
    W32kLeaveUser();
    return Result;
}

static
VOID
W32kListThreadInputContexts(
    _In_ PW32K_THREAD W32Thread,
    _Out_writes_to_(Count, *Size) HANDLE *Buffer,
    _In_ UINT Count,
    _Inout_ UINT *Size)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_INPUT_CONTEXT Context;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (Queue == NULL)
        return;
    for (Entry = Queue->InputContexts.Flink; Entry != &Queue->InputContexts && *Size < Count; Entry = Entry->Flink)
    {
        Context = CONTAINING_RECORD(Entry, W32K_INPUT_CONTEXT, Link);
        ASSERT(Context->Thread == W32Thread);
        Buffer[(*Size)++] = (HANDLE)Context->Header.Handle;
    }
}

NTSTATUS
NTAPI
NtUserBuildHimcList(
    _In_ UINT ThreadId,
    _In_ UINT Count,
    _Out_writes_to_(Count, *UserSize) HANDLE *UserBuffer,
    _Out_ UINT *UserSize)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_THREAD Other;
    PLIST_ENTRY ThreadEntry;
    HANDLE *Buffer = NULL;
    UINT Size = 0;
    BOOLEAN Found = (ThreadId == (UINT)-1);
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserBuffer == NULL)
        return STATUS_UNSUCCESSFUL;
    if (W32Thread == NULL)
        return STATUS_ACCESS_DENIED;
    if (Count > MAXULONG / sizeof(HANDLE))
        return STATUS_INVALID_PARAMETER;

    /* Every GUI thread has a default input context, a thread that has not used windows yet included */
    if (W32kThreadQueue(W32Thread) == NULL)
    {
        W32kEnterUserExclusive();
        Status = W32kEnsureThreadState(W32Thread);
        W32kLeaveUser();
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (ThreadId == 0)
        ThreadId = HandleToULong(PsGetCurrentThreadId());
    if (Count != 0)
    {
        Buffer = ExAllocatePoolWithTag(PagedPool, Count * sizeof(HANDLE), W32K_TAG_FULL);
        if (Buffer == NULL)
            return STATUS_NO_MEMORY;
    }

    W32kEnterUserShared();
    /* The newest thread comes first */
    for (ThreadEntry = W32Thread->Process->Threads.Blink; ThreadEntry != &W32Thread->Process->Threads;
         ThreadEntry = ThreadEntry->Blink)
    {
        Other = CONTAINING_RECORD(ThreadEntry, W32K_THREAD, ProcessLink);
        if (ThreadId != (UINT)-1 && HandleToULong(PsGetThreadId(Other->Thread)) != ThreadId)
            continue;
        Found = TRUE;
        W32kListThreadInputContexts(Other, Buffer, Count, &Size);
    }
    W32kLeaveUser();
    if (!Found)
    {
        if (Buffer != NULL)
            ExFreePoolWithTag(Buffer, W32K_TAG_FULL);
        return STATUS_INVALID_PARAMETER;
    }

    _SEH2_TRY
    {
        ProbeForWrite(UserSize, sizeof(*UserSize), sizeof(UINT));
        if (Size != 0)
        {
            ProbeForWrite(UserBuffer, Size * sizeof(HANDLE), sizeof(ULONG));
            RtlCopyMemory(UserBuffer, Buffer, Size * sizeof(HANDLE));
        }
        *UserSize = Size;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Buffer != NULL)
        ExFreePoolWithTag(Buffer, W32K_TAG_FULL);
    return Status;
}

static
BOOLEAN
W32kNeedsImeWindow(
    _In_ PW32K_WINDOW Window)
{
    UNICODE_STRING ImeClass = RTL_CONSTANT_STRING(L"IME");
    RTL_ATOM Atom;

    if (Window->Class == NULL || (Window->Class->Style & CS_IME))
        return FALSE;
    return !NT_SUCCESS(W32kLookupClassAtom(&ImeClass, &Atom)) || Window->Class->Atom != Atom;
}

/* Every window of a thread but IME ones, the desktop and message-only ones shares the "Default IME" window of the thread */
VOID
W32kRegisterImeWindow(
    _Inout_ PW32K_WINDOW Window)
{
    UNICODE_STRING ClassName = RTL_CONSTANT_STRING(L"IME");
    PW32K_THREAD W32Thread = Window->Thread;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_QUEUE Queue;
    HWND Handle;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL || W32Thread != W32kGetCurrentThread() || !W32kNeedsImeWindow(Window))
        return;
    Queue = W32kThreadQueue(W32Thread);
    FullProcess = W32kFullProcess(W32Thread->Process);
    if (Queue == NULL || Queue->ImeDisabled || FullProcess == NULL || FullProcess->ImeDisabled)
        return;

    Window->Flags |= W32K_WINDOW_HAS_IME_WINDOW;
    if (Queue->ImeWindowCount++ != 0)
        return;

    Handle = W32kCreateNamedClassWindow(&ClassName, L"Default IME", WS_POPUP | WS_DISABLED | WS_CLIPSIBLINGS, 1, 1);
    if (W32kThreadQueue(W32Thread) == Queue && Queue->ImeWindowCount != 0)
        Queue->ImeWindow = Handle;
}

static
HWND
W32kDetachImeWindow(
    _Inout_ PW32K_QUEUE Queue)
{
    HWND Handle = Queue->ImeWindow;

    Queue->ImeWindow = NULL;
    Queue->ImeWindowCount = 0;
    return Handle;
}

static
VOID
W32kDestroyImeWindowHandle(
    _In_opt_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window = W32kValidateWindow(Handle);

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL)
        return;
    W32kThreadLock(Window, &Lock);
    W32kDestroyWindow(Window);
    W32kThreadUnlock(&Lock);
}

VOID
W32kUnregisterImeWindow(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Thread == NULL || IsListEmpty(&Window->ThreadLink))
        return;
    Queue = W32kThreadQueue(Window->Thread);
    ASSERT(Queue != NULL);
    if (Queue->ImeWindow != NULL && Queue->ImeWindow == W32kWindowHandle(Window))
    {
        W32kDetachImeWindow(Queue);
        return;
    }
    if (!(Window->Flags & W32K_WINDOW_HAS_IME_WINDOW))
        return;
    Window->Flags &= ~W32K_WINDOW_HAS_IME_WINDOW;
    if (Queue->ImeWindowCount == 0 || --Queue->ImeWindowCount != 0)
        return;
    if (Window->Thread == W32kGetCurrentThread())
        W32kDestroyImeWindowHandle(W32kDetachImeWindow(Queue));
    else if (Queue->ImeWindow != NULL)
        W32kPostQueueImeDestroy(Window->Thread, Queue->ImeWindow);
}

/* A window freed without the destroy sequence no longer stands for the default IME window of its thread */
VOID
W32kImeWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Thread == NULL || IsListEmpty(&Window->ThreadLink))
        return;
    Queue = W32kThreadQueue(Window->Thread);
    ASSERT(Queue != NULL);
    if (Queue->ImeWindow != NULL && Queue->ImeWindow == W32kWindowHandle(Window))
        W32kDetachImeWindow(Queue);
}

/* Another thread disabled the IME of the process: the owner thread destroys its default IME window */
VOID
W32kDestroyQueueImeWindow(
    _Inout_ PW32K_QUEUE Queue,
    _In_ HWND Handle)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    if (Queue->ImeWindow == NULL || Queue->ImeWindow != Handle)
        return;
    W32kDestroyImeWindowHandle(W32kDetachImeWindow(Queue));
}

HWND
W32kDefaultImeWindow(
    _In_opt_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    ASSERT(W32kIsUserLocked());

    return (Queue != NULL) ? Queue->ImeWindow : NULL;
}

/* The default IME window belongs to the top-level window with the focus and stays above it */
static
VOID
W32kOwnImeWindow(
    _Inout_ PW32K_WINDOW ImeWindow,
    _In_ PW32K_WINDOW Owner)
{
    PW32K_WINDOW Current;

    ASSERT(W32kIsUserLockedExclusive());

    if (ImeWindow->Thread != W32kGetCurrentThread() || Owner->Parent == NULL || Owner->Parent != ImeWindow->Parent)
        return;
    for (Current = Owner; Current != NULL; Current = Current->Owner)
    {
        if (Current == ImeWindow)
            return;
    }
    W32kSetWindowOwner(ImeWindow, Owner);
    W32kBringImeWindows(Owner);
}

/* Tell imm32 in the default IME window of the window's thread that the window gains or loses the focus */
VOID
W32kSendImeInternal(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM Code)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW ImeWindow;

    ASSERT(W32kIsUserLockedExclusive());

    ImeWindow = W32kValidateWindow(W32kDefaultImeWindow(Window->Thread));
    if (ImeWindow == NULL || ImeWindow == Window)
        return;
    if (Code == W32K_IME_INTERNAL_ACTIVATE)
        W32kOwnImeWindow(ImeWindow, W32kRootWindow(Window));
    W32kThreadLock(ImeWindow, &Lock);
    W32kSendMessage(ImeWindow, W32K_WM_IME_INTERNAL, Code, (LPARAM)HandleToULong(W32kWindowHandle(Window)), FALSE);
    W32kThreadUnlock(&Lock);
}

/* The composition window belongs to the focus window and follows it and its ancestors */
VOID
W32kImeFollowsPlacement(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);
    PW32K_WINDOW Focus = (Input != NULL) ? (PW32K_WINDOW)Input->Focus : NULL;
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());

    if (Focus == NULL || !W32kWindowAlive(Focus) || Focus->Thread != W32kGetCurrentThread())
        return;
    if (Input->MoveSize != NULL || (Focus != Window && !W32kIsChildOf(Focus, Window)))
        return;
    W32kThreadLock(Focus, &Lock);
    W32kSendImeInternal(Focus, W32K_IME_INTERNAL_UPDATE_UI);
    W32kThreadUnlock(&Lock);
}

/* Tell imm32 in the default IME window of the current thread that the thread leaves or takes a keyboard layout */
VOID
W32kSendImeLayout(
    _In_ PW32K_THREAD W32Thread,
    _In_ WPARAM Code,
    _In_opt_ HKL Layout)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW ImeWindow;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());
    ASSERT(Code == W32K_IME_INTERNAL_HKL_ACTIVATE || Code == W32K_IME_INTERNAL_HKL_DEACTIVATE);

    ImeWindow = W32kValidateWindow(W32kDefaultImeWindow(W32Thread));
    if (ImeWindow == NULL)
        return;
    W32kThreadLock(ImeWindow, &Lock);
    W32kSendMessage(ImeWindow, W32K_WM_IME_INTERNAL, Code, (LPARAM)HandleToULong(Layout), FALSE);
    W32kThreadUnlock(&Lock);
}

BOOL
NTAPI
NtUserDisableThreadIme(
    _In_ DWORD ThreadId)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess;
    PW32K_THREAD Other;
    PW32K_QUEUE Queue;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    HWND Handle;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;
    if (ThreadId != (DWORD)-1 && ThreadId != 0 && ThreadId != HandleToULong(PsGetCurrentThreadId()))
        return FALSE;

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Queue = W32kThreadQueue(W32Thread);
    if (ThreadId == (DWORD)-1)
    {
        FullProcess = W32kFullProcess(W32Thread->Process);
        ASSERT(FullProcess != NULL);
        FullProcess->ImeDisabled = TRUE;
        for (Entry = W32Thread->Process->Threads.Flink; Entry != &W32Thread->Process->Threads; Entry = Entry->Flink)
        {
            Other = CONTAINING_RECORD(Entry, W32K_THREAD, ProcessLink);
            if (Other == W32Thread || W32kThreadQueue(Other) == NULL || W32kThreadQueue(Other)->ImeWindow == NULL)
                continue;
            W32kPostQueueImeDestroy(Other, W32kThreadQueue(Other)->ImeWindow);
        }
    }
    else
    {
        Queue->ImeDisabled = TRUE;
    }
    Handle = W32kDetachImeWindow(Queue);
    W32kDestroyImeWindowHandle(Handle);
    W32kLeaveUser();
    return TRUE;
}
