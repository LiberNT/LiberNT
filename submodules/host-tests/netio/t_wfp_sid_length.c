/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WFP filter match takes the length of a SID without paged code at DISPATCH_LEVEL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netio/wfp/engine.c"
#include "drivers/network/netio/wfp/events.c"
#include <hostrt.h>

static int PagedCallsAboveApc;

BOOLEAN NTAPI RtlValidSid(PSID Sid)
{
    if (HostIrql > APC_LEVEL)
        PagedCallsAboveApc++;
    return ((SID *)Sid)->Revision == SID_REVISION &&
           ((SID *)Sid)->SubAuthorityCount <= SID_MAX_SUB_AUTHORITIES;
}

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
    FWPS_INCOMING_VALUE0 Values[FWPS_FIELD_ALE_AUTH_CONNECT_V4_MAX] = {0};
    WFP_IOCTL_NET_EVENTS Events;
    ULONG_PTR Information;

    Value.type = FWP_SID;
    Value.sid = &Users.Sid;
    HostIrql = DISPATCH_LEVEL;
    Size = WfpBytes(FWP_SID, &Value, &Bytes);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK_MSG(PagedCallsAboveApc == 0, "the length of the SID was taken with paged code at DISPATCH_LEVEL");
    HOST_CHECK_MSG(Size == 16 && Bytes == (const UCHAR *)&Users.Sid, "the bytes of the SID were not matched whole");

    WfpRecordEvent(FALSE, FWPS_LAYER_ALE_AUTH_CONNECT_V4, Values, RTL_NUMBER_OF(Values),
                   NULL, &Users.Sid, NULL, 1);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    HOST_CHECK_MSG(PagedCallsAboveApc == 0, "paged SID calls while recording a drop: %d", PagedCallsAboveApc);
    HOST_CHECK(WfpReadNetEvents(WFP_NET_EVENT_DROPPED, &Events, sizeof(Events), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Events.Count == 1);
    HOST_CHECK(Events.Events[0].UserIdSize == Size);
    HOST_CHECK(RtlEqualMemory(Events.Events[0].UserId, &Users, Size));

    HostIrql = DISPATCH_LEVEL;
    WfpRecordEvent(FALSE, FWPS_LAYER_ALE_AUTH_CONNECT_V4, Values, RTL_NUMBER_OF(Values),
                   NULL, NULL, NULL, 2);
    HOST_CHECK(HostIrql == DISPATCH_LEVEL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(WfpNetEvents[WFP_NET_EVENT_DROPPED].Count == 2);
    HOST_CHECK(WfpDroppedSlots[1].Event.FilterId == 2);
    HOST_CHECK(WfpDroppedSlots[1].Event.UserIdSize == 0);
    return HOST_CHECK_DONE();
}
