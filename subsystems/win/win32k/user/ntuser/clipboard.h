#pragma once

typedef struct _CLIP
{
    UINT   fmt;
    HANDLE hData;
    BOOL   fGlobalHandle;
} CLIP, *PCLIP;

UINT APIENTRY
UserEnumClipboardFormats(UINT uFormat);

VOID FASTCALL
UserClipboardRelease(PWND pWindow);

VOID FASTCALL
UserClipboardFreeWindow(PWND pWindow);

VOID FASTCALL
UserClipboardEndThread(PTHREADINFO pti);

BOOL NTAPI
UserOpenClipboard(HWND hWnd);

BOOL NTAPI
UserCloseClipboard(VOID);

BOOL NTAPI
UserEmptyClipboard(VOID);

VOID NTAPI
UserEmptyClipboardData(struct _WINSTATION_OBJECT *pWinSta);

HANDLE NTAPI
UserSetClipboardData(UINT fmt, HANDLE hData, PSETCLIPBDATA scd);
