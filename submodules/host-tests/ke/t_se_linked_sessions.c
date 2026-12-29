/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Linked logon sessions: which can be linked, how long each half lives, and what a lost race leaves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/sesrm.c"
#include <hostrt.h>
#include <stdlib.h>

static LONG Blocks;
static BOOLEAN Held;
static LONG References[9];
static TOKEN Tokens[9];

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    Blocks++;
    return malloc(NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    Blocks--;
    free(P);
}

VOID SepDeleteCachedHandlesTable(PSEP_CACHED_HANDLES_TABLE Table) { HOST_CHECK(!Held); }

VOID NTAPI KeAcquireGuardedMutex(PKGUARDED_MUTEX Mutex)
{
    if (Mutex != &SepLogonSessionLock) return;
    HOST_CHECK(!Held);
    Held = TRUE;
}

VOID NTAPI KeReleaseGuardedMutex(PKGUARDED_MUTEX Mutex)
{
    if (Mutex != &SepLogonSessionLock) return;
    HOST_CHECK(Held);
    Held = FALSE;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Held);
    return ++References[(PTOKEN)Object - Tokens];
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(!Held);
    return --References[(PTOKEN)Object - Tokens];
}

static VOID Prepare(PTOKEN Token, ULONG Id)
{
    RtlZeroMemory(Token, sizeof(*Token));
    Token->AuthenticationId.LowPart = Id;
}

static VOID LogOn(PTOKEN Token, ULONG Id)
{
    Prepare(Token, Id);
    HOST_CHECK(SepCreateLogonSession(&Token->AuthenticationId) == STATUS_SUCCESS);
    HOST_CHECK(SepRmInsertLogonSessionIntoToken(Token) == STATUS_SUCCESS);
}

static VOID Keep(PTOKEN Token, ULONG Id)
{
    Prepare(Token, Id);
    Token->TokenFlags = TOKEN_SESSION_NOT_REFERENCED;
    References[Token - Tokens] = 1;
}

static BOOLEAN Exists(ULONG Id)
{
    LUID LogonId = {Id, 0};

    return SepFindLogonSession(&LogonId) != NULL;
}

static VOID CheckPartner(PTOKEN Token, PTOKEN ExpectedOwn, PTOKEN ExpectedPartner)
{
    PTOKEN Own, Partner;

    SepRmReferenceLinkedTokens(Token, &Own, &Partner);
    HOST_CHECK(Own == ExpectedOwn);
    HOST_CHECK(Partner == ExpectedPartner);
    if (Own != NULL) ObDereferenceObject(Own);
    if (Partner != NULL) ObDereferenceObject(Partner);
}

int main(void)
{
    PTOKEN Full = &Tokens[0], Limited = &Tokens[1], Same = &Tokens[2], Third = &Tokens[3], System = &Tokens[4];
    PTOKEN FullCopy = &Tokens[5], LimitedCopy = &Tokens[6], LateCopy = &Tokens[7], LaterCopy = &Tokens[8];
    LUID FullId = {0x1000, 0}, LimitedId = {0x1001, 0}, ThirdId = {0x1002, 0};

    InitializeListHead(&SepLsaNoticeList);

    LogOn(Full, 0x1000);
    LogOn(Limited, 0x1001);
    LogOn(Third, 0x1002);
    LogOn(System, 0x3e7);
    Prepare(Same, 0x1000);
    HOST_CHECK(SepRmInsertLogonSessionIntoToken(Same) == STATUS_SUCCESS);
    Keep(FullCopy, 0x1000);
    Keep(LimitedCopy, 0x1001);
    Keep(LateCopy, 0x1002);
    Keep(LaterCopy, 0x1000);

    HOST_CHECK(SepRmLinkLogonSessions(Full, FullCopy, Same, LimitedCopy) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(SepRmLinkLogonSessions(Full, FullCopy, Full, LimitedCopy) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!SepRmTokenTakesPartner(System));
    HOST_CHECK(SepRmLinkLogonSessions(Full, FullCopy, System, LimitedCopy) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(SepRmLinkLogonSessions(System, FullCopy, Limited, LimitedCopy) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(SepRmTokenElevationType(Full) == TokenElevationTypeDefault);
    HOST_CHECK(SepRmTokenElevationType(Limited) == TokenElevationTypeDefault);
    CheckPartner(Full, NULL, NULL);
    HOST_CHECK(((PSEP_LOGON_SESSION_REFERENCES)Full->LogonSession)->ReferenceCount == 3);

    HOST_CHECK(SepRmLinkLogonSessions(Full, FullCopy, Limited, LimitedCopy) == STATUS_SUCCESS);
    HOST_CHECK(SepRmTokenElevationType(Same) == TokenElevationTypeFull);
    HOST_CHECK(SepRmTokenElevationType(Limited) == TokenElevationTypeLimited);
    CheckPartner(Full, FullCopy, LimitedCopy);
    CheckPartner(Limited, LimitedCopy, FullCopy);

    /* The caller that lost the race to link either half passed its first check before the winner linked them */
    HOST_CHECK(SepRmLinkLogonSessions(Limited, LateCopy, Third, LaterCopy) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(SepRmLinkLogonSessions(Third, LateCopy, Full, LaterCopy) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(SepRmTokenElevationType(Third) == TokenElevationTypeDefault);
    CheckPartner(Full, FullCopy, LimitedCopy);

    /* The limited half keeps the full one; its own end drops both copies */
    SepRmRemoveLogonSessionFromToken(Same);
    SepRmRemoveLogonSessionFromToken(Full);
    HOST_CHECK(SepDeleteLogonSession(&FullId) == STATUS_SUCCESS);
    HOST_CHECK(Exists(0x1000));
    CheckPartner(Limited, LimitedCopy, FullCopy);
    HOST_CHECK(References[FullCopy - Tokens] == 1);
    SepRmRemoveLogonSessionFromToken(Limited);
    HOST_CHECK(Exists(0x1000));
    HOST_CHECK(SepDeleteLogonSession(&LimitedId) == STATUS_SUCCESS);
    HOST_CHECK(!Exists(0x1000));
    HOST_CHECK(!Exists(0x1001));
    HOST_CHECK(References[FullCopy - Tokens] == 0);
    HOST_CHECK(References[LimitedCopy - Tokens] == 0);

    /* The other way round the full half stays, without a partner and not to be linked again */
    LogOn(Full, 0x1000);
    LogOn(Limited, 0x1001);
    Keep(FullCopy, 0x1000);
    Keep(LimitedCopy, 0x1001);
    HOST_CHECK(SepRmLinkLogonSessions(Full, FullCopy, Limited, LimitedCopy) == STATUS_SUCCESS);
    SepRmRemoveLogonSessionFromToken(Limited);
    HOST_CHECK(SepDeleteLogonSession(&LimitedId) == STATUS_SUCCESS);
    HOST_CHECK(!Exists(0x1001));
    HOST_CHECK(References[LimitedCopy - Tokens] == 0);
    CheckPartner(Full, FullCopy, NULL);
    HOST_CHECK(SepRmTokenElevationType(Full) == TokenElevationTypeFull);
    HOST_CHECK(!SepRmTokenTakesPartner(Full));
    SepRmRemoveLogonSessionFromToken(Full);
    HOST_CHECK(SepDeleteLogonSession(&FullId) == STATUS_SUCCESS);
    HOST_CHECK(!Exists(0x1000));
    HOST_CHECK(References[FullCopy - Tokens] == 0);

    SepRmRemoveLogonSessionFromToken(Third);
    HOST_CHECK(SepDeleteLogonSession(&ThirdId) == STATUS_SUCCESS);
    SepRmRemoveLogonSessionFromToken(System);
    HOST_CHECK(SepDeleteLogonSession(&System->AuthenticationId) == STATUS_SUCCESS);
    HOST_CHECK(SepLogonSessions == NULL);
    return HOST_CHECK_DONE();
}
