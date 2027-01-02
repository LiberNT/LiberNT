/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Input contexts of IMM programs served by the text services framework
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

/* What the default IME window is asked for to find the window that shows compositions */
#define IMN_TEXT_SERVICES_UI 0x17

BOOL TextServicesInitialize(void);
void TextServicesUninitialize(void);
void TextServicesForgetThread(void);

BOOL TextServicesActive(void);
BOOL TextServicesActivate(void);
BOOL TextServicesDeactivate(void);

void TextServicesAttachContext(HIMC Context, CLIENTIMC *Client);
void TextServicesDetachContext(HIMC Context, CLIENTIMC *Client);
void TextServicesSelectLayout(HIMC Context, HKL Layout);
void TextServicesSetActiveContext(HIMC Context, BOOL Active, HWND Window);

BOOL TextServicesProcessKey(HIMC Context, UINT VirtualKey, LPARAM KeyData, const BYTE *KeyState);
BOOL TextServicesProcessHotKey(HIMC Context, UINT VirtualKey, LPARAM KeyData);
UINT TextServicesTranslateKey(HIMC Context, UINT VirtualKey, UINT ScanCode, const BYTE *KeyState, TRANSMSGLIST *Messages);
BOOL TextServicesNotify(HIMC Context, DWORD Action, DWORD Index, DWORD Value);
DWORD TextServicesProperty(HKL Layout);
HMODULE TextServicesUiClass(const WCHAR **Class);
