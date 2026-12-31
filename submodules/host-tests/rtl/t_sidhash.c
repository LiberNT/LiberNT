/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RtlSidHashLookup stays inside the SIDs it compares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include "rtl.h"

#include "sdk/lib/rtl/sidhash.c"

#define HOLDERS 70

static unsigned Checks, Failures;

#define CHECK(c) do { Checks++; if (!(c)) { Failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

ULONG NTAPI RtlLengthSid(PSID Sid)
{
    return offsetof(SID, SubAuthority) + ((PISID)Sid)->SubAuthorityCount * sizeof(ULONG);
}

BOOLEAN NTAPI RtlEqualSid(PSID First, PSID Second)
{
    if (((PISID)First)->SubAuthorityCount != ((PISID)Second)->SubAuthorityCount) return FALSE;
    return !memcmp(First, Second, RtlLengthSid(First));
}

static PISID Make(UCHAR Count, ULONG First, ULONG Last)
{
    PISID Sid = calloc(1, offsetof(SID, SubAuthority) + Count * sizeof(ULONG));

    Sid->Revision = 1;
    Sid->SubAuthorityCount = Count;
    Sid->SubAuthority[0] = First;
    Sid->SubAuthority[Count - 1] = Last;
    return Sid;
}

int main(void)
{
    SID_AND_ATTRIBUTES Holders[HOLDERS];
    SID_AND_ATTRIBUTES_HASH Hash;
    PISID Long = Make(15, 5, 77), Other = Make(1, 78, 78);
    unsigned i;

    for (i = 0; i < HOLDERS; i++)
    {
        Holders[i].Sid = i % 2 ? Make(2, i, 77) : Make(1, 77, 77);
        Holders[i].Attributes = i;
    }
    CHECK(RtlSidHashInitialize(Holders, HOLDERS, &Hash) == STATUS_SUCCESS);
    CHECK(RtlSidHashLookup(&Hash, Long) == NULL);
    CHECK(RtlSidHashLookup(&Hash, Other) == NULL);
    CHECK(RtlSidHashLookup(&Hash, Holders[4].Sid) == &Holders[0]);
    for (i = 1; i < HOLDERS; i += 2) CHECK(RtlSidHashLookup(&Hash, Holders[i].Sid) == &Holders[i]);

    for (i = 0; i < HOLDERS; i++) free(Holders[i].Sid);
    free(Long);
    free(Other);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
