/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Gives the token layout test a token of each kind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/sefuncs.h>
#include "SeTokenLayout.h"

START_TEST(SeTokenLayout)
{
    SID_IDENTIFIER_AUTHORITY PackageAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityDelegation, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES ObjectAttributes = {sizeof(ObjectAttributes)};
    HANDLE Handles[SE_LAYOUT_TOKENS] = {NULL};
    PSID Package = NULL, World = NULL, Capability = NULL;
    SID_IDENTIFIER_AUTHORITY WorldAuthority = {SECURITY_WORLD_SID_AUTHORITY};
    SID_AND_ATTRIBUTES Capabilities[1];
    TOKEN_GROUPS Restricted;
    PVOID Previous;
    ULONG i;

    ok_eq_hex(RtlAllocateAndInitializeSid(&PackageAuthority, 8, SECURITY_APP_PACKAGE_BASE_RID, 7, 6, 5, 4, 3, 2, 1, &Package), STATUS_SUCCESS);
    ok_eq_hex(RtlAllocateAndInitializeSid(&PackageAuthority, 2, SECURITY_CAPABILITY_BASE_RID, 1, 0, 0, 0, 0, 0, 0, &Capability), STATUS_SUCCESS);
    ok_eq_hex(RtlAllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &World), STATUS_SUCCESS);
    Capabilities[0].Sid = Capability;
    Capabilities[0].Attributes = SE_GROUP_ENABLED;
    Restricted.GroupCount = 1;
    Restricted.Groups[0].Sid = World;
    Restricted.Groups[0].Attributes = 0;
    ObjectAttributes.SecurityQualityOfService = &Quality;

    ok_eq_hex(NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &Handles[SE_LAYOUT_OWN]), STATUS_SUCCESS);
    ok_eq_hex(NtDuplicateToken(Handles[SE_LAYOUT_OWN], TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Handles[SE_LAYOUT_COPY]), STATUS_SUCCESS);
    ok_eq_hex(NtFilterToken(Handles[SE_LAYOUT_OWN], 0, NULL, NULL, &Restricted, &Handles[SE_LAYOUT_RESTRICTED]), STATUS_SUCCESS);
    ok_eq_hex(NtCreateLowBoxToken(&Handles[SE_LAYOUT_LOWBOX], Handles[SE_LAYOUT_OWN], TOKEN_ALL_ACCESS, NULL, Package, 1, Capabilities, 0, NULL), STATUS_SUCCESS);

    Previous = NtCurrentTeb()->NtTib.ArbitraryUserPointer;
    NtCurrentTeb()->NtTib.ArbitraryUserPointer = Handles;
    KmtRunKernelTest("SeTokenLayoutKM");
    NtCurrentTeb()->NtTib.ArbitraryUserPointer = Previous;

    for (i = 0; i < SE_LAYOUT_TOKENS; i++)
        if (Handles[i]) NtClose(Handles[i]);
    RtlFreeSid(Package);
    RtlFreeSid(Capability);
    RtlFreeSid(World);
}
