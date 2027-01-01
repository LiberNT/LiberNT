/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RtlSidHashLookup stays inside the SIDs it compares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/rtl/sidhash.c"
#include <hostcheck.h>

#define HOLDERS 70

VOID FASTCALL CHECK_PAGED_CODE_RTL(char *file, int line)
{
    (void)file;
    (void)line;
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
    HOST_CHECK(RtlSidHashInitialize(Holders, HOLDERS, &Hash) == STATUS_SUCCESS);
    HOST_CHECK(RtlSidHashLookup(&Hash, Long) == NULL);
    HOST_CHECK(RtlSidHashLookup(&Hash, Other) == NULL);
    HOST_CHECK(RtlSidHashLookup(&Hash, Holders[4].Sid) == &Holders[0]);
    for (i = 1; i < HOLDERS; i += 2) HOST_CHECK(RtlSidHashLookup(&Hash, Holders[i].Sid) == &Holders[i]);

    for (i = 0; i < HOLDERS; i++) free(Holders[i].Sid);
    free(Long);
    free(Other);
    return HOST_CHECK_DONE();
}
