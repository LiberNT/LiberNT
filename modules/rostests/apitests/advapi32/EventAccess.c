/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test EventAccessControl, EventAccessQuery and EventAccessRemove
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <wmistr.h>
#include <evntcons.h>

static GUID TestProvider = { 0x4c1a9f60, 0x2b7e, 0x4d33, { 0x9a, 0x51, 0x6e, 0x0f, 0x3c, 0x88, 0x21, 0x7d } };

static BOOL
FindAce(PSECURITY_DESCRIPTOR Sd, PSID Sid, BYTE Type, ACCESS_MASK Mask)
{
    BOOL Present = FALSE, Defaulted;
    PACL Dacl = NULL;
    ULONG i;
    void *Ace;

    if (!GetSecurityDescriptorDacl(Sd, &Present, &Dacl, &Defaulted) || !Present || !Dacl) return FALSE;
    for (i = 0; i < Dacl->AceCount; i++)
    {
        ACCESS_ALLOWED_ACE *Allowed;

        if (!GetAce(Dacl, i, &Ace)) continue;
        Allowed = Ace;
        if (Allowed->Header.AceType == Type && Allowed->Mask == Mask && EqualSid(&Allowed->SidStart, Sid)) return TRUE;
    }
    return FALSE;
}

START_TEST(EventAccess)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE], Sd[4096];
    DWORD SidSize = sizeof(SidBuffer);
    ULONG Size, Status;

    if (!CreateWellKnownSid(WinBuiltinUsersSid, NULL, SidBuffer, &SidSize)) return;

    Size = sizeof(Sd);
    Status = EventAccessQuery(&TestProvider, Sd, &Size);
    trace("query before any change: %lu, %lu bytes\n", Status, Size);
    ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND, "query before any change: %lu\n", Status);

    Status = EventAccessControl(&TestProvider, EventSecuritySetDACL, SidBuffer, TRACELOG_GUID_ENABLE, TRUE);
    if (Status == ERROR_ACCESS_DENIED)
    {
        skip("changing trace security needs administrator rights\n");
        return;
    }
    ok(Status == ERROR_SUCCESS, "EventSecuritySetDACL: %lu\n", Status);

    Size = 0;
    Status = EventAccessQuery(&TestProvider, NULL, &Size);
    ok(Status == ERROR_MORE_DATA && Size > sizeof(SECURITY_DESCRIPTOR_RELATIVE), "size query: %lu, %lu\n", Status, Size);
    Size = sizeof(Sd);
    Status = EventAccessQuery(&TestProvider, Sd, &Size);
    ok(Status == ERROR_SUCCESS && IsValidSecurityDescriptor(Sd), "query: %lu\n", Status);
    ok(Status == ERROR_SUCCESS && FindAce(Sd, SidBuffer, ACCESS_ALLOWED_ACE_TYPE, TRACELOG_GUID_ENABLE), "the allow ACE is missing\n");

    Status = EventAccessControl(&TestProvider, EventSecurityAddDACL, SidBuffer, TRACELOG_LOG_EVENT, FALSE);
    ok(Status == ERROR_SUCCESS, "EventSecurityAddDACL: %lu\n", Status);
    Size = sizeof(Sd);
    Status = EventAccessQuery(&TestProvider, Sd, &Size);
    ok(Status == ERROR_SUCCESS && FindAce(Sd, SidBuffer, ACCESS_DENIED_ACE_TYPE, TRACELOG_LOG_EVENT), "the deny ACE is missing\n");
    ok(Status == ERROR_SUCCESS && FindAce(Sd, SidBuffer, ACCESS_ALLOWED_ACE_TYPE, TRACELOG_GUID_ENABLE), "adding dropped the allow ACE\n");

    Status = EventAccessControl(&TestProvider, 99, SidBuffer, TRACELOG_LOG_EVENT, TRUE);
    ok(Status == ERROR_INVALID_PARAMETER, "an unknown operation: %lu\n", Status);
    Status = EventAccessControl(&TestProvider, EventSecuritySetDACL, NULL, TRACELOG_LOG_EVENT, TRUE);
    ok(Status == ERROR_INVALID_PARAMETER, "a NULL SID: %lu\n", Status);

    ok(EventAccessRemove(&TestProvider) == ERROR_SUCCESS, "EventAccessRemove failed\n");
    Size = sizeof(Sd);
    Status = EventAccessQuery(&TestProvider, Sd, &Size);
    ok(Status != ERROR_SUCCESS || !FindAce(Sd, SidBuffer, ACCESS_DENIED_ACE_TYPE, TRACELOG_LOG_EVENT), "the removed descriptor is still returned\n");
    Status = EventAccessRemove(&TestProvider);
    trace("removing twice: %lu\n", Status);
}
