#pragma once

#define MSQ_HUNG        5000
#define MSQ_NORMAL      0
#define MSQ_ISHOOK      1
#define MSQ_INJECTMODULE 2

typedef struct _USER_MESSAGE
{
  LIST_ENTRY ListEntry;
  MSG Msg;
  DWORD QS_Flags;
  LONG_PTR ExtraInfo;
  DWORD dwQEvent;
  PTHREADINFO pti;
  INPUT_MESSAGE_SOURCE Source;
  PRAWINPUT RawInput;
  ULONGLONG Id;
} USER_MESSAGE, *PUSER_MESSAGE;

struct _USER_MESSAGE_QUEUE;

typedef struct _USER_SENT_MESSAGE
{
  LIST_ENTRY ListEntry;
  MSG Msg;
  DWORD QS_Flags;  // Original QS bits used to create this message.
  PKEVENT pkCompletionEvent;
  LRESULT lResult;
  DWORD flags;
  PTHREADINFO ptiSender;
  PTHREADINFO ptiReceiver;
  SENDASYNCPROC CompletionCallback;
  PTHREADINFO ptiCallBackSender;
  ULONG_PTR CompletionCallbackContext;
  INT HookMessage;
  BOOL HasPackedLParam;
  SIZE_T OwnedLParamSize;
  KEVENT CompletionEvent;
} USER_SENT_MESSAGE, *PUSER_SENT_MESSAGE;

#define SMF_RECEIVERDIED    0x00000002
#define SMF_SENDERDIED      0x00000004
#define SMF_RECEIVERFREE    0x00000008
#define SMF_RECEIVEDMESSAGE 0x00000010
#define SMF_RECEIVERBUSY    0x00004000

typedef struct _USER_MESSAGE_QUEUE
{
  /* Reference counter, only access this variable with interlocked functions! */
  LONG References;

  /* Desktop that the message queue is attached to */
  struct _DESKTOP *Desktop;

  PTHREADINFO ptiSysLock;
  ULONG_PTR   idSysLock;
  ULONG_PTR   idSysPeek;
  PTHREADINFO ptiMouse;
  PTHREADINFO ptiKeyboard;

  /* Queue for hardware messages for the queue. */
  LIST_ENTRY HardwareMessagesListHead;
  /* Last click message for translating double clicks */
  MSG msgDblClk;
  /* Current capture window for this queue. */
  PWND spwndCapture;
  /* Current window with focus (ie. receives keyboard input) for this queue. */
  PWND spwndFocus;
  /* Current active window for this queue. */
  PWND spwndActive;
  PWND spwndActivePrev;
  /* Current move/size window for this queue */
  HWND MoveSize;
  /* Current menu owner window for this queue */
  HWND MenuOwner;
  /* Identifes the menu state */
  BYTE MenuState;
  /* Message Queue Flags */
  DWORD QF_flags;
  DWORD cThreads; // Shared message queue counter.

  /* Extra message information */
  LPARAM ExtraInfo;
  /* Extra information of the last pointer message retrieved, naming its pointer frame */
  LPARAM PointerExtraInfo;

  /* Mouse move that is not in the list of hardware messages yet, valid with QF_MOUSEMOVED */
  POINT ptMouseMove;
  DWORD MouseMoveTime;
  ULONG_PTR MouseMoveExtraInfo;
  INPUT_MESSAGE_SOURCE MouseMoveSource;

  /* State of each key */
  BYTE afKeyRecentDown[256 / 8]; // 1 bit per key
  BYTE afKeyState[256 * 2 / 8]; // 2 bits per key
  BYTE afKeyStateSync[256 * 2 / 8];

  /* Showing cursor counter (value>=0 - cursor visible, value<0 - cursor hidden) */
  INT iCursorLevel;
  /* Cursor object */
  PCURICON_OBJECT CursorObject;

  /* Caret information for this queue */
  THRDCARETINFO CaretInfo;
} USER_MESSAGE_QUEUE, *PUSER_MESSAGE_QUEUE;

#define QF_UPDATEKEYSTATE         0x00000001
#define QF_FMENUSTATUSBREAK       0x00000004
#define QF_FMENUSTATUS            0x00000008
#define QF_FF10STATUS             0x00000010
#define QF_MOUSEMOVED             0x00000020
#define QF_ACTIVATIONCHANGE       0x00000040
#define QF_TABSWITCHING           0x00000080
#define QF_KEYSTATERESET          0x00000100
#define QF_INDESTROY              0x00000200
#define QF_LOCKNOREMOVE           0x00000400
#define QF_FOCUSNULLSINCEACTIVE   0x00000800
#define QF_DIALOGACTIVE           0x00004000
#define QF_EVENTDEACTIVATEREMOVED 0x00008000
#define QF_TRACKMOUSELEAVE        0x00020000
#define QF_TRACKMOUSEHOVER        0x00040000
#define QF_TRACKMOUSEFIRING       0x00080000
#define QF_CAPTURELOCKED          0x00100000
#define QF_ACTIVEWNDTRACKING      0x00200000

/* Internal messages codes */
enum internal_event_message
{
    WM_ASYNC_SHOWWINDOW = 0x80000000,
    WM_ASYNC_SETWINDOWPOS,
    WM_ASYNC_SETACTIVEWINDOW,
    WM_ASYNC_DESTROYWINDOW,
    WM_ASYNC_UPDATEMAXIMIZED,
    WM_ASYNC_UPDATEFRAME,
    WM_ASYNC_UPDATEDPI,
    WM_ASYNC_FOLLOWMONITOR,
    WM_ASYNC_RETURNTOMONITOR
};

#define POSTEVENT_DAW 4
#define POSTEVENT_SAW 5
#define POSTEVENT_NWE 14
#define POSTEVENT_CMT 0x100
#define POSTEVENT_DELEGATED 0x101
#define POSTEVENT_PASSED 0x102
#define POSTEVENT_MODEENDS 0x103
#define POSTEVENT_NONE 0xFFFF

extern LIST_ENTRY usmList;
extern PUSER_MESSAGE_QUEUE gpqCursor;

BOOL FASTCALL MsqIsHung(PTHREADINFO pti, DWORD TimeOut);
VOID CALLBACK HungAppSysTimerProc(HWND,UINT,UINT_PTR,DWORD);
NTSTATUS FASTCALL co_MsqSendMessage(PTHREADINFO ptirec,
           HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam,
           UINT uTimeout, UINT Flags, INT HookMessage, ULONG_PTR *uResult);
PUSER_MESSAGE FASTCALL MsqCreateMessage(LPMSG Msg);
VOID FASTCALL MsqDestroyMessage(PUSER_MESSAGE Message);
VOID FASTCALL MsqPostMessage(PTHREADINFO, MSG*, BOOLEAN, DWORD, DWORD, LONG_PTR);
VOID FASTCALL MsqPostMessageEx(PTHREADINFO, MSG*, BOOLEAN, DWORD, DWORD, LONG_PTR, const INPUT_MESSAGE_SOURCE*);
extern INPUT_MESSAGE_SOURCE gMouseInputSource;
BOOL FASTCALL MsqPostRawInputMessage(PTHREADINFO, MSG*, PRAWINPUT, LONG_PTR, const INPUT_MESSAGE_SOURCE*);
VOID FASTCALL MsqPostQuitMessage(PTHREADINFO pti, ULONG ExitCode);
BOOLEAN APIENTRY
MsqPeekMessage(IN PTHREADINFO pti,
	              IN BOOLEAN Remove,
	              IN PWND Window,
	              IN UINT MsgFilterLow,
	              IN UINT MsgFilterHigh,
	              IN UINT QSflags,
	              OUT LONG_PTR *ExtraInfo,
	              OUT DWORD *dwQEvent,
	              OUT PMSG Message,
	              OUT PUSER_MESSAGE *Delegated,
	              OUT BOOLEAN *Passed);
BOOL APIENTRY
co_MsqPeekHardwareMessage(IN PTHREADINFO pti,
	                      IN BOOL Remove,
	                      IN PWND Window,
	                      IN UINT MsgFilterLow,
	                      IN UINT MsgFilterHigh,
	                      IN UINT QSflags,
	                      OUT MSG* pMsg);
BOOLEAN FASTCALL MsqInitializeMessageQueue(PTHREADINFO, PUSER_MESSAGE_QUEUE);
PUSER_MESSAGE_QUEUE FASTCALL MsqCreateMessageQueue(PTHREADINFO);
VOID FASTCALL MsqCleanupThreadCallbacks(PTHREADINFO);
VOID FASTCALL MsqCleanupThreadMsgs(PTHREADINFO);
VOID FASTCALL MsqDestroyMessageQueue(_In_ PTHREADINFO pti);
CODE_SEG("INIT") NTSTATUS NTAPI MsqInitializeImpl(VOID);
VOID NTAPI MsqFreeImpl(VOID);
BOOLEAN FASTCALL co_MsqDispatchOneSentMessage(_In_ PTHREADINFO pti);
NTSTATUS FASTCALL
co_MsqWaitForNewMessages(PTHREADINFO pti, PWND WndFilter,
                      UINT MsgFilterMin, UINT MsgFilterMax);
VOID FASTCALL MsqIncPaintCountQueue(PTHREADINFO);
VOID FASTCALL MsqDecPaintCountQueue(PTHREADINFO);
LRESULT FASTCALL co_IntSendMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT FASTCALL co_IntSendSystemMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT FASTCALL co_IntSendSystemMessageNoWait(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT FASTCALL co_IntPostOrSendMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT FASTCALL
co_IntSendMessageTimeout(HWND hWnd,
                      UINT Msg,
                      WPARAM wParam,
                      LPARAM lParam,
                      UINT uFlags,
                      UINT uTimeout,
                      ULONG_PTR *uResult);

BOOL FASTCALL UserSendNotifyMessage( HWND hWnd,UINT Msg,WPARAM wParam,LPARAM lParam );
BOOL FASTCALL UserSendNotifyMessageToDesktop( PWND DesktopWindow,UINT Msg,WPARAM wParam,LPARAM lParam );
LRESULT FASTCALL co_UserBroadcastSystemMessage(UINT Msg, WPARAM wParam, LPARAM lParam, ULONG_PTR ResultInfo);
LRESULT FASTCALL co_IntSendMessageNoWait(HWND hWnd,
                        UINT Msg,
                        WPARAM wParam,
                        LPARAM lParam);
LRESULT FASTCALL
co_IntSendMessageWithCallBack(HWND hWnd,
                              UINT Msg,
                              WPARAM wParam,
                              LPARAM lParam,
                              SENDASYNCPROC CompletionCallback,
                              ULONG_PTR CompletionCallbackContext,
                              ULONG_PTR *uResult);
BOOL FASTCALL
co_MsqSendMessageAsync(PTHREADINFO ptiReceiver,
                       HWND hwnd,
                       UINT Msg,
                       WPARAM wParam,
                       LPARAM lParam,
                       SENDASYNCPROC CompletionCallback,
                       ULONG_PTR CompletionCallbackContext,
                       BOOL HasPackedLParam,
                       INT HookMessage);

VOID FASTCALL IntCoalesceMouseMove(PTHREADINFO);
VOID FASTCALL MsqCancelMouseMove(_Inout_ PUSER_MESSAGE_QUEUE MessageQueue);
VOID FASTCALL MsqMoveMouseMessages(_Inout_ PUSER_MESSAGE_QUEUE OldQueue, _Inout_ PUSER_MESSAGE_QUEUE NewQueue,
                                   _In_ PTHREADINFO pti);
LRESULT FASTCALL IntDispatchMessage(MSG* Msg);
BOOL FASTCALL IntTranslateKbdMessage(LPMSG lpMsg, UINT flags);
BOOL FASTCALL co_MsqInsertMouseMessage(MSG* Msg, DWORD flags, ULONG_PTR dwExtraInfo, BOOL Hook);
BOOL FASTCALL MsqIsClkLck(LPMSG Msg, BOOL Remove);
BOOL FASTCALL MsqIsDblClk(LPMSG Msg, BOOL Remove);
HWND FASTCALL MsqSetStateWindow(PTHREADINFO pti, ULONG Type, HWND hWnd);
BOOL APIENTRY IntInitMessagePumpHook(VOID);
BOOL APIENTRY IntUninitMessagePumpHook(VOID);

LPARAM FASTCALL MsqSetMessageExtraInfo(LPARAM lParam);
LPARAM FASTCALL MsqGetMessageExtraInfo(VOID);
VOID APIENTRY MsqRemoveWindowMessagesFromQueue(PWND pWindow);

#define IntReferenceMessageQueue(MsgQueue) \
  InterlockedIncrement(&(MsgQueue)->References)

#define IntDereferenceMessageQueue(MsgQueue) \
  do { \
    if(InterlockedDecrement(&(MsgQueue)->References) == 0) \
    { \
      TRACE("Free message queue 0x%p\n", (MsgQueue)); \
      ExFreePoolWithTag((MsgQueue), USERTAG_Q); \
    } \
  } while(0)

#define IS_BTN_MESSAGE(message,code) \
  ((message) == WM_LBUTTON##code || \
   (message) == WM_MBUTTON##code || \
   (message) == WM_RBUTTON##code || \
   (message) == WM_XBUTTON##code || \
   (message) == WM_NCLBUTTON##code || \
   (message) == WM_NCMBUTTON##code || \
   (message) == WM_NCRBUTTON##code || \
   (message) == WM_NCXBUTTON##code )

#define WM_NCMOUSEFIRST WM_NCMOUSEMOVE
#define WM_NCMOUSELAST  (WM_NCMOUSEFIRST+(WM_MOUSELAST-WM_MOUSEFIRST))

#define IS_MOUSE_MESSAGE(message) \
    ((message >= WM_NCMOUSEFIRST && message <= WM_NCMOUSELAST) || \
            (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST))

#define IS_KBD_MESSAGE(message) \
    (message >= WM_KEYFIRST && message <= WM_KEYLAST)

HANDLE FASTCALL IntMsqSetWakeMask(DWORD WakeMask);
BOOL FASTCALL IntMsqClearWakeMask(VOID);
UINT FASTCALL GetWakeMask(UINT first, UINT last);

VOID FASTCALL IdlePing(_In_ BOOL Waiting);
VOID FASTCALL IdlePong(VOID);
BOOL FASTCALL co_MsqReplyMessage(LRESULT);
VOID FASTCALL MsqWakeQueue(PTHREADINFO,DWORD,BOOL);
VOID FASTCALL ClearMsgBitsMask(PTHREADINFO,UINT);
VOID CoreMsgInitThread(PTHREADINFO pti);
VOID CoreMsgCleanupThread(PTHREADINFO pti);
VOID CoreMsgWindowDestroyed(PWND Window);
BOOL co_CoreMsgDrainCompletions(PTHREADINFO pti);
BOOL CoreMsgDrainsCompletions(PTHREADINFO pti);
VOID co_CoreMsgDispatchNotifications(PTHREADINFO pti);
BOOL CoreMsgHasRecord(VOID);
VOID DelegateWindowDestroyed(PWND Window);
BOOLEAN DelegateWantsPointer(PWND Window);
VOID MsqRemovePassedMessage(PTHREADINFO pti, const MSG *Msg, LONG_PTR ExtraInfo);
BOOLEAN DelegatePointer(PWND Window, const MSG *Msg, LONG_PTR ExtraInfo, const INPUT_MESSAGE_SOURCE *Source);
BOOLEAN DelegateMouse(PWND Window, const MSG *Msg, LONG_PTR ExtraInfo, const INPUT_MESSAGE_SOURCE *Source);
BOOLEAN co_DelegateRetrieve(PTHREADINFO pti, PUSER_MESSAGE Message, BOOLEAN Remove);
PWND FASTCALL IntInputWindowFromPoint(PWND pWnd, INT x, INT y);
PUSER_MESSAGE FASTCALL MsqLastPostedMessage(PTHREADINFO pti, HWND hwnd, UINT Message);
VOID DelegateThreadExit(PTHREADINFO pti);
VOID co_CoreMsgPostedRetrieved(PTHREADINFO pti, PMSG Msg);
VOID FASTCALL MsqForgetEvents(PTHREADINFO pti);
BOOL FASTCALL IntCallMsgFilter(LPMSG,INT);
WPARAM FASTCALL MsqGetDownKeyState(PUSER_MESSAGE_QUEUE);
BOOL FASTCALL IsThreadSuspended(PTHREADINFO);
PUSER_SENT_MESSAGE FASTCALL AllocateUserMessage(BOOL);
VOID FASTCALL FreeUserMessage(PUSER_SENT_MESSAGE);
VOID FASTCALL MsqDestroyMessage(PUSER_MESSAGE);

int UserShowCursor(BOOL bShow);
PCURICON_OBJECT
FASTCALL
UserSetCursor(PCURICON_OBJECT NewCursor,
              BOOL ForceChange);

DWORD APIENTRY IntGetQueueStatus(DWORD);

#define LIST_TEXT_CHARS 1024
UINT lParamMemorySize(UINT Msg, WPARAM wParam, LPARAM lParam);
VOID IntSetListTextSize(UINT Msg, LPARAM lParam, ULONG Size);
BOOL IntMessageLacksData(UINT Msg, WPARAM wParam, LPARAM lParam);
INT lParamMemoryFlags(UINT Msg);
NTSTATUS IntCaptureSentLParam(UINT Msg, WPARAM wParam, LPARAM lParam, PVOID *ppCopy, SIZE_T *pSize);
VOID IntReturnSentLParam(UINT Msg, WPARAM wParam, LPARAM lParam, PVOID pCopy, SIZE_T Size);
#define LPARAM_MEMORY_READ  0x01
#define LPARAM_MEMORY_WRITE 0x02

BOOL APIENTRY
co_IntGetPeekMessage( PMSG pMsg,
                      HWND hWnd,
                      UINT MsgFilterMin,
                      UINT MsgFilterMax,
                      UINT RemoveMsg,
                      BOOL bGMSG );
BOOL FASTCALL
UserPostThreadMessage( PTHREADINFO pti,
                       UINT Msg,
                       WPARAM wParam,
                       LPARAM lParam );
BOOL FASTCALL
co_IntWaitMessage( PWND Window,
                   UINT MsgFilterMin,
                   UINT MsgFilterMax );

VOID FASTCALL
MsqReleaseModifierKeys(PUSER_MESSAGE_QUEUE MessageQueue);

/* EOF */
