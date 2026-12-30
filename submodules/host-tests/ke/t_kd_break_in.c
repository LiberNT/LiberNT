/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The debugger's break-in poll on a running system leaves the PC keyboard controller to its driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/kd/kdconsole.c"
#include <hostrt.h>

KDP_DEBUG_MODE KdpDebugMode;
static int KeyboardReads, SerialReads;
static CHAR SerialByte = (CHAR)-1, KeyboardByte = (CHAR)-1;

BOOLEAN KdpNetPollBreakIn(VOID) { return FALSE; }

CHAR KdbpTryGetCharSerial(ULONG Retry) { return (CHAR)-1; }

BOOLEAN NTAPI KdPortGetByteEx(PCPPORT Port, PUCHAR Byte)
{
    SerialReads++;
    *Byte = (UCHAR)SerialByte;
    return SerialByte != (CHAR)-1;
}

/* Reading the controller's data port takes the byte from whoever was waiting for it */
CHAR KdbpTryGetCharKeyboard(PULONG ScanCode, ULONG Retry)
{
    (void)Retry;
    *ScanCode = 0;
    KeyboardReads++;
    return KeyboardByte;
}

CHAR KdpUsbKeyboardTryGetChar(PULONG ScanCode)
{
    *ScanCode = 0;
    return (CHAR)-1;
}

int main(void)
{
    KeyboardByte = 0x03;
    HOST_CHECK(!KdpTerminalPollBreakIn());
    HOST_CHECK_MSG(KeyboardReads == 0, "the break-in poll read the keyboard controller %d times", KeyboardReads);
    HOST_CHECK(!KdpTerminalAnswered);

    KdTermSerial = TRUE;
    KdpDebugMode.Serial = TRUE;
    SerialByte = 'a';
    HOST_CHECK(!KdpTerminalPollBreakIn());
    HOST_CHECK(KdpTerminalAnswered);
    SerialByte = 0x03;
    HOST_CHECK(KdpTerminalPollBreakIn());
    HOST_CHECK(SerialReads == 2 && KeyboardReads == 0);
    return HOST_CHECK_DONE();
}
