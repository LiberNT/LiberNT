/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Message queues: sent, posted and timer messages, retrieval and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <w32kdefproc.h>
#include "dpivirt.h"
#include <dde.h>

#define W32K_HWND_BROADCAST ((HWND)(ULONG_PTR)0xFFFF)
#define W32K_HWND_TOPMOST ((HWND)(LONG_PTR)-1)
#define W32K_FIRST_THREAD_TIMER 0x7FFF
#define W32K_LAST_THREAD_TIMER 0x0100
#define W32K_QS_PUBLIC (QS_ALLINPUT | QS_ALLPOSTMESSAGE)
#define W32K_QS_STATUS_ONLY 0x4000
#define W32K_WAIT_FLAGS 0x1f
/* The boost a thread gets that waited for the answer to its message */
#define W32K_MESSAGE_INCREMENT 2
#define W32K_ISMEX_SEND 0x00000001UL
#define W32K_ISMEX_NOTIFY 0x00000002UL
#define W32K_ISMEX_CALLBACK 0x00000004UL
#define W32K_ISMEX_REPLIED 0x00000008UL

#define W32K_POINTER_BIT(Message) (1UL << ((Message) & 31))

static const ULONG W32kPointerMessages[] =
{
    W32K_POINTER_BIT(WM_CREATE) | W32K_POINTER_BIT(WM_SETTEXT) | W32K_POINTER_BIT(WM_GETTEXT) |
        W32K_POINTER_BIT(WM_WININICHANGE) | W32K_POINTER_BIT(WM_DEVMODECHANGE),
    W32K_POINTER_BIT(WM_GETMINMAXINFO) | W32K_POINTER_BIT(WM_DRAWITEM) | W32K_POINTER_BIT(WM_MEASUREITEM) |
        W32K_POINTER_BIT(WM_DELETEITEM) | W32K_POINTER_BIT(WM_COMPAREITEM),
    W32K_POINTER_BIT(WM_WINDOWPOSCHANGING) | W32K_POINTER_BIT(WM_WINDOWPOSCHANGED) | W32K_POINTER_BIT(WM_COPYDATA) |
        W32K_POINTER_BIT(WM_HELP),
    W32K_POINTER_BIT(WM_STYLECHANGING) | W32K_POINTER_BIT(WM_STYLECHANGED),
    W32K_POINTER_BIT(WM_NCCREATE) | W32K_POINTER_BIT(WM_NCCALCSIZE) | W32K_POINTER_BIT(WM_GETDLGCODE) |
        W32K_POINTER_BIT(W32K_WM_KLUDGEMINRECT),
    W32K_POINTER_BIT(EM_GETSEL) | W32K_POINTER_BIT(EM_GETRECT) | W32K_POINTER_BIT(EM_SETRECT) |
        W32K_POINTER_BIT(EM_SETRECTNP),
    W32K_POINTER_BIT(EM_REPLACESEL) | W32K_POINTER_BIT(EM_GETLINE) | W32K_POINTER_BIT(EM_SETTABSTOPS),
    W32K_POINTER_BIT(SBM_GETRANGE) | W32K_POINTER_BIT(SBM_SETSCROLLINFO) | W32K_POINTER_BIT(SBM_GETSCROLLINFO) |
        W32K_POINTER_BIT(SBM_GETSCROLLBARINFO),
    0,
    0,
    W32K_POINTER_BIT(CB_GETEDITSEL) | W32K_POINTER_BIT(CB_ADDSTRING) | W32K_POINTER_BIT(CB_DIR) |
        W32K_POINTER_BIT(CB_GETLBTEXT) | W32K_POINTER_BIT(CB_INSERTSTRING) | W32K_POINTER_BIT(CB_FINDSTRING) |
        W32K_POINTER_BIT(CB_SELECTSTRING) | W32K_POINTER_BIT(CB_GETDROPPEDCONTROLRECT) |
        W32K_POINTER_BIT(CB_FINDSTRINGEXACT),
    W32K_POINTER_BIT(CB_GETCOMBOBOXINFO),
    W32K_POINTER_BIT(LB_ADDSTRING) | W32K_POINTER_BIT(LB_INSERTSTRING) | W32K_POINTER_BIT(LB_GETTEXT) |
        W32K_POINTER_BIT(LB_SELECTSTRING) | W32K_POINTER_BIT(LB_DIR) | W32K_POINTER_BIT(LB_FINDSTRING) |
        W32K_POINTER_BIT(LB_GETSELITEMS) | W32K_POINTER_BIT(LB_SETTABSTOPS) | W32K_POINTER_BIT(LB_ADDFILE) |
        W32K_POINTER_BIT(LB_GETITEMRECT),
    W32K_POINTER_BIT(LB_FINDSTRINGEXACT),
    0,
    0,
    W32K_POINTER_BIT(WM_NEXTMENU) | W32K_POINTER_BIT(WM_SIZING) | W32K_POINTER_BIT(WM_MOVING) |
        W32K_POINTER_BIT(WM_POWERBROADCAST) | W32K_POINTER_BIT(WM_DEVICECHANGE),
    W32K_POINTER_BIT(WM_MDICREATE) | W32K_POINTER_BIT(WM_MDIGETACTIVE) | W32K_POINTER_BIT(0x022A) |
        W32K_POINTER_BIT(0x022B) | W32K_POINTER_BIT(0x022D) | W32K_POINTER_BIT(0x022E) | W32K_POINTER_BIT(0x022F),
    0,
    0,
    0,
    0,
    0,
    W32K_POINTER_BIT(WM_DPICHANGED) | W32K_POINTER_BIT(WM_GETDPISCALEDSIZE),
    W32K_POINTER_BIT(WM_ASKCBFORMATNAME),
    W32K_POINTER_BIT(WM_GETTITLEBARINFOEX)
};

/* The messages below WM_USER that only a sender who waits may use, whether their data is copied to another thread or not */
static const ULONG W32kSyncOnlyMessages[] =
{
    0x0c107002, 0x13023890, 0x060806c0, 0x30010000, 0x003f18aa, 0x001d0000, 0x00000814, 0x00000e08,
    0x14010500, 0x01fc0010, 0x01043709, 0x00000010, 0x01469603, 0x00043c04, 0x00000000, 0x00000800,
    0x00590000, 0x0000ee01, 0x00002000, 0x00000000, 0x0000010a, 0x00000000, 0x00000000, 0x0400007f,
    0x00101a00, 0x80001000, 0x00000012
};

typedef struct _W32K_SEND_REQUEST
{
    W32K_SENT_KIND Kind;
    BOOLEAN Ansi;
    BOOLEAN KernelLParam;
    BOOLEAN FollowDpi;
    /* The message is one of the calling thread, whose coordinates are those of its own view of the screen */
    BOOLEAN FromCaller;
    ULONG Flags;
    ULONG Timeout;
    ULONG Mapping;
    ULONG_PTR Callback;
    ULONG_PTR CallbackData;
    PW32K_WIN_PROC_PARAMS ClientParams;
    BOOLEAN ClientDispatch;
    BOOLEAN Success;
} W32K_SEND_REQUEST, *PW32K_SEND_REQUEST;

typedef struct _W32K_MESSAGE_FILTER
{
    HWND Window;
    UINT First;
    UINT Last;
    UINT Flags;
    PW32K_LOOP_IS_OVER IsOver;
    PVOID Context;
} W32K_MESSAGE_FILTER, *PW32K_MESSAGE_FILTER;

BOOLEAN
W32kIsPointerMessage(
    _In_ UINT Message,
    _In_ WPARAM WParam)
{
    if (Message >= 32 * RTL_NUMBER_OF(W32kPointerMessages))
        return FALSE;
    if (Message == WM_DEVICECHANGE && !(WParam & 0x8000))
        return FALSE;
    if (Message == WM_POWERBROADCAST && WParam != PBT_POWERSETTINGCHANGE)
        return FALSE;
    return (W32kPointerMessages[Message / 32] & W32K_POINTER_BIT(Message)) != 0;
}

static
BOOLEAN
W32kIsSyncOnlyMessage(
    _In_ UINT Message,
    _In_ WPARAM WParam)
{
    if (Message == WM_DEVICECHANGE || Message == WM_POWERBROADCAST)
        return W32kIsPointerMessage(Message, WParam);
    return Message < 32 * RTL_NUMBER_OF(W32kSyncOnlyMessages) &&
           (W32kSyncOnlyMessages[Message / 32] & W32K_POINTER_BIT(Message)) != 0;
}

/* Touch and pointer input comes from the system only */
static
BOOLEAN
W32kIsPointerInputMessage(
    _In_ UINT Message)
{
    return Message == 0x0119 || (Message >= 0x0240 && Message <= 0x0257 && Message != 0x024D);
}

/* Why no program may post the message to a window, its own windows included */
static
DWORD
W32kWindowPostError(
    _In_ UINT Message)
{
    if (Message == 0x0119 || Message == 0x0240)
        return ERROR_INVALID_PARAMETER;
    if (Message == 0x011B || W32kIsPointerInputMessage(Message))
        return ERROR_INVALID_MESSAGE;
    switch (Message)
    {
        case 0x003C:
        case 0x02E6:
        case 0x02ED:
        case 0x02EE:
        case 0x02FB:
        case 0x032C:
        case 0x032D:
        case 0x032E:
        case 0x032F:
            return ERROR_ACCESS_DENIED;
        default:
            return (Message >= 0x0341 && Message <= 0x0349) ? ERROR_ACCESS_DENIED : ERROR_SUCCESS;
    }
}

ULONGLONG
W32kGetTickCount64(VOID)
{
    return KeQueryInterruptTime() / 10000;
}

static
PW32K_THREAD_INFO
W32kCurrentThreadInfo(VOID)
{
    PTEB Teb = PsGetCurrentThreadTeb();

    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return NULL;
    return (PW32K_THREAD_INFO)Teb->Win32ClientInfo;
}

static
ULONG
W32kExchangeReceiveFlags(
    _In_ ULONG Flags)
{
    PW32K_THREAD_INFO Info = W32kCurrentThreadInfo();
    ULONG Previous = 0;

    if (Info == NULL)
        return 0;
    _SEH2_TRY
    {
        Previous = Info->ReceiveFlags;
        Info->ReceiveFlags = Flags;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Previous = 0;
    }
    _SEH2_END;
    return Previous;
}

/* A sent message has no input source while its window procedure runs */
static
INPUT_MESSAGE_SOURCE
W32kExchangeMessageSource(
    _In_ INPUT_MESSAGE_SOURCE Source)
{
    PW32K_THREAD_INFO Info = W32kCurrentThreadInfo();
    INPUT_MESSAGE_SOURCE Previous = { IMDT_UNAVAILABLE, IMO_UNAVAILABLE };

    if (Info == NULL)
        return Previous;
    _SEH2_TRY
    {
        Previous.deviceType = (INPUT_MESSAGE_DEVICE_TYPE)Info->MessageSourceDeviceType;
        Previous.originId = (INPUT_MESSAGE_ORIGIN_ID)Info->MessageSourceOriginId;
        Info->MessageSourceDeviceType = Source.deviceType;
        Info->MessageSourceOriginId = Source.originId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    return Previous;
}

static
INPUT_MESSAGE_SOURCE
W32kCurrentMessageSource(VOID)
{
    PW32K_THREAD_INFO Info = W32kCurrentThreadInfo();
    INPUT_MESSAGE_SOURCE Source = { IMDT_UNAVAILABLE, IMO_UNAVAILABLE };

    if (Info == NULL)
        return Source;
    _SEH2_TRY
    {
        Source.deviceType = (INPUT_MESSAGE_DEVICE_TYPE)((volatile W32K_THREAD_INFO *)Info)->MessageSourceDeviceType;
        Source.originId = (INPUT_MESSAGE_ORIGIN_ID)((volatile W32K_THREAD_INFO *)Info)->MessageSourceOriginId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Source.deviceType = IMDT_UNAVAILABLE;
        Source.originId = IMO_UNAVAILABLE;
    }
    _SEH2_END;
    return Source;
}

VOID
W32kPublishMessageState(
    _In_ PW32K_QUEUE Queue)
{
    PW32K_THREAD_INFO Info = W32kCurrentThreadInfo();
    ULONG Position = Queue->MessagePos;
    ULONG Dpi;

    if (Info == NULL)
        return;
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        Position = MAKELONG((WORD)W32kDpiToLogical((SHORT)LOWORD(Position), Dpi),
                            (WORD)W32kDpiToLogical((SHORT)HIWORD(Position), Dpi));
    _SEH2_TRY
    {
        Info->MessageTime = Queue->MessageTime;
        Info->MessagePos = Position;
        Info->MessageExtra = (ULONGLONG)Queue->MessageExtra;
        Info->MessageSourceDeviceType = Queue->MessageSource.deviceType;
        Info->MessageSourceOriginId = Queue->MessageSource.originId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
}

static
LRESULT
W32kCallSentWindowProc(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN KernelLParam,
    _In_ ULONG Mapping,
    _In_ BOOLEAN OtherThread,
    _In_ ULONG VirtualDpi)
{
    PW32K_DPI_MESSAGE Convert = NULL;
    W32K_POOL_LOCK ConvertLock;
    LRESULT Result = 0;
    SIZE_T Packed = 0;
    SIZE_T ReplySize;

    ASSERT(W32kIsUserLockedExclusive());

    if (VirtualDpi != 0)
    {
        W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, VirtualDpi, TRUE);
        if (KernelLParam && LParam != 0 && W32kDpiMessageHasRects(Message))
        {
            Convert = ExAllocatePoolWithTag(PagedPool, sizeof(*Convert), W32K_TAG_MESSAGE);
            if (Convert == NULL)
                return 0;
            LParam = W32kDpiBeginMessage(Window, Message, WParam, (PVOID)LParam, Convert, VirtualDpi, TRUE);
            W32kPushPoolLock(Convert, W32K_TAG_MESSAGE, &ConvertLock);
        }
    }

    /* What the window procedure writes can no longer tell how long the data is */
    if (KernelLParam && LParam != 0)
        Packed = W32kPackedSize(Message, WParam, LParam, &ReplySize);
    W32kCallWndProcHooks(WH_CALLWNDPROC, Window, Message, WParam, LParam, Packed, OtherThread, 0);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Result = W32kCallWindowProc(Window, Message, WParam, LParam, Ansi, KernelLParam, Mapping);
        W32kCallWndProcHooks(WH_CALLWNDPROCRET, Window, Message, WParam, LParam, Packed, OtherThread, Result);
    }

    if (Convert != NULL)
    {
        W32kDpiEndMessage(Convert);
        W32kPopAndFreePoolLock(&ConvertLock);
    }
    return Result;
}

static
PW32K_QUEUE
W32kCurrentQueue(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    ASSERT(W32kIsUserLocked());
    return (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
}

PW32K_QUEUE
W32kWindowQueue(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;
}

VOID
W32kWakeQueue(
    _Inout_ PW32K_QUEUE Queue,
    _In_ ULONG Bits)
{
    ASSERT(W32kIsUserLockedExclusive());

    Queue->WakeBits |= Bits;
    Queue->ChangedBits |= Bits;
    Queue->Arrivals++;
    if ((Bits & Queue->WakeMask) || (Bits & Queue->ChangedMask))
        KeSetEvent(Queue->Event, IO_NO_INCREMENT, FALSE);
}

VOID
W32kClearQueueBits(
    _Inout_ PW32K_QUEUE Queue,
    _In_ ULONG Bits)
{
    ASSERT(W32kIsUserLockedExclusive());

    Queue->WakeBits &= ~Bits;
    Queue->ChangedBits &= ~Bits;
}

static
ULONGLONG
W32kTimerDue(
    _In_ ULONG Rate)
{
    ULONGLONG Due = KeQueryInterruptTime();

    Due = Due - Due % W32K_USER_TIMER_TICK + (ULONGLONG)Rate * 10000 + W32K_USER_TIMER_TICK - 1;
    return Due - Due % W32K_USER_TIMER_TICK;
}

static
BOOLEAN
W32kTimerExpired(
    _In_ PW32K_QUEUE Queue,
    _In_ ULONGLONG Now)
{
    PW32K_TIMER Timer;
    PLIST_ENTRY Entry;

    for (Entry = Queue->Timers.Flink; Entry != &Queue->Timers; Entry = Entry->Flink)
    {
        Timer = CONTAINING_RECORD(Entry, W32K_TIMER, Link);
        if (Timer->Due <= Now)
            return TRUE;
    }
    return FALSE;
}

VOID
W32kRefreshQueueBits(
    _Inout_ PW32K_QUEUE Queue)
{
    PLIST_ENTRY Entry;
    BOOLEAN HotKey = FALSE;

    ASSERT(W32kIsUserLockedExclusive());

    if (IsListEmpty(&Queue->Posted) && !Queue->QuitPosted && !Queue->QuitTaken)
        Queue->WakeBits &= ~(QS_POSTMESSAGE | QS_ALLPOSTMESSAGE);
    for (Entry = Queue->Posted.Flink; Entry != &Queue->Posted && !HotKey; Entry = Entry->Flink)
        HotKey = CONTAINING_RECORD(Entry, W32K_POSTED_MESSAGE, Link)->Message.message == WM_HOTKEY;
    if (!HotKey)
        Queue->WakeBits &= ~QS_HOTKEY;
    if (IsListEmpty(&Queue->Sent) && IsListEmpty(&Queue->Results) && IsListEmpty(&Queue->WinEvents))
        Queue->WakeBits &= ~QS_SENDMESSAGE;
    if (W32kTimerExpired(Queue, KeQueryInterruptTime()))
    {
        if (!(Queue->WakeBits & QS_TIMER))
            Queue->ChangedBits |= QS_TIMER;
        Queue->WakeBits |= QS_TIMER;
    }
    else
    {
        Queue->WakeBits &= ~QS_TIMER;
    }
    if (Queue->PaintCount == 0)
        Queue->WakeBits &= ~QS_PAINT;
    Queue->WakeBits &= ~(W32K_QS_INPUT_MESSAGES & ~W32kInputMessageBits(Queue));
    if (IsListEmpty(&Queue->Events) && Queue->LeftWindow == NULL)
        Queue->WakeBits &= ~W32K_QS_EVENT;
}

static
VOID
W32kReleaseSent(
    _Inout_ PW32K_SENT_MESSAGE Sent)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Sent->References > 0);

    if (--Sent->References != 0)
        return;
    ASSERT(Sent->Sender == NULL || Sent->Kind == W32kSentNotify || IsListEmpty(&Sent->SenderLink));
    if (Sent->Hook != NULL)
        W32kReleaseHookRequest(Sent->Hook);
    if (Sent->Copy != NULL)
        ExFreePoolWithTag(Sent->Copy, W32K_TAG_MESSAGE);
    if (Sent->SenderThread != NULL)
        ObDereferenceObject(Sent->SenderThread);
    ExFreePoolWithTag(Sent, W32K_TAG_MESSAGE);
}

/* What InSendMessageEx tells about the message that a thread is receiving */
static
ULONG
W32kSentFlags(
    _In_ const W32K_SENT_MESSAGE *Sent)
{
    ASSERT(W32kIsUserLocked());

    switch (Sent->Kind)
    {
        case W32kSentNotify:
            return W32K_ISMEX_NOTIFY;
        case W32kSentCallback:
            return (Sent->Callback != 0 ? W32K_ISMEX_CALLBACK : W32K_ISMEX_NOTIFY) |
                   (Sent->Replied ? W32K_ISMEX_REPLIED : 0);
        default:
            /* Nobody waits for the answer once the sender has ended */
            return (Sent->SenderThread != NULL && PsIsThreadTerminating(Sent->SenderThread) ? W32K_ISMEX_NOTIFY
                                                                                           : W32K_ISMEX_SEND) |
                   (Sent->Replied ? W32K_ISMEX_REPLIED : 0);
    }
}

ULONG
W32kReceivedMessageFlags(
    _In_ PW32K_QUEUE Queue)
{
    ASSERT(W32kIsUserLocked());

    if (IsListEmpty(&Queue->Receiving))
        return 0;
    return W32kSentFlags(CONTAINING_RECORD(Queue->Receiving.Flink, W32K_SENT_MESSAGE, Link));
}

/* The answer to a message sent with a callback goes to the sender as soon as there is one */
static
VOID
W32kPassResult(
    _Inout_ PW32K_SENT_MESSAGE Sent)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Sent->Kind == W32kSentCallback);
    ASSERT(Sent->Replied);
    ASSERT(IsListEmpty(&Sent->ResultLink));

    if (Sent->Sender == NULL)
        return;
    InsertTailList(&Sent->Sender->Results, &Sent->ResultLink);
    W32kWakeQueue(Sent->Sender, QS_SENDMESSAGE);
}

static
VOID
W32kDetachSender(
    _Inout_ PW32K_SENT_MESSAGE Sent)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!IsListEmpty(&Sent->SenderLink))
    {
        RemoveEntryList(&Sent->SenderLink);
        InitializeListHead(&Sent->SenderLink);
    }
    Sent->Sender = NULL;
}

static
VOID
W32kCompleteSent(
    _Inout_ PW32K_SENT_MESSAGE Sent,
    _In_ LRESULT Result)
{
    BOOLEAN Answered = Sent->Replied;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Sent->State == W32kSentReceiving);
    ASSERT(Sent->Kind != W32kSentWinEvent || Sent->Receiver->Exiting);

    RemoveEntryList(&Sent->Link);
    InitializeListHead(&Sent->Link);
    if (!Sent->Replied)
    {
        Sent->Replied = TRUE;
        Sent->Result = Result;
    }

    Sent->State = W32kSentReplied;
    if (Sent->Kind == W32kSentSync)
        KeSetEvent(&Sent->Done, W32K_MESSAGE_INCREMENT, FALSE);
    else if (Sent->Kind == W32kSentCallback && !Answered)
        W32kPassResult(Sent);
    W32kReleaseSent(Sent);
}

static
VOID
W32kCallSendAsyncCallback(
    _Inout_ PW32K_SENT_MESSAGE Sent)
{
    W32K_SEND_ASYNC_PARAMS Params;

    if (Sent->Callback == 0)
        return;
    Params.Callback = Sent->Callback;
    Params.Window = Sent->Window;
    Params.Message = Sent->Message;
    Params.Data = Sent->CallbackData;
    Params.Result = Sent->Result;
    W32kCallClient(W32kCallbackSendAsyncCallback, &Params, sizeof(Params), NULL, NULL);
}

static
BOOLEAN
W32kDispatchCallbackResult(
    _Inout_ PW32K_QUEUE Queue)
{
    PW32K_SENT_MESSAGE Sent;

    ASSERT(W32kIsUserLockedExclusive());

    if (IsListEmpty(&Queue->Results))
        return FALSE;

    Sent = CONTAINING_RECORD(RemoveHeadList(&Queue->Results), W32K_SENT_MESSAGE, ResultLink);
    InitializeListHead(&Sent->ResultLink);
    ASSERT(Sent->Kind == W32kSentCallback);
    ASSERT(Sent->Replied);
    ASSERT(Sent->Sender == Queue);
    W32kDetachSender(Sent);
    W32kCallSendAsyncCallback(Sent);
    W32kReleaseSent(Sent);
    return TRUE;
}

static
VOID
NTAPI
W32kReleaseSentWinEvent(
    _In_ PVOID Object)
{
    PW32K_SENT_MESSAGE Sent = Object;

    ASSERT(Sent->Kind == W32kSentWinEvent);
    ASSERT(Sent->State == W32kSentReceiving);
    ASSERT(IsListEmpty(&Sent->Link));
    ASSERT(Sent->References == 1);

    Sent->State = W32kSentReplied;
    W32kReleaseSent(Sent);
}

static
BOOLEAN
W32kDispatchOneSentMessage(
    _Inout_ PW32K_QUEUE Queue)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_SENT_MESSAGE Sent;
    PW32K_WINDOW Window;
    LRESULT Result = 0;
    ULONG PreviousFlags;
    INPUT_MESSAGE_SOURCE PreviousSource, PreviousSendSource;
    static const INPUT_MESSAGE_SOURCE Unavailable = { IMDT_UNAVAILABLE, IMO_UNAVAILABLE };

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    if (IsListEmpty(&Queue->Sent))
        return W32kDispatchCallbackResult(Queue);

    Sent = CONTAINING_RECORD(RemoveHeadList(&Queue->Sent), W32K_SENT_MESSAGE, Link);
    ASSERT(Sent->State == W32kSentQueued);
    ASSERT(Sent->Receiver == Queue);
    ASSERT(Sent->Kind != W32kSentWinEvent);
    Sent->State = W32kSentReceiving;
    if (IsListEmpty(&Queue->Sent) && IsListEmpty(&Queue->Results) && IsListEmpty(&Queue->WinEvents))
        W32kClearQueueBits(Queue, QS_SENDMESSAGE);

    InsertHeadList(&Queue->Receiving, &Sent->Link);

    PreviousFlags = W32kExchangeReceiveFlags(W32kSentFlags(Sent));
    PreviousSource = W32kExchangeMessageSource(Unavailable);
    PreviousSendSource = Queue->SendMessageSource;
    Queue->SendMessageSource = Sent->SenderSource;

    if (Sent->Hook != NULL)
    {
        Result = W32kRunHookRequest(Sent->Hook, (INT)Sent->Message, Sent->WParam, Sent->LParam, Sent->Copy,
                                    (ULONG)Sent->CopySize);
    }
    else
    {
        Window = W32kValidateWindow(Sent->Window);
        if (Window != NULL && W32kWindowQueue(Window) == Queue)
        {
            W32kThreadLock(Window, &WindowLock);
            if (Sent->FollowDpi)
                W32kFollowMonitorDpi(Window);
            else
                Result = W32kCallSentWindowProc(Window, Sent->Message, Sent->WParam,
                                                Sent->Copy != NULL ? (LPARAM)Sent->Copy : Sent->LParam,
                                                Sent->Copy != NULL ? FALSE : Sent->Ansi, Sent->Copy != NULL,
                                                W32K_WMCHAR_MAP_RECVMESSAGE, TRUE, W32kWindowVirtualDpi(Window));
            W32kThreadUnlock(&WindowLock);
        }
    }

    Queue->SendMessageSource = PreviousSendSource;
    W32kExchangeMessageSource(PreviousSource);
    W32kExchangeReceiveFlags(PreviousFlags);
    ASSERT(Sent->State == W32kSentReceiving);
    W32kCompleteSent(Sent, Result);
    return TRUE;
}

static
VOID
W32kDispatchSentMessages(
    _Inout_ PW32K_QUEUE Queue)
{
    while (W32kDispatchOneSentMessage(Queue))
        NOTHING;
}

static
VOID
W32kDispatchWinEvents(
    _Inout_ PW32K_QUEUE Queue)
{
    W32K_POOL_LOCK EventLock;
    PW32K_SENT_MESSAGE Sent;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    while (!IsListEmpty(&Queue->WinEvents))
    {
        Sent = CONTAINING_RECORD(RemoveHeadList(&Queue->WinEvents), W32K_SENT_MESSAGE, Link);
        ASSERT(Sent->Kind == W32kSentWinEvent);
        ASSERT(Sent->State == W32kSentQueued);
        ASSERT(Sent->Receiver == Queue);
        InitializeListHead(&Sent->Link);
        Sent->State = W32kSentReceiving;
        if (IsListEmpty(&Queue->Sent) && IsListEmpty(&Queue->Results) && IsListEmpty(&Queue->WinEvents))
            W32kClearQueueBits(Queue, QS_SENDMESSAGE);
        W32kPushReleaseLock(Sent, W32kReleaseSentWinEvent, &EventLock);
        W32kRunWinEventRequest(Sent->Hook, Sent->Copy, (ULONG)Sent->CopySize);
        W32kPopAndFreePoolLock(&EventLock);
        W32kDispatchSentMessages(Queue);
    }
}

static
NTSTATUS
W32kWaitQueue(
    _Inout_ PW32K_QUEUE Queue,
    _In_opt_ PVOID Extra,
    _In_opt_ PLARGE_INTEGER Timeout)
{
    PVOID Objects[2];
    ULONG Count = 0;
    ULONG Depth;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    if (Extra != NULL)
        Objects[Count++] = Extra;
    Objects[Count++] = Queue->Event;

    Depth = W32kLeaveUserForCallout();
    if (Count == 1)
        Status = KeWaitForSingleObject(Objects[0], WrUserRequest, UserMode, FALSE, Timeout);
    else
        Status = KeWaitForMultipleObjects(Count, Objects, WaitAny, WrUserRequest, UserMode, FALSE, Timeout, NULL);
    W32kEnterUserAfterCallout(Depth);
    /* A non-alertable user-mode wait ends with STATUS_USER_APC only for a thread being terminated, which has to get back to user mode to end */
    if (Status == STATUS_USER_APC)
    {
        ASSERT(PsIsThreadTerminating(PsGetCurrentThread()));
        return STATUS_THREAD_IS_TERMINATING;
    }
    return Status;
}

static
BOOLEAN
W32kMessageInRange(
    _In_ UINT Message,
    _In_ PW32K_MESSAGE_FILTER Filter)
{
    if (Filter->First == 0 && Filter->Last == 0)
        return TRUE;
    if (Filter->First <= Filter->Last)
        return Message >= Filter->First && Message <= Filter->Last;
    return Message >= Filter->First || Message <= Filter->Last;
}

static
BOOLEAN
W32kWindowMatchesFilter(
    _In_opt_ HWND Handle,
    _In_ PW32K_MESSAGE_FILTER Filter)
{
    PW32K_WINDOW Window;
    PW32K_WINDOW Wanted;

    if (Filter->Window == NULL)
        return TRUE;
    if (Filter->Window == W32K_HWND_TOPMOST)
        return Handle == NULL;
    if (Handle == Filter->Window)
        return TRUE;
    if (Handle == NULL)
        return FALSE;
    Window = W32kValidateWindow(Handle);
    Wanted = W32kValidateWindow(Filter->Window);
    return Window != NULL && Wanted != NULL && W32kIsChildOf(Window, Wanted);
}

/*
 * The time until a timer can end the wait: with a filter only a timer whose message it accepts, and without one only the
 * timers that are not reported yet. -1 when there is none.
 */
static
LONGLONG
W32kNextTimerDelay(
    _In_ PW32K_QUEUE Queue,
    _In_opt_ PW32K_MESSAGE_FILTER Filter)
{
    PW32K_TIMER Timer;
    PLIST_ENTRY Entry;
    ULONGLONG Performance;
    ULONGLONG Now = KeQueryInterruptTimePrecise(&Performance);
    ULONGLONG Next = MAXULONGLONG;
    BOOLEAN Reported = Filter == NULL && (Queue->WakeBits & QS_TIMER) != 0;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Queue->Timers.Flink; Entry != &Queue->Timers; Entry = Entry->Flink)
    {
        Timer = CONTAINING_RECORD(Entry, W32K_TIMER, Link);
        if (Reported && Timer->Due <= Now)
            continue;
        if (Filter != NULL && (!W32kMessageInRange(Timer->Message, Filter) || !W32kWindowMatchesFilter(Timer->Window, Filter)))
            continue;
        if (Timer->Due < Next)
            Next = Timer->Due;
    }
    if (Next == MAXULONGLONG)
        return -1;
    return (Next <= Now) ? 1 : (LONGLONG)(Next - Now);
}

/* Waits for the receiver to answer; any status but STATUS_SUCCESS means the message was given up and released */
static
NTSTATUS
W32kAwaitSentReply(
    _Inout_ PW32K_QUEUE Sender,
    _Inout_ PW32K_SENT_MESSAGE Sent,
    _In_ ULONG Flags,
    _In_ ULONG Timeout)
{
    LARGE_INTEGER Deadline;
    LARGE_INTEGER Wait;
    LONGLONG Remaining;
    LONGLONG HungIn;
    BOOLEAN WatchHung = (Flags & (SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG)) != 0;
    BOOLEAN Hung;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Sent->Kind == W32kSentSync);
    ASSERT(Sent->Sender == Sender);

    Deadline.QuadPart = 0;
    /* The time-out counts as signed: INFINITE is over at once */
    if (Timeout != 0)
        Deadline.QuadPart = (LONGLONG)W32kGetTickCount64() + (LONG)Timeout;

    while (!Sent->Replied)
    {
        if (!(Flags & SMTO_BLOCK) && W32kDispatchOneSentMessage(Sender))
            continue;

        KeClearEvent(Sender->Event);
        if (Sent->Replied)
            break;
        /* The receiver lives while the message waits for its reply: its teardown replies to every message it holds */
        ASSERT(Sent->Receiver != NULL);
        Hung = WatchHung && W32kIsThreadHung(Sent->Receiver->Thread);
        if (Hung && (Flags & SMTO_ABORTIFHUNG))
        {
            Status = STATUS_TIMEOUT;
        }
        else
        {
            Remaining = -1;
            if (Timeout != 0)
            {
                Remaining = Deadline.QuadPart - (LONGLONG)W32kGetTickCount64();
                /* SMTO_NOTIMEOUTIFNOTHUNG: the time-out holds only once the receiver stops reading its queue */
                if (Remaining <= 0 && (Flags & SMTO_NOTIMEOUTIFNOTHUNG) && !Hung)
                    Remaining = -1;
                else if (Remaining < 0)
                    Remaining = 0;
            }
            /* Wake when the receiver would turn hung to look at it again */
            if (WatchHung && !Hung)
            {
                HungIn = (LONGLONG)W32K_HUNG_APP_TIMEOUT + 1 - (LONG)(W32kGetTickCount() - Sent->Receiver->LastReadTime);
                if (HungIn < 1)
                    HungIn = 1;
                if (Remaining < 0 || HungIn < Remaining)
                    Remaining = HungIn;
            }
            Sender->WakeMask |= QS_SENDMESSAGE;
            if (Remaining == 0)
            {
                Status = STATUS_TIMEOUT;
            }
            else if (Remaining > 0)
            {
                Wait.QuadPart = -Remaining * 10000;
                Status = W32kWaitQueue(Sender, &Sent->Done, &Wait);
            }
            else
            {
                Status = W32kWaitQueue(Sender, &Sent->Done, NULL);
            }
            Sender->WakeMask &= ~QS_SENDMESSAGE;
            /* A wake to look at the receiver again is no time-out of the message */
            if (Status == STATUS_TIMEOUT && Remaining != 0 &&
                (Timeout == 0 || (LONGLONG)W32kGetTickCount64() < Deadline.QuadPart ||
                 (Flags & SMTO_NOTIMEOUTIFNOTHUNG)))
            {
                continue;
            }
        }

        if ((Status == STATUS_TIMEOUT || !NT_SUCCESS(Status)) && !Sent->Replied)
        {
            if (Sent->State == W32kSentQueued)
            {
                RemoveEntryList(&Sent->Link);
                InitializeListHead(&Sent->Link);
                W32kReleaseSent(Sent);
            }
            /* Nobody waits for the answer any more, which the receiver sees as a message already replied to */
            Sent->Replied = TRUE;
            W32kDetachSender(Sent);
            W32kReleaseSent(Sent);
            return (Status == STATUS_TIMEOUT) ? STATUS_TIMEOUT : Status;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
W32kSendHookRequest(
    _Inout_ PW32K_QUEUE Receiver,
    _In_ PVOID Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _In_ ULONG Timeout,
    _Out_ LRESULT *Result)
{
    PW32K_QUEUE Sender = W32kCurrentQueue();
    PW32K_SENT_MESSAGE Sent;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Sender != NULL);
    ASSERT(Receiver != Sender);
    ASSERT(!Receiver->Exiting);
    ASSERT((Data != NULL) == (Size != 0));

    *Result = 0;
    Sent = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Sent), W32K_TAG_MESSAGE);
    if (Sent == NULL)
        return STATUS_NO_MEMORY;
    if (Data != NULL)
    {
        Sent->Copy = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_MESSAGE);
        if (Sent->Copy == NULL)
        {
            ExFreePoolWithTag(Sent, W32K_TAG_MESSAGE);
            return STATUS_NO_MEMORY;
        }
        RtlCopyMemory(Sent->Copy, Data, Size);
        Sent->CopySize = Size;
    }

    InitializeListHead(&Sent->SenderLink);
    KeInitializeEvent(&Sent->Done, NotificationEvent, FALSE);
    Sent->Kind = W32kSentSync;
    Sent->State = W32kSentQueued;
    Sent->References = 2;
    Sent->Receiver = Receiver;
    Sent->Message = (UINT)Code;
    Sent->WParam = WParam;
    Sent->LParam = LParam;
    W32kReferenceUserObject(Hook);
    Sent->Hook = Hook;
    Sent->Sender = Sender;
    InsertTailList(&Sender->Outstanding, &Sent->SenderLink);
    InsertTailList(&Receiver->Sent, &Sent->Link);
    W32kWakeQueue(Receiver, QS_SENDMESSAGE);

    Status = W32kAwaitSentReply(Sender, Sent, SMTO_NORMAL, Timeout);
    if (Status != STATUS_SUCCESS)
        return Status;
    *Result = Sent->Result;
    W32kDetachSender(Sent);
    W32kReleaseSent(Sent);
    return STATUS_SUCCESS;
}

/* The WINDOWPOS that WM_NCCALCSIZE points to is checked too. A message without one is dropped, with no error. */
static
BOOLEAN
W32kHasCalcSizePosition(
    _In_ LPARAM LParam)
{
    const NCCALCSIZE_PARAMS *Params = (const NCCALCSIZE_PARAMS *)LParam;
    const WINDOWPOS *Position;
    WINDOWPOS Probe;
    BOOLEAN Readable = TRUE;

    _SEH2_TRY
    {
        ProbeForRead(Params, sizeof(*Params), sizeof(ULONG));
        Position = ReadPointerNoFence((PVOID volatile *)&Params->lppos);
        ProbeForRead(Position, sizeof(*Position), sizeof(ULONG));
        RtlCopyMemory(&Probe, Position, sizeof(Probe));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Readable = FALSE;
    }
    _SEH2_END;
    return Readable;
}

/* The captured copy of a message in place: between the view of the calling thread and the pixels of the displays */
static
VOID
W32kDpiConvertCopy(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _Inout_ PVOID Copy,
    _Out_ PW32K_DPI_MESSAGE Convert,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    NCCALCSIZE_PARAMS *Params = Copy;
    WINDOWPOS *Position;

    ASSERT(Copy != NULL);

    W32kDpiBeginMessage(Window, Message, WParam, Copy, Convert, Dpi, ToLogical);
    switch (Message)
    {
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
            *(WINDOWPOS *)Copy = Convert->Data.Position;
            break;
        case WM_GETMINMAXINFO:
            *(MINMAXINFO *)Copy = Convert->Data.MinMax;
            break;
        case WM_SIZING:
        case WM_MOVING:
            *(RECT *)Copy = Convert->Data.Rect;
            break;
        case WM_NCCALCSIZE:
            if (!WParam)
            {
                *(RECT *)Copy = Convert->Data.Rect;
                break;
            }
            Position = Params->lppos;
            *Params = Convert->Data.Calc.Params;
            Params->lppos = Position;
            *Position = Convert->Data.Calc.Position;
            break;
        case WM_NCCREATE:
        case WM_CREATE:
            *(CREATESTRUCTW *)Copy = Convert->Data.Create;
            break;
        case WM_GETTITLEBARINFOEX:
            if (ToLogical)
                W32kDpiConvertTitleBar(Copy, Dpi);
            break;
        default:
            break;
    }
}

static
LRESULT
W32kSendToOtherThread(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ PW32K_SEND_REQUEST Request)
{
    PW32K_QUEUE Receiver;
    PW32K_QUEUE Sender = W32kCurrentQueue();
    PW32K_SENT_MESSAGE Sent;
    W32K_THREAD_LOCK WindowLock;
    PVOID Copy = NULL;
    SIZE_T CopySize = 0;
    BOOLEAN Gone;
    LRESULT Result;
    NTSTATUS Status;
    W32K_DPI_MESSAGE Convert;
    ULONG CallerDpi = Request->FromCaller ? W32kCallerVirtualDpi() : 0;

    ASSERT(W32kIsUserLockedExclusive());

    if (CallerDpi != 0)
        W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, CallerDpi, FALSE);

    /* A thread may send before it has a queue of its own */
    if (Sender == NULL && W32kGetCurrentThread() != NULL && NT_SUCCESS(W32kEnsureThreadState(W32kGetCurrentThread())))
        Sender = W32kCurrentQueue();

    if (Request->Kind == W32kSentSync && Sender != NULL && W32kCompletionsActive(Sender))
    {
        W32kThreadLock(Window, &WindowLock);
        W32kDrainCompletions(Sender);
        Gone = (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) != 0;
        W32kThreadUnlock(&WindowLock);
        if (Gone)
        {
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return 0;
        }
    }

    if (!Request->KernelLParam && W32kIsPointerMessage(Message, WParam))
    {
        ASSERT(Request->Kind == W32kSentSync);
        if (!W32kIsMessageDataReadable(Message, WParam, LParam, Request->Ansi))
            return 0;
        W32kThreadLock(Window, &WindowLock);
        Status = W32kCaptureMessage(Window, Message, WParam, LParam, Request->Ansi, &Copy, &CopySize);
        Gone = (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) != 0;
        W32kThreadUnlock(&WindowLock);
        if (!NT_SUCCESS(Status) || Gone)
        {
            W32kFreeCapturedMessage(Copy);
            if (Gone)
                W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            else if (Status != STATUS_ACCESS_VIOLATION)
                W32kSetLastNtError(Status);
            return 0;
        }
        ASSERT(Copy == NULL || CopySize != 0);
    }

    Receiver = W32kWindowQueue(Window);
    ASSERT(Receiver != NULL);

    if (Receiver->Exiting || (Request->Kind != W32kSentNotify && Sender == NULL))
    {
        W32kFreeCapturedMessage(Copy);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }

    /* SMTO_ABORTIFHUNG gives up at once on a receiver that is hung */
    if (Request->Kind == W32kSentSync && (Request->Flags & SMTO_ABORTIFHUNG) && W32kIsThreadHung(Receiver->Thread))
    {
        W32kFreeCapturedMessage(Copy);
        W32kSetLastError(ERROR_TIMEOUT);
        return 0;
    }

    Sent = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Sent), W32K_TAG_MESSAGE);
    if (Sent == NULL)
    {
        W32kFreeCapturedMessage(Copy);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    if (Copy != NULL)
    {
        ASSERT(!Request->KernelLParam);
        Sent->Copy = Copy;
        Sent->CopySize = CopySize;
        if (CallerDpi != 0 && W32kDpiMessageHasRects(Message))
            W32kDpiConvertCopy(Window, Message, WParam, Copy, &Convert, CallerDpi, FALSE);
    }
    else if (Request->KernelLParam && LParam != 0 && Message != WM_DISPLAYCHANGE)
    {
        Sent->CopySize = W32kKernelLParamSize(Message, WParam, LParam);
        if (Sent->CopySize == 0)
        {
            /* FIXME: kernel data of this message cannot be passed to another thread yet */
            ExFreePoolWithTag(Sent, W32K_TAG_MESSAGE);
            return 0;
        }
        Sent->Copy = ExAllocatePoolWithTag(PagedPool, Sent->CopySize, W32K_TAG_MESSAGE);
        if (Sent->Copy == NULL)
        {
            ExFreePoolWithTag(Sent, W32K_TAG_MESSAGE);
            return 0;
        }
        RtlCopyMemory(Sent->Copy, (PVOID)LParam, Sent->CopySize);
        if (Message == WM_NCCALCSIZE && WParam)
            ((NCCALCSIZE_PARAMS *)Sent->Copy)->lppos = (WINDOWPOS *)((NCCALCSIZE_PARAMS *)Sent->Copy + 1);
    }

    InitializeListHead(&Sent->SenderLink);
    InitializeListHead(&Sent->ResultLink);
    KeInitializeEvent(&Sent->Done, NotificationEvent, FALSE);
    Sent->SenderThread = PsGetCurrentThread();
    ObReferenceObject(Sent->SenderThread);
    Sent->Kind = Request->Kind;
    Sent->State = W32kSentQueued;
    Sent->References = (Request->Kind == W32kSentNotify) ? 1 : 2;
    Sent->Receiver = Receiver;
    Sent->Window = W32kWindowHandle(Window);
    Sent->Message = Message;
    Sent->WParam = WParam;
    Sent->LParam = LParam;
    Sent->Ansi = Request->Ansi;
    Sent->Callback = Request->Callback;
    Sent->CallbackData = Request->CallbackData;
    Sent->FollowDpi = Request->FollowDpi;
    Sent->SenderSource = W32kCurrentMessageSource();
    if (Request->Kind != W32kSentNotify)
    {
        Sent->Sender = Sender;
        InsertTailList(&Sender->Outstanding, &Sent->SenderLink);
    }
    InsertTailList(&Receiver->Sent, &Sent->Link);
    W32kWakeQueue(Receiver, QS_SENDMESSAGE);
    Request->Success = TRUE;

    if (Request->Kind != W32kSentSync)
        return TRUE;

    Status = W32kAwaitSentReply(Sender, Sent, Request->Flags, Request->Timeout);
    if (Status != STATUS_SUCCESS)
    {
        Request->Success = FALSE;
        if (Status == STATUS_TIMEOUT)
            W32kSetLastError(ERROR_TIMEOUT);
        else
            W32kSetLastNtError(Status);
        return 0;
    }
    if ((Request->Flags & SMTO_ERRORONEXIT) && Sent->ReceiverExited)
    {
        Request->Success = FALSE;
        W32kDetachSender(Sent);
        W32kReleaseSent(Sent);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }

    Result = Sent->Result;
    if (Copy != NULL)
    {
        ASSERT(Sent->Copy == Copy);
        if (CallerDpi != 0 && W32kDpiMessageHasRects(Message) && W32kWindowAlive(Window))
            W32kDpiConvertCopy(Window, Message, WParam, Copy, &Convert, CallerDpi, TRUE);
        Result = W32kReturnMessage(Message, WParam, LParam, Request->Ansi,
                                   !Request->Ansi && Request->Mapping == W32K_WMCHAR_MAP_SENDMESSAGE, Sent->Copy,
                                   Sent->CopySize, Result);
    }
    else if (Sent->Copy != NULL)
    {
        RtlCopyMemory((PVOID)LParam, Sent->Copy, Sent->CopySize);
        if (Message == WM_NCCALCSIZE && WParam)
            ((NCCALCSIZE_PARAMS *)LParam)->lppos = (WINDOWPOS *)((NCCALCSIZE_PARAMS *)LParam + 1);
    }
    W32kDetachSender(Sent);
    W32kReleaseSent(Sent);
    return Result;
}

static
BOOLEAN
W32kFillClientParams(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ PW32K_SEND_REQUEST Request)
{
    W32K_WIN_PROC_PARAMS Params;
    NTSTATUS Status = STATUS_SUCCESS;

    W32kInitWinProcParams(&Params, Window, Message, WParam, LParam, Request->Ansi, Request->Mapping);
    _SEH2_TRY
    {
        ProbeForWrite(Request->ClientParams, sizeof(*Request->ClientParams), sizeof(ULONG_PTR));
        *Request->ClientParams = Params;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return NT_SUCCESS(Status);
}

static
LRESULT
W32kSendMessageRequest(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ PW32K_SEND_REQUEST Request)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_THREAD Current = W32kGetCurrentThread();
    LRESULT Result;
    W32K_SENT_MESSAGE Local;
    INPUT_MESSAGE_SOURCE Unavailable = { IMDT_UNAVAILABLE, IMO_UNAVAILABLE };
    INPUT_MESSAGE_SOURCE PreviousSource;
    W32K_POOL_LOCK CopyLock;
    HWND Handle = W32kWindowHandle(Window);
    PVOID Copy = NULL;
    SIZE_T CopySize = 0;
    ULONG VirtualDpi;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    if (Message == WM_NCCALCSIZE && WParam != 0 && !Request->KernelLParam && Request->ClientParams == NULL &&
        !W32kHasCalcSizePosition(LParam))
    {
        Request->Success = FALSE;
        return 0;
    }

    if (Message == WM_DRAWITEM && !Request->KernelLParam && Request->Kind == W32kSentSync && LParam != 0 &&
        (Window->Thread != Current || Request->ClientParams == NULL || W32kIsHooked(WH_CALLWNDPROC) || W32kIsHooked(WH_CALLWNDPROCRET)) &&
        !W32kIsDrawItemSendable(LParam))
    {
        Request->Success = TRUE;
        return 0;
    }

    /* No callback with 1 as its data asks to queue the message even to a window of the calling thread */
    if (Window->Thread != NULL &&
        (Window->Thread != Current ||
         (Request->Kind == W32kSentCallback && Request->Callback == 0 && Request->CallbackData == 1)))
    {
        return W32kSendToOtherThread(Window, Message, WParam, LParam, Request);
    }

    /* FIXME: rectangles that a thread sends to a window of its own with the other scale arrive as they are */
    VirtualDpi = W32kWindowVirtualDpi(Window);
    if (Request->FromCaller && (W32kCallerVirtualDpi() != 0) == (VirtualDpi != 0))
    {
        VirtualDpi = 0;
    }
    else if (Request->FromCaller && VirtualDpi == 0)
    {
        W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, W32kCallerVirtualDpi(), FALSE);
    }
    else if (Request->FromCaller)
    {
        W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, VirtualDpi, TRUE);
        VirtualDpi = 0;
    }

    Request->Success = TRUE;
    if (Request->ClientParams != NULL && Window->ServerProc == NULL && Request->Kind == W32kSentSync &&
        !W32kIsHooked(WH_CALLWNDPROC) && !W32kIsHooked(WH_CALLWNDPROCRET))
    {
        Request->ClientDispatch = W32kFillClientParams(Window, Message, WParam, LParam, Request);
        return 0;
    }
    if (!Request->KernelLParam && W32kIsPointerMessage(Message, WParam))
    {
        Request->Success = W32kIsMessageDataReadable(Message, WParam, LParam, Request->Ansi);
        if (!Request->Success || !W32kIsLateMessageDataReadable(Message, WParam, LParam))
            return 0;
    }

    W32kThreadLock(Window, &WindowLock);
    if (Request->FromCaller && !Request->KernelLParam && Request->Kind == W32kSentSync && Window->ServerProc == NULL &&
        W32kIsCopiedForOwnWindow(Message, WParam, LParam))
    {
        ASSERT(VirtualDpi == 0);
        Status = W32kCaptureMessage(Window, Message, WParam, LParam, Request->Ansi, &Copy, &CopySize);
        if (!NT_SUCCESS(Status) || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        {
            W32kFreeCapturedMessage(Copy);
            W32kThreadUnlock(&WindowLock);
            if (!NT_SUCCESS(Status) && Status != STATUS_ACCESS_VIOLATION)
                W32kSetLastNtError(Status);
            return 0;
        }
        ASSERT(Copy != NULL);
        ASSERT(CopySize != 0);
        W32kPushPoolLock(Copy, W32K_TAG_MESSAGE, &CopyLock);
    }
    PreviousSource = W32kExchangeMessageSource(Unavailable);
    if (Copy != NULL)
        Result = W32kCallSentWindowProc(Window, Message, WParam, (LPARAM)Copy, FALSE, TRUE, Request->Mapping, FALSE, 0);
    else
        Result = W32kCallSentWindowProc(Window, Message, WParam, LParam, Request->KernelLParam ? FALSE : Request->Ansi,
                                        Request->KernelLParam, Request->Mapping, FALSE, VirtualDpi);
    W32kExchangeMessageSource(PreviousSource);
    if (Copy != NULL)
    {
        Result = W32kReturnOwnMessage(Message, WParam, LParam, Request->Ansi, Copy, CopySize, Result);
        W32kPopAndFreePoolLock(&CopyLock);
    }
    else if (!Request->KernelLParam)
    {
        W32kCheckReturnedNumber(Message, LParam);
    }
    W32kThreadUnlock(&WindowLock);

    if (Request->Kind == W32kSentCallback)
    {
        RtlZeroMemory(&Local, sizeof(Local));
        Local.Callback = Request->Callback;
        Local.CallbackData = Request->CallbackData;
        Local.Window = Handle;
        Local.Message = Message;
        Local.Result = Result;
        W32kCallSendAsyncCallback(&Local);
        return TRUE;
    }
    return (Request->Kind == W32kSentNotify) ? TRUE : Result;
}

LRESULT
W32kSendMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN KernelLParam)
{
    W32K_SEND_REQUEST Request;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return 0;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Kind = W32kSentSync;
    Request.KernelLParam = KernelLParam;
    Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGE;
    return W32kSendMessageRequest(Window, Message, WParam, LParam, &Request);
}

ULONG
W32kSnapshotChildren(
    _In_opt_ PW32K_WINDOW Parent,
    _Outptr_result_maybenull_ HWND **Handles,
    _Out_ PW32K_POOL_LOCK Lock)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    ULONG Index = 0;

    ASSERT(W32kIsUserLocked());

    *Handles = NULL;
    if (Parent == NULL)
        return 0;
    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
        Count++;
    if (Count == 0)
        return 0;
    *Handles = ExAllocatePoolWithTag(PagedPool, Count * sizeof(HWND), W32K_TAG_MESSAGE);
    if (*Handles == NULL)
        return 0;
    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
        (*Handles)[Index++] = W32kWindowHandle(CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink));
    ASSERT(Index == Count);
    W32kPushPoolLock(*Handles, W32K_TAG_MESSAGE, Lock);
    return Count;
}

static
PW32K_WINDOW
W32kNextDescendant(
    _In_ PW32K_WINDOW Parent,
    _In_ PW32K_WINDOW Window)
{
    if (!IsListEmpty(&Window->Children))
        return CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink);
    while (Window != Parent)
    {
        ASSERT(Window->Parent != NULL);
        if (Window->SiblingLink.Flink != &Window->Parent->Children)
            return CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink);
        Window = Window->Parent;
    }
    return NULL;
}

/* The windows below a window, each one before its own children */
ULONG
W32kSnapshotDescendants(
    _In_ PW32K_WINDOW Parent,
    _Outptr_result_maybenull_ HWND **Handles,
    _Out_ PW32K_POOL_LOCK Lock)
{
    PW32K_WINDOW Window;
    ULONG Count = 0;
    ULONG Index = 0;

    ASSERT(W32kIsUserLocked());

    *Handles = NULL;
    for (Window = W32kNextDescendant(Parent, Parent); Window != NULL; Window = W32kNextDescendant(Parent, Window))
        Count++;
    if (Count == 0)
        return 0;
    *Handles = ExAllocatePoolWithTag(PagedPool, Count * sizeof(HWND), W32K_TAG_MESSAGE);
    if (*Handles == NULL)
        return 0;
    for (Window = W32kNextDescendant(Parent, Parent); Window != NULL; Window = W32kNextDescendant(Parent, Window))
        (*Handles)[Index++] = W32kWindowHandle(Window);
    ASSERT(Index == Count);
    W32kPushPoolLock(*Handles, W32K_TAG_MESSAGE, Lock);
    return Count;
}

ULONG
W32kSnapshotTopLevel(
    _In_ PW32K_DESKTOP Desktop,
    _Outptr_result_maybenull_ HWND **Handles,
    _Out_ PW32K_POOL_LOCK Lock)
{
    return W32kSnapshotChildren(W32kGetDesktopWindow(Desktop), Handles, Lock);
}

VOID
W32kFreeSnapshot(
    _In_ HWND *Handles,
    _Inout_ PW32K_POOL_LOCK Lock)
{
    ASSERT(Handles != NULL);
    ASSERT(Lock->Pool == Handles);
    ASSERT(Lock->Tag == W32K_TAG_MESSAGE);

    W32kPopAndFreePoolLock(Lock);
}

static
LRESULT
W32kBroadcastSend(
    _In_ PW32K_DESKTOP Desktop,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ PW32K_SEND_REQUEST Request)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    W32K_SEND_REQUEST Each;
    PW32K_WINDOW Window;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL || Desktop == NULL || Desktop->FullState == NULL)
        return 0;

    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window == NULL || Window->Thread == NULL || (Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
            continue;
        if (!Request->KernelLParam && !W32kMessageFilterAllows(W32Thread, Window, Message))
            continue;
        Each = *Request;
        Each.ClientParams = NULL;
        W32kSendMessageRequest(Window, Message, WParam, LParam, &Each);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
    Request->Success = TRUE;
    return 1;
}

/* The meaning of these messages is up to each window class, so a broadcast of one reaches nobody */
static
BOOLEAN
W32kIsPrivateMessage(
    _In_ UINT Message)
{
    return Message >= WM_USER && Message < 0xC000;
}

/* A message whose lParam has to point to a structure is not delivered without one */
static
BOOLEAN
W32kMessageLacksData(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    if (LParam != 0)
        return FALSE;
    switch (Message)
    {
        case WM_GETTEXT:
        case LB_GETSELITEMS:
            return WParam != 0;
        case WM_DEVICECHANGE:
            return (WParam & 0x8000) != 0;
        case WM_GETMINMAXINFO:
        case W32K_WM_KLUDGEMINRECT:
        case WM_NCCALCSIZE:
        case WM_NCCREATE:
        case WM_STYLECHANGED:
        case WM_STYLECHANGING:
        case WM_COPYDATA:
        case W32K_WM_COPYGLOBALDATA:
        case WM_WINDOWPOSCHANGED:
        case WM_WINDOWPOSCHANGING:
        case WM_SIZING:
        case WM_MOVING:
        case WM_DPICHANGED:
        case WM_GETDPISCALEDSIZE:
        case WM_MEASUREITEM:
        case WM_DELETEITEM:
        case WM_COMPAREITEM:
        case WM_DRAWITEM:
        case WM_HELP:
        case WM_GETTITLEBARINFOEX:
        case WM_NEXTMENU:
        case WM_ASKCBFORMATNAME:
        case WM_MDICREATE:
        case EM_SETRECT:
        case EM_SETRECTNP:
        case EM_GETLINE:
        case SBM_SETSCROLLINFO:
        case SBM_GETSCROLLINFO:
        case SBM_GETSCROLLBARINFO:
        case CB_GETCOMBOBOXINFO:
        case LB_GETITEMRECT:
            return TRUE;
        default:
            return FALSE;
    }
}

static
LRESULT
W32kSendMessageService(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ PW32K_SEND_REQUEST Request)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    /* A notice of the kernel carries a copy of its data */
    if (Request->Kind != W32kSentSync && !(Request->KernelLParam && Request->Kind == W32kSentNotify) &&
        W32kIsSyncOnlyMessage(Message, WParam))
    {
        W32kSetLastError(ERROR_MESSAGE_SYNC_ONLY);
        return FALSE;
    }

    if ((Handle == W32K_HWND_BROADCAST || Handle == W32K_HWND_TOPMOST) && W32kIsPrivateMessage(Message))
    {
        Request->Success = TRUE;
        return TRUE;
    }
    if (Handle == W32K_HWND_BROADCAST || Handle == W32K_HWND_TOPMOST)
        return W32kBroadcastSend(W32kGetCurrentThread() != NULL ? W32kGetCurrentThread()->Desktop : NULL, Message,
                                 WParam, LParam, Request);

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (!Request->KernelLParam && !W32kMessageFilterAllows(W32kGetCurrentThread(), Window, Message))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    if (W32kMessageLacksData(Message, WParam, LParam))
        return 0;
    return W32kSendMessageRequest(Window, Message, WParam, LParam, Request);
}

BOOLEAN
W32kSendNotifyMessage(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_SEND_REQUEST Request;
    LRESULT Result;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Kind = W32kSentNotify;
    Request.KernelLParam = TRUE;
    Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
    Result = W32kSendMessageService(Handle, Message, WParam, LParam, &Request);
    return Result != 0;
}

/* A notice of the system waits in the queue of the window's thread, also when that is the calling thread */
static
VOID
W32kQueueSystemRequest(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN FollowDpi)
{
    W32K_SEND_REQUEST Request;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || Window->Thread == NULL || W32kWindowQueue(Window) == NULL)
        return;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Kind = W32kSentNotify;
    Request.KernelLParam = TRUE;
    Request.FollowDpi = FollowDpi;
    Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
    W32kSendToOtherThread(Window, Message, WParam, LParam, &Request);
}

VOID
W32kQueueSystemMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PAGED_CODE();
    W32kQueueSystemRequest(Window, Message, WParam, LParam, FALSE);
}

VOID
W32kQueueDpiFollow(
    _In_ PW32K_WINDOW Window)
{
    PAGED_CODE();
    W32kQueueSystemRequest(Window, WM_NULL, 0, 0, TRUE);
}

/* A notice of the system to the top-level windows of a desktop, as HWND_BROADCAST gives it on the caller's own */
VOID
W32kSendNotifyDesktop(
    _In_ PW32K_DESKTOP Desktop,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_SEND_REQUEST Request;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Kind = W32kSentNotify;
    Request.KernelLParam = TRUE;
    Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
    W32kBroadcastSend(Desktop, Message, WParam, LParam, &Request);
}

LRESULT
W32kSendMessageTimeout(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ UINT Flags,
    _In_ UINT Timeout,
    _Out_opt_ PBOOLEAN Success)
{
    W32K_SEND_REQUEST Request;
    LRESULT Result;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Kind = W32kSentSync;
    Request.KernelLParam = TRUE;
    Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
    Request.Flags = Flags;
    Request.Timeout = Timeout;
    Result = W32kSendMessageService(Handle, Message, WParam, LParam, &Request);
    if (Success != NULL)
        *Success = Request.Success;
    return Result;
}

static
VOID
W32kLinkPosted(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_POSTED_MESSAGE Posted)
{
    ASSERT(W32kIsUserLockedExclusive());

    InsertTailList(&Queue->Posted, &Posted->Link);
    Queue->PostedCount++;
    ASSERT(Queue->PostedCount != 0);
}

static
VOID
W32kUnlinkPosted(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_POSTED_MESSAGE Posted)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->PostedCount != 0);

    RemoveEntryList(&Posted->Link);
    Queue->PostedCount--;
    ASSERT((Queue->PostedCount == 0) == (IsListEmpty(&Queue->Posted) != FALSE));
}

BOOLEAN
W32kPostMessage(
    _In_ PW32K_QUEUE Queue,
    _In_opt_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_POSTED_MESSAGE Posted;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue->Exiting || Queue->PostedCount >= W32K_MAX_POSTED_MESSAGES)
        return FALSE;

    Posted = ExAllocatePoolZero(PagedPool, sizeof(*Posted), W32K_TAG_MESSAGE);
    if (Posted == NULL)
        return FALSE;
    Posted->Message.hwnd = Window;
    Posted->Message.message = Message;
    Posted->Message.wParam = WParam;
    Posted->Message.lParam = LParam;
    Posted->Message.time = W32kGetTickCount();
    Posted->Message.pt.x = (SHORT)LOWORD(W32kGetMessagePos());
    Posted->Message.pt.y = (SHORT)HIWORD(W32kGetMessagePos());
    W32kLinkPosted(Queue, Posted);
    W32kWakeQueue(Queue, QS_POSTMESSAGE | QS_ALLPOSTMESSAGE | (Message == WM_HOTKEY ? QS_HOTKEY : 0));
    return TRUE;
}

NTSTATUS
W32kPostDdeMessage(
    _In_ PW32K_QUEUE Queue,
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID UserData,
    _In_ ULONG Size)
{
    PW32K_POSTED_MESSAGE Posted;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message >= WM_DDE_FIRST && Message <= WM_DDE_LAST);

    if (Queue->Exiting)
        return STATUS_SUCCESS;
    if (Queue->PostedCount >= W32K_MAX_POSTED_MESSAGES)
        return STATUS_QUOTA_EXCEEDED;
    if (Size != 0 && UserData == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Size > MAXULONG - sizeof(*Posted))
        return STATUS_NO_MEMORY;

    Posted = ExAllocatePoolZero(PagedPool, sizeof(*Posted) + Size, W32K_TAG_MESSAGE);
    if (Posted == NULL)
        return STATUS_NO_MEMORY;
    Posted->DdeData = (PUCHAR)(Posted + 1);
    Posted->DdeSize = Size;
    Posted->DdePacked = TRUE;
    if (Size != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserData, Size, sizeof(UCHAR));
            RtlCopyMemory(Posted->DdeData, UserData, Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Posted, W32K_TAG_MESSAGE);
            return Status;
        }
    }
    Posted->Message.hwnd = Window;
    Posted->Message.message = Message;
    Posted->Message.wParam = WParam;
    Posted->Message.lParam = LParam;
    Posted->Message.time = W32kGetTickCount();
    Posted->Message.pt.x = (SHORT)LOWORD(W32kGetMessagePos());
    Posted->Message.pt.y = (SHORT)HIWORD(W32kGetMessagePos());
    W32kLinkPosted(Queue, Posted);
    W32kWakeQueue(Queue, QS_POSTMESSAGE | QS_ALLPOSTMESSAGE);
    return STATUS_SUCCESS;
}

/* A DDE message posted to another process goes through user32, which packs its global memory for the receiver */
static
BOOLEAN
W32kPostDdeThroughClient(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_POST_DDE_PARAMS Params;
    W32K_THREAD_LOCK Lock;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Thread != NULL);

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Window = W32kWindowHandle(Window);
    Params.Message = Message;
    Params.WParam = WParam;
    Params.LParam = LParam;
    Params.DestinationThreadId = HandleToUlong(PsGetThreadId(Window->Thread->Thread));
    W32kThreadLock(Window, &Lock);
    Status = W32kCallClient(W32kCallbackPostDDEMessage, &Params, sizeof(Params), NULL, NULL);
    W32kThreadUnlock(&Lock);
    return Status == STATUS_SUCCESS;
}

static
VOID
W32kRemoveTimer(
    _Inout_ PW32K_TIMER Timer)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!IsListEmpty(&Timer->Link));

    RemoveEntryList(&Timer->Link);
    InitializeListHead(&Timer->Link);
    W32kDestroyUserObject(Timer);
}

VOID
W32kRemoveWindowMessages(
    _In_ PW32K_WINDOW Window)
{
    PW32K_QUEUE Queue = W32kWindowQueue(Window);
    HWND Handle = W32kWindowHandle(Window);
    PW32K_POSTED_MESSAGE Posted;
    PW32K_TIMER Timer;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL)
        return;

    W32kRemoveInputMessages(Queue, Handle);
    for (Entry = Queue->Posted.Flink; Entry != &Queue->Posted; Entry = Next)
    {
        Next = Entry->Flink;
        Posted = CONTAINING_RECORD(Entry, W32K_POSTED_MESSAGE, Link);
        if (Posted->Message.hwnd == Handle && Posted->Busy)
        {
            Posted->Dropped = TRUE;
        }
        else if (Posted->Message.hwnd == Handle && Posted->Message.message == WM_QUIT)
        {
            /* It ends the message loop of the thread also without its window; the first one counts */
            if (!Queue->QuitPosted)
            {
                Queue->QuitPosted = TRUE;
                Queue->QuitCode = (INT)Posted->Message.wParam;
            }
            W32kUnlinkPosted(Queue, Posted);
            ExFreePoolWithTag(Posted, W32K_TAG_MESSAGE);
        }
        else if (Posted->Message.hwnd == Handle)
        {
            W32kUnlinkPosted(Queue, Posted);
            ExFreePoolWithTag(Posted, W32K_TAG_MESSAGE);
        }
    }
    for (Entry = Queue->Timers.Flink; Entry != &Queue->Timers; Entry = Next)
    {
        Next = Entry->Flink;
        Timer = CONTAINING_RECORD(Entry, W32K_TIMER, Link);
        if (Timer->Window == Handle)
        {
            W32kRemoveTimer(Timer);
        }
    }
    W32kRefreshQueueBits(Queue);
}

NTSTATUS
W32kCreateQueue(
    _Inout_ PW32K_THREAD W32Thread)
{
    OBJECT_ATTRIBUTES Attributes;
    PW32K_QUEUE Queue;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread->FullState == NULL);

    Queue = ExAllocatePoolZero(PagedPool, sizeof(*Queue), W32K_TAG_QUEUE);
    if (Queue == NULL)
        return STATUS_NO_MEMORY;
    Queue->Input = W32kAllocInputQueue();
    if (Queue->Input == NULL)
    {
        ExFreePoolWithTag(Queue, W32K_TAG_QUEUE);
        return STATUS_NO_MEMORY;
    }

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Status = ZwCreateEvent(&Queue->EventHandle, SYNCHRONIZE, &Attributes, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        W32kReleaseInputQueue(Queue->Input);
        ExFreePoolWithTag(Queue, W32K_TAG_QUEUE);
        return Status;
    }
    Status = ObReferenceObjectByHandle(Queue->EventHandle, SYNCHRONIZE, *ExEventObjectType, UserMode,
                                       (PVOID *)&Queue->Event, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = W32kProtectClientHandle(Queue->EventHandle);
        if (!NT_SUCCESS(Status))
            ObDereferenceObject(Queue->Event);
    }
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Queue->EventHandle, UserMode);
        W32kReleaseInputQueue(Queue->Input);
        ExFreePoolWithTag(Queue, W32K_TAG_QUEUE);
        return Status;
    }

    Queue->Thread = W32Thread;
    InitializeListHead(&Queue->Posted);
    InitializeListHead(&Queue->Sent);
    InitializeListHead(&Queue->WinEvents);
    InitializeListHead(&Queue->Receiving);
    InitializeListHead(&Queue->Outstanding);
    InitializeListHead(&Queue->Results);
    InitializeListHead(&Queue->Timers);
    InitializeListHead(&Queue->Windows);
    InitializeListHead(&Queue->Events);
    InitializeListHead(&Queue->InputContexts);
    W32kInitializeCompletions(Queue);
    Queue->NextTimerId = W32K_FIRST_THREAD_TIMER;
    Queue->LastReadTime = W32kGetTickCount();
    W32Thread->FullState = Queue;
    Queue->ForegroundRight = W32kStartsInForeground(W32Thread);
    return STATUS_SUCCESS;
}

/* Not hung: a thread waiting for input, one of a GUI process still starting up, or one that read its queue lately */
BOOLEAN
W32kIsThreadHung(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLocked());

    Queue = W32kThreadQueue(W32Thread);
    if (Queue == NULL || Queue->Exiting)
        return FALSE;
    /* A wait for a sent reply alone is no wait for input: a thread blocked on a hung thread hangs too */
    if ((Queue->WakeMask & ~QS_SENDMESSAGE) != 0)
        return FALSE;
    FullProcess = W32kFullProcess(W32Thread->Process);
    if (FullProcess != NULL && FullProcess->GuiImage && !FullProcess->StartedUp)
        return FALSE;
    return W32kGetTickCount() - Queue->LastReadTime > W32K_HUNG_APP_TIMEOUT;
}

VOID
W32kDestroyQueue(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_SENT_MESSAGE Sent;
    PW32K_POSTED_MESSAGE Posted;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL)
        return;
    ASSERT(IsListEmpty(&Queue->Windows));
    Queue->Exiting = TRUE;

    while (!IsListEmpty(&Queue->Receiving))
    {
        Sent = CONTAINING_RECORD(Queue->Receiving.Flink, W32K_SENT_MESSAGE, Link);
        Sent->ReceiverExited = TRUE;
        W32kCompleteSent(Sent, 0);
    }
    while (!IsListEmpty(&Queue->Sent))
    {
        Sent = CONTAINING_RECORD(Queue->Sent.Flink, W32K_SENT_MESSAGE, Link);
        Sent->State = W32kSentReceiving;
        Sent->ReceiverExited = TRUE;
        W32kCompleteSent(Sent, 0);
    }
    while (!IsListEmpty(&Queue->WinEvents))
    {
        Sent = CONTAINING_RECORD(Queue->WinEvents.Flink, W32K_SENT_MESSAGE, Link);
        Sent->State = W32kSentReceiving;
        W32kCompleteSent(Sent, 0);
    }
    while (!IsListEmpty(&Queue->Results))
    {
        Sent = CONTAINING_RECORD(RemoveHeadList(&Queue->Results), W32K_SENT_MESSAGE, ResultLink);
        InitializeListHead(&Sent->ResultLink);
        W32kDetachSender(Sent);
        W32kReleaseSent(Sent);
    }
    while (!IsListEmpty(&Queue->Outstanding))
    {
        Sent = CONTAINING_RECORD(Queue->Outstanding.Flink, W32K_SENT_MESSAGE, SenderLink);
        ASSERT(Sent->Sender == Queue);
        if (Sent->State == W32kSentQueued)
        {
            RemoveEntryList(&Sent->Link);
            InitializeListHead(&Sent->Link);
            Sent->State = W32kSentReplied;
            W32kReleaseSent(Sent);
        }
        W32kDetachSender(Sent);
        W32kReleaseSent(Sent);
    }
    while (!IsListEmpty(&Queue->Posted))
    {
        Posted = CONTAINING_RECORD(Queue->Posted.Flink, W32K_POSTED_MESSAGE, Link);
        ASSERT(!Posted->Busy);
        W32kUnlinkPosted(Queue, Posted);
        ExFreePoolWithTag(Posted, W32K_TAG_MESSAGE);
    }
    W32kRemoveInputMessages(Queue, NULL);
    ASSERT(!W32kHasInputMessages(Queue));
    W32kSetCurrentRawInput(Queue, NULL);
    W32kFreeQueueEvents(Queue);
    while (!IsListEmpty(&Queue->Timers))
    {
        W32kRemoveTimer(CONTAINING_RECORD(Queue->Timers.Flink, W32K_TIMER, Link));
    }

    W32kCloseCompletions(Queue);
    W32kCloseClientHandle(Queue->EventHandle, Queue->Event);
    ObDereferenceObject(Queue->Event);
    W32kDetachExitingThread(W32Thread);
    W32kAddCursorLevel(Queue, -Queue->CursorLevel);
    W32kReleaseInputQueue(Queue->Input);
    W32Thread->FullState = NULL;
    ExFreePoolWithTag(Queue, W32K_TAG_QUEUE);
}

static
VOID
NTAPI
W32kReleaseUnpackingDde(
    _In_ PVOID Object)
{
    PW32K_POSTED_MESSAGE Posted = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Posted->Busy);

    Posted->Busy = FALSE;
}

/* The receiver's user32 remakes the global memory of a packed DDE message; a message it cannot unpack is dropped */
static
BOOLEAN
W32kUnpackPostedDde(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_POSTED_MESSAGE Posted)
{
    W32K_UNPACK_DDE_RESULT Result;
    PW32K_UNPACK_DDE_PARAMS Params;
    W32K_POOL_LOCK ParamsLock;
    W32K_POOL_LOCK PostedLock;
    BOOLEAN Unpacked = FALSE;
    ULONG OutputLength;
    PVOID Output;
    SIZE_T Length;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Posted->DdePacked);
    ASSERT(!Posted->Busy);
    ASSERT(!Posted->Dropped);

    Length = FIELD_OFFSET(W32K_UNPACK_DDE_PARAMS, Data) + (SIZE_T)Posted->DdeSize;
    Params = (Length <= MAXULONG) ? ExAllocatePoolZero(PagedPool, Length, W32K_TAG_MESSAGE) : NULL;
    if (Params != NULL)
    {
        Params->Window = Posted->Message.hwnd;
        Params->Message = Posted->Message.message;
        Params->WParam = Posted->Message.wParam;
        Params->LParam = Posted->Message.lParam;
        RtlCopyMemory(Params->Data, Posted->DdeData, Posted->DdeSize);
        Posted->Busy = TRUE;
        W32kPushReleaseLock(Posted, W32kReleaseUnpackingDde, &PostedLock);
        W32kPushPoolLock(Params, W32K_TAG_MESSAGE, &ParamsLock);
        Status = W32kCallClient(W32kCallbackUnpackDDEMessage, Params, (ULONG)Length, &Output, &OutputLength);
        ASSERT(W32kIsUserLockedExclusive());
        W32kPopAndFreePoolLock(&ParamsLock);
        W32kPopAndFreePoolLock(&PostedLock);
        if (NT_SUCCESS(Status) && Output != NULL && OutputLength == sizeof(Result))
        {
            _SEH2_TRY
            {
                ProbeForRead(Output, sizeof(Result), sizeof(UCHAR));
                Result = *(volatile W32K_UNPACK_DDE_RESULT *)Output;
                Unpacked = TRUE;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Unpacked = FALSE;
            }
            _SEH2_END;
        }
    }
    if (!Unpacked || Posted->Dropped)
    {
        W32kUnlinkPosted(Queue, Posted);
        ExFreePoolWithTag(Posted, W32K_TAG_MESSAGE);
        return FALSE;
    }
    Posted->Message.wParam = Result.WParam;
    Posted->Message.lParam = Result.LParam;
    Posted->DdePacked = FALSE;
    return TRUE;
}

static
BOOLEAN
W32kPeekPosted(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_MESSAGE_FILTER Filter,
    _Out_ PMSG Message)
{
    PW32K_POSTED_MESSAGE Posted;
    PLIST_ENTRY Entry;

    for (Entry = Queue->Posted.Flink; Entry != &Queue->Posted; Entry = Entry->Flink)
    {
        Posted = CONTAINING_RECORD(Entry, W32K_POSTED_MESSAGE, Link);
        if (Posted->Busy || !W32kMessageInRange(Posted->Message.message, Filter) ||
            !W32kWindowMatchesFilter(Posted->Message.hwnd, Filter))
            continue;
        if (Posted->DdePacked && !W32kUnpackPostedDde(Queue, Posted))
        {
            Entry = &Queue->Posted;
            continue;
        }

        *Message = Posted->Message;
        Queue->MessageExtra = Posted->ExtraInfo;
        RtlZeroMemory(&Queue->MessageSource, sizeof(Queue->MessageSource));
        if (Filter->Flags & PM_REMOVE)
        {
            W32kUnlinkPosted(Queue, Posted);
            ExFreePoolWithTag(Posted, W32K_TAG_MESSAGE);
            W32kSetCurrentRawInput(Queue, NULL);
        }
        return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kMouseFilterInRange(
    _In_ PW32K_MESSAGE_FILTER Filter)
{
    UINT Message;

    for (Message = WM_NCMOUSEMOVE; Message <= WM_NCXBUTTONDBLCLK; Message++)
    {
        if (W32kMessageInRange(Message, Filter))
            return TRUE;
    }
    for (Message = WM_MOUSEFIRST; Message <= WM_MOUSELAST; Message++)
    {
        if (W32kMessageInRange(Message, Filter))
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kKeyFilterInRange(
    _In_ PW32K_MESSAGE_FILTER Filter)
{
    UINT Message;

    for (Message = WM_KEYFIRST; Message <= WM_KEYLAST; Message++)
    {
        if (W32kMessageInRange(Message, Filter))
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kPointerFilterInRange(
    _In_ PW32K_MESSAGE_FILTER Filter)
{
    UINT Message;

    for (Message = WM_NCPOINTERUPDATE; Message <= WM_POINTERHWHEEL; Message++)
    {
        if (W32kMessageInRange(Message, Filter))
            return TRUE;
    }
    return FALSE;
}

static
VOID
NTAPI
W32kReleaseHookedInput(
    _In_ PVOID Object)
{
    PW32K_INPUT_MESSAGE Entry = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Busy);

    Entry->Busy = FALSE;
}

VOID
NTAPI
W32kReleaseInputViewer(
    _In_ PVOID Object)
{
    PW32K_INPUT_MESSAGE Entry = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Viewers > 0);

    Entry->Viewers--;
}

static
BOOLEAN
W32kInputHookDiscards(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry,
    _In_ UINT Flags)
{
    W32K_POOL_LOCK InputLock;
    W32K_POOL_LOCK EntryLock;
    PW32K_INPUT_QUEUE Input = Queue->Input;
    INT Code = (Flags & PM_REMOVE) ? HC_ACTION : HC_NOREMOVE;
    MOUSEHOOKSTRUCTEX Mouse;
    ULONG Dpi;
    UINT Message = Entry->Message.message;
    LRESULT Result;
    LPARAM KeyParam;
    WPARAM VirtualKey;
    BOOLEAN Dead;
    BOOLEAN Key;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Translated);
    ASSERT(!Entry->Busy);
    ASSERT(!Entry->Dead);

    if (!W32kIsHooked((Entry->WakeBit == QS_KEY) ? WH_KEYBOARD : WH_MOUSE))
        return FALSE;

    W32kLockInputQueue(Input, &InputLock);
    if (Entry->WakeBit == QS_KEY)
    {
        Entry->Busy = TRUE;
        W32kPushReleaseLock(Entry, W32kReleaseHookedInput, &EntryLock);
    }
    else
    {
        Entry->Viewers++;
        W32kPushReleaseLock(Entry, W32kReleaseInputViewer, &EntryLock);
    }
    if (Entry->WakeBit == QS_KEY)
    {
        Result = W32kCallHooks(WH_KEYBOARD, Code, Entry->Message.wParam, Entry->Message.lParam, NULL, 0, NULL, 0);
    }
    else
    {
        RtlZeroMemory(&Mouse, sizeof(Mouse));
        Mouse.pt = Entry->Message.pt;
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0)
            W32kDpiPointToLogical(&Mouse.pt, Dpi);
        Mouse.hwnd = Entry->Message.hwnd;
        Mouse.dwExtraInfo = (ULONG_PTR)Entry->ExtraInfo;
        if (Message >= WM_NCMOUSEMOVE && Message <= WM_NCXBUTTONDBLCLK)
            Mouse.wHitTestCode = LOWORD(Entry->Message.wParam);
        else
            /* FIXME: a wheel message keeps no hit-test code; it is reported as HTCLIENT */
            Mouse.wHitTestCode = HTCLIENT;
        if (Message == WM_MOUSEWHEEL || Message == WM_MOUSEHWHEEL || Message == WM_XBUTTONDOWN || Message == WM_XBUTTONUP ||
            Message == WM_XBUTTONDBLCLK || Message == WM_NCXBUTTONDOWN || Message == WM_NCXBUTTONUP ||
            Message == WM_NCXBUTTONDBLCLK)
            Mouse.mouseData = (DWORD)(Entry->Message.wParam & 0xffff0000);
        Result = W32kCallHooks(WH_MOUSE, Code, Message, (LPARAM)&Mouse, &Mouse, sizeof(Mouse), NULL, 0);
    }
    W32kPopAndFreePoolLock(&EntryLock);
    if (Result != 0 && !Entry->ToSink)
    {
        W32kFollowLostButton(Input, Entry);
        /* A click the hook takes is not the first half of a double click */
        if (!Entry->Dead && W32kIsButtonDown(Entry->RawMessage))
            Queue->LastClick.message = 0;
    }
    W32kUnlockInputQueue(&InputLock);

    if (!Entry->Dead && Result == 0)
        return FALSE;
    Dead = Entry->Dead;
    KeyParam = Entry->Message.lParam;
    Key = (Entry->WakeBit == QS_KEY);
    VirtualKey = LOWORD(Entry->Message.wParam);
    W32kFreeInputMessage(Entry);
    /* The CBT hook learns that the keyboard or mouse hook removed the message */
    if (!Dead && W32kIsHooked(WH_CBT))
    {
        if (Key)
            W32kCallHooks(WH_CBT, HCBT_KEYSKIPPED, VirtualKey, KeyParam, NULL, 0, NULL, 0);
        else
            W32kCallHooks(WH_CBT, HCBT_CLICKSKIPPED, Message, (LPARAM)&Mouse, &Mouse, sizeof(Mouse), NULL, 0);
    }
    return TRUE;
}

/* imm32 shows a removed key to the IME of the window first; one it takes reaches the program as VK_PROCESSKEY */
static
BOOLEAN
W32kImeTakesKey(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    W32K_IME_KEY_PARAMS Params;
    W32K_POOL_LOCK InputLock;
    W32K_POOL_LOCK EntryLock;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->WakeBit == QS_KEY);
    ASSERT(!Entry->Busy);
    ASSERT(!Entry->Dead);

    if (Entry->Message.message < WM_KEYDOWN || Entry->Message.message > WM_SYSKEYUP || Entry->Message.message == WM_CHAR ||
        Entry->Message.message == WM_DEADCHAR || Entry->Message.wParam == VK_PACKET || Entry->Message.hwnd == NULL)
    {
        return FALSE;
    }
    RtlZeroMemory(&Params, sizeof(Params));
    Params.Window = Entry->Message.hwnd;
    Params.Layout = W32kThreadLayoutHandle(W32kGetCurrentThread());
    Params.VirtualKey = LOWORD(Entry->Message.wParam);
    Params.KeyData = Entry->Message.lParam;
    Entry->Busy = TRUE;
    W32kLockInputQueue(Queue->Input, &InputLock);
    W32kPushReleaseLock(Entry, W32kReleaseHookedInput, &EntryLock);
    Status = W32kCallClient(W32kCallbackImmProcessKey, &Params, sizeof(Params), NULL, NULL);
    W32kPopAndFreePoolLock(&EntryLock);
    W32kUnlockInputQueue(&InputLock);
    return NT_SUCCESS(Status);
}

/* Retrieving the help key or the menu key also posts what it asks for; a menu handles both keys itself */
static
VOID
W32kPostKeyCommand(
    _Inout_ PW32K_QUEUE Queue,
    _In_ const MSG *Message)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kThreadInMenuLoop(Queue->Thread))
        return;
    if (Message->message == WM_KEYDOWN && Message->wParam == VK_F1)
        W32kPostMessage(Queue, Message->hwnd, W32K_WM_KEYF1, 0, 0);
    else if (Message->message == WM_KEYUP && Message->wParam == VK_APPS)
        W32kPostMessage(Queue, Message->hwnd, WM_CONTEXTMENU, (WPARAM)Message->hwnd, -1);
}

static
BOOLEAN
W32kPeekInput(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_MESSAGE_FILTER Filter,
    _In_ ULONG Types,
    _Out_ PMSG Message)
{
    BOOLEAN MouseInRange = W32kMouseFilterInRange(Filter);
    BOOLEAN PointerInRange = W32kPointerFilterInRange(Filter);
    PW32K_INPUT_QUEUE Input;
    PW32K_INPUT_MESSAGE Entry;
    BOOLEAN Translated;
    BOOLEAN ImeKey;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());

    do
    {
        Input = Queue->Input;
        ASSERT(Input != NULL);
        Translated = FALSE;
        for (Link = Input->Messages.Flink; Link != &Input->Messages; Link = Link->Flink)
        {
            Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
            if (Entry->Thread != Queue->Thread || Entry->Busy || Entry->Dead || !(Types & Entry->WakeBit))
                continue;
            if (!W32kWindowMatchesFilter(Entry->Message.hwnd, Filter))
                continue;
            if (!Entry->Translated)
            {
                if (Entry->WakeBit == QS_POINTER ? !PointerInRange : !MouseInRange)
                    continue;
                if (Entry->WakeBit == QS_POINTER)
                    W32kTranslatePointerInput(Queue, Entry);
                else
                    W32kTranslateMouseInput(Queue, Entry);
                Translated = TRUE;
                break;
            }
            if (!W32kMessageInRange(Entry->Message.message, Filter))
                continue;
            if (Entry->Delegated == W32kInputDelegated)
            {
                if (W32kRetrieveDelegated(Queue, Entry, (Filter->Flags & PM_REMOVE) != 0))
                {
                    *Message = Entry->Message;
                    return TRUE;
                }
                Translated = TRUE;
                break;
            }
            if (Entry->Delegated == W32kInputPassed && !W32kPointerSeenByWindow(Entry, (Filter->Flags & PM_REMOVE) != 0))
            {
                MSG Lost = Entry->Message;

                W32kFreeInputMessage(Entry);
                W32kClickForLostPointer(&Lost);
                Translated = TRUE;
                break;
            }
            if (Entry->Silent)
            {
                ASSERT(Entry->WakeBit == QS_KEY);
                W32kUpdateKeyStateForMessage(Input, Entry->Message.message, Entry->Message.wParam, Entry->SpecificKey,
                                             &Entry->KeyChange);
                W32kFreeInputMessage(Entry);
                Translated = TRUE;
                break;
            }
            if (Entry->WakeBit == QS_KEY && Entry->Message.wParam <= 0xff)
                W32kMarkPreviousKeyState(Input, &Entry->Message);
            /* The keyboard hook already sees the state that the key leaves */
            if (Entry->WakeBit == QS_KEY && (Filter->Flags & PM_REMOVE))
            {
                W32kUpdateKeyStateForMessage(Input, Entry->Message.message, Entry->Message.wParam, Entry->SpecificKey,
                                             &Entry->KeyChange);
                if (Entry->ModeEnds)
                    W32kEndKeyMode(Input, (UCHAR)Entry->Message.wParam);
            }
            if ((Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON) && !Entry->ToSink &&
                (Filter->Flags & PM_REMOVE))
                W32kTrackRetrievedMouse(Queue, Entry);
            if (Entry->WakeBit != QS_RAWINPUT && Entry->WakeBit != QS_POINTER && !Entry->ToSink &&
                W32kInputHookDiscards(Queue, Entry, Filter->Flags))
            {
                Translated = TRUE;
                break;
            }
            if ((Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON) && !Entry->ToSink &&
                !W32kDeliverMouseInput(Queue, Entry, (Filter->Flags & PM_REMOVE) != 0))
            {
                Translated = TRUE;
                break;
            }
            ImeKey = FALSE;
            if (Entry->WakeBit == QS_KEY && (Filter->Flags & PM_REMOVE))
            {
                ImeKey = W32kImeTakesKey(Queue, Entry);
                if (Entry->Dead)
                {
                    W32kFreeInputMessage(Entry);
                    Translated = TRUE;
                    break;
                }
            }
            Input = Queue->Input;

            *Message = Entry->Message;
            if (ImeKey)
                Message->wParam = VK_PROCESSKEY;
            Queue->MessageExtra = Entry->ExtraInfo;
            Queue->MessageSource = Entry->Source;
            if (Entry->WakeBit == QS_POINTER)
            {
                Queue->PointerFrameId = Entry->ExtraInfo;
                Queue->MessageExtra = W32kPointerExtraInfo(Entry->ExtraInfo);
            }
            if ((Filter->Flags & PM_REMOVE) && Entry->WakeBit == QS_RAWINPUT)
            {
                ASSERT(Entry->RawInput != NULL);
                W32kSetCurrentRawInput(Queue, Entry->RawInput);
                Entry->RawInput = NULL;
                W32kFreeInputMessage(Entry);
            }
            else if (Filter->Flags & PM_REMOVE)
            {
                W32kSetCurrentRawInput(Queue, NULL);
                if ((Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON) && !Entry->ToSink)
                    W32kRecordMousePointer(Queue, Entry);
                if (Entry->WakeBit != QS_KEY && Entry->WakeBit != QS_POINTER)
                {
                    W32kUpdateKeyStateForMessage(Input, Entry->Message.message, Entry->Message.wParam, 0, &Entry->KeyChange);
                }
                if (Entry->WakeBit == QS_KEY && Entry->Message.wParam == VK_PACKET)
                    Queue->PacketChar = Entry->Packet;
                if (Entry->WakeBit == QS_KEY && !ImeKey)
                    W32kPostKeyCommand(Queue, &Entry->Message);
                W32kFreeInputMessage(Entry);
            }
            return TRUE;
        }
    } while (Translated);
    return FALSE;
}

static
BOOLEAN
W32kPeekPaint(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_MESSAGE_FILTER Filter,
    _Out_ PMSG Message)
{
    PW32K_WINDOW Window;

    if (Queue->PaintCount == 0 || !W32kMessageInRange(WM_PAINT, Filter) || Filter->Window == W32K_HWND_TOPMOST)
        return FALSE;
    Window = W32kFindWindowToRepaint(Queue->Thread, Filter->Window);
    if (Window == NULL)
        return FALSE;

    RtlZeroMemory(Message, sizeof(*Message));
    Message->hwnd = W32kWindowHandle(Window);
    Message->message = WM_PAINT;
    Message->time = W32kGetTickCount();
    Message->pt.x = (SHORT)LOWORD(W32kGetMessagePos());
    Message->pt.y = (SHORT)HIWORD(W32kGetMessagePos());
    Queue->MessageExtra = 0;
    RtlZeroMemory(&Queue->MessageSource, sizeof(Queue->MessageSource));
    return TRUE;
}

/* A timer that a peek has seen keeps its place among the messages posted before and after that peek */
static
BOOLEAN
W32kPostSeenTimer(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_TIMER Timer,
    _In_ const MSG *Message)
{
    PW32K_POSTED_MESSAGE Posted;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->message == WM_TIMER);

    for (Entry = Queue->Posted.Flink; Entry != &Queue->Posted; Entry = Entry->Flink)
    {
        Posted = CONTAINING_RECORD(Entry, W32K_POSTED_MESSAGE, Link);
        if (Posted->Message.message == WM_TIMER && Posted->Message.hwnd == Message->hwnd &&
            Posted->Message.wParam == Message->wParam)
            return TRUE;
    }
    Posted = ExAllocatePoolZero(PagedPool, sizeof(*Posted), W32K_TAG_MESSAGE);
    if (Posted == NULL)
        return FALSE;
    Posted->Message = *Message;
    W32kLinkPosted(Queue, Posted);
    Queue->WakeBits |= QS_POSTMESSAGE | QS_ALLPOSTMESSAGE;
    return TRUE;
}

static
BOOLEAN
W32kPeekTimer(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_MESSAGE_FILTER Filter,
    _Out_ PMSG Message)
{
    ULONGLONG Now = KeQueryInterruptTime();
    PW32K_TIMER Timer;
    PLIST_ENTRY Entry;

    for (Entry = Queue->Timers.Flink; Entry != &Queue->Timers; Entry = Entry->Flink)
    {
        Timer = CONTAINING_RECORD(Entry, W32K_TIMER, Link);
        if (Timer->Due > Now || !W32kMessageInRange(Timer->Message, Filter) ||
            !W32kWindowMatchesFilter(Timer->Window, Filter))
            continue;

        RtlZeroMemory(Message, sizeof(*Message));
        Message->hwnd = Timer->Window;
        Message->message = Timer->Message;
        Message->wParam = Timer->Id;
        Message->lParam = (LPARAM)Timer->Proc;
        Message->time = W32kGetTickCount();
        Message->pt.x = (SHORT)LOWORD(W32kGetMessagePos());
        Message->pt.y = (SHORT)HIWORD(W32kGetMessagePos());
        Queue->MessageExtra = 0;
        RtlZeroMemory(&Queue->MessageSource, sizeof(Queue->MessageSource));
        if ((Filter->Flags & PM_REMOVE) ||
            (Timer->Message == WM_TIMER && W32kPostSeenTimer(Queue, Timer, Message)))
        {
            Timer->Due = W32kTimerDue(Timer->Rate);
            RemoveEntryList(Entry);
            InsertTailList(&Queue->Timers, Entry);
        }
        return TRUE;
    }
    return FALSE;
}

/* A peek takes back only the wake bits of the kinds it looked at; QS_ALLPOSTMESSAGE goes only with an unfiltered one */
static
ULONG
W32kPeekedBits(
    _In_ PW32K_MESSAGE_FILTER Filter)
{
    ULONG Types = HIWORD(Filter->Flags);
    BOOLEAN Ranged = Filter->First != 0 || (Filter->Last != 0 && Filter->Last != MAXULONG);
    BOOLEAN PostedAndSent;

    if (Types == 0 && !Ranged)
        return MAXULONG;
    if (Types == 0)
        Types = QS_ALLINPUT;
    PostedAndSent = (Types & (QS_SENDMESSAGE | QS_POSTMESSAGE)) == (QS_SENDMESSAGE | QS_POSTMESSAGE) && !Ranged;
    /* A peek for one kind of input looks at all of it, and one for hot keys or timers at everything posted */
    if (Types & QS_INPUT)
        Types |= QS_INPUT;
    if (Types & (QS_POSTMESSAGE | QS_HOTKEY | QS_TIMER))
        Types |= QS_POSTMESSAGE | QS_HOTKEY | QS_TIMER;
    Types |= QS_SENDMESSAGE | W32K_QS_EVENT;
    /* Only a peek for sent and posted messages together has seen all posted messages */
    if (PostedAndSent)
        Types |= QS_ALLPOSTMESSAGE;
    else
        Types &= ~QS_ALLPOSTMESSAGE;
    if (!Ranged)
        return Types;

    if (!W32kMessageInRange(WM_TIMER, Filter) && !W32kMessageInRange(WM_SYSTIMER, Filter))
        Types &= ~QS_TIMER;
    if (!W32kMessageInRange(WM_PAINT, Filter))
        Types &= ~QS_PAINT;
    if (!W32kKeyFilterInRange(Filter))
        Types &= ~QS_KEY;
    if (!W32kMouseFilterInRange(Filter))
        Types &= ~(QS_MOUSEMOVE | QS_MOUSEBUTTON);
    if (!W32kPointerFilterInRange(Filter))
        Types &= ~QS_POINTER;
    if (!W32kMessageInRange(WM_INPUT, Filter))
        Types &= ~QS_RAWINPUT;
    return Types;
}

static
BOOLEAN
W32kPeekMessageLocked(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_MESSAGE_FILTER Filter,
    _In_ BOOLEAN Get,
    _Out_ PMSG Message)
{
    ULONG Types = HIWORD(Filter->Flags);
    ULONG KeptBits = 0;
    BOOLEAN OnlySent = FALSE;
    BOOLEAN RunsEvents;

    ASSERT(W32kIsUserLockedExclusive());

    if (Types == 0)
        Types = QS_ALLINPUT;
    if (Types & QS_INPUT)
        Types |= QS_INPUT;

    Queue->LastReadTime = W32kGetTickCount();
    if (!(Types & QS_SENDMESSAGE) && !IsListEmpty(&Queue->Sent))
    {
        /* A peek that does not ask for sent messages takes them only when what it asks for waits too, and nothing else then */
        W32kRefreshQueueBits(Queue);
        OnlySent = Filter->Window != NULL ||
                   (Queue->WakeBits & W32kPeekedBits(Filter) & ~(QS_SENDMESSAGE | W32K_QS_EVENT)) != 0;
    }
    if (OnlySent)
    {
        W32kDispatchSentMessages(Queue);
        if (!IsListEmpty(&Queue->Sent) || !IsListEmpty(&Queue->Results) || !IsListEmpty(&Queue->WinEvents))
            KeptBits = QS_SENDMESSAGE;
        if (!IsListEmpty(&Queue->Events))
            KeptBits |= W32K_QS_EVENT;
        Queue->ChangedBits &= KeptBits | ~W32kPeekedBits(Filter);
        W32kRefreshQueueBits(Queue);
        return FALSE;
    }
    if (Filter->Window != NULL || (Types & QS_SENDMESSAGE))
        W32kDispatchSentMessages(Queue);
    else if (!IsListEmpty(&Queue->Sent) || !IsListEmpty(&Queue->Results))
        KeptBits = QS_SENDMESSAGE;
    RunsEvents = Filter->Window != W32K_HWND_TOPMOST && (Get || ((Types & QS_SENDMESSAGE) && (Types & QS_INPUT)));
    if (RunsEvents)
    {
        W32kDispatchWinEvents(Queue);
        /* What is sent while an event runs its callbacks is received by the same peek */
        do
        {
            W32kProcessQueueEvents(Queue);
            W32kDispatchSentMessages(Queue);
        } while (!IsListEmpty(&Queue->Events));
    }
    else
    {
        /* A peek that runs neither WinEvents nor queue events still stops them from waking the thread, unless it asks for neither */
        if (Filter->Window == NULL && !(Types & (QS_INPUT | QS_SENDMESSAGE)))
        {
            if (!IsListEmpty(&Queue->WinEvents))
                KeptBits |= QS_SENDMESSAGE;
            if (!IsListEmpty(&Queue->Events))
                KeptBits |= W32K_QS_EVENT;
        }
        else
        {
            if (!IsListEmpty(&Queue->WinEvents) && KeptBits == 0)
                W32kClearQueueBits(Queue, QS_SENDMESSAGE);
            W32kClearQueueBits(Queue, W32K_QS_EVENT);
        }
    }
    if (W32kCompletionsActive(Queue))
    {
        W32kRefreshQueueBits(Queue);
        if (Get ? (Filter->Flags & PM_REMOVE) != 0 :
                  (Filter->Window != NULL || Queue->WakeBits != 0 || W32kHasDispatcherRecord()))
            W32kDrainCompletions(Queue);
    }
    /* What arrived while the callbacks above ran has not been seen by anyone and still ends the next wait */
    if (!IsListEmpty(&Queue->Sent) || !IsListEmpty(&Queue->Results) || (RunsEvents && !IsListEmpty(&Queue->WinEvents)))
        KeptBits |= QS_SENDMESSAGE;
    if (RunsEvents && !IsListEmpty(&Queue->Events))
        KeptBits |= W32K_QS_EVENT;
    Queue->ChangedBits &= KeptBits | ~W32kPeekedBits(Filter);
    if (Types & QS_POSTMESSAGE)
        Queue->QuitTaken = FALSE;

    if ((Types & QS_POSTMESSAGE) && W32kPeekPosted(Queue, Filter, Message))
    {
        if (Filter->Flags & PM_REMOVE)
            W32kDispatchNotificationRetrieved(Queue, Message);
        Queue->MessageTime = Message->time;
        Queue->MessagePos = MAKELONG(Message->pt.x, Message->pt.y);
        W32kRefreshQueueBits(Queue);
        return TRUE;
    }

    if ((Types & QS_POSTMESSAGE) && Queue->QuitPosted)
    {
        RtlZeroMemory(Message, sizeof(*Message));
        Message->message = WM_QUIT;
        Message->wParam = (WPARAM)Queue->QuitCode;
        Message->time = W32kGetTickCount();
        if (Filter->Flags & PM_REMOVE)
        {
            /* GetQueueStatus reports the quit message until the next look at the posted messages */
            Queue->QuitPosted = FALSE;
            Queue->QuitTaken = TRUE;
        }
        Queue->MessageTime = Message->time;
        W32kRefreshQueueBits(Queue);
        return TRUE;
    }

    if (RunsEvents)
        W32kPostPendingMouseLeave(Queue);

    if ((Types & W32K_QS_INPUT_MESSAGES) && W32kPeekInput(Queue, Filter, Types, Message))
    {
        Queue->MessageTime = Message->time;
        Queue->MessagePos = MAKELONG(Message->pt.x, Message->pt.y);
        W32kRefreshQueueBits(Queue);
        return TRUE;
    }

    if (W32kNotificationsPending(Queue) && (Get || HIWORD(Filter->Flags) == 0) && Filter->Window != W32K_HWND_TOPMOST)
        W32kDispatchNotifications(Queue);

    if ((Types & QS_PAINT) && W32kPeekPaint(Queue, Filter, Message))
    {
        Queue->MessageTime = Message->time;
        Queue->MessagePos = MAKELONG(Message->pt.x, Message->pt.y);
        W32kRefreshQueueBits(Queue);
        return TRUE;
    }

    if ((Types & QS_TIMER) && W32kPeekTimer(Queue, Filter, Message))
    {
        if (!(Filter->Flags & PM_NOYIELD))
            W32kSetThreadIdle(Queue->Thread);
        Queue->MessageTime = Message->time;
        Queue->MessagePos = MAKELONG(Message->pt.x, Message->pt.y);
        W32kRefreshQueueBits(Queue);
        return TRUE;
    }

    W32kRefreshQueueBits(Queue);
    return FALSE;
}

/* The thread is about to wait for input: WH_FOREGROUNDIDLE runs first when it is the foreground thread */
static
VOID
W32kEnterInputIdle(
    _In_ PW32K_THREAD W32Thread)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());

    W32kSetThreadIdle(W32Thread);
    if (W32kIsHooked(WH_FOREGROUNDIDLE) && W32kThreadInput(W32Thread) == W32kGetForegroundInputQueue())
        W32kCallHooks(WH_FOREGROUNDIDLE, HC_ACTION, 0, 0, NULL, 0, NULL, 0);
}

/* What arrived while callbacks ran set no event, so the caller looks again; the idle hook runs once for each wait */
static
BOOLEAN
W32kArrivedBeforeWait(
    _In_ PW32K_QUEUE Queue,
    _In_ ULONG Arrivals,
    _Inout_ PBOOLEAN Idle)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->WakeMask == 0);
    ASSERT(Queue->ChangedMask == 0);

    if (Queue->Arrivals != Arrivals)
        return TRUE;
    if (*Idle)
        return FALSE;
    *Idle = TRUE;
    W32kEnterInputIdle(Queue->Thread);
    return Queue->Arrivals != Arrivals;
}

static
INT
W32kGetMessageLocked(
    _In_ PW32K_THREAD W32Thread,
    _Inout_ PW32K_MESSAGE_FILTER Filter,
    _In_ BOOLEAN Wait,
    _Out_ PMSG Message)
{
    PW32K_QUEUE Queue;
    LARGE_INTEGER Timeout;
    MSG Given;
    MSG Seen;
    BOOLEAN Idle = FALSE;
    LONGLONG Delay;
    ULONG Arrivals;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return -1;
    }
    W32kLoadUserApiHook(W32Thread);
    if (W32kOwnsKeyboardInput(W32Thread))
        W32kSyncForegroundLayout(W32Thread);
    Queue = W32kThreadQueue(W32Thread);

    if (Filter->Window == W32K_HWND_BROADCAST || Filter->Window == HWND_BOTTOM)
        Filter->Window = W32K_HWND_TOPMOST;
    if (Filter->Window != NULL && Filter->Window != W32K_HWND_TOPMOST && W32kValidateWindow(Filter->Window) == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return -1;
    }

    for (;;)
    {
        KeClearEvent(Queue->Event);
        Arrivals = Queue->Arrivals;
        if (W32kPeekMessageLocked(Queue, Filter, Wait, Message))
            break;
        if (!Wait)
        {
            if (Filter->Window == W32K_HWND_TOPMOST)
                W32kSetThreadIdle(W32Thread);
            else if (!(Filter->Flags & PM_NOYIELD))
                W32kPulseThreadIdle(W32Thread);
            return 0;
        }

        if (Filter->IsOver != NULL && Filter->IsOver(Filter->Context))
            return 0;
        if (W32kArrivedBeforeWait(Queue, Arrivals, &Idle))
            continue;
        Idle = FALSE;
        Queue->WakeMask = QS_ALLINPUT | QS_ALLPOSTMESSAGE | W32K_QS_EVENT;
        Delay = W32kNextTimerDelay(Queue, Filter);
        if (Delay >= 0)
        {
            Timeout.QuadPart = -Delay;
            Status = W32kWaitQueue(Queue, W32kCompletionWaitObject(Queue), &Timeout);
        }
        else
        {
            Status = W32kWaitQueue(Queue, W32kCompletionWaitObject(Queue), NULL);
        }
        Queue->WakeMask = 0;
        W32kClearThreadIdle(W32Thread);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return -1;
        }
    }

    if (W32kIsHooked(WH_GETMESSAGE))
    {
        Given = *Message;
        W32kDpiConvertRetrievedMessage(&Given);
        Seen = Given;
        W32kCallHooks(WH_GETMESSAGE, HC_ACTION, Filter->Flags & PM_REMOVE, (LPARAM)&Seen, &Seen, sizeof(Seen), &Seen,
                      sizeof(Seen));
        ASSERT(W32kThreadQueue(W32Thread) == Queue);
        W32kDpiReturnRetrievedMessage(Message, &Given, &Seen);
    }
    W32kPublishMessageState(Queue);
    return 1;
}

static
NTSTATUS
W32kWriteMessage(
    _Out_ PMSG UserMessage,
    _In_ const MSG *Message)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(UserMessage, sizeof(*UserMessage), sizeof(ULONG_PTR));
        *UserMessage = *Message;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

BOOL
NTAPI
NtUserPeekMessage(
    _Out_ PMSG UserMessage,
    _In_opt_ HWND Window,
    _In_ UINT First,
    _In_ UINT Last,
    _In_ UINT Flags,
    _In_ ULONG_PTR Argument6)
{
    W32K_MESSAGE_FILTER Filter = { 0 };
    PW32K_THREAD W32Thread;
    MSG Message;
    INT Result;
    NTSTATUS Status;

    PAGED_CODE();
    /* FIXME: the sixth argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument6);

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Filter.Window = Window;
    Filter.First = First;
    Filter.Last = Last;
    Filter.Flags = Flags;
    W32kEnterUserExclusive();
    Result = W32kGetMessageLocked(W32Thread, &Filter, FALSE, &Message);
    if (Result > 0)
        W32kDpiConvertRetrievedMessage(&Message);
    W32kLeaveUser();
    if (Result <= 0)
        return FALSE;

    Status = W32kWriteMessage(UserMessage, &Message);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserGetMessage(
    _Out_ PMSG UserMessage,
    _In_opt_ HWND Window,
    _In_ UINT First,
    _In_ UINT Last)
{
    W32K_MESSAGE_FILTER Filter = { 0 };
    PW32K_THREAD W32Thread;
    MSG Message;
    INT Result;
    NTSTATUS Status;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return -1;
    }

    Filter.Window = Window;
    Filter.First = First;
    Filter.Last = Last;
    Filter.Flags = PM_REMOVE;
    W32kEnterUserExclusive();
    Result = W32kGetMessageLocked(W32Thread, &Filter, TRUE, &Message);
    if (Result > 0)
        W32kDpiConvertRetrievedMessage(&Message);
    W32kLeaveUser();
    if (Result < 0)
        return -1;

    Status = W32kWriteMessage(UserMessage, &Message);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return -1;
    }
    return Message.message != WM_QUIT;
}

INT
W32kGetLoopMessage(
    _In_ PW32K_THREAD W32Thread,
    _In_ UINT First,
    _In_ UINT Last,
    _In_ UINT Flags,
    _In_ BOOLEAN Wait,
    _Out_ PMSG Message)
{
    W32K_MESSAGE_FILTER Filter = { 0 };

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());

    Filter.Window = NULL;
    Filter.First = First;
    Filter.Last = Last;
    Filter.Flags = Flags;
    return W32kGetMessageLocked(W32Thread, &Filter, Wait, Message);
}

/* Waits for the next message of a loop that a sent message can end: 0 when it is over, and the message stays in the queue */
INT
W32kPeekLoopMessage(
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_LOOP_IS_OVER IsOver,
    _In_ PVOID Context,
    _Out_ PMSG Message)
{
    W32K_MESSAGE_FILTER Filter = { 0 };
    INT Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());
    ASSERT(IsOver != NULL);

    Filter.Flags = PM_NOREMOVE;
    Filter.IsOver = IsOver;
    Filter.Context = Context;
    Result = W32kGetMessageLocked(W32Thread, &Filter, TRUE, Message);
    return (Result > 0 && IsOver(Context)) ? 0 : Result;
}

BOOL
NTAPI
NtUserWaitMessage(VOID)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    LARGE_INTEGER Timeout;
    BOOLEAN Idle = FALSE;
    LONGLONG Delay;
    ULONG Arrivals;
    NTSTATUS Status;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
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

    for (;;)
    {
        KeClearEvent(Queue->Event);
        Arrivals = Queue->Arrivals;
        /* New input ends the wait and stays for the caller, sent messages included */
        W32kRefreshQueueBits(Queue);
        if (Queue->ChangedBits & (QS_ALLINPUT | QS_ALLPOSTMESSAGE | W32K_QS_EVENT))
            break;
        W32kDispatchSentMessages(Queue);
        if (W32kDrainCompletions(Queue))
            break;
        W32kRefreshQueueBits(Queue);
        if (Queue->ChangedBits & (QS_ALLINPUT | QS_ALLPOSTMESSAGE | W32K_QS_EVENT))
            break;

        if (W32kArrivedBeforeWait(Queue, Arrivals, &Idle))
            continue;
        Idle = FALSE;
        Queue->ChangedMask = QS_ALLINPUT | QS_ALLPOSTMESSAGE | W32K_QS_EVENT;
        Delay = W32kNextTimerDelay(Queue, NULL);
        Timeout.QuadPart = -Delay;
        Status = W32kWaitQueue(Queue, W32kCompletionWaitObject(Queue), Delay >= 0 ? &Timeout : NULL);
        Queue->ChangedMask = 0;
        W32kClearThreadIdle(W32Thread);
        if (!NT_SUCCESS(Status))
            break;
    }
    W32kLeaveUser();
    return TRUE;
}

static
BOOLEAN
W32kQueueSatisfies(
    _Inout_ PW32K_QUEUE Queue,
    _In_ ULONG Mask,
    _In_ ULONG Flags)
{
    W32kRefreshQueueBits(Queue);
    if (Flags & MWMO_INPUTAVAILABLE)
        return (Queue->WakeBits & Mask) != 0;
    return (Queue->ChangedBits & Mask) != 0;
}

/* A queued WinEvent or queue event wakes only a wait that asked for QS_SENDMESSAGE; a sent message wakes every wait */
static
BOOLEAN
W32kWaitIsSatisfied(
    _Inout_ PW32K_QUEUE Queue,
    _In_ ULONG Mask,
    _In_ BOOLEAN SeesWinEvents,
    _In_ ULONG Flags)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!SeesWinEvents && IsListEmpty(&Queue->Sent) && IsListEmpty(&Queue->Results))
        Mask &= ~QS_SENDMESSAGE;
    return W32kQueueSatisfies(Queue, Mask, Flags);
}

DWORD
NTAPI
NtUserMsgWaitForMultipleObjectsEx(
    _In_ DWORD Count,
    _In_reads_opt_(Count) const HANDLE *UserHandles,
    _In_ DWORD Milliseconds,
    _In_ DWORD Mask,
    _In_ DWORD Flags)
{
    HANDLE Handles[MAXIMUM_WAIT_OBJECTS];
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    LARGE_INTEGER Timeout;
    LARGE_INTEGER NoWait;
    LONGLONG Delay;
    ULONGLONG Deadline = 0;
    ULONG Index;
    ULONG Depth;
    ULONG WaitCount;
    PVOID Object;
    ULONG Arrivals;
    BOOLEAN SeesWinEvents;
    BOOLEAN Idle = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL || Count >= MAXIMUM_WAIT_OBJECTS || (Flags & ~W32K_WAIT_FLAGS) != 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return WAIT_FAILED;
    }
    Mask &= W32K_QS_PUBLIC | W32K_QS_EVENT;

    if (Count != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserHandles, Count * sizeof(HANDLE), sizeof(HANDLE));
            RtlCopyMemory(Handles, UserHandles, Count * sizeof(HANDLE));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return WAIT_FAILED;
        }
        for (Index = 0; Index < Count; Index++)
        {
            Status = ObReferenceObjectByHandle(Handles[Index], SYNCHRONIZE, NULL, UserMode, &Object, NULL);
            if (!NT_SUCCESS(Status))
            {
                W32kSetLastNtError(Status);
                return WAIT_FAILED;
            }
            ObDereferenceObject(Object);
        }
    }

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return WAIT_FAILED;
    }
    Queue = W32kThreadQueue(W32Thread);
    Handles[Count] = Queue->EventHandle;
    SeesWinEvents = (Mask & QS_SENDMESSAGE) != 0;
    if (SeesWinEvents)
        Mask |= W32K_QS_EVENT;
    Mask |= QS_SENDMESSAGE;
    if (Milliseconds != INFINITE)
        Deadline = W32kGetTickCount64() + Milliseconds;

    for (;;)
    {
        KeClearEvent(Queue->Event);
        Arrivals = Queue->Arrivals;
        if (W32kWaitIsSatisfied(Queue, Mask, SeesWinEvents, Flags))
        {
            if (!(Flags & MWMO_WAITALL) || Count == 0)
            {
                Status = (NTSTATUS)(STATUS_WAIT_0 + Count);
                break;
            }
            KeSetEvent(Queue->Event, IO_NO_INCREMENT, FALSE);
        }

        WaitCount = Count + 1;
        if (!(Flags & MWMO_WAITALL) && W32kCompletionsActive(Queue))
        {
            if (Count != 0)
            {
                NoWait.QuadPart = 0;
                Status = ObWaitForMultipleObjects(Count, Handles, WaitAny, WrUserRequest, UserMode, FALSE, &NoWait);
                if (Status != STATUS_TIMEOUT)
                    break;
            }
            if (W32kDrainCompletions(Queue))
                continue;
            if (Count + 2 <= MAXIMUM_WAIT_OBJECTS)
                Handles[WaitCount++] = W32kCompletionWaitHandle(Queue);
        }

        if (W32kArrivedBeforeWait(Queue, Arrivals, &Idle))
            continue;
        Idle = FALSE;
        if (Flags & MWMO_INPUTAVAILABLE)
            Queue->WakeMask = Mask;
        else
            Queue->ChangedMask = Mask;

        Delay = (Mask & QS_TIMER) ? W32kNextTimerDelay(Queue, NULL) : -1;
        if (Milliseconds != INFINITE)
        {
            LONGLONG Left = (LONGLONG)Deadline - (LONGLONG)W32kGetTickCount64();
            if (Left < 0)
                Left = 0;
            if (Delay < 0 || Left * 10000 < Delay)
                Delay = Left * 10000;
        }
        Timeout.QuadPart = -Delay;

        Depth = W32kLeaveUserForCallout();
        Status = ObWaitForMultipleObjects(WaitCount, Handles, (Flags & MWMO_WAITALL) ? WaitAll : WaitAny, WrUserRequest,
                                          UserMode, (Flags & MWMO_ALERTABLE) != 0, Delay >= 0 ? &Timeout : NULL);
        W32kEnterUserAfterCallout(Depth);
        Queue->WakeMask = 0;
        Queue->ChangedMask = 0;

        if ((Flags & MWMO_WAITALL) && Count != 0)
        {
            if (Status == STATUS_WAIT_0 && !W32kWaitIsSatisfied(Queue, Mask, SeesWinEvents, Flags))
                continue;
        }
        else if (Status == (NTSTATUS)(STATUS_WAIT_0 + Count))
        {
            continue;
        }
        if (WaitCount > Count + 1 && Status == (NTSTATUS)(STATUS_WAIT_0 + Count + 1))
            continue;
        if (Status == STATUS_TIMEOUT && (Milliseconds == INFINITE || W32kGetTickCount64() < Deadline))
            continue;
        break;
    }

    W32kLeaveUser();

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return WAIT_FAILED;
    }
    if (Status == STATUS_TIMEOUT)
        return WAIT_TIMEOUT;
    return (DWORD)Status;
}

DWORD
NTAPI
NtUserGetQueueStatus(
    _In_ UINT Flags)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    DWORD Result;

    PAGED_CODE();

    if (Flags & ~(W32K_QS_PUBLIC | W32K_QS_STATUS_ONLY))
    {
        W32kSetLastError(ERROR_INVALID_FLAGS);
        return 0;
    }

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return 0;

    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
    {
        W32kLeaveUser();
        return 0;
    }
    Queue = W32kThreadQueue(W32Thread);
    if (Flags & QS_POSTMESSAGE)
        W32kDrainCompletions(Queue);
    W32kRefreshQueueBits(Queue);
    Result = MAKELONG(Queue->ChangedBits & Flags, Queue->WakeBits & Flags);
    Queue->ChangedBits &= ~Flags;
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserPostMessage(
    _In_opt_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles;
    ULONG Count;
    ULONG Index;
    ULONG Dpi;
    BOOLEAN SyncOnly;
    BOOLEAN Posted = FALSE;
    DWORD Error;

    PAGED_CODE();

    if (Message > W32K_WM_MAXIMUM)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    SyncOnly = W32kIsSyncOnlyMessage(Message, WParam);
    if (SyncOnly && (Handle == NULL || Handle == W32K_HWND_BROADCAST || Handle == W32K_HWND_TOPMOST))
    {
        W32kSetLastError(ERROR_MESSAGE_SYNC_ONLY);
        return FALSE;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    if (Handle == NULL)
    {
        if (W32Thread != NULL && NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
            Posted = W32kPostMessage(W32kThreadQueue(W32Thread), NULL, Message, WParam, LParam);
    }
    else if ((Handle == W32K_HWND_BROADCAST || Handle == W32K_HWND_TOPMOST) && W32kIsPrivateMessage(Message))
    {
        Posted = TRUE;
    }
    else if (Handle == W32K_HWND_BROADCAST || Handle == W32K_HWND_TOPMOST)
    {
        Count = (W32Thread != NULL && W32Thread->Desktop != NULL) ? W32kSnapshotTopLevel(W32Thread->Desktop, &Handles, &HandlesLock) : 0;
        for (Index = 0; Index < Count; Index++)
        {
            Window = W32kValidateWindow(Handles[Index]);
            Queue = (Window != NULL && W32kMessageFilterAllows(W32Thread, Window, Message)) ? W32kWindowQueue(Window) : NULL;
            if (Queue != NULL)
                W32kPostMessage(Queue, Handles[Index], Message, WParam, LParam);
        }
        if (Count != 0)
            W32kFreeSnapshot(Handles, &HandlesLock);
        Posted = TRUE;
    }
    else
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(SyncOnly ? ERROR_MESSAGE_SYNC_ONLY : ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
        Error = W32kWindowPostError(Message);
        if (Error == ERROR_SUCCESS && !W32kMessageFilterAllows(W32Thread, Window, Message))
            Error = ERROR_ACCESS_DENIED;
        if (Error == ERROR_SUCCESS && SyncOnly)
            Error = ERROR_MESSAGE_SYNC_ONLY;
        if (Error != ERROR_SUCCESS)
        {
            W32kLeaveUser();
            W32kSetLastError(Error);
            return FALSE;
        }
        Queue = W32kWindowQueue(Window);
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0)
            W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, Dpi, FALSE);
        if (Queue == NULL)
        {
            /* FIXME: posting to the desktop or message window drops the message */
            Posted = TRUE;
        }
        else if (Message >= WM_DDE_FIRST && Message <= WM_DDE_LAST && W32Thread != NULL &&
                 Window->Thread->Process != W32Thread->Process)
        {
            Posted = W32kPostDdeThroughClient(Window, Message, WParam, LParam);
            W32kLeaveUser();
            return Posted;
        }
        else
        {
            Posted = W32kPostMessage(Queue, W32kWindowHandle(Window), Message, WParam, LParam);
        }
    }
    W32kLeaveUser();

    if (!Posted)
        W32kSetLastError(ERROR_NOT_ENOUGH_QUOTA);
    return Posted;
}

BOOL
NTAPI
NtUserPostThreadMessage(
    _In_ DWORD ThreadId,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PETHREAD Thread;
    PW32K_THREAD W32Thread;
    BOOLEAN SyncOnly;
    BOOLEAN Posted = FALSE;
    DWORD Error = ERROR_INVALID_THREAD_ID;
    NTSTATUS Status;

    PAGED_CODE();

    if (Message > W32K_WM_MAXIMUM)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Message == 0x0119 || Message == 0x0240)
    {
        W32kSetLastError(ERROR_INVALID_MESSAGE);
        return FALSE;
    }
    SyncOnly = W32kIsSyncOnlyMessage(Message, WParam);

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(SyncOnly ? ERROR_MESSAGE_SYNC_ONLY : ERROR_INVALID_THREAD_ID);
        return FALSE;
    }

    W32kEnterUserExclusive();
    W32Thread = PsGetThreadWin32Thread(Thread);
    if (W32Thread != NULL && !PsIsThreadTerminating(Thread) && W32kThreadQueue(W32Thread) != NULL)
    {
        if (!W32kThreadMessageFilterAllows(W32kGetCurrentThread(), W32Thread, Message))
        {
            Error = ERROR_ACCESS_DENIED;
        }
        else if (SyncOnly || W32kIsPointerInputMessage(Message))
        {
            Error = SyncOnly ? ERROR_MESSAGE_SYNC_ONLY : ERROR_INVALID_MESSAGE;
        }
        else
        {
            Posted = W32kPostMessage(W32kThreadQueue(W32Thread), NULL, Message, WParam, LParam);
            if (!W32kThreadQueue(W32Thread)->Exiting)
                Error = ERROR_NOT_ENOUGH_QUOTA;
        }
    }
    else if (SyncOnly)
    {
        Error = ERROR_MESSAGE_SYNC_ONLY;
    }
    W32kLeaveUser();
    ObDereferenceObject(Thread);

    if (!Posted)
        W32kSetLastError(Error);
    return Posted;
}

BOOL
NTAPI
NtUserPostQuitMessage(
    _In_ INT ExitCode)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
    {
        W32kLeaveUser();
        return FALSE;
    }
    Queue = W32kThreadQueue(W32Thread);
    Queue->QuitPosted = TRUE;
    Queue->QuitCode = ExitCode;
    W32kWakeQueue(Queue, QS_POSTMESSAGE | QS_ALLPOSTMESSAGE);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserReplyMessage(
    _In_ LRESULT Result)
{
    PW32K_SENT_MESSAGE Sent;
    PW32K_QUEUE Queue;
    BOOLEAN Replied = FALSE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Queue = W32kCurrentQueue();
    if (Queue != NULL && !IsListEmpty(&Queue->Receiving))
    {
        Sent = CONTAINING_RECORD(Queue->Receiving.Flink, W32K_SENT_MESSAGE, Link);
        if (Sent->Kind == W32kSentNotify)
        {
            Replied = TRUE;
        }
        else if (!Sent->Replied)
        {
            /* A sender that gave up waiting gets no answer, yet the message counts as answered */
            Replied = Sent->Kind != W32kSentSync || Sent->Sender != NULL;
            Sent->Replied = TRUE;
            Sent->Result = Result;
            if (Sent->Kind == W32kSentSync)
                KeSetEvent(&Sent->Done, W32K_MESSAGE_INCREMENT, FALSE);
            else if (Sent->Kind == W32kSentCallback)
                W32kPassResult(Sent);
            W32kExchangeReceiveFlags(W32kSentFlags(Sent));
        }
    }
    W32kLeaveUser();
    return Replied;
}

static
PW32K_QUEUE
W32kTimerQueue(
    _In_opt_ HWND Handle,
    _In_ BOOLEAN AnyThread,
    _Out_ PW32K_WINDOW *Window)
{
    *Window = NULL;
    if (Handle == NULL)
        return W32kCurrentQueue();
    *Window = W32kValidateWindow(Handle);
    if (*Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    /* Only the kernel's own system timers may run for the window of another process */
    if (!AnyThread && ((*Window)->Thread == NULL || (*Window)->Thread->Process != W32kGetCurrentProcess()))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return W32kWindowQueue(*Window);
}

static
PW32K_TIMER
W32kFindTimer(
    _In_ PW32K_QUEUE Queue,
    _In_opt_ HWND Window,
    _In_ UINT_PTR Id,
    _In_ UINT Message)
{
    PW32K_TIMER Timer;
    PLIST_ENTRY Entry;

    for (Entry = Queue->Timers.Flink; Entry != &Queue->Timers; Entry = Entry->Flink)
    {
        Timer = CONTAINING_RECORD(Entry, W32K_TIMER, Link);
        if (Timer->Window == Window && Timer->Id == Id && Timer->Message == Message)
            return Timer;
    }
    return NULL;
}

static
UINT_PTR
W32kSetTimerLocked(
    _In_opt_ HWND Handle,
    _In_ UINT_PTR Id,
    _In_ UINT Elapse,
    _In_opt_ ULONG_PTR Proc,
    _In_ UINT Message,
    _In_ BOOLEAN AnyThread)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;
    PW32K_TIMER Timer;
    HANDLE Object;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    ASSERT(!AnyThread || Handle != NULL);
    Queue = W32kTimerQueue(Handle, AnyThread, &Window);
    if (Queue == NULL)
        return 0;

    if (Window == NULL)
    {
        Timer = (Id != 0) ? W32kFindTimer(Queue, NULL, Id, Message) : NULL;
        if (Timer == NULL)
        {
            do
            {
                Id = Queue->NextTimerId;
                if (--Queue->NextTimerId <= W32K_LAST_THREAD_TIMER)
                    Queue->NextTimerId = W32K_FIRST_THREAD_TIMER;
            } while (W32kFindTimer(Queue, NULL, Id, Message) != NULL);
        }
    }
    else
    {
        Timer = W32kFindTimer(Queue, Handle, Id, Message);
    }

    if (Timer == NULL)
    {
        Timer = W32kCreateUserObject(W32kUserTimer, sizeof(*Timer), Queue->Thread, &Object);
        if (Timer == NULL)
            return 0;
        Timer->Window = Handle;
        Timer->Id = Id;
        Timer->Message = Message;
        InsertTailList(&Queue->Timers, &Timer->Link);
    }

    Timer->Rate = min(max(Elapse, W32K_USER_TIMER_MINIMUM), W32K_USER_TIMER_MAXIMUM);
    Timer->Proc = Proc;
    Timer->Due = W32kTimerDue(Timer->Rate);
    KeSetEvent(Queue->Event, IO_NO_INCREMENT, FALSE);
    return Id != 0 ? Id : 1;
}

UINT_PTR
NTAPI
NtUserSetTimer(
    _In_opt_ HWND Window,
    _In_ UINT_PTR Id,
    _In_ UINT Elapse,
    _In_opt_ TIMERPROC Proc,
    _In_ ULONG Tolerance)
{
    UINT_PTR Result;

    PAGED_CODE();
    /* TODO: coalescing with the tolerance */
    UNREFERENCED_PARAMETER(Tolerance);

    if (W32kGetCurrentThread() == NULL)
        return 0;
    W32kEnterUserExclusive();
    Result = W32kSetTimerLocked(Window, Id, Elapse, (ULONG_PTR)Proc, WM_TIMER, FALSE);
    W32kLeaveUser();
    return Result;
}

UINT_PTR
NTAPI
NtUserSetSystemTimer(
    _In_opt_ HWND Window,
    _In_ UINT_PTR Id,
    _In_ UINT Elapse)
{
    UINT_PTR Result;

    PAGED_CODE();

    if (W32kGetCurrentThread() == NULL)
        return 0;
    W32kEnterUserExclusive();
    Result = W32kSetTimerLocked(Window, Id, Elapse, 0, WM_SYSTIMER, FALSE);
    W32kLeaveUser();
    return Result;
}

UINT_PTR
W32kSetSystemTimer(
    _In_ HWND Window,
    _In_ UINT_PTR Id,
    _In_ UINT Elapse)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    return W32kSetTimerLocked(Window, Id, Elapse, 0, WM_SYSTIMER, TRUE);
}

static
BOOL
W32kKillTimerLocked(
    _In_opt_ HWND Handle,
    _In_ UINT_PTR Id,
    _In_ UINT Message,
    _In_ BOOLEAN Kernel)
{
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;
    PW32K_TIMER Timer = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    Queue = W32kTimerQueue(Handle, Kernel, &Window);
    if (Queue != NULL)
        Timer = W32kFindTimer(Queue, Handle, Id, Message);
    if (Timer != NULL)
    {
        W32kRemoveTimer(Timer);
        W32kRefreshQueueBits(Queue);
    }
    else if (Queue != NULL && !Kernel)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    }
    return Timer != NULL;
}

BOOL
W32kKillSystemTimer(
    _In_ HWND Window,
    _In_ UINT_PTR Id)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    return W32kKillTimerLocked(Window, Id, WM_SYSTIMER, TRUE);
}

static
BOOL
W32kKillTimerService(
    _In_opt_ HWND Handle,
    _In_ UINT_PTR Id,
    _In_ UINT Message)
{
    BOOL Killed;

    PAGED_CODE();

    if (W32kGetCurrentThread() == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Killed = W32kKillTimerLocked(Handle, Id, Message, FALSE);
    W32kLeaveUser();
    return Killed;
}

BOOL
NTAPI
NtUserKillTimer(
    _In_opt_ HWND Window,
    _In_ UINT_PTR Id)
{
    return W32kKillTimerService(Window, Id, WM_TIMER);
}

BOOL
NTAPI
NtUserKillSystemTimer(
    _In_opt_ HWND Window,
    _In_ UINT_PTR Id)
{
    return W32kKillTimerService(Window, Id, WM_SYSTIMER);
}

/* FIXME: only the timers of the calling thread are searched; whether the timers of its other threads count is not measured */
static
BOOLEAN
W32kIsThreadTimerProc(
    _In_opt_ PW32K_THREAD W32Thread,
    _In_ ULONG_PTR Proc)
{
    PW32K_QUEUE Queue;
    PW32K_TIMER Timer;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (Proc == 0 || W32Thread == NULL)
        return FALSE;
    Queue = W32kThreadQueue(W32Thread);
    if (Queue == NULL)
        return FALSE;
    for (Entry = Queue->Timers.Flink; Entry != &Queue->Timers; Entry = Entry->Flink)
    {
        Timer = CONTAINING_RECORD(Entry, W32K_TIMER, Link);
        if (Timer->Proc == Proc)
            return TRUE;
    }
    return FALSE;
}

BOOL
APIENTRY
NtUserValidateTimerCallback(
    _In_ ULONG_PTR Callback)
{
    PW32K_THREAD W32Thread;
    BOOL Found;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (Callback == 0 || W32Thread == NULL)
        return FALSE;
    W32kEnterUserShared();
    Found = W32kIsThreadTimerProc(W32Thread, Callback);
    W32kLeaveUser();
    return Found;
}

/* The key the IME took becomes the messages of the IME */
static
BOOLEAN
W32kImeTranslatesKey(
    _In_ const MSG *Message)
{
    W32K_IME_TRANSLATE_PARAMS Params;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->wParam == VK_PROCESSKEY);

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Window = Message->hwnd;
    Params.Message = Message->message;
    Params.WParam = Message->wParam;
    Params.KeyData = Message->lParam;
    return NT_SUCCESS(W32kCallClient(W32kCallbackImmTranslateMessage, &Params, sizeof(Params), NULL, NULL));
}

BOOL
NTAPI
NtUserTranslateMessage(
    _In_ const MSG *UserMessage,
    _In_ UINT Flags)
{
    MSG Message;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Posted;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Flags);

    _SEH2_TRY
    {
        ProbeForRead(UserMessage, sizeof(*UserMessage), sizeof(ULONG_PTR));
        Message = *UserMessage;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return FALSE;

    switch (Message.message)
    {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
            W32kEnterUserExclusive();
            Posted = Message.wParam == VK_PROCESSKEY && W32kImeTranslatesKey(&Message);
            if (!Posted)
                Posted = W32kTranslateKeyMessage(&Message);
            W32kLeaveUser();
            return Posted;
        default:
            return FALSE;
    }
}

LRESULT
W32kDispatchMessageLocked(
    _In_ const MSG *Message)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    LRESULT Result;
    WPARAM WParam;
    LPARAM LParam;

    ASSERT(W32kIsUserLockedExclusive());

    /* A WM_TIMER that carries a procedure calls it with the tick count instead of the window procedure; a procedure no timer of the thread registered is not called */
    if (Message->message == WM_TIMER && Message->lParam != 0)
    {
        if (!W32kIsThreadTimerProc(W32kGetCurrentThread(), (ULONG_PTR)Message->lParam))
            return 0;
        return W32kCallTimerProc((ULONG_PTR)Message->lParam, Message->hwnd, WM_TIMER, Message->wParam,
                                 (LPARAM)W32kGetTickCount());
    }
    if (Message->hwnd == NULL)
        return 0;
    Window = W32kValidateWindow(Message->hwnd);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (Window->Thread != W32kGetCurrentThread())
    {
        W32kSetLastError(ERROR_MESSAGE_SYNC_ONLY);
        return 0;
    }

    if (Message->message == WM_SYSTIMER && Message->wParam == W32K_SYSTEM_TIMER_CARET)
    {
        W32kToggleCaret(Window);
        return 0;
    }
    if (Message->message == WM_SYSTIMER && Message->wParam == W32K_SYSTEM_TIMER_TRACK_MOUSE)
    {
        W32kUpdateMouseTracking(Window);
        return 0;
    }
    if (Message->message == WM_SYSTIMER && Message->wParam == W32K_SYSTEM_TIMER_FLASH)
    {
        W32kFlashTimerExpired(Window);
        return 0;
    }
    /* TODO: the menu scrolling system timer */

    WParam = Message->wParam;
    LParam = Message->lParam;
    if (W32kWindowVirtualDpi(Window) != 0 && W32kCallerVirtualDpi() == 0)
        W32kDpiConvertMessageValue(Window, Message->message, &WParam, &LParam, W32kWindowVirtualDpi(Window), TRUE);
    W32kThreadLock(Window, &WindowLock);
    Result = W32kCallWindowProc(Window, Message->message, WParam, LParam, FALSE, FALSE,
                                W32K_WMCHAR_MAP_DISPATCHMESSAGE);
    if (Message->message == WM_PAINT)
        W32kPaintAfterDispatch(Window);
    W32kThreadUnlock(&WindowLock);
    return Result;
}

LRESULT
NTAPI
NtUserDispatchMessage(
    _In_ const MSG *UserMessage)
{
    MSG Message;
    LRESULT Result = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserMessage, sizeof(*UserMessage), sizeof(ULONG_PTR));
        Message = *UserMessage;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }

    W32kEnterUserExclusive();
    Result = W32kDispatchMessageLocked(&Message);
    W32kLeaveUser();
    return Result;
}

static
BOOLEAN
W32kCallWindowProcParams(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ PW32K_WIN_PROC_PARAMS UserParams,
    _In_ BOOLEAN Ansi)
{
    W32K_WIN_PROC_PARAMS Params;
    BOOLEAN AnsiProc = Ansi != FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(&Params, sizeof(Params));
    _SEH2_TRY
    {
        ProbeForWrite(UserParams, sizeof(*UserParams), sizeof(ULONG_PTR));
        Params.Func = UserParams->Func;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) || Params.Func == 0)
        return FALSE;

    Params.Window = Handle;
    Params.Message = Message;
    Params.WParam = WParam;
    Params.LParam = LParam;
    Params.Ansi = Ansi;
    Params.Mapping = W32K_WMCHAR_MAP_CALLWINDOWPROC;
    Params.DpiContext = W32kWindowDpiContext(W32kValidateWindow(Handle));
    W32kResolveProc(Params.Func, &Params.ProcA, &Params.ProcW, &AnsiProc);
    Params.AnsiDst = AnsiProc;

    _SEH2_TRY
    {
        *UserParams = Params;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return NT_SUCCESS(Status);
}

static
LRESULT
W32kGetDispatchParams(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ PW32K_WIN_PROC_PARAMS UserParams,
    _In_ BOOLEAN Ansi)
{
    W32K_SEND_REQUEST Request;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    if (Handle == NULL)
        return FALSE;
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread != W32kGetCurrentThread() || Window->ServerProc != NULL)
    {
        W32kSetLastError(ERROR_MESSAGE_SYNC_ONLY);
        return FALSE;
    }

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Ansi = Ansi;
    Request.Mapping = W32K_WMCHAR_MAP_DISPATCHMESSAGE;
    Request.ClientParams = UserParams;
    return W32kFillClientParams(Window, Message, WParam, LParam, &Request);
}

static
NTSTATUS
W32kExchangeUserRects(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_ W32K_DPI_MESSAGE_DATA *Data,
    _In_ BOOLEAN Write)
{
    NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)LParam;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Size = sizeof(RECT);

    ASSERT(Message == WM_NCCALCSIZE || Message == WM_WINDOWPOSCHANGING || Message == WM_WINDOWPOSCHANGED);

    if (Message != WM_NCCALCSIZE)
        Size = sizeof(WINDOWPOS);
    _SEH2_TRY
    {
        if (Message == WM_NCCALCSIZE && WParam)
        {
            ProbeForWrite(Params, sizeof(*Params), sizeof(ULONG));
            if (Write)
            {
                RtlCopyMemory(Params->rgrc, Data->Calc.Params.rgrc, sizeof(Params->rgrc));
            }
            else
            {
                Data->Calc.Params = *Params;
                ProbeForRead(Data->Calc.Params.lppos, sizeof(WINDOWPOS), sizeof(ULONG));
                Data->Calc.Position = *Data->Calc.Params.lppos;
                Data->Calc.Params.lppos = &Data->Calc.Position;
            }
        }
        else
        {
            ProbeForWrite((PVOID)LParam, Size, sizeof(ULONG));
            if (Write)
                RtlCopyMemory((PVOID)LParam, Data, Size);
            else
                RtlCopyMemory(Data, (PVOID)LParam, Size);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

typedef struct _W32K_CALLER_RECTS
{
    W32K_DPI_MESSAGE Convert;
    W32K_DPI_MESSAGE_DATA Data;
} W32K_CALLER_RECTS, *PW32K_CALLER_RECTS;

/* The default handling of a message whose coordinates are those of the calling thread */
static
LRESULT
W32kCallerDefWindowProc(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi)
{
    PW32K_CALLER_RECTS Rects;
    W32K_POOL_LOCK RectsLock;
    ULONG Dpi = W32kCallerVirtualDpi();
    LRESULT Result;
    LPARAM Converted;

    ASSERT(W32kIsUserLockedExclusive());

    if (Dpi == 0)
        return W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);
    if (LParam == 0 ||
        (Message != WM_NCCALCSIZE && Message != WM_WINDOWPOSCHANGING && Message != WM_WINDOWPOSCHANGED))
    {
        W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, Dpi, FALSE);
        Result = W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);
        if (Message == WM_GETTITLEBARINFOEX && LParam != 0)
            W32kDpiConvertUserTitleBar((TITLEBARINFOEX *)LParam, Dpi);
        return Result;
    }

    Rects = ExAllocatePoolWithTag(PagedPool, sizeof(*Rects), W32K_TAG_MESSAGE);
    if (Rects == NULL)
        return 0;
    if (!NT_SUCCESS(W32kExchangeUserRects(Message, WParam, LParam, &Rects->Data, FALSE)))
    {
        ExFreePoolWithTag(Rects, W32K_TAG_MESSAGE);
        return 0;
    }
    Converted = W32kDpiBeginMessage(Window, Message, WParam, &Rects->Data, &Rects->Convert, Dpi, FALSE);
    W32kPushPoolLock(Rects, W32K_TAG_MESSAGE, &RectsLock);
    Result = W32kDefWindowProc(Window, Message, WParam, Converted, Ansi, TRUE);
    W32kDpiEndMessage(&Rects->Convert);
    if (Message != WM_WINDOWPOSCHANGED)
        W32kExchangeUserRects(Message, WParam, LParam, &Rects->Data, TRUE);
    W32kPopAndFreePoolLock(&RectsLock);
    return Result;
}

static
LRESULT
W32kMessageCallLocked(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_opt_ PVOID ResultInfo,
    _In_ DWORD Type,
    _In_ BOOLEAN Ansi)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_SEND_TIMEOUT_PARAMS Timeout;
    W32K_SEND_CALLBACK_PARAMS Callback;
    W32K_SEND_REQUEST Request;
    PW32K_WINDOW Window;
    LRESULT Result;
    ULONG Dpi;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Ansi = Ansi;
    Request.FromCaller = TRUE;

    switch (Type)
    {
        case W32K_MESSAGE_CALL_DEF_WINDOW_PROC:
        case W32K_MESSAGE_CALL_DESKTOP_PROC:
            Window = W32kValidateWindow(Handle);
            if (Window == NULL)
            {
                W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
                return 0;
            }
            if (Type == W32K_MESSAGE_CALL_DESKTOP_PROC && !(Window->Flags & W32K_WINDOW_DESKTOP))
                return 0;
            if (Type == W32K_MESSAGE_CALL_DEF_WINDOW_PROC && !W32kDefaultProcAllows(Window, Message))
            {
                W32kSetLastError(ERROR_ACCESS_DENIED);
                return 0;
            }
            W32kThreadLock(Window, &WindowLock);
            Result = (Type == W32K_MESSAGE_CALL_DESKTOP_PROC) ?
                         W32kDesktopServerProc(Window, Message, WParam, LParam, FALSE) :
                         W32kCallerDefWindowProc(Window, Message, WParam, LParam, Ansi);
            W32kThreadUnlock(&WindowLock);
            return Result;

        case W32K_MESSAGE_CALL_CALL_WINDOW_PROC:
            if (ResultInfo == NULL)
                return FALSE;
            return W32kCallWindowProcParams(Handle, Message, WParam, LParam, ResultInfo, Ansi);

        case W32K_MESSAGE_CALL_SEND_MESSAGE:
            if (Message > W32K_WM_MAXIMUM)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            Request.Kind = W32kSentSync;
            Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGE;
            Request.ClientParams = ResultInfo;
            return W32kSendMessageService(Handle, Message, WParam, LParam, &Request);

        case W32K_MESSAGE_CALL_SEND_MESSAGE_TIMEOUT:
            if (ResultInfo == NULL || Message > W32K_WM_MAXIMUM)
                return 0;
            _SEH2_TRY
            {
                ProbeForWrite(ResultInfo, sizeof(Timeout), sizeof(ULONG_PTR));
                Timeout = *(PW32K_SEND_TIMEOUT_PARAMS)ResultInfo;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (!NT_SUCCESS(Status))
            {
                W32kSetLastNtError(Status);
                return 0;
            }
            Request.Kind = W32kSentSync;
            Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
            Request.Flags = Timeout.Flags;
            Request.Timeout = Timeout.Timeout;
            Result = W32kSendMessageService(Handle, Message, WParam, LParam, &Request);
            _SEH2_TRY
            {
                ((PW32K_SEND_TIMEOUT_PARAMS)ResultInfo)->Result = Request.Success;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                NOTHING;
            }
            _SEH2_END;
            return Result;

        case W32K_MESSAGE_CALL_SEND_NOTIFY_MESSAGE:
            if (Message > W32K_WM_MAXIMUM)
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            Request.Kind = W32kSentNotify;
            Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
            Result = W32kSendMessageService(Handle, Message, WParam, LParam, &Request);
            return Request.Success ? TRUE : Result;

        case W32K_MESSAGE_CALL_SEND_MESSAGE_CALLBACK:
            if (Message > W32K_WM_MAXIMUM)
                W32kSetLastError(ERROR_INVALID_PARAMETER);
            if (ResultInfo == NULL || Message > W32K_WM_MAXIMUM)
                return FALSE;
            _SEH2_TRY
            {
                ProbeForRead(ResultInfo, sizeof(Callback), sizeof(ULONG_PTR));
                Callback = *(PW32K_SEND_CALLBACK_PARAMS)ResultInfo;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (!NT_SUCCESS(Status))
            {
                W32kSetLastNtError(Status);
                return FALSE;
            }
            Request.Kind = W32kSentCallback;
            Request.Mapping = W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT;
            Request.Callback = Callback.Callback;
            Request.CallbackData = Callback.Data;
            Result = W32kSendMessageService(Handle, Message, WParam, LParam, &Request);
            return Request.Success ? TRUE : Result;

        case W32K_MESSAGE_CALL_GET_DISPATCH_PARAMS:
            if (ResultInfo == NULL)
                return FALSE;
            return W32kGetDispatchParams(Handle, Message, WParam, LParam, ResultInfo, Ansi);

        case W32K_MESSAGE_CALL_SPY_ENTER:
        case W32K_MESSAGE_CALL_SPY_EXIT:
        case W32K_MESSAGE_CALL_SPY_GET_MSG_NAME:
            return 0;

        case W32K_MESSAGE_CALL_SCROLL_BAR_PROC:
            Window = W32kValidateWindow(Handle);
            if (Window == NULL)
            {
                W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
                return 0;
            }
            W32kThreadLock(Window, &WindowLock);
            Dpi = W32kCallerVirtualDpi();
            if (Dpi != 0)
                W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, Dpi, FALSE);
            Result = W32kScrollBarProc(Window, Message, WParam, LParam, Ansi);
            W32kThreadUnlock(&WindowLock);
            return Result;

        case W32K_MESSAGE_CALL_POPUP_MENU_PROC:
            Window = W32kValidateWindow(Handle);
            if (Window == NULL)
            {
                W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
                return 0;
            }
            W32kThreadLock(Window, &WindowLock);
            Dpi = W32kCallerVirtualDpi();
            if (Dpi != 0)
                W32kDpiConvertMessageValue(Window, Message, &WParam, &LParam, Dpi, FALSE);
            Result = W32kPopupMenuProc(Window, Message, WParam, LParam, Ansi);
            W32kThreadUnlock(&WindowLock);
            return Result;

        case W32K_MESSAGE_CALL_POST_DDE:
        {
            W32K_POST_DDE_CALL_PARAMS DdeCall;

            if (ResultInfo == NULL || Message < WM_DDE_FIRST || Message > WM_DDE_LAST)
                return STATUS_INVALID_PARAMETER;
            _SEH2_TRY
            {
                ProbeForRead(ResultInfo, sizeof(DdeCall), sizeof(ULONG_PTR));
                DdeCall = *(PW32K_POST_DDE_CALL_PARAMS)ResultInfo;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (!NT_SUCCESS(Status))
                return Status;
            Window = W32kValidateWindow(Handle);
            if (Window == NULL || Window->Thread == NULL || W32kWindowQueue(Window) == NULL ||
                HandleToUlong(PsGetThreadId(Window->Thread->Thread)) != DdeCall.DestinationThreadId)
            {
                W32kSetLastError(ERROR_INVALID_THREAD_ID);
                return STATUS_INVALID_PARAMETER;
            }
            return W32kPostDdeMessage(W32kWindowQueue(Window), W32kWindowHandle(Window), Message, WParam, LParam,
                                      DdeCall.Data, DdeCall.Size);
        }

        default:
            /* TODO: the clipboard, IME, tray, drag-drop and wintab calls of Wine's user32 drivers */
            return 0;
    }
}

LRESULT
NTAPI
NtUserMessageCall(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Inout_opt_ PVOID ResultInfo,
    _In_ DWORD Type,
    _In_ BOOL Ansi)
{
    PW32K_THREAD W32Thread;
    LRESULT Result;
    NTSTATUS Status;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return 0;
    }
    Result = W32kMessageCallLocked(Handle, Message, WParam, LParam, ResultInfo, Type, Ansi != FALSE);
    W32kLeaveUser();
    return Result;
}

DWORD
NTAPI
NtUserWaitForInputIdle(
    _In_ HANDLE ProcessHandle,
    _In_ DWORD Milliseconds,
    _In_ BOOL Wow)
{
    PW32K_FULL_PROCESS FullProcess;
    PW32K_PROCESS_IDLE Idle;
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    PEPROCESS Process;
    PVOID Objects[3];
    LARGE_INTEGER Timeout;
    ULONGLONG Deadline = 0;
    LONGLONG Left;
    LONG References;
    ULONG Depth;
    NTSTATUS Status;
    DWORD Result;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Wow);

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return WAIT_FAILED;
    }

    Status = ObReferenceObjectByHandle(ProcessHandle, SYNCHRONIZE, *PsProcessType, UserMode, (PVOID *)&Process, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return WAIT_FAILED;
    }

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    FullProcess = W32kLookupFullProcess(Process);
    Idle = NULL;
    if (NT_SUCCESS(Status) && FullProcess != NULL)
    {
        Idle = FullProcess->Idle;
        ASSERT(Idle != NULL);
        References = InterlockedIncrement(&Idle->References);
        ASSERT(References > 1);
    }
    else if (NT_SUCCESS(Status))
    {
        Idle = W32kReferencePendingIdle(Process);
    }
    if (Idle == NULL)
    {
        W32kLeaveUser();
        ObDereferenceObject(Process);
        if (!NT_SUCCESS(Status))
            W32kSetLastNtError(Status);
        return WAIT_FAILED;
    }
    Queue = W32kThreadQueue(W32Thread);

    Objects[0] = &Idle->Event;
    Objects[1] = Process;
    Objects[2] = Queue->Event;
    if (Milliseconds != INFINITE)
        Deadline = W32kGetTickCount64() + Milliseconds;

    for (;;)
    {
        KeClearEvent(Queue->Event);
        W32kDispatchSentMessages(Queue);
        if (KeReadStateEvent(&Idle->Event))
        {
            Result = 0;
            break;
        }

        if (Milliseconds != INFINITE)
        {
            Left = (LONGLONG)(Deadline - W32kGetTickCount64());
            if (Left < 0)
                Left = 0;
            Timeout.QuadPart = -Left * 10000;
        }
        Queue->WakeMask = QS_SENDMESSAGE;
        Depth = W32kLeaveUserForCallout();
        Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, WrUserRequest, UserMode, FALSE,
                                          (Milliseconds != INFINITE) ? &Timeout : NULL, NULL);
        W32kEnterUserAfterCallout(Depth);
        Queue->WakeMask = 0;
        if (Status == STATUS_WAIT_0 || Status == STATUS_WAIT_1)
        {
            Result = 0;
            break;
        }
        if (Status == STATUS_TIMEOUT)
        {
            Result = WAIT_TIMEOUT;
            break;
        }
        if (Status != STATUS_WAIT_2)
        {
            W32kSetLastNtError((Status == STATUS_USER_APC) ? STATUS_THREAD_IS_TERMINATING : Status);
            Result = WAIT_FAILED;
            break;
        }
    }

    W32kReleasePendingIdle(Idle);
    W32kLeaveUser();
    ObDereferenceObject(Process);
    return Result;
}

LPARAM
NTAPI
NtUserSetMessageExtraInfo(
    _In_ LPARAM ExtraInfo)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    LPARAM Previous;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
        return 0;

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return 0;
    }
    Queue = W32kThreadQueue(W32Thread);
    Previous = Queue->MessageExtra;
    Queue->MessageExtra = ExtraInfo;
    W32kLeaveUser();
    return Previous;
}

BOOL
NTAPI
NtUserGetCurrentInputMessageSource(
    _Out_ INPUT_MESSAGE_SOURCE *UserSource)
{
    INPUT_MESSAGE_SOURCE Source;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserSource == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Source = W32kCurrentMessageSource();
    _SEH2_TRY
    {
        ProbeForWrite(UserSource, sizeof(*UserSource), sizeof(ULONG));
        *UserSource = Source;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserGetCIMSSM(
    _Out_ INPUT_MESSAGE_SOURCE *UserSource)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    INPUT_MESSAGE_SOURCE Source = { IMDT_UNAVAILABLE, IMO_UNAVAILABLE };
    PW32K_QUEUE Queue;

    PAGED_CODE();

    if (UserSource == NULL || W32kCurrentMessageSource().deviceType != IMDT_UNAVAILABLE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (W32Thread != NULL)
    {
        W32kEnterUserShared();
        Queue = W32kThreadQueue(W32Thread);
        if (Queue != NULL)
            Source = Queue->SendMessageSource;
        W32kLeaveUser();
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserSource, sizeof(*UserSource), sizeof(ULONG));
        *UserSource = Source;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

DWORD
NTAPI
NtUserGetUnpredictedMessagePos(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    DWORD Position = 0;

    PAGED_CODE();

    if (W32Thread == NULL)
        return 0;
    /* TODO: the position before pointer prediction, once pointer input is predicted; until then it is the message position */
    W32kEnterUserShared();
    Queue = W32kThreadQueue(W32Thread);
    if (Queue != NULL)
        Position = Queue->MessagePos;
    W32kLeaveUser();
    return Position;
}

/* FIXME: the argument shape stands in until measured */
DWORD
APIENTRY
NtUserGetQueueStatusReadonly(
    _In_ UINT Flags)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    DWORD Result;

    PAGED_CODE();

    Flags &= W32K_QS_PUBLIC;
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return 0;
    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
    {
        W32kLeaveUser();
        return 0;
    }
    Queue = W32kThreadQueue(W32Thread);
    W32kRefreshQueueBits(Queue);
    Result = MAKELONG(Queue->ChangedBits & Flags, Queue->WakeBits & Flags);
    W32kLeaveUser();
    return Result;
}

/* FIXME: the argument shape stands in until measured */
BOOL
APIENTRY
NtUserQuerySendMessage(
    _Out_opt_ PMSG UserMessage)
{
    PW32K_SENT_MESSAGE Sent;
    PW32K_QUEUE Queue;
    MSG Message;
    BOOL Found = FALSE;

    PAGED_CODE();

    RtlZeroMemory(&Message, sizeof(Message));
    W32kEnterUserShared();
    Queue = W32kCurrentQueue();
    if (Queue != NULL && !IsListEmpty(&Queue->Receiving))
    {
        Sent = CONTAINING_RECORD(Queue->Receiving.Flink, W32K_SENT_MESSAGE, Link);
        Message.hwnd = Sent->Window;
        Message.message = Sent->Message;
        Message.wParam = Sent->WParam;
        Message.lParam = Sent->LParam;
        Found = TRUE;
    }
    W32kLeaveUser();
    if (!Found || UserMessage == NULL)
        return Found;
    _SEH2_TRY
    {
        ProbeForWrite(UserMessage, sizeof(*UserMessage), sizeof(ULONG_PTR));
        *UserMessage = Message;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Found = FALSE;
    }
    _SEH2_END;
    if (!Found)
        W32kSetLastError(ERROR_NOACCESS);
    return Found;
}

/* FIXME: the argument shapes, results and last errors of the services below stand in until measured */
BOOL
APIENTRY
NtUserClearWakeMask(VOID)
{
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Queue = W32kCurrentQueue();
    if (Queue != NULL)
    {
        Queue->WakeMask = 0;
        Queue->ChangedMask = 0;
    }
    W32kLeaveUser();
    return Queue != NULL;
}

HWND
APIENTRY
NtUserGetSendMessageReceiver(
    _In_ DWORD ThreadId)
{
    PW32K_SENT_MESSAGE Sent;
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    PLIST_ENTRY Entry;
    PETHREAD Thread;
    NTSTATUS Status;
    HWND Receiver = NULL;

    PAGED_CODE();

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32kEnterUserShared();
    W32Thread = PsGetThreadWin32Thread(Thread);
    Queue = (W32Thread != NULL && W32Thread->FullState != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    if (Queue != NULL)
    {
        for (Entry = Queue->Outstanding.Flink; Entry != &Queue->Outstanding; Entry = Entry->Flink)
        {
            Sent = CONTAINING_RECORD(Entry, W32K_SENT_MESSAGE, SenderLink);
            if (Sent->Kind == W32kSentSync && !Sent->Replied)
            {
                Receiver = Sent->Window;
                break;
            }
        }
    }
    W32kLeaveUser();
    ObDereferenceObject(Thread);
    return Receiver;
}

DWORD
APIENTRY
NtUserSetThreadState(
    _In_ DWORD Flags,
    _In_ DWORD Mask)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    DWORD Previous;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return 0;
    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
    {
        W32kLeaveUser();
        return 0;
    }
    Queue = W32kThreadQueue(W32Thread);
    /* TODO: act on the state bits Windows gives meaning to, such as the active dialog */
    Previous = Queue->StateFlags;
    Queue->StateFlags = (Previous & ~Mask) | (Flags & Mask);
    W32kLeaveUser();
    return Previous;
}

BOOL
APIENTRY
NtUserRealWaitMessageEx(
    _In_ UINT Mask,
    _In_ DWORD Milliseconds)
{
    return NtUserMsgWaitForMultipleObjectsEx(0, NULL, Milliseconds, Mask, 0) == (DWORD)STATUS_WAIT_0;
}

BOOL
APIENTRY
NtUserWaitAvailableMessageEx(
    _In_ UINT Mask,
    _In_ DWORD Milliseconds)
{
    return NtUserMsgWaitForMultipleObjectsEx(0, NULL, Milliseconds, Mask, MWMO_INPUTAVAILABLE) == (DWORD)STATUS_WAIT_0;
}

BOOL
APIENTRY
NtUserRealInternalGetMessage(
    _Out_ PMSG UserMessage,
    _In_opt_ HWND Window,
    _In_ UINT First,
    _In_ UINT Last,
    _In_ UINT Flags,
    _In_ BOOL Get)
{
    if (Get)
        return NtUserGetMessage(UserMessage, Window, First, Last);
    return NtUserPeekMessage(UserMessage, Window, First, Last, Flags, 0);
}
