/*
 * PROJECT:     LiberNT Security Host
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Audit policy categories, subcategories and policy queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "ntsecapi.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(advapi);

typedef struct _LNT_AUDIT_POLICY_INFORMATION
{
    GUID AuditSubCategoryGuid;
    ULONG AuditingInformation;
    GUID AuditCategoryGuid;
} LNT_AUDIT_POLICY_INFORMATION;

#define AUDIT_SUBCATEGORY_BASE 0x0cce9210
#define AUDIT_CATEGORY_BASE    0x69979848

static const BYTE audit_guid_tail[8] = { 0xbe, 0xd3, 0x50, 0x50, 0x54, 0x50, 0x30, 0x30 };

static const WCHAR *const category_names[] =
{
    L"System", L"Logon/Logoff", L"Object Access", L"Privilege Use", L"Detailed Tracking",
    L"Policy Change", L"Account Management", L"DS Access", L"Account Logon",
};

static const struct
{
    BYTE id;
    BYTE category;
    const WCHAR *name;
    BYTE defaults;
}
subcategories[] =
{
    { 0x00, 0, L"Security State Change", 1 },
    { 0x01, 0, L"Security System Extension", 0 },
    { 0x02, 0, L"System Integrity", 3 },
    { 0x03, 0, L"IPsec Driver", 0 },
    { 0x04, 0, L"Other System Events", 3 },
    { 0x05, 1, L"Logon", 3 },
    { 0x06, 1, L"Logoff", 1 },
    { 0x07, 1, L"Account Lockout", 1 },
    { 0x08, 1, L"IPsec Main Mode", 0 },
    { 0x09, 1, L"IPsec Quick Mode", 0 },
    { 0x0a, 1, L"IPsec Extended Mode", 0 },
    { 0x0b, 1, L"Special Logon", 1 },
    { 0x0c, 1, L"Other Logon/Logoff Events", 0 },
    { 0x33, 1, L"Network Policy Server", 3 },
    { 0x37, 1, L"User / Device Claims", 0 },
    { 0x39, 1, L"Group Membership", 0 },
    { 0x3b, 1, L"Access Rights", 0 },
    { 0x0d, 2, L"File System", 0 },
    { 0x0e, 2, L"Registry", 0 },
    { 0x0f, 2, L"Kernel Object", 0 },
    { 0x10, 2, L"SAM", 0 },
    { 0x11, 2, L"Certification Services", 0 },
    { 0x12, 2, L"Application Generated", 0 },
    { 0x13, 2, L"Handle Manipulation", 0 },
    { 0x14, 2, L"File Share", 0 },
    { 0x15, 2, L"Filtering Platform Packet Drop", 0 },
    { 0x16, 2, L"Filtering Platform Connection", 0 },
    { 0x17, 2, L"Other Object Access Events", 0 },
    { 0x34, 2, L"Detailed File Share", 0 },
    { 0x35, 2, L"Removable Storage", 0 },
    { 0x36, 2, L"Central Policy Staging", 0 },
    { 0x18, 3, L"Sensitive Privilege Use", 0 },
    { 0x19, 3, L"Non Sensitive Privilege Use", 0 },
    { 0x1a, 3, L"Other Privilege Use Events", 0 },
    { 0x1b, 4, L"Process Creation", 0 },
    { 0x1c, 4, L"Process Termination", 0 },
    { 0x1d, 4, L"DPAPI Activity", 0 },
    { 0x1e, 4, L"RPC Events", 0 },
    { 0x38, 4, L"Plug and Play Events", 0 },
    { 0x3a, 4, L"Token Right Adjusted Events", 0 },
    { 0x1f, 5, L"Audit Policy Change", 1 },
    { 0x20, 5, L"Authentication Policy Change", 1 },
    { 0x21, 5, L"Authorization Policy Change", 0 },
    { 0x22, 5, L"MPSSVC Rule-Level Policy Change", 0 },
    { 0x23, 5, L"Filtering Platform Policy Change", 0 },
    { 0x24, 5, L"Other Policy Change Events", 0 },
    { 0x25, 6, L"User Account Management", 1 },
    { 0x26, 6, L"Computer Account Management", 0 },
    { 0x27, 6, L"Security Group Management", 1 },
    { 0x28, 6, L"Distribution Group Management", 0 },
    { 0x29, 6, L"Application Group Management", 0 },
    { 0x2a, 6, L"Other Account Management Events", 0 },
    { 0x2b, 7, L"Directory Service Access", 0 },
    { 0x2c, 7, L"Directory Service Changes", 0 },
    { 0x2d, 7, L"Directory Service Replication", 0 },
    { 0x2e, 7, L"Detailed Directory Service Replication", 0 },
    { 0x2f, 8, L"Credential Validation", 0 },
    { 0x30, 8, L"Kerberos Service Ticket Operations", 0 },
    { 0x31, 8, L"Other Account Logon Events", 0 },
    { 0x32, 8, L"Kerberos Authentication Service", 0 },
};

static void make_guid(GUID *guid, DWORD data1, WORD data2)
{
    guid->Data1 = data1;
    guid->Data2 = data2;
    guid->Data3 = 0x11d9;
    memcpy(guid->Data4, audit_guid_tail, sizeof(guid->Data4));
}

static void category_guid(GUID *guid, ULONG index)
{
    make_guid(guid, AUDIT_CATEGORY_BASE + index, 0x797a);
}

static void subcategory_guid(GUID *guid, ULONG index)
{
    make_guid(guid, AUDIT_SUBCATEGORY_BASE + subcategories[index].id, 0x69ae);
}

static BOOL is_audit_guid(const GUID *guid, WORD data2)
{
    return guid->Data2 == data2 && guid->Data3 == 0x11d9 && !memcmp(guid->Data4, audit_guid_tail, sizeof(audit_guid_tail));
}

static int find_category(const GUID *guid)
{
    if (!guid || !is_audit_guid(guid, 0x797a)) return -1;
    if (guid->Data1 < AUDIT_CATEGORY_BASE || guid->Data1 >= AUDIT_CATEGORY_BASE + ARRAY_SIZE(category_names)) return -1;
    return guid->Data1 - AUDIT_CATEGORY_BASE;
}

static int find_subcategory(const GUID *guid)
{
    ULONG i;

    if (!guid || !is_audit_guid(guid, 0x69ae)) return -1;
    for (i = 0; i < ARRAY_SIZE(subcategories); i++)
        if (guid->Data1 == AUDIT_SUBCATEGORY_BASE + subcategories[i].id) return i;
    return -1;
}

static BOOL security_privilege_enabled(void)
{
    PRIVILEGE_SET privileges;
    HANDLE token;
    BOOL result = FALSE;

    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token) &&
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return FALSE;
    privileges.PrivilegeCount = 1;
    privileges.Control = PRIVILEGE_SET_ALL_NECESSARY;
    privileges.Privilege[0].Attributes = 0;
    if (!LookupPrivilegeValueW(NULL, L"SeSecurityPrivilege", &privileges.Privilege[0].Luid) ||
        !PrivilegeCheck(token, &privileges, &result))
        result = FALSE;
    CloseHandle(token);
    return result;
}

static BOOLEAN fail(DWORD error)
{
    SetLastError(error);
    return FALSE;
}

BOOLEAN WINAPI AuditEnumerateCategories(GUID **ppAuditCategoriesArray, PULONG pdwCountReturned)
{
    GUID *array;
    ULONG i;

    TRACE("%p %p\n", ppAuditCategoriesArray, pdwCountReturned);

    if (!ppAuditCategoriesArray || !pdwCountReturned) return fail(ERROR_INVALID_PARAMETER);
    if (!(array = LocalAlloc(LMEM_FIXED, sizeof(GUID) * ARRAY_SIZE(category_names)))) return fail(ERROR_NOT_ENOUGH_MEMORY);
    for (i = 0; i < ARRAY_SIZE(category_names); i++) category_guid(&array[i], i);
    *ppAuditCategoriesArray = array;
    *pdwCountReturned = ARRAY_SIZE(category_names);
    return TRUE;
}

BOOLEAN WINAPI AuditEnumerateSubCategories(const GUID *pAuditCategoryGuid, BOOLEAN bRetrieveAllSubCategories,
                                           GUID **ppAuditSubCategoriesArray, PULONG pdwCountReturned)
{
    int category = -1;
    ULONG i, count = 0;
    GUID *array;

    TRACE("%s %d %p %p\n", debugstr_guid(pAuditCategoryGuid), bRetrieveAllSubCategories, ppAuditSubCategoriesArray,
          pdwCountReturned);

    if (!ppAuditSubCategoriesArray || !pdwCountReturned) return fail(ERROR_INVALID_PARAMETER);
    if (!bRetrieveAllSubCategories && (category = find_category(pAuditCategoryGuid)) < 0)
        return fail(ERROR_INVALID_PARAMETER);

    for (i = 0; i < ARRAY_SIZE(subcategories); i++)
        if (bRetrieveAllSubCategories || subcategories[i].category == category) count++;
    if (!(array = LocalAlloc(LMEM_FIXED, sizeof(GUID) * (count ? count : 1)))) return fail(ERROR_NOT_ENOUGH_MEMORY);
    for (i = 0, count = 0; i < ARRAY_SIZE(subcategories); i++)
        if (bRetrieveAllSubCategories || subcategories[i].category == category) subcategory_guid(&array[count++], i);
    *ppAuditSubCategoriesArray = array;
    *pdwCountReturned = count;
    return TRUE;
}

static BOOLEAN return_name(const WCHAR *name, PWSTR *out)
{
    SIZE_T size = (wcslen(name) + 1) * sizeof(WCHAR);
    PWSTR copy = LocalAlloc(LMEM_FIXED, size);

    if (!copy) return fail(ERROR_NOT_ENOUGH_MEMORY);
    memcpy(copy, name, size);
    *out = copy;
    return TRUE;
}

BOOLEAN WINAPI AuditLookupCategoryNameW(const GUID *pAuditCategoryGuid, PWSTR *ppszCategoryName)
{
    int category = find_category(pAuditCategoryGuid);

    TRACE("%s %p\n", debugstr_guid(pAuditCategoryGuid), ppszCategoryName);

    if (!ppszCategoryName || category < 0) return fail(ERROR_INVALID_PARAMETER);
    return return_name(category_names[category], ppszCategoryName);
}

BOOLEAN WINAPI AuditLookupSubCategoryNameW(const GUID *pAuditSubCategoryGuid, PWSTR *ppszSubCategoryName)
{
    int subcategory = find_subcategory(pAuditSubCategoryGuid);

    TRACE("%s %p\n", debugstr_guid(pAuditSubCategoryGuid), ppszSubCategoryName);

    if (!ppszSubCategoryName || subcategory < 0) return fail(ERROR_INVALID_PARAMETER);
    return return_name(subcategories[subcategory].name, ppszSubCategoryName);
}

void NTAPI AuditFree(PVOID Buffer)
{
    TRACE("%p\n", Buffer);
    LocalFree(Buffer);
}

#define AUDIT_SYSTEM_DEFAULTS 0xffffffff

static BOOLEAN query_policy(const GUID *guids, ULONG count, ULONG value, PAUDIT_POLICY_INFORMATION *out)
{
    LNT_AUDIT_POLICY_INFORMATION *info;
    ULONG i;

    if (!guids || !count || !out) return fail(ERROR_INVALID_PARAMETER);
    for (i = 0; i < count; i++)
        if (find_subcategory(&guids[i]) < 0) return fail(ERROR_INVALID_PARAMETER);
    if (!(info = LocalAlloc(LMEM_FIXED, sizeof(*info) * count))) return fail(ERROR_NOT_ENOUGH_MEMORY);
    for (i = 0; i < count; i++)
    {
        int sub = find_subcategory(&guids[i]);

        info[i].AuditSubCategoryGuid = guids[i];
        info[i].AuditingInformation = value == AUDIT_SYSTEM_DEFAULTS ? subcategories[sub].defaults : value;
        category_guid(&info[i].AuditCategoryGuid, subcategories[sub].category);
    }
    *out = (PAUDIT_POLICY_INFORMATION)info;
    return TRUE;
}

BOOLEAN WINAPI AuditQuerySystemPolicy(const GUID *pSubCategoryGuids, ULONG dwPolicyCount,
                                      PAUDIT_POLICY_INFORMATION *ppAuditPolicy)
{
    TRACE("%p %lu %p\n", pSubCategoryGuids, dwPolicyCount, ppAuditPolicy);
    if (!ppAuditPolicy) return fail(ERROR_INVALID_PARAMETER);
    *ppAuditPolicy = NULL;

    /* FIXME: the local security authority keeps no audit policy and generates no audit events; this is the Windows 11 default */
    return query_policy(pSubCategoryGuids, dwPolicyCount, AUDIT_SYSTEM_DEFAULTS, ppAuditPolicy);
}

BOOLEAN WINAPI AuditSetSystemPolicy(PAUDIT_POLICY_INFORMATION pAuditPolicy, ULONG dwPolicyCount)
{
    FIXME("%p %lu: audit policy storage is not implemented\n", pAuditPolicy, dwPolicyCount);
    if (!pAuditPolicy || !dwPolicyCount) return fail(ERROR_INVALID_PARAMETER);
    return fail(ERROR_NOT_SUPPORTED);
}

BOOLEAN WINAPI AuditComputeEffectivePolicyBySid(const PSID pSid, const GUID *pSubCategoryGuids, ULONG dwPolicyCount,
                                                PAUDIT_POLICY_INFORMATION *ppAuditPolicy)
{
    TRACE("%p %p %lu %p\n", pSid, pSubCategoryGuids, dwPolicyCount, ppAuditPolicy);

    if (!pSid || !ppAuditPolicy) return fail(ERROR_INVALID_PARAMETER);
    *ppAuditPolicy = NULL;
    return fail(ERROR_NOT_SUPPORTED);
}

BOOLEAN WINAPI AuditQueryPerUserPolicy(const PSID pSid, const GUID *pSubCategoryGuids, ULONG dwPolicyCount,
                                       PAUDIT_POLICY_INFORMATION *ppAuditPolicy)
{
    TRACE("%p %p %lu %p\n", pSid, pSubCategoryGuids, dwPolicyCount, ppAuditPolicy);

    if (!pSid || !ppAuditPolicy) return fail(ERROR_INVALID_PARAMETER);
    *ppAuditPolicy = NULL;
    if (!IsValidSid(pSid)) return fail(ERROR_INVALID_PARAMETER);
    return query_policy(pSubCategoryGuids, dwPolicyCount, PER_USER_POLICY_UNCHANGED, ppAuditPolicy);
}

BOOLEAN WINAPI AuditSetPerUserPolicy(const PSID pSid, PAUDIT_POLICY_INFORMATION pAuditPolicy, ULONG dwPolicyCount)
{
    FIXME("%p %p %lu: per-user audit policy storage is not implemented\n", pSid, pAuditPolicy, dwPolicyCount);
    if (!pSid || !IsValidSid(pSid) || !pAuditPolicy || !dwPolicyCount) return fail(ERROR_INVALID_PARAMETER);
    return fail(ERROR_NOT_SUPPORTED);
}

BOOLEAN WINAPI AuditEnumeratePerUserPolicy(PPOLICY_AUDIT_SID_ARRAY *ppAuditSidArray)
{
    PPOLICY_AUDIT_SID_ARRAY array;

    TRACE("%p\n", ppAuditSidArray);

    if (!ppAuditSidArray) return fail(ERROR_INVALID_PARAMETER);
    if (!(array = LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, sizeof(*array)))) return fail(ERROR_NOT_ENOUGH_MEMORY);
    *ppAuditSidArray = array;
    return TRUE;
}

BOOLEAN WINAPI AuditQuerySecurity(SECURITY_INFORMATION SecurityInformation, PSECURITY_DESCRIPTOR *ppSecurityDescriptor)
{
    FIXME("%#lx %p: the audit policy security descriptor is not implemented\n", SecurityInformation, ppSecurityDescriptor);
    if (!ppSecurityDescriptor) return fail(ERROR_INVALID_PARAMETER);
    *ppSecurityDescriptor = NULL;
    return fail(ERROR_NOT_SUPPORTED);
}

BOOLEAN WINAPI AuditSetSecurity(SECURITY_INFORMATION SecurityInformation, PSECURITY_DESCRIPTOR pSecurityDescriptor)
{
    FIXME("%#lx %p: the audit policy security descriptor is not implemented\n", SecurityInformation, pSecurityDescriptor);
    if (!pSecurityDescriptor) return fail(ERROR_INVALID_PARAMETER);
    return fail(ERROR_NOT_SUPPORTED);
}

BOOLEAN WINAPI AuditQueryGlobalSaclW(PCWSTR ObjectTypeName, PACL *Acl)
{
    TRACE("%s %p\n", debugstr_w(ObjectTypeName), Acl);

    if (!ObjectTypeName || !Acl) return fail(ERROR_INVALID_PARAMETER);
    if (!security_privilege_enabled()) return fail(ERROR_PRIVILEGE_NOT_HELD);
    if (wcscmp(ObjectTypeName, L"File") && wcscmp(ObjectTypeName, L"Key")) return fail(ERROR_INVALID_PARAMETER);
    *Acl = NULL;
    return TRUE;
}

BOOLEAN WINAPI AuditSetGlobalSaclW(PCWSTR ObjectTypeName, PACL Acl)
{
    FIXME("%s %p: global SACL storage is not implemented\n", debugstr_w(ObjectTypeName), Acl);
    if (!ObjectTypeName) return fail(ERROR_INVALID_PARAMETER);
    return fail(ERROR_NOT_SUPPORTED);
}
