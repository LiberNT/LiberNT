/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that C++ callers link to the functions of dsrole.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dsrole.h>

START_TEST(DsRoleCxxLinkage)
{
    DSROLE_PRIMARY_DOMAIN_INFO_BASIC *Info = NULL;
    DWORD Error;

    Error = DsRoleGetPrimaryDomainInformation(NULL, DsRolePrimaryDomainInfoBasic, reinterpret_cast<PBYTE *>(&Info));
    ok(Error == ERROR_SUCCESS, "DsRoleGetPrimaryDomainInformation returned %lu\n", Error);
    ok(Info != NULL, "no information returned\n");
    if (Info)
        DsRoleFreeMemory(Info);
}
