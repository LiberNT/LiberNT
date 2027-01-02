/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the security descriptor of a service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <aclapi.h>
#include <ndk/setypes.h>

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

static SECURITY_DESCRIPTOR_CONTROL
QueryControl(SC_HANDLE Service)
{
    PSECURITY_DESCRIPTOR Descriptor = QueryDescriptor(Service, DACL_SECURITY_INFORMATION);
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    DWORD Revision;

    if (!Descriptor) return 0;
    ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "Error %lu\n", GetLastError());
    LocalFree(Descriptor);
    return Control;
}

static VOID
CheckStoredControl(SC_HANDLE Service, LPCWSTR Name, SECURITY_DESCRIPTOR_CONTROL Expected)
{
    SECURITY_DESCRIPTOR_CONTROL Control;
    BYTE Stored[1024];
    WCHAR Path[128];
    DWORD Size = sizeof(Stored);
    LONG Error;

    Control = QueryControl(Service);
    ok(Control == Expected, "Control 0x%x, expected 0x%x\n", Control, Expected);

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%s\\Security", Name);
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Security", RRF_RT_REG_BINARY, NULL, Stored, &Size);
    ok(Error == ERROR_SUCCESS, "Error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Control = ((PISECURITY_DESCRIPTOR_RELATIVE)Stored)->Control;
        ok((Control & (SE_DACL_PROTECTED | SE_DACL_AUTO_INHERITED)) ==
           (Expected & (SE_DACL_PROTECTED | SE_DACL_AUTO_INHERITED)),
           "Stored control 0x%x, expected 0x%x\n", Control, Expected);
    }
}

static VOID
CheckProtection(SC_HANDLE Manager, SC_HANDLE Service, LPCWSTR Name)
{
    static const SECURITY_DESCRIPTOR_CONTROL Plain = SE_SELF_RELATIVE | SE_DACL_PRESENT;
    static const SECURITY_INFORMATION Flags[] =
    {
        0,
        PROTECTED_DACL_SECURITY_INFORMATION,
        UNPROTECTED_DACL_SECURITY_INFORMATION,
        PROTECTED_DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
        PROTECTED_SACL_SECURITY_INFORMATION,
        UNPROTECTED_SACL_SECURITY_INFORMATION
    };
    static const struct
    {
        SECURITY_DESCRIPTOR_CONTROL Written, Kept;
    } Controls[] =
    {
        { 0, 0 },
        { SE_DACL_PROTECTED, SE_DACL_PROTECTED },
        { SE_DACL_AUTO_INHERITED, 0 },
        { SE_DACL_AUTO_INHERITED | SE_DACL_AUTO_INHERIT_REQ, SE_DACL_AUTO_INHERITED },
    };
    PSECURITY_DESCRIPTOR Original;
    SECURITY_DESCRIPTOR Change;
    BOOL Present, Defaulted, Result;
    SC_HANDLE Reader;
    PACL Dacl = NULL;
    DWORD i, j, Error;

    Original = QueryDescriptor(Service, DACL_SECURITY_INFORMATION);
    if (!Original) return;
    Result = GetSecurityDescriptorDacl(Original, &Present, &Dacl, &Defaulted) && Present && Dacl;
    ok(Result, "No DACL\n");
    if (!Result)
    {
        LocalFree(Original);
        return;
    }

    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        for (j = 0; j < ARRAYSIZE(Controls); j++)
        {
            winetest_push_context("Flags 0x%lx, control 0x%x", Flags[i], Controls[j].Written);
            ok(InitializeSecurityDescriptor(&Change, SECURITY_DESCRIPTOR_REVISION), "Error %lu\n", GetLastError());
            ok(SetSecurityDescriptorDacl(&Change, TRUE, Dacl, FALSE), "Error %lu\n", GetLastError());
            Change.Control |= Controls[j].Written;
            Result = SetServiceObjectSecurity(Service, DACL_SECURITY_INFORMATION | Flags[i], &Change);
            ok(Result, "Error %lu\n", GetLastError());
            CheckStoredControl(Service, Name, Plain | Controls[j].Kept);
            winetest_pop_context();
        }
    }

    Change.Control = SE_DACL_PRESENT | SE_DACL_PROTECTED;
    ok(SetServiceObjectSecurity(Service, DACL_SECURITY_INFORMATION, &Change), "Error %lu\n", GetLastError());
    Change.Control = SE_DACL_PRESENT;
    Reader = OpenServiceW(Manager, Name, SERVICE_QUERY_CONFIG);
    ok(Reader != NULL, "Error %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        winetest_push_context("Flags 0x%lx alone", Flags[i]);
        ok(SetServiceObjectSecurity(Service, Flags[i], &Change), "Error %lu\n", GetLastError());
        ok(SetServiceObjectSecurity(Reader, Flags[i], &Change), "Error %lu\n", GetLastError());
        CheckStoredControl(Service, Name, Plain | SE_DACL_PROTECTED);
        SetLastError(0xdeadbeef);
        ok(!SetServiceObjectSecurity(Reader, DACL_SECURITY_INFORMATION | Flags[i], &Change), "Succeeded\n");
        ok(GetLastError() == ERROR_ACCESS_DENIED, "Error %lu\n", GetLastError());
        winetest_pop_context();
    }
    if (Reader) CloseServiceHandle(Reader);

    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        winetest_push_context("SetSecurityInfo, flags 0x%lx", Flags[i]);
        Error = SetSecurityInfo(Service, SE_SERVICE, DACL_SECURITY_INFORMATION | Flags[i], NULL, NULL, Dacl, NULL);
        ok(Error == ERROR_SUCCESS, "Error %lu\n", Error);
        CheckStoredControl(Service, Name,
                           Plain | ((Flags[i] & PROTECTED_DACL_SECURITY_INFORMATION) ? SE_DACL_PROTECTED : 0));
        Error = SetNamedSecurityInfoW((LPWSTR)Name, SE_SERVICE, DACL_SECURITY_INFORMATION | Flags[i],
                                      NULL, NULL, Dacl, NULL);
        ok(Error == ERROR_SUCCESS, "By name: error %lu\n", Error);
        CheckStoredControl(Service, Name,
                           Plain | ((Flags[i] & PROTECTED_DACL_SECURITY_INFORMATION) ? SE_DACL_PROTECTED : 0));
        winetest_pop_context();
    }
    LocalFree(Original);
}

static VOID
CheckSaclProtection(SC_HANDLE Manager, LPCWSTR Name)
{
    static const SECURITY_INFORMATION Flags[] =
    {
        0, PROTECTED_SACL_SECURITY_INFORMATION, UNPROTECTED_SACL_SECURITY_INFORMATION
    };
    SECURITY_DESCRIPTOR_CONTROL Control, Expected;
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR Change;
    BYTE World[SECURITY_MAX_SID_SIZE];
    DWORD i, Protected, Error, Revision, Size = sizeof(World);
    ULONG AclBuffer[16];
    BOOLEAN Enabled;
    SC_HANDLE Service;
    PACL Sacl = (PACL)AclBuffer;
    NTSTATUS Status;

    Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("No security privilege, status 0x%lx\n", Status);
        return;
    }
    Service = OpenServiceW(Manager, Name, ACCESS_SYSTEM_SECURITY);
    ok(Service != NULL, "Error %lu\n", GetLastError());
    ok(CreateWellKnownSid(WinWorldSid, NULL, World, &Size), "Error %lu\n", GetLastError());
    ok(InitializeAcl(Sacl, sizeof(AclBuffer), ACL_REVISION), "Error %lu\n", GetLastError());
    ok(AddAuditAccessAce(Sacl, ACL_REVISION, SERVICE_ALL_ACCESS, World, FALSE, TRUE), "Error %lu\n", GetLastError());
    for (i = 0; Service && i < 3 * ARRAYSIZE(Flags); i++)
    {
        Protected = i / ARRAYSIZE(Flags);
        winetest_push_context("SACL %lu", i);
        Expected = SE_SELF_RELATIVE | SE_SACL_PRESENT;
        if (Protected < 2)
        {
            InitializeSecurityDescriptor(&Change, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorSacl(&Change, TRUE, Sacl, FALSE);
            if (Protected) Change.Control |= SE_SACL_PROTECTED;
            Expected |= Change.Control & SE_SACL_PROTECTED;
            ok(SetServiceObjectSecurity(Service, SACL_SECURITY_INFORMATION | Flags[i % ARRAYSIZE(Flags)], &Change),
               "Error %lu\n", GetLastError());
        }
        else
        {
            if (Flags[i % ARRAYSIZE(Flags)] & PROTECTED_SACL_SECURITY_INFORMATION) Expected |= SE_SACL_PROTECTED;
            Error = SetSecurityInfo(Service, SE_SERVICE, SACL_SECURITY_INFORMATION | Flags[i % ARRAYSIZE(Flags)],
                                    NULL, NULL, NULL, Sacl);
            ok(Error == ERROR_SUCCESS, "Error %lu\n", Error);
        }
        Descriptor = QueryDescriptor(Service, SACL_SECURITY_INFORMATION);
        if (Descriptor)
        {
            Control = 0;
            ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "Error %lu\n", GetLastError());
            ok(Control == Expected, "Control 0x%x, expected 0x%x\n", Control, Expected);
            LocalFree(Descriptor);
        }
        winetest_pop_context();
    }
    if (Service) CloseServiceHandle(Service);
    if (!Enabled) RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, FALSE, FALSE, &Enabled);
}

static VOID
CheckDeleted(SC_HANDLE Service)
{
    PSECURITY_DESCRIPTOR Descriptor = QueryDescriptor(Service, DACL_SECURITY_INFORMATION);

    if (!Descriptor) return;
    ok(SetServiceObjectSecurity(Service, 0, Descriptor), "Error %lu\n", GetLastError());
    ok(SetServiceObjectSecurity(Service, PROTECTED_DACL_SECURITY_INFORMATION, Descriptor),
       "Error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!SetServiceObjectSecurity(Service, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, Descriptor),
       "Succeeded\n");
    ok(GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE, "Error %lu\n", GetLastError());
    LocalFree(Descriptor);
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
        CheckProtection(Manager, Service, Name);
        CheckSaclProtection(Manager, Name);
        ok(DeleteService(Service), "Error %lu\n", GetLastError());
        CheckDeleted(Service);
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}
