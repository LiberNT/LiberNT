/*
 * Copyright 2023 Rémi Bernon for CodeWeavers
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

#include <stdarg.h>
#include <stddef.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winnls.h"
#include "winreg.h"

#include "imm.h"
#include "immdev.h"
#include "winternl.h"
#include "libernt/imm32_undoc.h"
#include "ntuser.h"
#include "objbase.h"

#include "wine/debug.h"
#include "wine/list.h"

#define IPHK_HOTKEY 0x0001
#define IPHK_PROCESSBYIME 0x0002

extern HMODULE imm32_module;

extern BOOL GetImeInfo( HKL hkl, IMEINFOEX *info );

/* MSIME messages */
extern UINT WM_MSIME_SERVICE;
extern UINT WM_MSIME_RECONVERTOPTIONS;
extern UINT WM_MSIME_MOUSE;
extern UINT WM_MSIME_RECONVERTREQUEST;
extern UINT WM_MSIME_RECONVERT;
extern UINT WM_MSIME_QUERYPOSITION;
extern UINT WM_MSIME_DOCUMENTFEED;

void ime_update_composition( HIMC himc, BOOL completed );
INPUTCONTEXT *ime_leaving_context( HIMC himc );
void imm_coinit_thread(void);
BOOL WINAPI CtfImmIsComStartedInThread(void);
BOOLEAN NTAPI RtlIsThreadWithinLoaderCallout(void);

/* The IME that hands the input of a layout without an IME file to the text services framework */
struct text_services
{
    HMODULE Module;
    HRESULT (WINAPI *CtfImeCreateThreadMgr)(void);
    HRESULT (WINAPI *CtfImeDestroyThreadMgr)(void);
    HRESULT (WINAPI *CtfImeCreateInputContext)(HIMC);
    HRESULT (WINAPI *CtfImeDestroyInputContext)(HIMC);
    HRESULT (WINAPI *CtfImeSetActiveContextAlways)(HIMC, BOOL, HWND, HKL);
    HRESULT (WINAPI *CtfImeProcessCicHotkey)(HIMC, UINT, LPARAM);
    HRESULT (WINAPI *CtfImeInquireExW)(IMEINFO *, WCHAR *, DWORD, HKL);
    BOOL (WINAPI *CtfImeSelectEx)(HIMC, BOOL, HKL);
    LRESULT (WINAPI *CtfImeEscapeEx)(HIMC, UINT, void *, HKL);
    HRESULT (WINAPI *CtfImeGetGuidAtom)(HIMC, DWORD, DWORD *);
    BOOL (WINAPI *CtfImeIsGuidMapEnable)(HIMC);
    BOOL (WINAPI *ImeConfigure)(HKL, HWND, DWORD, void *);
    BOOL (WINAPI *ImeProcessKey)(HIMC, UINT, LPARAM, const BYTE *);
    UINT (WINAPI *ImeToAsciiEx)(UINT, UINT, const BYTE *, TRANSMSGLIST *, UINT, HIMC);
    BOOL (WINAPI *ImeSetCompositionString)(HIMC, DWORD, const void *, DWORD, const void *, DWORD);
    BOOL (WINAPI *NotifyIME)(HIMC, DWORD, DWORD, DWORD);
};

const struct text_services *get_text_services(void);
BOOL text_services_attach(void);
void text_services_detach(void);
BOOL text_services_active(void);
HRESULT text_services_activate(void);
HRESULT text_services_deactivate(void);
BOOL text_services_process_hotkey( HIMC himc, UINT vkey, LPARAM lparam );
BOOL WINAPI text_services_configure( HKL hkl, HWND hwnd, DWORD mode, void *data );
BOOL WINAPI text_services_process_key( HIMC himc, UINT vkey, LPARAM lparam, const BYTE *state );
UINT WINAPI text_services_to_ascii_ex( UINT vkey, UINT scan, const BYTE *state, TRANSMSGLIST *msgs, UINT flags,
                                       HIMC himc );
BOOL WINAPI text_services_set_composition_string( HIMC himc, DWORD index, const void *comp, DWORD comp_len,
                                                  const void *read, DWORD read_len );
BOOL WINAPI text_services_notify_ime( HIMC himc, DWORD action, DWORD index, DWORD value );

static inline const char *debugstr_wm_ime( UINT msg )
{
    switch (msg)
    {
    case WM_IME_STARTCOMPOSITION: return "WM_IME_STARTCOMPOSITION";
    case WM_IME_ENDCOMPOSITION: return "WM_IME_ENDCOMPOSITION";
    case WM_IME_COMPOSITION: return "WM_IME_COMPOSITION";
    case WM_IME_SETCONTEXT: return "WM_IME_SETCONTEXT";
    case WM_IME_NOTIFY: return "WM_IME_NOTIFY";
    case WM_IME_CONTROL: return "WM_IME_CONTROL";
    case WM_IME_COMPOSITIONFULL: return "WM_IME_COMPOSITIONFULL";
    case WM_IME_SELECT: return "WM_IME_SELECT";
    case WM_IME_CHAR: return "WM_IME_CHAR";
    case WM_IME_REQUEST: return "WM_IME_REQUEST";
    case WM_IME_KEYDOWN: return "WM_IME_KEYDOWN";
    case WM_IME_KEYUP: return "WM_IME_KEYUP";
    default:
        if (msg == WM_MSIME_SERVICE) return "WM_MSIME_SERVICE";
        else if (msg == WM_MSIME_RECONVERTOPTIONS) return "WM_MSIME_RECONVERTOPTIONS";
        else if (msg == WM_MSIME_MOUSE) return "WM_MSIME_MOUSE";
        else if (msg == WM_MSIME_RECONVERTREQUEST) return "WM_MSIME_RECONVERTREQUEST";
        else if (msg == WM_MSIME_RECONVERT) return "WM_MSIME_RECONVERT";
        else if (msg == WM_MSIME_QUERYPOSITION) return "WM_MSIME_QUERYPOSITION";
        else if (msg == WM_MSIME_DOCUMENTFEED) return "WM_MSIME_DOCUMENTFEED";
        return wine_dbg_sprintf( "%#x", msg );
    }
}
