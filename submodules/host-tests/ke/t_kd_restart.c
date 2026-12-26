/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The debugger's restart lets the drivers stop their hardware before the machine resets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/crash.c"
#include "ntos/kdbg/kdbcli.c"
#include <hostrt.h>
#include <setjmp.h>

#define CARDS 3

static KBUGCHECK_CALLBACK_RECORD Records[CARDS];
static ULONG Cards[CARDS], Stopped, Resets;
static sigjmp_buf Reset;

static VOID NTAPI StopCard(PVOID Buffer, ULONG Length)
{
    HOST_CHECK(Resets == 0);
    HOST_CHECK_MSG(KeGetCurrentIrql() == HIGH_LEVEL, "a card is stopped at IRQL %u", KeGetCurrentIrql());
    HOST_CHECK(Length == sizeof(ULONG));
    ++*(PULONG)Buffer;
    ++Stopped;
}

VOID NTAPI KdbPuts(PCSTR Text) { (void)Text; }

VOID NTAPI HalReturnToFirmware(FIRMWARE_REENTRY Action)
{
    HOST_CHECK(Action == HalRebootRoutine);
    ++Resets;
    siglongjmp(Reset, 1);
}

static void Restart(void)
{
    Stopped = Resets = 0;
    HostIrql = DISPATCH_LEVEL;
    if (sigsetjmp(Reset, 0) == 0)
    {
        (void)KdbpCmdReboot(0, NULL);
        HOST_CHECK_MSG(FALSE, "the restart came back");
    }
    HOST_CHECK(Resets == 1);
}

int main(void)
{
    ULONG i;

    InitializeListHead(&KeBugcheckCallbackListHead);
    for (i = 0; i < CARDS; ++i)
    {
        KeInitializeCallbackRecord(&Records[i]);
        HostIrql = PASSIVE_LEVEL;
        HOST_CHECK(KeRegisterBugCheckCallback(&Records[i], StopCard, &Cards[i], sizeof(Cards[i]), (PUCHAR)"card"));
    }

    /* A record that no longer holds what was registered is not called */
    Records[2].Checksum ^= 1;
    Restart();
    HOST_CHECK_MSG(Stopped == 2, "%u of 2 cards were stopped before the reset", Stopped);
    HOST_CHECK(Cards[0] == 1 && Cards[1] == 1 && Cards[2] == 0);

    /* What a bug check has stopped already is not stopped again */
    Restart();
    HOST_CHECK(Stopped == 0);
    HOST_CHECK(Cards[0] == 1 && Cards[1] == 1 && Cards[2] == 0);

    return HOST_CHECK_DONE();
}
