/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for reading the security descriptor of a service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static PSECURITY_DESCRIPTOR
QueryDescriptor(SC_HANDLE Service, SECURITY_INFORMATION Information)
{
    PSECURITY_DESCRIPTOR Descriptor;
    DWORD Needed = 0, Written = 0;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = QueryServiceObjectSecurity(Service, Information, NULL, 0, &Needed);
    ok(!Result, "Information 0x%lx: the size query succeeded\n", Information);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER,
       "Information 0x%lx: the size query gave error %lu\n", Information, GetLastError());
    ok(Needed >= sizeof(SECURITY_DESCRIPTOR_RELATIVE),
       "Information 0x%lx: %lu bytes needed\n", Information, Needed);
    if (Needed < sizeof(SECURITY_DESCRIPTOR_RELATIVE)) return NULL;

    Descriptor = LocalAlloc(LMEM_FIXED, Needed);
    if (!Descriptor) return NULL;

    SetLastError(0xdeadbeef);
    Result = QueryServiceObjectSecurity(Service, Information, Descriptor, Needed - 1, &Written);
    ok(!Result, "Information 0x%lx: a buffer one byte short was filled\n", Information);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER,
       "Information 0x%lx: a buffer one byte short gave error %lu\n", Information, GetLastError());
    ok(Written == Needed, "Information 0x%lx: %lu bytes needed, first %lu\n", Information, Written, Needed);

    Written = 0;
    Result = QueryServiceObjectSecurity(Service, Information, Descriptor, Needed, &Written);
    ok(Result, "Information 0x%lx: error %lu\n", Information, GetLastError());
    if (!Result)
    {
        LocalFree(Descriptor);
        return NULL;
    }
    ok(IsValidSecurityDescriptor(Descriptor), "Information 0x%lx: not valid\n", Information);
    ok(GetSecurityDescriptorLength(Descriptor) == Needed, "Information 0x%lx: length %lu, needed %lu\n",
       Information, GetSecurityDescriptorLength(Descriptor), Needed);
    return Descriptor;
}

static VOID
CheckParts(SC_HANDLE Service, SECURITY_INFORMATION Information)
{
    PSECURITY_DESCRIPTOR Descriptor = QueryDescriptor(Service, Information);
    BOOL Present = FALSE, Defaulted;
    PSID Owner = NULL, Group = NULL;
    PACL Acl = NULL;

    if (!Descriptor) return;

    ok(GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted), "0x%lx: no owner field\n", Information);
    ok((Owner != NULL) == !!(Information & OWNER_SECURITY_INFORMATION), "0x%lx: owner %p\n", Information, Owner);
    ok(GetSecurityDescriptorGroup(Descriptor, &Group, &Defaulted), "0x%lx: no group field\n", Information);
    ok((Group != NULL) == !!(Information & GROUP_SECURITY_INFORMATION), "0x%lx: group %p\n", Information, Group);
    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted), "0x%lx: no DACL field\n", Information);
    ok(Present == !!(Information & DACL_SECURITY_INFORMATION), "0x%lx: DACL present %d\n", Information, Present);
    ok(!Present || Acl != NULL, "0x%lx: the DACL is NULL\n", Information);
    LocalFree(Descriptor);
}

static VOID
CheckBadBuffers(SC_HANDLE Service)
{
    BYTE Buffer[1024];
    DWORD Needed = 0;

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Service, DACL_SECURITY_INFORMATION, NULL, sizeof(Buffer), &Needed),
       "Succeeded without a buffer\n");
    ok(GetLastError() == ERROR_INVALID_ADDRESS, "Error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Service, DACL_SECURITY_INFORMATION, (PSECURITY_DESCRIPTOR)Buffer,
                                   sizeof(Buffer), NULL),
       "Succeeded without a place for the size\n");
    ok(GetLastError() == ERROR_INVALID_ADDRESS, "Error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Service, DACL_SECURITY_INFORMATION, NULL, 0, NULL),
       "Succeeded without a buffer and a place for the size\n");
    ok(GetLastError() == ERROR_INVALID_ADDRESS, "Error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(NULL, DACL_SECURITY_INFORMATION, NULL, 0, &Needed),
       "Succeeded without a handle\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
}

START_TEST(ServiceObjectSecurity)
{
    static const WCHAR Name[] = L"LntObjectSecurity";
    static const SECURITY_INFORMATION Parts[] =
    {
        OWNER_SECURITY_INFORMATION,
        GROUP_SECURITY_INFORMATION,
        DACL_SECURITY_INFORMATION,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION
    };
    SC_HANDLE Manager, Service;
    DWORD i;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "Error %lu\n", GetLastError());
    if (!Manager) return;

    Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, L"%SystemRoot%\\system32\\svchost.exe",
                             NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "Error %lu\n", GetLastError());
    if (Service)
    {
        for (i = 0; i < ARRAYSIZE(Parts); i++)
            CheckParts(Service, Parts[i]);
        CheckBadBuffers(Service);
        ok(DeleteService(Service), "Error %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}
