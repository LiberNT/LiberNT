/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell change delivery preserves the event time and both item lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostatl.h>
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#define WIN32_NO_STATUS
#define COBJMACROS
#define NTOS_MODE_USER
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <wincon.h>
#include <commdlg.h>
#include <ddeml.h>
#include <userenv.h>
#include <shlwapi.h>
#include <wininet.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <emptyvc.h>
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>
#include <tchar.h>
#include <strsafe.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlwin.h>
#include <atlstr.h>
#include <atlsimpcoll.h>
#include <atlcoll.h>
#include <powrprof.h>
#include <winnetwk.h>
#include <objsafe.h>
#include <regstr.h>
#include <comctl32_undoc.h>
#include <shlguid_undoc.h>
#include <shlobj_undoc.h>
#include <shlwapi_undoc.h>
#include <ishellfolder_helpers.h>
#include <shellapi.h>
#undef ShellExecute
#include <undocshell.h>
#include <browseui_undoc.h>
#include <shellutils.h>
#include <oleacc.h>
#include <shdeprecated.h>
/* The sources use long for the 32-bit LONG */
#define long int
#include "dll/win32/shell32/changenotify.cpp"
#undef long
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>

static DWORD Requested;
static const WORD Item[] = {4, 1, 0};
static const WORD Other[] = {4, 2, 0};

extern "C"
{
/* The constructors of the ATL module */
BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = (HMODULE)1; return TRUE; }
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) { }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) { }

HANDLE WINAPI SHAllocShared(LPCVOID, DWORD Size, DWORD)
{
    Requested = Size;
    return calloc(1, sizeof(DELITICKET) + DWORD_ALIGNMENT(sizeof(Item)) + sizeof(Other));
}
LPVOID WINAPI SHLockSharedEx(HANDLE Ticket, DWORD, BOOL Write) { HOST_CHECK(Write); return Ticket; }
BOOL WINAPI SHUnlockShared(LPVOID) { return TRUE; }
BOOL WINAPI SHFreeShared(HANDLE Ticket, DWORD) { free(Ticket); return TRUE; }
UINT WINAPI ILGetSize(LPCITEMIDLIST) { return sizeof(Item); }
}

static void CheckTicket(DWORD Tick, LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    LPDELITICKET Ticket = (LPDELITICKET)CreateNotificationParam(0, 0, First, Second, 1, Tick);
    HOST_CHECK(Ticket != NULL);
    if (!Ticket)
        return;
    HOST_CHECK(Ticket->dwTick == Tick);
    HOST_CHECK(Requested >= sizeof(*Ticket));
    if (First)
    {
        HOST_CHECK(Ticket->ibOffset1 >= sizeof(*Ticket));
        HOST_CHECK(Ticket->ibOffset1 + sizeof(Item) <= Requested);
        HOST_CHECK(!memcmp((BYTE *)Ticket + Ticket->ibOffset1, First, sizeof(Item)));
    }
    if (Second)
    {
        HOST_CHECK(Ticket->ibOffset2 >= sizeof(*Ticket));
        HOST_CHECK(Ticket->ibOffset2 + sizeof(Other) <= Requested);
        HOST_CHECK(!memcmp((BYTE *)Ticket + Ticket->ibOffset2, Second, sizeof(Other)));
    }
    free(Ticket);
}

int main(void)
{
    CheckTicket(0, NULL, NULL);
    CheckTicket(100, (LPCITEMIDLIST)Item, NULL);
    CheckTicket(1101, (LPCITEMIDLIST)Item, NULL);
    CheckTicket(0, NULL, (LPCITEMIDLIST)Other);
    CheckTicket(MAXDWORD, (LPCITEMIDLIST)Item, (LPCITEMIDLIST)Other);
    return HOST_CHECK_DONE();
}
