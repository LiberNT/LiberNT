/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Linked tokens as drivers see them, and the end of a linked logon session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ntifs.h>
#include "SeLinkedPair.h"

typedef NTSTATUS (NTAPI *PGET_LINKED)(ULONG, PACCESS_TOKEN, PACCESS_TOKEN *);
typedef NTSTATUS (NTAPI *PSET_SESSION)(HANDLE, ULONG);
typedef NTSTATUS (NTAPI *PSET_INFORMATION)(HANDLE, TOKEN_INFORMATION_CLASS, PVOID, ULONG);

static PGET_LINKED pGetLinked;
static LUID Awaited;
static KEVENT Ended;

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
NTSTATUS
NTAPI
SessionEnded(
    _In_ PLUID LogonId)
{
    if (RtlEqualLuid(LogonId, &Awaited)) KeSetEvent(&Ended, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
PACCESS_TOKEN
Reference(
    _In_ HANDLE Handle)
{
    PACCESS_TOKEN Token = NULL;

    ok_eq_hex(ObReferenceObjectByHandle(Handle, 0, *SeTokenObjectType, KernelMode, &Token, NULL), STATUS_SUCCESS);
    return Token;
}

static
VOID
CheckLinked(
    _In_ ULONG Line,
    _In_ ULONG Type,
    _In_ PACCESS_TOKEN Token,
    _In_ NTSTATUS Expected,
    _In_ PLUID LogonId,
    _In_ ULONG SessionId)
{
    PACCESS_TOKEN Linked = (PACCESS_TOKEN)1;
    ULONG Session = MAXULONG;
    NTSTATUS Status;
    LUID Found;

    Status = pGetLinked(Type, Token, &Linked);
    ok(Status == Expected, "%lu: type %lu returned 0x%lx, expected 0x%lx\n", Line, Type, Status, Expected);
    if (!NT_SUCCESS(Status))
    {
        ok(Linked == NULL, "%lu: type %lu left %p\n", Line, Type, Linked);
        return;
    }

    ok(Linked != Token, "%lu: the token itself came back\n", Line);
    ok(SeTokenType(Linked) == TokenPrimary, "%lu: type %u\n", Line, SeTokenType(Linked));
    ok_eq_hex(SeQueryAuthenticationIdToken(Linked, &Found), STATUS_SUCCESS);
    ok(RtlEqualLuid(&Found, LogonId), "%lu: type %lu gave session 0x%lx, expected 0x%lx\n", Line, Type, Found.LowPart, LogonId->LowPart);
    ok_eq_hex(SeQuerySessionIdToken(Linked, &Session), STATUS_SUCCESS);
    ok(Session == SessionId, "%lu: type %lu gave terminal session %lu, expected %lu\n", Line, Type, Session, SessionId);
    ObDereferenceObject(Linked);
}

#define CHECK_LINKED(Type, Token, Expected, LogonId, SessionId) CheckLinked(__LINE__, Type, Token, Expected, LogonId, SessionId)

START_TEST(SeLinkedPairKM)
{
    PSET_SESSION pSetSession = Routine(L"SeSetSessionIdTokenWithLinked");
    PSET_INFORMATION pSetInformation = Routine(L"ZwSetInformationToken");
    HANDLE Handles[SE_LINKED_TOKENS] = {NULL};
    PACCESS_TOKEN Full, Limited;
    TOKEN_LINKED_TOKEN Partner;
    LUID FullId, LimitedId;
    ULONG FullSession, LimitedSession, Moved, Session;
    NTSTATUS Status = STATUS_SUCCESS;

    pGetLinked = Routine(L"SeGetLinkedToken");
    if (!pGetLinked || !pSetSession || !pSetInformation)
    {
        skip(FALSE, "SeGetLinkedToken, SeSetSessionIdTokenWithLinked or ZwSetInformationToken missing\n");
        return;
    }

    _SEH2_TRY
    {
        RtlCopyMemory(Handles, ((PNT_TIB)PsGetCurrentThreadTeb())->ArbitraryUserPointer, sizeof(Handles));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Full = Reference(Handles[SE_LINKED_FULL]);
    Limited = Reference(Handles[SE_LINKED_LIMITED]);
    if (!Full || !Limited) goto Done;

    ok_eq_hex(SeQueryAuthenticationIdToken(Full, &FullId), STATUS_SUCCESS);
    ok_eq_hex(SeQueryAuthenticationIdToken(Limited, &LimitedId), STATUS_SUCCESS);
    ok_eq_hex(SeQuerySessionIdToken(Full, &FullSession), STATUS_SUCCESS);
    ok_eq_hex(SeQuerySessionIdToken(Limited, &LimitedSession), STATUS_SUCCESS);

    CHECK_LINKED(2, Full, STATUS_SUCCESS, &FullId, FullSession);
    CHECK_LINKED(3, Full, STATUS_SUCCESS, &FullId, FullSession);
    ok_eq_hex(pSetSession(Handles[SE_LINKED_FULL], FullSession + 5), STATUS_SUCCESS);
    CHECK_LINKED(2, Full, STATUS_SUCCESS, &FullId, FullSession);
    CHECK_LINKED(3, Full, STATUS_SUCCESS, &FullId, FullSession);

    Partner.LinkedToken = Handles[SE_LINKED_LIMITED];
    Status = pSetInformation(Handles[SE_LINKED_FULL], TokenLinkedToken, &Partner, sizeof(Partner));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) goto Done;

    CHECK_LINKED(1, Full, STATUS_INVALID_PARAMETER, &FullId, FullSession);
    CHECK_LINKED(4, Full, STATUS_INVALID_PARAMETER, &FullId, FullSession);
    CHECK_LINKED(2, Full, STATUS_SUCCESS, &FullId, FullSession);
    CHECK_LINKED(3, Full, STATUS_SUCCESS, &LimitedId, LimitedSession);
    CHECK_LINKED(2, Limited, STATUS_SUCCESS, &FullId, FullSession);
    CHECK_LINKED(3, Limited, STATUS_SUCCESS, &LimitedId, LimitedSession);

    ok_eq_hex(pSetSession(Handles[SE_LINKED_FULL], FullSession + 7), STATUS_SUCCESS);
    ok_eq_hex(SeQuerySessionIdToken(Full, &Moved), STATUS_SUCCESS);
    ok_eq_ulong(Moved, FullSession);
    ok_eq_hex(SeQuerySessionIdToken(Limited, &Moved), STATUS_SUCCESS);
    ok_eq_ulong(Moved, LimitedSession);
    CHECK_LINKED(2, Limited, STATUS_SUCCESS, &FullId, FullSession + 7);
    CHECK_LINKED(3, Full, STATUS_SUCCESS, &LimitedId, FullSession + 7);
    CHECK_LINKED(2, Full, STATUS_SUCCESS, &FullId, FullSession);
    CHECK_LINKED(3, Limited, STATUS_SUCCESS, &LimitedId, LimitedSession);

    Session = FullSession + 9;
    ok_eq_hex(pSetInformation(Handles[SE_LINKED_FULL], TokenSessionId, &Session, sizeof(Session)), STATUS_SUCCESS);
    CHECK_LINKED(2, Full, STATUS_SUCCESS, &FullId, FullSession + 9);
    CHECK_LINKED(2, Limited, STATUS_SUCCESS, &FullId, FullSession + 7);

    /* The limited session ends with its last token; the full one stays, linked to nothing */
    KeInitializeEvent(&Ended, NotificationEvent, FALSE);
    Awaited = LimitedId;
    ok_eq_hex(SeRegisterLogonSessionTerminatedRoutine(SessionEnded), STATUS_SUCCESS);
    ok_eq_hex(SeMarkLogonSessionForTerminationNotification(&LimitedId), STATUS_SUCCESS);
    ObDereferenceObject(Limited);
    Limited = NULL;
    ok_eq_hex(ObCloseHandle(Handles[SE_LINKED_LIMITED], UserMode), STATUS_SUCCESS);
    ok_eq_hex(KeWaitForSingleObject(&Ended, Executive, KernelMode, FALSE, NULL), STATUS_SUCCESS);
    ok_eq_hex(SeUnregisterLogonSessionTerminatedRoutine(SessionEnded), STATUS_SUCCESS);

    CHECK_LINKED(2, Full, STATUS_SUCCESS, &FullId, FullSession + 9);
    CHECK_LINKED(3, Full, STATUS_NO_SUCH_LOGON_SESSION, &LimitedId, FullSession + 7);
    ok_eq_hex(pSetSession(Handles[SE_LINKED_FULL], FullSession), STATUS_NO_SUCH_LOGON_SESSION);

Done:
    if (Full) ObDereferenceObject(Full);
    if (Limited) ObDereferenceObject(Limited);
}
