/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what is left of a drive whose window was closed before the server answered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define WIN32_LEAN_AND_MEAN
#define WINE_NO_TRACE_MSGS
#define WINE_NO_DEBUG_MSGS
#include <setjmp.h>
#include <stdlib.h>
#define _MPR_PCH_
#include <wchar.h>
#include <wctype.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wingdi.h>
#include <winuser.h>
#include <winnetwk.h>
#include <wine/debug.h>
#include <hostcheck.h>

#include "dll/win32/mpr/mprres.h"
#include "dll/win32/mpr/wnetdlg.c"

static jmp_buf Ended;
static DWORD Answer, Cancelled, CancelFlags, Posted;

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, PVOID Block) { free(Block); return TRUE; }
HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return NULL; }
VOID WINAPI FreeLibraryAndExitThread(HMODULE Module, DWORD Code) { longjmp(Ended, 1); }
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam) { Posted++; return TRUE; }
DWORD WINAPI WNetUseConnectionW(HWND Owner, LPNETRESOURCEW Resource, LPCWSTR Password, LPCWSTR User, DWORD Flags, LPWSTR Access, LPDWORD Size, LPDWORD Result) { return Answer; }

DWORD WINAPI WNetCancelConnection2W(LPCWSTR Name, DWORD Flags, BOOL Force)
{
    HOST_CHECK(Name[0] == L'X' && Force);
    CancelFlags = Flags;
    Cancelled++;
    return NO_ERROR;
}

static VOID
Finish(LONG Given, DWORD Error, BOOL Persist)
{
    PMAP_DRIVE Map = calloc(1, sizeof(*Map));

    Map->References = 1;
    Map->Given = Given;
    Map->Persist = Persist;
    Map->Flags = CONNECT_INTERACTIVE | (Persist ? CONNECT_UPDATE_PROFILE : CONNECT_TEMPORARY);
    Map->Letter[0] = L'X';
    Map->Letter[1] = L':';
    Answer = Error;
    Cancelled = Posted = CancelFlags = 0;
    if (!setjmp(Ended))
        MapThread(Map);
}

int
main(void)
{
    Finish(0, NO_ERROR, TRUE);
    HOST_CHECK(Posted == 1 && Cancelled == 0);
    Finish(0, ERROR_BAD_NETPATH, TRUE);
    HOST_CHECK(Posted == 1 && Cancelled == 0);
    Finish(2, ERROR_BAD_NETPATH, TRUE);
    HOST_CHECK(Posted == 0 && Cancelled == 0);
    Finish(2, NO_ERROR, TRUE);
    HOST_CHECK(Posted == 0 && Cancelled == 1 && CancelFlags == CONNECT_UPDATE_PROFILE);
    /* what the user had remembered for the letter before is not of this window */
    Finish(2, NO_ERROR, FALSE);
    HOST_CHECK(Posted == 0 && Cancelled == 1 && CancelFlags == 0);
    return HOST_CHECK_DONE();
}
