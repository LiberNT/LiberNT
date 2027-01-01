/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which tokens speak for an administrator: not one that may only be identified, nor one of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/setokenquery.c"
#include "ntos/se/sesid.c"
#include <hostrt.h>

#define ENABLED (SE_GROUP_ENABLED | SE_GROUP_ENABLED_BY_DEFAULT)
#define ABSENT MAXULONG

typedef struct { SID Sid; ULONG More; } SID2;

static SID User = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SERVICE_RID}};
static SID World = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static SID2 Admins = {{SID_REVISION, 2, {SECURITY_NT_AUTHORITY}, {SECURITY_BUILTIN_DOMAIN_RID}}, DOMAIN_ALIAS_RID_ADMINS};
static ERESOURCE Resource;

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }

static BOOLEAN IsAdmin(LONG Level, ULONG Flags, ULONG Group, ULONG Restricting)
{
    SID_AND_ATTRIBUTES Groups[3] = {{&User, 0}, {&World, ENABLED}, {&Admins, Group}};
    SID_AND_ATTRIBUTES Restricted[2] = {{&World, ENABLED}, {&Admins, Restricting}};
    TOKEN Token = {0};

    Token.TokenLock = &Resource;
    Token.TokenType = Level < 0 ? TokenPrimary : TokenImpersonation;
    Token.ImpersonationLevel = Level < 0 ? SecurityAnonymous : (SECURITY_IMPERSONATION_LEVEL)Level;
    Token.TokenFlags = Flags;
    Token.UserAndGroups = Groups;
    Token.UserAndGroupCount = Group == ABSENT ? 2 : 3;
    RtlSidHashInitialize(Groups, Token.UserAndGroupCount, &Token.SidHash);
    if (Flags & TOKEN_IS_RESTRICTED)
    {
        Token.RestrictedSids = Restricted;
        Token.RestrictedSidCount = Restricting == ABSENT ? 1 : 2;
        RtlSidHashInitialize(Restricted, Token.RestrictedSidCount, &Token.RestrictedSidHash);
    }
    return SeTokenIsAdmin(&Token);
}

int main(void)
{
    static const ULONG Attributes[] = {ENABLED, SE_GROUP_ENABLED, 0, SE_GROUP_USE_FOR_DENY_ONLY, ABSENT};
    BOOLEAN Acts, Holds;
    LONG Level;
    ULONG i;

    SeAliasAdminsSid = &Admins;
    for (Level = -1; Level <= SecurityDelegation; Level++)
    {
        Acts = Level < 0 || Level >= SecurityImpersonation;
        for (i = 0; i < RTL_NUMBER_OF(Attributes); i++)
        {
            Holds = Acts && i < 2;
            HOST_CHECK_MSG(IsAdmin(Level, 0, Attributes[i], ABSENT) == Holds, "level %d, group %u", (int)Level, (unsigned)i);
            HOST_CHECK_MSG(!IsAdmin(Level, TOKEN_LOWBOX, Attributes[i], ABSENT), "level %d, group %u, package", (int)Level,
                           (unsigned)i);

            /* A restricted token needs the group on both of its lists */
            HOST_CHECK_MSG(!IsAdmin(Level, TOKEN_IS_RESTRICTED, Attributes[i], ABSENT), "level %d, group %u, restricted",
                           (int)Level, (unsigned)i);
            HOST_CHECK_MSG(IsAdmin(Level, TOKEN_IS_RESTRICTED, Attributes[i], ENABLED) == Holds,
                           "level %d, group %u, restricted to administrators", (int)Level, (unsigned)i);
        }
    }
    return HOST_CHECK_DONE();
}
