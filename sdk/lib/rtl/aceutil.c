/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     ACE lookup helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

static
PSID
RtlpAceSid(
    _In_ PACE_HEADER Ace)
{
    PACCESS_ALLOWED_OBJECT_ACE ObjectAce;
    PUCHAR Start;

    switch (Ace->AceType)
    {
        case ACCESS_ALLOWED_ACE_TYPE:
        case ACCESS_DENIED_ACE_TYPE:
        case SYSTEM_AUDIT_ACE_TYPE:
        case SYSTEM_ALARM_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_ACE_TYPE:
            return &((PACCESS_ALLOWED_ACE)Ace)->SidStart;

        case ACCESS_ALLOWED_COMPOUND_ACE_TYPE:
            return (PSID)((PUCHAR)Ace + sizeof(ACE_HEADER) + sizeof(ACCESS_MASK) + 2 * sizeof(USHORT));

        case ACCESS_ALLOWED_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_OBJECT_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_OBJECT_ACE_TYPE:
            ObjectAce = (PACCESS_ALLOWED_OBJECT_ACE)Ace;
            Start = (PUCHAR)&ObjectAce->ObjectType;
            if (ObjectAce->Flags & ACE_OBJECT_TYPE_PRESENT)
                Start += sizeof(GUID);
            if (ObjectAce->Flags & ACE_INHERITED_OBJECT_TYPE_PRESENT)
                Start += sizeof(GUID);
            return (PSID)Start;

        default:
            return NULL;
    }
}

PVOID
NTAPI
RtlFindAceByType(
    _In_ PACL Acl,
    _In_ UCHAR AceType,
    _Inout_opt_ PULONG Index)
{
    PACE_HEADER Ace;
    ULONG Current;

    if (Acl == NULL)
        return NULL;

    Ace = (PACE_HEADER)(Acl + 1);
    for (Current = 0; Current < Acl->AceCount; Current++)
    {
        if ((Index == NULL || Current >= *Index) && Ace->AceType == AceType)
        {
            if (Index != NULL)
                *Index = Current;
            return Ace;
        }
        Ace = (PACE_HEADER)((PUCHAR)Ace + Ace->AceSize);
    }
    return NULL;
}

BOOLEAN
NTAPI
RtlOwnerAcesPresent(
    _In_ PACL Acl)
{
    static SID_IDENTIFIER_AUTHORITY CreatorAuthority = { SECURITY_CREATOR_SID_AUTHORITY };
    UCHAR OwnerRightsBuffer[SECURITY_SID_SIZE(1)];
    PSID OwnerRights = (PSID)OwnerRightsBuffer;
    PACE_HEADER Ace;
    PSID Sid;
    ULONG Current;

    if (Acl == NULL)
        return FALSE;

    RtlInitializeSid(OwnerRights, &CreatorAuthority, 1);
    *RtlSubAuthoritySid(OwnerRights, 0) = SECURITY_CREATOR_OWNER_RIGHTS_RID;

    Ace = (PACE_HEADER)(Acl + 1);
    for (Current = 0; Current < Acl->AceCount; Current++)
    {
        if (!(Ace->AceFlags & INHERIT_ONLY_ACE))
        {
            Sid = RtlpAceSid(Ace);
            if (Sid != NULL && RtlEqualSid(Sid, OwnerRights))
                return TRUE;
        }
        Ace = (PACE_HEADER)((PUCHAR)Ace + Ace->AceSize);
    }
    return FALSE;
}
