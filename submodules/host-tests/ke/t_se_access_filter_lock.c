/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The conditions of an access filter are evaluated without the token lock, which evaluating them takes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/seextras.c"
#include <hostrt.h>

static ULONG Holders, Checks;

VOID SepAcquireTokenLockShared(PTOKEN Token)
{
    Holders++;
}

VOID SepReleaseTokenLock(PTOKEN Token)
{
    HOST_CHECK(Holders != 0);
    Holders--;
}

PACE SepGetTrustLabelAce(PSECURITY_DESCRIPTOR SecurityDescriptor)
{
    return NULL;
}

VOID SepCheckAccessFilter(PSECURITY_DESCRIPTOR SecurityDescriptor, PTOKEN Token, PACCESS_MASK AllowedAccess, PBOOLEAN TrustProtected)
{
    Checks++;
    HOST_CHECK_MSG(Holders == 0, "the filter is checked with the token lock held");
    *AllowedAccess = READ_CONTROL;
    *TrustProtected = TRUE;
}

int main(void)
{
    static ULONG64 TypeBuffer[(sizeof(OBJECT_TYPE) + 7) / 8];
    POBJECT_TYPE Type = (POBJECT_TYPE)TypeBuffer;
    SECURITY_DESCRIPTOR Descriptor = {SECURITY_DESCRIPTOR_REVISION};
    ACCESS_STATE State = {0};
    TOKEN Token = {0};

    State.SubjectSecurityContext.PrimaryToken = &Token;
    State.RemainingDesiredAccess = READ_CONTROL;
    HOST_CHECK(SeShouldCheckForAccessRightsFromParent(Type, &Descriptor, &State));
    State.RemainingDesiredAccess = WRITE_DAC;
    HOST_CHECK(!SeShouldCheckForAccessRightsFromParent(Type, &Descriptor, &State));

    Type->TypeInfo.ObjectTypeCode = 0x1;
    State.Flags = TOKEN_HAS_BACKUP_PRIVILEGE;
    State.PreviouslyGrantedAccess = READ_CONTROL | FILE_READ_DATA;
    SeAdjustAccessStateForAccessConstraints(Type, &Descriptor, &State);
    HOST_CHECK(State.PreviouslyGrantedAccess == READ_CONTROL);
    HOST_CHECK(Checks == 3);
    HOST_CHECK(Holders == 0);
    return HOST_CHECK_DONE();
}
