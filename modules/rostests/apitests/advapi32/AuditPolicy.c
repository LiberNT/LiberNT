/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the audit policy category, subcategory and policy query functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ntsecapi.h>

typedef struct _TEST_AUDIT_POLICY_INFORMATION
{
    GUID AuditSubCategoryGuid;
    ULONG AuditingInformation;
    GUID AuditCategoryGuid;
} TEST_AUDIT_POLICY_INFORMATION;

static const GUID TestAuditLogon = { 0x69979849, 0x797a, 0x11d9, { 0xbe, 0xd3, 0x50, 0x50, 0x54, 0x50, 0x30, 0x30 } };
static const GUID TestAuditLogonLogon = { 0x0cce9215, 0x69ae, 0x11d9, { 0xbe, 0xd3, 0x50, 0x50, 0x54, 0x50, 0x30, 0x30 } };
static const GUID TestAuditProcessCreation = { 0x0cce922b, 0x69ae, 0x11d9, { 0xbe, 0xd3, 0x50, 0x50, 0x54, 0x50, 0x30, 0x30 } };

START_TEST(AuditPolicy)
{
    GUID *Categories = NULL, *Subcategories = NULL, Bad = { 1 };
    TEST_AUDIT_POLICY_INFORMATION *Policy = NULL;
    PPOLICY_AUDIT_SID_ARRAY SidArray = NULL;
    GUID Query[2];
    PWSTR Name = NULL;
    ULONG Count = 0, AllCount = 0, Total = 0, i;
    PACL Acl = (PACL)1;
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    DWORD SidSize = sizeof(SidBuffer);
    BOOLEAN Ret;

    Ret = AuditEnumerateCategories(&Categories, &Count);
    ok(Ret && Count == 9 && Categories, "AuditEnumerateCategories: %d, %lu\n", Ret, Count);
    if (Ret && Count >= 2) ok(IsEqualGUID(&Categories[1], &TestAuditLogon), "the second category is not Logon/Logoff\n");
    for (i = 0; Ret && i < Count; i++)
    {
        ULONG SubCount = 0;

        ok(AuditEnumerateSubCategories(&Categories[i], FALSE, &Subcategories, &SubCount) && SubCount > 0,
           "category %lu has no subcategories\n", i);
        Total += SubCount;
        if (Subcategories) AuditFree(Subcategories);
        Subcategories = NULL;
    }

    Ret = AuditEnumerateSubCategories(NULL, TRUE, &Subcategories, &AllCount);
    ok(Ret && AllCount == Total && AllCount >= 59, "all subcategories: %d, %lu, per-category total %lu\n", Ret, AllCount, Total);
    if (Subcategories) AuditFree(Subcategories);
    Subcategories = NULL;
    SetLastError(0xdeadbeef);
    Ret = AuditEnumerateSubCategories(&Bad, FALSE, &Subcategories, &Count);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "an unknown category: %d, %lu\n", Ret, GetLastError());

    ok(AuditLookupCategoryNameW(&TestAuditLogon, &Name) && Name && !wcscmp(Name, L"Logon/Logoff"), "category name %ls\n", Name ? Name : L"(null)");
    if (Name) AuditFree(Name);
    Name = NULL;
    ok(AuditLookupSubCategoryNameW(&TestAuditProcessCreation, &Name) && Name && !wcscmp(Name, L"Process Creation"), "subcategory name %ls\n", Name ? Name : L"(null)");
    if (Name) AuditFree(Name);
    Name = NULL;
    SetLastError(0xdeadbeef);
    ok(!AuditLookupSubCategoryNameW(&TestAuditLogon, &Name) && GetLastError() == ERROR_INVALID_PARAMETER, "a category GUID has a subcategory name\n");

    Query[0] = TestAuditLogonLogon;
    Query[1] = TestAuditProcessCreation;
    Ret = AuditQuerySystemPolicy(Query, 2, (PAUDIT_POLICY_INFORMATION *)&Policy);
    if (!Ret && GetLastError() == ERROR_PRIVILEGE_NOT_HELD)
        skip("querying the system audit policy needs SeSecurityPrivilege\n");
    else
    {
        ok(Ret && Policy, "AuditQuerySystemPolicy: %d, %lu\n", Ret, GetLastError());
        if (Ret && Policy)
        {
            ok(IsEqualGUID(&Policy[0].AuditSubCategoryGuid, &TestAuditLogonLogon), "the first subcategory changed\n");
            ok(IsEqualGUID(&Policy[0].AuditCategoryGuid, &TestAuditLogon), "the category of Logon is wrong\n");
            ok(!(Policy[1].AuditingInformation & ~(POLICY_AUDIT_EVENT_SUCCESS | POLICY_AUDIT_EVENT_FAILURE | POLICY_AUDIT_EVENT_NONE)),
               "auditing information %#lx\n", Policy[1].AuditingInformation);
            ok(Policy[0].AuditingInformation == (POLICY_AUDIT_EVENT_SUCCESS | POLICY_AUDIT_EVENT_FAILURE) && Policy[1].AuditingInformation == 0,
               "Logon auditing %#lx, process creation auditing %#lx\n", Policy[0].AuditingInformation, Policy[1].AuditingInformation);
            AuditFree(Policy);
        }
    }
    Policy = NULL;
    SetLastError(0xdeadbeef);
    Ret = AuditQuerySystemPolicy(&Bad, 1, (PAUDIT_POLICY_INFORMATION *)&Policy);
    ok(!Ret, "an unknown subcategory was queried\n");
    trace("unknown subcategory error %lu\n", GetLastError());

    if (CreateWellKnownSid(WinBuiltinUsersSid, NULL, SidBuffer, &SidSize))
    {
        Ret = AuditComputeEffectivePolicyBySid(SidBuffer, Query, 2, (PAUDIT_POLICY_INFORMATION *)&Policy);
        ok(!Ret && GetLastError() == ERROR_NOT_SUPPORTED, "AuditComputeEffectivePolicyBySid: %d, %lu\n", Ret, Ret ? 0 : GetLastError());
        if (Ret && Policy) AuditFree(Policy);
    }
    Ret = AuditEnumeratePerUserPolicy(&SidArray);
    trace("AuditEnumeratePerUserPolicy: %d, %lu, %lu users\n", Ret, Ret ? 0 : GetLastError(), SidArray ? SidArray->UsersCount : 0);
    if (Ret && SidArray) AuditFree(SidArray);

    Ret = AuditQueryGlobalSaclW(L"File", &Acl);
    trace("AuditQueryGlobalSaclW(File): %d, %lu, %p\n", Ret, Ret ? 0 : GetLastError(), Acl);
    if (Ret && Acl && Acl != (PACL)1) AuditFree(Acl);
    SetLastError(0xdeadbeef);
    ok(!AuditQueryGlobalSaclW(L"LiberNTNoSuchType", &Acl), "an unknown object type has a global SACL\n");
    if (Categories) AuditFree(Categories);
}
