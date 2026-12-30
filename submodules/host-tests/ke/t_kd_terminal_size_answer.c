/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A terminal answering the debugger's size query does not count as a host answering file requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/kd/kdconsole.c"
#include <hostrt.h>

KDP_DEBUG_MODE KdpDebugMode;
static PCSTR Line = "";
static BOOLEAN Asked;

CHAR KdbpTryGetCharSerial(ULONG Retry)
{
    (void)Retry;
    return (Asked && *Line) ? *Line++ : (CHAR)-1;
}

CHAR KdbpTryGetCharKeyboard(PULONG ScanCode, ULONG Retry)
{
    (void)Retry;
    *ScanCode = 0;
    return (CHAR)-1;
}

CHAR KdpUsbKeyboardTryGetChar(PULONG ScanCode)
{
    *ScanCode = 0;
    return (CHAR)-1;
}

BOOLEAN KdpNetPollBreakIn(VOID) { return FALSE; }
BOOLEAN KdpNetQueryAttached(PULONG Columns, PULONG Rows) { (void)Columns; (void)Rows; return FALSE; }

VOID KdbpSendCommandSerial(PCSTR Command)
{
    if (strstr(Command, "\x1b[6n"))
        Asked = TRUE;
}

int main(void)
{
    SIZE Size;

    KdTermSerial = TRUE;

    /* A terminal program answers the cursor report by itself, with nobody at the keyboard */
    KdTermConnected = TRUE;
    Line = "\x1b[24;132R";
    HOST_CHECK_MSG(KdpUpdateTerminalSize(&Size), "the size report was not read");
    HOST_CHECK_MSG(Size.cx == 132 && Size.cy == 24, "size %dx%d", (int)Size.cx, (int)Size.cy);
    HOST_CHECK_MSG(!KdpTerminalHasAnswered(), "the terminal's own size report counted as someone answering");

    /* A byte typed while the system runs still makes the terminal answered */
    Asked = TRUE;
    Line = "x";
    KdpFlushTerminalInput();
    HOST_CHECK_MSG(KdpTerminalHasAnswered(), "a typed byte did not count");

    /* Once answered, asking the size again keeps it answered */
    Asked = FALSE;
    Line = "\x1b[30;100R";
    HOST_CHECK_MSG(KdpUpdateTerminalSize(&Size) && KdpTerminalHasAnswered(), "a later size query lost the answer");
    HOST_CHECK(Size.cx == 100 && Size.cy == 30);
    return HOST_CHECK_DONE();
}
