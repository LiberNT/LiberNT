#pragma once

extern PUSER_MESSAGE_QUEUE gpqForeground;
extern PUSER_MESSAGE_QUEUE gpqForegroundPrev;
extern PUSER_MESSAGE_QUEUE gpqForegroundLast;
extern HWND ghwndForeground;
extern HWND ghwndForegroundPrev;
extern PTHREADINFO ptiLastInput;
extern PPROCESSINFO gppiLastInput;
extern PPROCESSINFO gppiThreadForeground;

/*
 * These functions take the window handles from current message queue.
 */
HWND FASTCALL IntGetCaptureWindow(VOID);
HWND FASTCALL co_UserSetCapture(HWND hWnd);
BOOL FASTCALL IntReleaseCapture(VOID);

/*
 * These functions take the window handles from current thread queue.
 */
HWND FASTCALL IntGetThreadFocusWindow(VOID);
HWND APIENTRY IntGetCapture(VOID);
HWND FASTCALL UserGetActiveWindow(VOID);
BOOL FASTCALL co_IntMouseActivateWindow(PWND Window);
BOOL FASTCALL co_IntSetForegroundWindow(PWND Window);
BOOL FASTCALL co_IntSetForegroundWindowMouse(PWND Window);
BOOL FASTCALL co_IntSetActiveWindow(PWND,BOOL,BOOL,BOOL);
BOOL FASTCALL IntUserSetActiveWindow(PWND,BOOL,BOOL,BOOL);
BOOL FASTCALL UserSetActiveWindow(PWND Wnd);
BOOL FASTCALL CanActivateForeground(PTHREADINFO pti);
BOOL FASTCALL IntLockSetForegroundWindow(UINT uLockCode);
VOID FASTCALL IntSetLastInputProcess(_In_ PPROCESSINFO ppi);
BOOL FASTCALL IntAllowSetForegroundWindow(DWORD dwProcessId);
BOOL FASTCALL IntNotifyProcessCreate(PEPROCESS,PEPROCESS,BOOL);
VOID FASTCALL IntApplyProcessStart(PPROCESSINFO);
NTSTATUS FASTCALL IntSetConsoleForeground(PEPROCESS,BOOL);
VOID FASTCALL IntActivateWindow(PWND,PTHREADINFO,HANDLE,DWORD);
BOOL FASTCALL IntDeactivateWindow(PTHREADINFO,HANDLE);
BOOL FASTCALL co_IntSetForegroundMessageQueue(PWND,PTHREADINFO,BOOL,BOOL );
VOID FASTCALL IntSetForegroundThread(PTHREADINFO);
VOID FASTCALL IntSetInputDesktopForeground(PDESKTOP);
VOID FASTCALL UpdateShellHook(PWND);
BOOL FASTCALL IntCheckFullscreen(PWND Window);
VOID FASTCALL co_IntUpdateFullscreenState(PWND Window);
