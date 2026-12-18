/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WFP filter match takes the length of a SID without paged code at DISPATCH_LEVEL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netio/wfp/engine.c"
#include <hostrt.h>

static int PagedCallsAboveApc;

ULONG NTAPI RtlLengthSid(PSID Sid)
{
    if (HostIrql > APC_LEVEL)
        PagedCallsAboveApc++;
    return FIELD_OFFSET(SID, SubAuthority[((SID *)Sid)->SubAuthorityCount]);
}

int main(void)
{
    static struct { SID Sid; DWORD More; } Users = { { 1, 2, { { 0, 0, 0, 0, 0, 5 } }, { 32 } }, 545 };
    FWP_CONDITION_VALUE0 Value;
    const UCHAR *Bytes = NULL;
    SIZE_T Size;

    Value.type = FWP_SID;
    Value.sid = &Users.Sid;
    HostIrql = DISPATCH_LEVEL;
    Size = WfpBytes(FWP_SID, &Value, &Bytes);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK_MSG(PagedCallsAboveApc == 0, "the length of the SID was taken with paged code at DISPATCH_LEVEL");
    HOST_CHECK_MSG(Size == 16 && Bytes == (const UCHAR *)&Users.Sid, "the bytes of the SID were not matched whole");
    return HOST_CHECK_DONE();
}
