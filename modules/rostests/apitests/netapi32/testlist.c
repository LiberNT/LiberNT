/*
 * PROJECT:     ReactOS netapi32.dll API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Test list
 * COPYRIGHT:   Copyright 2017 Colin Finck (colin@reactos.org)
 */

#define STANDALONE
#include <apitest.h>

extern void func_DcLocator(void);
extern void func_DsRoleGetPrimaryDomainInformation(void);
extern void func_NetGetAadJoinInformation(void);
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
extern void func_NetShareEnum(void);
extern void func_NetUse(void);
extern void func_NetWkstaGetInfo(void);

const struct test winetest_testlist[] =
{
    { "DcLocator", func_DcLocator },
    { "DsRoleGetPrimaryDomainInformation", func_DsRoleGetPrimaryDomainInformation },
    { "NetGetAadJoinInformation", func_NetGetAadJoinInformation },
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
    { "NetShareEnum", func_NetShareEnum },
    { "NetUse", func_NetUse },
    { "NetWkstaGetInfo", func_NetWkstaGetInfo },
    { 0, 0 }
};
