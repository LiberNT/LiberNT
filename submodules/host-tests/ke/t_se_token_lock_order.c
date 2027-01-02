/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two tokens are locked in the same order whichever of them the caller names first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/setokenbind.c"
#include "ntos/ex/exprobe.c"
#include <hostrt.h>

POBJECT_TYPE SeTokenObjectType;
static TOKEN Tokens[2];
static SID User = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SYSTEM_RID}};
static SID_AND_ATTRIBUTES Groups[2] = {{&User, 0}, {&User, 0}};
static PTOKEN Order[4], Held[4];
static ULONG Locked, HeldCount;

VOID SepAcquireTokenLockShared(PTOKEN Token)
{
    HOST_CHECK(Locked < RTL_NUMBER_OF(Order));
    Order[Locked++] = Token;
    Held[HeldCount++] = Token;
}

VOID SepReleaseTokenLock(PTOKEN Token)
{
    HOST_CHECK(HeldCount != 0);
    HeldCount--;
    HOST_CHECK_MSG(Held[HeldCount] == Token, "the outer lock is released first");
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType, KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return 1;
}

BOOLEAN NTAPI RtlEqualSid(PSID Sid1, PSID Sid2)
{
    return Sid1 == Sid2;
}

ULONG NTAPI SepGetTokenIntegrityRid(PACCESS_TOKEN Token)
{
    return SECURITY_MANDATORY_MEDIUM_RID;
}

BOOLEAN SepSecurityAttributesMatch(PTOKEN First, PTOKEN Second)
{
    HOST_CHECK_MSG(HeldCount == 2, "the attributes are compared with %u locks held", HeldCount);
    return TRUE;
}

static VOID Check(PCSTR What, PTOKEN Low, PTOKEN High)
{
    HOST_CHECK(HeldCount == 0);
    HOST_CHECK_MSG(Locked == 2 && Order[0] == Low && Order[1] == High, "%s: %u locks, the token at the higher address first", What, Locked);
    Locked = 0;
}

int main(void)
{
    PTOKEN Low = &Tokens[0], High = &Tokens[1];
    BOOLEAN Same = FALSE;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tokens); i++)
    {
        Tokens[i].UserAndGroups = &Groups[i];
        Tokens[i].UserAndGroupCount = 1;
    }

    HOST_CHECK(SeTokenCanImpersonate(Low, High, SecurityImpersonation));
    Check("SeTokenCanImpersonate, low token first", Low, High);
    HOST_CHECK(SeTokenCanImpersonate(High, Low, SecurityImpersonation));
    Check("SeTokenCanImpersonate, high token first", Low, High);

    HOST_CHECK(NtCompareTokens(Low, High, &Same) == STATUS_SUCCESS && Same);
    Check("NtCompareTokens, low token first", Low, High);
    HOST_CHECK(NtCompareTokens(High, Low, &Same) == STATUS_SUCCESS && Same);
    Check("NtCompareTokens, high token first", Low, High);

    HOST_CHECK(SeTokenCanImpersonate(Low, Low, SecurityImpersonation));
    HOST_CHECK(HeldCount == 0);
    return HOST_CHECK_DONE();
}
