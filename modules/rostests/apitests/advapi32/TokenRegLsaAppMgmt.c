/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test IsTokenUntrusted, RegConnectRegistryEx, LsaLookupSids2 and the managed application queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ntsecapi.h>
#include <appmgmt.h>

#ifndef LSA_LOOKUP_PREFER_INTERNET_NAMES
#define LSA_LOOKUP_PREFER_INTERNET_NAMES 0x40000000
#endif

static void
TestUntrusted(void)
{
    BYTE LabelBuffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    PTOKEN_MANDATORY_LABEL Label = (PTOKEN_MANDATORY_LABEL)LabelBuffer;
    BYTE UntrustedSid[SECURITY_MAX_SID_SIZE];
    DWORD SidSize = sizeof(UntrustedSid);
    HANDLE Token, Duplicate;
    BOOL Ret;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &Token), "OpenProcessToken failed\n");
    ok(!IsTokenUntrusted(Token), "the process token is untrusted\n");

    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Duplicate), "DuplicateTokenEx failed\n");
    ok(CreateWellKnownSid(WinUntrustedLabelSid, NULL, UntrustedSid, &SidSize), "CreateWellKnownSid failed\n");
    Label->Label.Attributes = SE_GROUP_INTEGRITY;
    Label->Label.Sid = UntrustedSid;
    Ret = SetTokenInformation(Duplicate, TokenIntegrityLevel, Label, sizeof(TOKEN_MANDATORY_LABEL) + SidSize);
    ok(Ret, "lowering the integrity level failed: %lu\n", GetLastError());
    if (Ret)
        ok(!IsTokenUntrusted(Duplicate), "an untrusted integrity token is reported as untrusted\n");
    CloseHandle(Duplicate);
    CloseHandle(Token);

    SetLastError(0xdeadbeef);
    ok(IsTokenUntrusted(NULL), "a NULL token is not reported as untrusted\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "NULL token: error %lu\n", GetLastError());
}

static void
TestConnectRegistry(void)
{
    HKEY Key = NULL;
    LONG Status;

    Status = RegConnectRegistryExW(NULL, HKEY_LOCAL_MACHINE, 0, &Key);
    ok(Status == ERROR_SUCCESS && Key != NULL, "local HKLM: %ld\n", Status);
    if (Key)
        RegCloseKey(Key);
    Key = NULL;
    Status = RegConnectRegistryExW(NULL, HKEY_LOCAL_MACHINE, REG_SECURE_CONNECTION, &Key);
    ok(Status == ERROR_SUCCESS && Key != NULL, "secure local HKLM: %ld\n", Status);
    if (Key)
        RegCloseKey(Key);
    Key = NULL;
    Status = RegConnectRegistryExA(NULL, HKEY_USERS, 0, &Key);
    ok(Status == ERROR_SUCCESS && Key != NULL, "ANSI HKU: %ld\n", Status);
    if (Key)
        RegCloseKey(Key);
    Key = NULL;
    Status = RegConnectRegistryExW(NULL, HKEY_LOCAL_MACHINE, 0x80, &Key);
    ok(Status == ERROR_SUCCESS && Key != NULL, "unknown flag: %ld\n", Status);
    if (Key)
        RegCloseKey(Key);
}

static void
TestLookupSids2(void)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };
    PLSA_REFERENCED_DOMAIN_LIST Domains = NULL, Domains2 = NULL;
    PLSA_TRANSLATED_NAME Names = NULL, Names2 = NULL;
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD SidSize = sizeof(Sid);
    PSID Sids[1] = { Sid };
    LSA_HANDLE Policy;
    NTSTATUS Status;

    CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &SidSize);
    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES, &Policy);
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy returned 0x%lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;

    ok(LsaLookupSids(Policy, 1, Sids, &Domains, &Names) == STATUS_SUCCESS, "LsaLookupSids failed\n");
    Status = LsaLookupSids2(Policy, 0, 1, Sids, &Domains2, &Names2);
    ok(Status == STATUS_SUCCESS, "LsaLookupSids2 returned 0x%lx\n", Status);
    if (Status == STATUS_SUCCESS && Names && Names2)
    {
        ok(Names2[0].Use == Names[0].Use, "use %d, LsaLookupSids %d\n", Names2[0].Use, Names[0].Use);
        ok(Names2[0].Name.Length == Names[0].Name.Length &&
           !memcmp(Names2[0].Name.Buffer, Names[0].Name.Buffer, Names[0].Name.Length), "the names differ\n");
    }
    if (Domains2) LsaFreeMemory(Domains2);
    if (Names2) LsaFreeMemory(Names2);
    Domains2 = NULL;
    Names2 = NULL;
    Status = LsaLookupSids2(Policy, LSA_LOOKUP_PREFER_INTERNET_NAMES, 1, Sids, &Domains2, &Names2);
    ok(Status == STATUS_SUCCESS, "LsaLookupSids2(prefer internet names) returned 0x%lx\n", Status);
    if (Domains2) LsaFreeMemory(Domains2);
    if (Names2) LsaFreeMemory(Names2);
    Domains2 = NULL;
    Names2 = NULL;
    Status = LsaLookupSids2(Policy, 0x1, 1, Sids, &Domains2, &Names2);
    ok(Status == STATUS_SUCCESS, "unknown option: 0x%lx\n", Status);
    if (Domains2) LsaFreeMemory(Domains2);
    if (Names2) LsaFreeMemory(Names2);

    if (Domains) LsaFreeMemory(Domains);
    if (Names) LsaFreeMemory(Names);
    LsaClose(Policy);
}

static void
TestAppMgmt(void)
{
    PMANAGEDAPPLICATION Managed = (PMANAGEDAPPLICATION)0xdeadbeef;
    PLOCALMANAGEDAPPLICATION Local = (PLOCALMANAGEDAPPLICATION)0xdeadbeef;
    APPCATEGORYINFOLIST Categories = { 0xdeadbeef, (APPCATEGORYINFO *)0xdeadbeef };
    LPWSTR Name = (LPWSTR)0xdeadbeef, Url = (LPWSTR)0xdeadbeef;
    WCHAR Product[] = L"{00000000-0000-0000-0000-000000000000}";
    DWORD Count = 0xdeadbeef, Status;

    Status = GetLocalManagedApplications(FALSE, &Count, &Local);
    ok((Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND) && Count == 0 && Local == NULL,
       "GetLocalManagedApplications: %lu, %lu, %p\n", Status, Count, Local);

    Count = 0xdeadbeef;
    Status = GetManagedApplications(NULL, MANAGED_APPS_USERAPPLICATIONS, MANAGED_APPS_INFOLEVEL_DEFAULT, &Count, &Managed);
    if (Status == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        ok(GetManagedApplications(NULL, MANAGED_APPS_FROMCATEGORY, MANAGED_APPS_INFOLEVEL_DEFAULT, &Count, &Managed) == ERROR_SERVICE_DOES_NOT_EXIST,
           "from a NULL category without the service\n");
        ok(GetManagedApplications(NULL, MANAGED_APPS_USERAPPLICATIONS, 0, &Count, &Managed) == ERROR_SERVICE_DOES_NOT_EXIST,
           "info level 0 without the service\n");
        ok(GetManagedApplicationCategories(0, &Categories) == ERROR_SERVICE_DOES_NOT_EXIST, "categories without the service\n");
    }
    else
    {
        ok(Status == ERROR_SUCCESS && Count == 0 && Managed == NULL, "GetManagedApplications: %lu, %lu, %p\n", Status, Count, Managed);
        Status = GetManagedApplications(NULL, MANAGED_APPS_FROMCATEGORY, MANAGED_APPS_INFOLEVEL_DEFAULT, &Count, &Managed);
        ok(Status == ERROR_INVALID_PARAMETER, "from a NULL category: %lu\n", Status);
        Status = GetManagedApplications(NULL, MANAGED_APPS_USERAPPLICATIONS, 0, &Count, &Managed);
        ok(Status == ERROR_INVALID_PARAMETER, "info level 0: %lu\n", Status);
        Status = GetManagedApplicationCategories(0, &Categories);
        ok(Status == ERROR_SUCCESS && Categories.cCategory == 0 && Categories.pCategoryInfo == NULL,
           "GetManagedApplicationCategories: %lu, %lu, %p\n", Status, Categories.cCategory, Categories.pCategoryInfo);
    }
    Status = GetManagedApplicationCategories(1, &Categories);
    ok(Status == ERROR_INVALID_PARAMETER, "reserved 1: %lu\n", Status);

    GetLocalManagedApplicationData(Product, &Name, &Url);
    ok(Name == NULL && Url == NULL, "unknown product: name %p url %p\n", Name, Url);
}

START_TEST(TokenRegLsaAppMgmt)
{
    TestUntrusted();
    TestConnectRegistry();
    TestLookupSids2();
    TestAppMgmt();
}
