/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A beep asks the user server for its visual signal, and is refused when the server has none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/basesrv/sndsntry.c"
#include <hostcheck.h>

static BOOL Loaded, Exported, Answer;
static ULONG Lookups, Signals;

static BOOL NTAPI Signal(VOID)
{
    Signals++;
    return Answer;
}

NTSTATUS NTAPI LdrGetDllHandle(PWSTR Path, PULONG Flags, PUNICODE_STRING Name, PVOID *Handle)
{
    Lookups++;
    if (!Loaded)
        return STATUS_DLL_NOT_FOUND;
    *Handle = &Loaded;
    return STATUS_SUCCESS;
}

/* The loader clears the address of a procedure it does not find */
NTSTATUS NTAPI LdrGetProcedureAddress(PVOID Base, PANSI_STRING Name, ULONG Ordinal, PVOID *Address)
{
    HOST_CHECK(Base == &Loaded);
    *Address = Exported ? (PVOID)Signal : NULL;
    return Exported ? STATUS_SUCCESS : STATUS_ENTRYPOINT_NOT_FOUND;
}

static NTSTATUS NotifyBeep(VOID)
{
    CSR_API_MESSAGE Message;
    CSR_REPLY_CODE Reply = CsrReplyImmediately;

    RtlZeroMemory(&Message, sizeof(Message));
    return BaseSrvSoundSentryNotification(&Message, &Reply);
}

static VOID Case(BOOL IsLoaded, BOOL IsExported, BOOL Result, NTSTATUS Expected)
{
    Loaded = IsLoaded;
    Exported = IsExported;
    Answer = Result;
    Lookups = 0;
    Signals = 0;
    _UserSoundSentry = FirstSoundSentry;
    HOST_CHECK(NotifyBeep() == Expected);
    HOST_CHECK(NotifyBeep() == Expected);
    HOST_CHECK(Lookups == 1);
    HOST_CHECK(Signals == (IsLoaded && IsExported ? 2 : 0));
}

int main(void)
{
    Case(FALSE, FALSE, FALSE, STATUS_ACCESS_DENIED);
    Case(TRUE, TRUE, TRUE, STATUS_SUCCESS);
    Case(TRUE, TRUE, FALSE, STATUS_ACCESS_DENIED);
    Case(TRUE, FALSE, FALSE, STATUS_ACCESS_DENIED);
    return HOST_CHECK_DONE();
}
