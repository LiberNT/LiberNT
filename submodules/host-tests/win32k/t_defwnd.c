/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The kernel default window procedure answers the messages it owns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/defwnd.c"
#include <hostrt.h>
#include <string.h>

static LONG LockDepth = 1;
static ULONG Sent;

BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID W32kAdjustWindowRect(PRECT Rect, ULONG Style, BOOLEAN Menu, ULONG ExStyle)
{
    (VOID)Rect;
    (VOID)Style;
    (VOID)Menu;
    (VOID)ExStyle;
}
BOOLEAN W32kDestroyWindow(PW32K_WINDOW Window)
{
    (VOID)Window;
    return TRUE;
}
LRESULT W32kSendMessage(PW32K_WINDOW Window, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    (VOID)Window;
    (VOID)Message;
    (VOID)WParam;
    (VOID)LParam;
    (VOID)KernelLParam;
    Sent++;
    return 0;
}
BOOLEAN W32kSetWindowText(PW32K_WINDOW Window, PCUNICODE_STRING Text)
{
    (VOID)Window;
    (VOID)Text;
    return TRUE;
}

static VOID TestNotifyFormat(VOID)
{
    W32K_WINDOW Window;
    LRESULT Result;

    memset(&Window, 0, sizeof(Window));
    Window.Flags = W32K_WINDOW_UNICODE;
    Result = W32kDefWindowProc(&Window, WM_NOTIFYFORMAT, 0, NF_QUERY, FALSE, TRUE);
    HOST_CHECK_MSG(Result == NFR_UNICODE, "a Unicode window answers WM_NOTIFYFORMAT with %ld", (long)Result);
    Result = W32kDefWindowProc(&Window, WM_NOTIFYFORMAT, 0, NF_QUERY, TRUE, TRUE);
    HOST_CHECK_MSG(Result == NFR_UNICODE, "the A entry changes the answer of a Unicode window (%ld)", (long)Result);
    Result = W32kDefWindowProc(&Window, WM_NOTIFYFORMAT, 0, NF_REQUERY, FALSE, TRUE);
    HOST_CHECK_MSG(Result == NFR_UNICODE, "NF_REQUERY gives %ld", (long)Result);

    Window.Flags = 0;
    Result = W32kDefWindowProc(&Window, WM_NOTIFYFORMAT, 0, NF_QUERY, FALSE, TRUE);
    HOST_CHECK_MSG(Result == NFR_ANSI, "an ANSI window answers WM_NOTIFYFORMAT with %ld", (long)Result);
    HOST_CHECK(Sent == 0);
}

int main(void)
{
    TestNotifyFormat();
    return HOST_CHECK_DONE();
}
