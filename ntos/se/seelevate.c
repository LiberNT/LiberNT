/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Groups and privileges that make a token elevated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define PRIVILEGE_BIT(Privilege) (1ULL << (Privilege))

static const ULONGLONG SepElevatedPrivileges =
    PRIVILEGE_BIT(SE_CREATE_TOKEN_PRIVILEGE) | PRIVILEGE_BIT(SE_TCB_PRIVILEGE) | PRIVILEGE_BIT(SE_TAKE_OWNERSHIP_PRIVILEGE) |
    PRIVILEGE_BIT(SE_LOAD_DRIVER_PRIVILEGE) | PRIVILEGE_BIT(SE_BACKUP_PRIVILEGE) | PRIVILEGE_BIT(SE_RESTORE_PRIVILEGE) |
    PRIVILEGE_BIT(SE_DEBUG_PRIVILEGE) | PRIVILEGE_BIT(SE_IMPERSONATE_PRIVILEGE) | PRIVILEGE_BIT(SE_RELABEL_PRIVILEGE) |
    PRIVILEGE_BIT(SE_DELEGATE_SESSION_USER_IMPERSONATE_PRIVILEGE);

static const ULONGLONG SepLimitedUserPrivileges =
    PRIVILEGE_BIT(SE_SHUTDOWN_PRIVILEGE) | PRIVILEGE_BIT(SE_CHANGE_NOTIFY_PRIVILEGE) | PRIVILEGE_BIT(SE_UNDOCK_PRIVILEGE) |
    PRIVILEGE_BIT(SE_INC_WORKING_SET_PRIVILEGE) | PRIVILEGE_BIT(SE_TIME_ZONE_PRIVILEGE);

C_ASSERT(SE_MAX_WELL_KNOWN_PRIVILEGE < 64);

static BOOLEAN
SepPrivilegeIn(const LUID *Privilege, ULONGLONG Set)
{
    return Privilege->HighPart == 0 && Privilege->LowPart <= SE_MAX_WELL_KNOWN_PRIVILEGE && (Set >> Privilege->LowPart & 1);
}

/* Only the last part of a SID counts, whoever issued it; the SIDs of services and their like are hashes and can end in any number */
static BOOLEAN
SepIsElevatedGroup(const SID_AND_ATTRIBUTES *Group)
{
    const SID *Sid = Group->Sid;
    const ULONG *Parts;

    ASSERT(Sid != NULL);
    if (Sid->SubAuthorityCount == 0 || (Group->Attributes & (SE_GROUP_INTEGRITY | SE_GROUP_USE_FOR_DENY_ONLY)))
        return FALSE;

    Parts = Sid->SubAuthority;
    if (Parts[0] >= SECURITY_MIN_BASE_RID && Parts[0] <= SECURITY_MAX_BASE_RID)
        return FALSE;

    switch (Parts[Sid->SubAuthorityCount - 1])
    {
        case SECURITY_LOCAL_ACCOUNT_AND_ADMIN_RID:
        case DOMAIN_GROUP_RID_ENTERPRISE_READONLY_DOMAIN_CONTROLLERS:
        case DOMAIN_GROUP_RID_ADMINS:
        case DOMAIN_GROUP_RID_CONTROLLERS:
        case DOMAIN_GROUP_RID_CERT_ADMINS:
        case DOMAIN_GROUP_RID_SCHEMA_ADMINS:
        case DOMAIN_GROUP_RID_ENTERPRISE_ADMINS:
        case DOMAIN_GROUP_RID_POLICY_ADMINS:
        case DOMAIN_GROUP_RID_READONLY_CONTROLLERS:
        case DOMAIN_ALIAS_RID_ADMINS:
        case DOMAIN_ALIAS_RID_POWER_USERS:
        case DOMAIN_ALIAS_RID_ACCOUNT_OPS:
        case DOMAIN_ALIAS_RID_SYSTEM_OPS:
        case DOMAIN_ALIAS_RID_PRINT_OPS:
        case DOMAIN_ALIAS_RID_BACKUP_OPS:
        case DOMAIN_ALIAS_RID_RAS_SERVERS:
        case DOMAIN_ALIAS_RID_PREW2KCOMPACCESS:
        case DOMAIN_ALIAS_RID_NETWORK_CONFIGURATION_OPS:
        case DOMAIN_ALIAS_RID_CRYPTO_OPERATORS:
            return TRUE;
        default:
            return FALSE;
    }
}

/* The caller holds the lock of the token the arrays belong to, or owns them */
ULONG
SepLimitGroups(PSID_AND_ATTRIBUTES Groups, ULONG Count)
{
    ULONG Index, Limited = 0;

    PAGED_CODE();
    ASSERT(Groups != NULL);
    ASSERT(Count != 0);
    for (Index = 0; Index < Count; ++Index)
    {
        if (!SepIsElevatedGroup(&Groups[Index]))
            continue;
        Groups[Index].Attributes &= ~(SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED | SE_GROUP_OWNER);
        Groups[Index].Attributes |= SE_GROUP_USE_FOR_DENY_ONLY;
        ASSERT(!SepIsElevatedGroup(&Groups[Index]));
        ++Limited;
    }
    return Limited;
}

/* A token that lost a group keeps only what every user may do, any other token loses only what elevates it */
BOOLEAN
SepLimitedTokenKeeps(const LUID *Privilege, BOOLEAN LostGroup)
{
    ASSERT(Privilege != NULL);
    return LostGroup ? SepPrivilegeIn(Privilege, SepLimitedUserPrivileges) : !SepPrivilegeIn(Privilege, SepElevatedPrivileges);
}

BOOLEAN
SepTokenIsElevated(PTOKEN Token)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(Token != NULL);
    ASSERT(Token->UserAndGroupCount != 0);
    for (Index = 0; Index < Token->UserAndGroupCount; ++Index)
        if (SepIsElevatedGroup(&Token->UserAndGroups[Index]))
            return TRUE;
    for (Index = 0; Index < Token->PrivilegeCount; ++Index)
        if (SepPrivilegeIn(&Token->Privileges[Index].Luid, SepElevatedPrivileges))
            return TRUE;
    return FALSE;
}
