/*
 * PROJECT:     ReactOS netapi32.dll API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Test list
 * COPYRIGHT:   Copyright 2017 Colin Finck (colin@reactos.org)
 */

#define STANDALONE
#include <apitest.h>

extern void func_DcLocator(void);
extern void func_DcLocatorArguments(void);
extern void func_DcLocatorDomain(void);
extern void func_DsRoleGetPrimaryDomainInformation(void);
extern void func_NetGetAadJoinInformation(void);
extern void func_NetJoinDomain(void);
extern void func_NetJoinDomainArguments(void);
extern void func_NetLocalGroupAddMembers(void);
extern void func_NetLocalGroupEnum(void);
extern void func_NetQueryDisplayInformation(void);
extern void func_NetScheduleJobEnum(void);
extern void func_NetStatisticsGet(void);
extern void func_NetWkstaGetInfo(void);
extern void func_NetUserAddSid(void);
extern void func_NetUserEnum(void);
extern void func_NetUserGetLocalGroups(void);
extern void func_RemoteComputerSupports(void);

const struct test winetest_testlist[] =
{
    { "DcLocator", func_DcLocator },
    { "DcLocatorArguments", func_DcLocatorArguments },
    { "DcLocatorDomain", func_DcLocatorDomain },
    { "DsRoleGetPrimaryDomainInformation", func_DsRoleGetPrimaryDomainInformation },
    { "NetGetAadJoinInformation", func_NetGetAadJoinInformation },
    { "NetJoinDomain", func_NetJoinDomain },
    { "NetJoinDomainArguments", func_NetJoinDomainArguments },
    { "NetLocalGroupAddMembers", func_NetLocalGroupAddMembers },
    { "NetLocalGroupEnum", func_NetLocalGroupEnum },
    { "NetQueryDisplayInformation", func_NetQueryDisplayInformation },
    { "NetScheduleJobEnum", func_NetScheduleJobEnum },
    { "NetStatisticsGet", func_NetStatisticsGet },
    { "NetWkstaGetInfo", func_NetWkstaGetInfo },
    { "NetUserAddSid", func_NetUserAddSid },
    { "NetUserEnum", func_NetUserEnum },
    { "NetUserGetLocalGroups", func_NetUserGetLocalGroups },
    { "RemoteComputerSupports", func_RemoteComputerSupports },

    { 0, 0 }
};
