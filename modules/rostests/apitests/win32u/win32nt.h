#ifndef _WIN32NT_APITEST_H_
#define _WIN32NT_APITEST_H_

/* Definitions */
#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#define NTOS_MODE_USER
#define __WINESRC__

#include <apitest.h>
#include <ntstatus.h>

/* SDK/DDK Headers. */
#include <assert.h>
#include <stdio.h>
#include <wingdi.h>
#include <objbase.h>
#include <imm.h>
#include <immdev.h>
#include <imm32_undoc.h>

#include <winddi.h>
#include <prntfont.h>

/* Public Win32K Headers */
#include <wine/ntuser.h>
#include <wine/ntgdi.h>

#include <gditools.h>

/* The numbers of the server-side window procedures; ntuser.h names some of them NtUser*WndProc */
enum
{
    FNID_SCROLLBAR = NtUserScrollBarWndProc,
    FNID_ICONTITLE,
    FNID_MENU,
    FNID_DESKTOP,
    FNID_DEFWINDOWPROC,
    FNID_MESSAGEWND,
    FNID_SWITCH,
    FNID_BUTTON,
    FNID_COMBOBOX,
    FNID_COMBOLBOX,
    FNID_DIALOG,
    FNID_EDIT,
    FNID_LISTBOX,
    FNID_MDICLIENT,
    FNID_STATIC,
    FNID_IME,
    FNID_GHOST,
    FNID_CALLWNDPROC
};

C_ASSERT((int)FNID_DEFWINDOWPROC == (int)NtUserDefWindowProc);
C_ASSERT((int)FNID_CALLWNDPROC == (int)NtUserCallWindowProc);

#ifndef ASSERT
#define ASSERT(x) assert(x)
#endif

#define TEST(x) ok(x, "TEST failed: %s\n", #x)
#define RTEST(x) ok(x, "RTEST failed: %s\n", #x)

#define GdiHandleTable GdiQueryTable()

#endif /* !_WIN32NT_APITEST_H_ */
