/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for CreateService
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static int MakeService(SC_HANDLE hScm, const wchar_t *serviceName, SC_HANDLE *hService, DWORD *tag)
{
    DWORD ret;
    HKEY hKey = NULL;
    DWORD type = 0, tagData = 0, tagSize;
    wchar_t keyName[256];

    SetLastError(DNS_ERROR_RCODE_NXRRSET);
    *hService = CreateServiceW(
                    hScm,
                    serviceName,
                    NULL,
                    DELETE,
                    SERVICE_KERNEL_DRIVER,
                    SERVICE_BOOT_START,
                    SERVICE_ERROR_IGNORE,
                    L"%systemroot%\\drivers\\win32k.sys",
                    L"advapi32_apitest_CreateService_Test_Group",
                    tag,
                    NULL,
                    NULL,
                    NULL);

    ok(*hService != NULL, "Failed to create service, error=0x%08lx\n", GetLastError());
    if (!*hService)
    {
        skip("No service; cannot proceed with CreateService test\n");
        return 1;
    }

    ok_err(ERROR_SUCCESS);

    ok(*tag != 0, "tag is zero, expected nonzero\n");

    StringCbPrintfW(keyName, sizeof keyName, L"System\\CurrentControlSet\\Services\\%ls", serviceName);
    ret = RegOpenKeyW(HKEY_LOCAL_MACHINE, keyName, &hKey);
    ok(ret == ERROR_SUCCESS, "RegOpenKeyW failed with 0x%08lx\n", ret);
    if (ret)
    {
        skip("No regkey; cannot proceed with CreateService test\n");
        return 2;
    }

    tagSize = sizeof tagData;
    ret = RegQueryValueExW(hKey, L"Tag", NULL, &type, (PBYTE)&tagData, &tagSize);
    ok(ret == ERROR_SUCCESS, "RegQueryValueExW returned 0x%08lx\n", ret);
    ok(type == REG_DWORD, "type=%lu, expected REG_DWORD\n", type);
    ok(tagSize == sizeof tagData, "tagSize=%lu, expected 4\n", tagSize);
    ok(tagData == *tag, "tag=%lu, but registry says %lu\n", *tag, tagData);

    RegCloseKey(hKey);

    return 0;
}

static void DestroyService(SC_HANDLE hService)
{
    LONG ret;

    if (!hService)
        return;
    SetLastError(DNS_ERROR_RCODE_NXRRSET);
    ret = DeleteService(hService);
    ok(ret == TRUE, "DeleteService returned %ld, expected 1\n", ret);
    ok(GetLastError() == DNS_ERROR_RCODE_NXRRSET /* win7 */
        || GetLastError() == ERROR_SUCCESS /* win2k3 */, "DeleteService GetLastError()=0x%08lx\n", GetLastError());

    CloseServiceHandle(hService);
}

static void Test_CreateService(void)
{
    SC_HANDLE hScm = NULL;
    SC_HANDLE hService1 = NULL, hService2 = NULL;
    SC_HANDLE hService3 = NULL;
    DWORD tag1 = 0, tag2 = 0;
    DWORD tag3 = 785;

    SetLastError(DNS_ERROR_RCODE_NXRRSET);
    hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    ok(hScm != NULL, "Failed to open service manager, error=0x%08lx\n", GetLastError());
    if (!hScm)
    {
        skip("No service control manager; cannot proceed with CreateService test\n");
        goto cleanup;
    }

    ok_err(ERROR_SUCCESS);

    if (MakeService(hScm, L"advapi32_apitest_CreateService_Test_Service1", &hService1, &tag1))
        goto cleanup;

    if (MakeService(hScm, L"advapi32_apitest_CreateService_Test_Service2", &hService2, &tag2))
        goto cleanup;

    ok(tag1 != tag2, "tag1=%lu, tag2=%lu\n", tag1, tag2);

    /* ask for a tag, but don't have a group */
    hService3 = CreateServiceW(
                    hScm,
                    L"advapi32_apitest_CreateService_Test_Service2",
                    NULL,
                    DELETE,
                    SERVICE_KERNEL_DRIVER,
                    SERVICE_BOOT_START,
                    SERVICE_ERROR_IGNORE,
                    L"%systemroot%\\drivers\\win32k.sys",
                    NULL,
                    &tag3,
                    NULL,
                    NULL,
                    NULL);
    ok(hService3 == NULL, "hService3=%p\n", hService3);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error=%lu\n", GetLastError());
    ok(tag3 == 785, "tag3=%lu\n", tag3);
    DestroyService(hService3);

    hService3 = CreateServiceW(
                    hScm,
                    L"advapi32_apitest_CreateService_Test_Service2",
                    NULL,
                    DELETE,
                    SERVICE_KERNEL_DRIVER,
                    SERVICE_BOOT_START,
                    SERVICE_ERROR_IGNORE,
                    L"%systemroot%\\drivers\\win32k.sys",
                    L"",
                    &tag3,
                    NULL,
                    NULL,
                    NULL);
    ok(hService3 == NULL, "hService3=%p\n", hService3);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error=%lu\n", GetLastError());
    ok(tag3 == 785, "tag3=%lu\n", tag3);
    DestroyService(hService3);

cleanup:

    DestroyService(hService2);
    DestroyService(hService1);

    if (hScm)
        CloseServiceHandle(hScm);
}

static DWORD SetKeyAccess(PCWSTR KeyName, BOOL Locked)
{
    SECURITY_DESCRIPTOR Descriptor;
    ACL Acl;
    HKEY Key;
    DWORD Error, Disposition;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, NULL, 0, WRITE_DAC, NULL, &Key, &Disposition);
    if (Error != ERROR_SUCCESS)
        return Error;
    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    InitializeAcl(&Acl, sizeof(Acl), ACL_REVISION);
    SetSecurityDescriptorDacl(&Descriptor, TRUE, Locked ? &Acl : NULL, FALSE);
    Error = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, &Descriptor);
    RegCloseKey(Key);
    return Error;
}

static SC_HANDLE CreateDisabled(SC_HANDLE Manager, PCWSTR Name, PCWSTR DisplayName)
{
    SetLastError(0xdeadbeef);
    return CreateServiceW(Manager, Name, DisplayName, DELETE, SERVICE_WIN32_OWN_PROCESS, SERVICE_DISABLED,
                          SERVICE_ERROR_IGNORE, L"%SystemRoot%\\system32\\svchost.exe", NULL, NULL, NULL, NULL, NULL);
}

static void Test_CreateFailure(void)
{
    static const struct
    {
        PCWSTR Name;
        PCWSTR DisplayName;
    } Services[] =
    {
        { L"advapi32_apitest_Unwritable1", NULL },
        { L"advapi32_apitest_Unwritable2", L"advapi32_apitest unwritable display name" },
    };
    WCHAR KeyName[128];
    SC_HANDLE Manager, Service;
    DWORD Error;
    UINT i;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (!Manager)
        return;

    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        StringCbPrintfW(KeyName, sizeof(KeyName), L"System\\CurrentControlSet\\Services\\%ls", Services[i].Name);
        Error = SetKeyAccess(KeyName, TRUE);
        ok(Error == ERROR_SUCCESS, "[%u] Locking the service key failed, error %lu\n", i, Error);
        if (Error != ERROR_SUCCESS)
            continue;

        Service = CreateDisabled(Manager, Services[i].Name, Services[i].DisplayName);
        Error = GetLastError();
        ok(Service == NULL, "[%u] A service was created without access to its key\n", i);
        ok(Error == ERROR_ACCESS_DENIED, "[%u] CreateServiceW failed with error %lu\n", i, Error);
        if (Service)
            CloseServiceHandle(Service);

        Service = OpenServiceW(Manager, Services[i].Name, DELETE);
        Error = GetLastError();
        ok(Service == NULL, "[%u] The failed service can be opened\n", i);
        ok(Error == ERROR_SERVICE_DOES_NOT_EXIST, "[%u] OpenServiceW failed with error %lu\n", i, Error);
        if (Service)
            CloseServiceHandle(Service);

        Error = SetKeyAccess(KeyName, FALSE);
        ok(Error == ERROR_SUCCESS, "[%u] Unlocking the service key failed, error %lu\n", i, Error);
        Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
        ok(Error == ERROR_SUCCESS, "[%u] Deleting the service key failed, error %lu\n", i, Error);

        Service = CreateDisabled(Manager, Services[i].Name, Services[i].DisplayName);
        ok(Service != NULL, "[%u] Creating the service again failed, error %lu\n", i, GetLastError());
        if (Service)
        {
            ok(DeleteService(Service), "[%u] DeleteService failed, error %lu\n", i, GetLastError());
            CloseServiceHandle(Service);
        }
    }
    CloseServiceHandle(Manager);
}

START_TEST(CreateService)
{
    Test_CreateService();
    Test_CreateFailure();
}
