/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The undocumented imm32.dll exports of the console IME, WINNLS and the text services framework
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "imm_private.h"
#include <ime.h>

WINE_DEFAULT_DEBUG_CHANNEL(imm);

#define DEFAULT_IME_FILE L"msctf.dll"
#define TMAE_FLAGS 2

static BOOL CallNotImplemented(void)
{
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

BOOL WINAPI ImmIMPGetIMEA(HWND Window, IMEPROA *Properties)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmIMPGetIMEW(HWND Window, IMEPROW *Properties)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmIMPQueryIMEA(IMEPROA *Properties)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmIMPQueryIMEW(IMEPROW *Properties)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmIMPSetIMEA(HWND Window, IMEPROA *Properties)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmIMPSetIMEW(HWND Window, IMEPROW *Properties)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmWINNLSEnableIME(HWND Window, BOOL Enable)
{
    return CallNotImplemented();
}

BOOL WINAPI ImmWINNLSGetEnableStatus(HWND Window)
{
    return CallNotImplemented();
}

UINT WINAPI ImmWINNLSGetIMEHotkey(HWND Window)
{
    return 0;
}

LRESULT WINAPI ImmSendIMEMessageExW(HWND Window, LPARAM Param)
{
    IMESTRUCT *Message = GlobalLock((HGLOBAL)Param);

    if (Message)
    {
        Message->wParam = IME_RS_INVALID;
        GlobalUnlock((HGLOBAL)Param);
    }
    return 0;
}

LRESULT WINAPI ImmSendIMEMessageExA(HWND Window, LPARAM Param)
{
    return ImmSendIMEMessageExW(Window, Param);
}

BOOL WINAPI ImmRegisterClient(void *SharedInfo, HINSTANCE Instance)
{
    return TRUE;
}

BOOL WINAPI ImmPutImeMenuItemsIntoMappedFile(HIMC Context)
{
    /* TODO: the menu items of another process's input context */
    SetLastError(ERROR_FILE_NOT_FOUND);
    return FALSE;
}

LRESULT WINAPI ImmSystemHandler(HIMC Context, WPARAM WParam, LPARAM LParam)
{
    /* TODO: the system commands that the default IME window hands over */
    return 0;
}

BOOL WINAPI ImmSetActiveContextConsoleIME(HWND Window, BOOL Activate)
{
    if (!IsWindow(Window))
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return ImmSetActiveContext(Window, ImmGetContext(Window), Activate);
}

DWORD WINAPI ImmCallImeConsoleIME(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT *VirtualKey)
{
    if (Message != WM_KEYDOWN && Message != WM_KEYUP && Message != WM_SYSKEYDOWN && Message != WM_SYSKEYUP)
        return 0;
    *VirtualKey = LOBYTE(WParam);
    return ImmProcessKey(Window, GetKeyboardLayout(0), *VirtualKey, LParam, 0);
}

UINT WINAPI GetKeyboardLayoutCP(LANGID Language)
{
    DWORD CodePage;

    if (!GetLocaleInfoW(MAKELCID(Language, SORT_DEFAULT), LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                        (WCHAR *)&CodePage, sizeof(CodePage) / sizeof(WCHAR)))
        return 0;
    return CodePage ? CodePage : CP_UTF8;
}

BOOL WINAPI ImmLoadLayout(HKL Layout, IMEINFOEX *Info)
{
    WCHAR File[ARRAY_SIZE(Info->wszImeFile)];

    if (!ImmGetIMEFileNameW(Layout, File, ARRAY_SIZE(File)) || !GetImeInfo(Layout, Info))
        return FALSE;
    wcscpy(Info->wszImeFile, File);
    return TRUE;
}

BOOL WINAPI ImmGetImeInfoEx(IMEINFOEX *Info, IMEINFOEXCLASS Class, void *Key)
{
    HKL Layout;

    TRACE("info %p, class %u, key %p\n", Info, Class, Key);

    if (Class == ImeInfoExImeFileName)
    {
        /* TODO: find the layout of an installed IME file */
        lstrcpynW(Info->wszImeFile, Key, ARRAY_SIZE(Info->wszImeFile));
        return FALSE;
    }
    if (Class != ImeInfoExKeyboardLayout && Class != ImeInfoExKeyboardLayoutTFS)
        return FALSE;
    Layout = *(HKL *)Key;
    if (ImmLoadLayout(Layout, Info))
        return TRUE;
    if (!GetImeInfo(Layout, Info))
        return FALSE;
    wcscpy(Info->wszImeFile, DEFAULT_IME_FILE);
    return TRUE;
}

IMEDPI *WINAPI ImmLockImeDpi(HKL Layout)
{
    /* TODO: publish the function table of the IME of the layout */
    return NULL;
}

void WINAPI ImmUnlockImeDpi(IMEDPI *Ime)
{
}

DWORD WINAPI ImmGetAppCompatFlags(HIMC Context)
{
    return 0;
}

void WINAPI CtfImmSetAppCompatFlags(DWORD Flags)
{
}

BOOL WINAPI CtfImmAppCompatEnableIMEonProtectedCode(void)
{
    return FALSE;
}

LRESULT WINAPI CtfImmDispatchDefImeMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return 0;
}

HKL WINAPI CtfImmGetCompatibleKeyboardLayout(HKL Layout)
{
    return NULL;
}

HRESULT WINAPI CtfImmGetGlobalIMEStatus(DWORD *Conversion, DWORD *Sentence)
{
    *Conversion = 0;
    *Sentence = 0;
    return S_OK;
}

HRESULT WINAPI CtfImmGetGuidAtom(HIMC Context, BYTE Attribute, DWORD *Atom)
{
    if (Atom)
        *Atom = 0;
    return E_FAIL;
}

BOOL WINAPI CtfImmIsGuidMapEnable(HIMC Context)
{
    if (!NtUserQueryInputContext(Context, NtUserInputContextThreadId))
        SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

UINT WINAPI CtfImmGetIMEFileName(WCHAR *Buffer, UINT Length)
{
    if (!Length)
        return 0;
    lstrcpynW(Buffer, DEFAULT_IME_FILE, Length);
    return wcslen(Buffer);
}

DWORD WINAPI CtfImmGetTMAEFlags(void)
{
    return TMAE_FLAGS;
}

BOOL WINAPI CtfImmIsTextFrameServiceDisabled(void)
{
    return FALSE;
}

HRESULT WINAPI CtfImmLastEnabledWndDestroy(BOOL Create)
{
    return S_OK;
}

HRESULT WINAPI CtfImmNotify(DWORD Notification, WPARAM WParam, LPARAM LParam)
{
    return S_OK;
}

HRESULT WINAPI CtfImmSetDefaultRemoteKeyboardLayout(DWORD Layout, DWORD Flags)
{
    return S_OK;
}

HRESULT WINAPI TextInputActivate(DWORD Flags, HKL Layout)
{
    /* TODO: activate the text services framework in the thread */
    return E_NOTIMPL;
}
