/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests service control manager handles opened with MAXIMUM_ALLOWED
 */

#include "precomp.h"

/*
 * Calls into the service control manager under a token whose Administrators
 * group is deny-only. MAXIMUM_ALLOWED must resolve to what the caller is
 * entitled to, so a restricted caller must not gain privileged operations
 * through it. Windows 11 is the reference for the exact statuses.
 */
static BOOL ImpersonateRestrictedUser(HANDLE *Token, HANDLE *Restricted)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    PSID AdminsSid = NULL;
    SID_AND_ATTRIBUTES DenyOnly = {0};

    *Token = NULL;
    *Restricted = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, Token))
        return FALSE;
    if (!AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &AdminsSid))
    {
        CloseHandle(*Token);
        *Token = NULL;
        return FALSE;
    }
    DenyOnly.Sid = AdminsSid;
    DenyOnly.Attributes = 0;
    if (!CreateRestrictedToken(*Token, 0, 1, &DenyOnly, 0, NULL, 0, NULL, Restricted))
    {
        FreeSid(AdminsSid);
        CloseHandle(*Token);
        *Token = NULL;
        return FALSE;
    }
    FreeSid(AdminsSid);
    if (!ImpersonateLoggedOnUser(*Restricted))
    {
        CloseHandle(*Restricted);
        CloseHandle(*Token);
        *Restricted = NULL;
        *Token = NULL;
        return FALSE;
    }
    return TRUE;
}

static void TestRestrictedMaximumAllowed(void)
{
    static const WCHAR ProbeName[] = L"MaxAllowedProbeSvc";
    static const WCHAR Probe2Name[] = L"MaxAllowedProbeSvc2";
    SC_HANDLE hAdminScm, hProbe, hUnexpected = NULL;
    SC_HANDLE hService;
    HANDLE Token, Restricted;
    DWORD Error;

    /* install a victim service as administrator first */
    hAdminScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    ok(hAdminScm != NULL, "admin OpenSCManagerW failed, error %lu\n", GetLastError());
    if (!hAdminScm)
    {
        skip("cannot prepare the probe service\n");
        return;
    }
    hProbe = CreateServiceW(hAdminScm, ProbeName, ProbeName,
                              SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                              SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                              L"C:\\Windows\\System32\\svchost.exe",
                              NULL, NULL, NULL, NULL, NULL);
    ok(hProbe != NULL, "installing the probe service failed, error %lu\n", GetLastError());
    if (!hProbe)
    {
        CloseServiceHandle(hAdminScm);
        return;
    }

    if (!ImpersonateRestrictedUser(&Token, &Restricted))
    {
        skip("restricted-token impersonation unavailable\n");
        goto cleanup;
    }

    /* Check generic mapping separately from MAXIMUM_ALLOWED. */
    {
        SC_HANDLE hScm = OpenSCManagerW(NULL, NULL, GENERIC_READ);
        ok(hScm != NULL, "restricted manager GENERIC_READ failed, error %lu\n", GetLastError());
        if (hScm)
        {
            hService = OpenServiceW(hScm, ProbeName, GENERIC_READ);
            ok(hService != NULL, "restricted service GENERIC_READ failed, error %lu\n", GetLastError());
            if (hService)
                CloseServiceHandle(hService);

            hService = OpenServiceW(hScm, ProbeName, GENERIC_WRITE);
            Error = GetLastError();
            ok(!hService && Error == ERROR_ACCESS_DENIED,
               "restricted service GENERIC_WRITE returned %p, error %lu\n", hService, Error);
            if (hService)
                CloseServiceHandle(hService);
            CloseServiceHandle(hScm);
        }

        hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
        Error = GetLastError();
        ok(!hScm && Error == ERROR_ACCESS_DENIED,
           "restricted manager create access returned %p, error %lu\n", hScm, Error);
        if (hScm)
            CloseServiceHandle(hScm);
    }

    /* a restricted caller must not create services through a MAXIMUM_ALLOWED handle */
    {
        SC_HANDLE hScm = OpenSCManagerW(NULL, NULL, MAXIMUM_ALLOWED);
        ok(hScm != NULL, "restricted OpenSCManagerW failed, error %lu\n", GetLastError());
        if (hScm)
        {
            SC_HANDLE hNew = CreateServiceW(hScm, Probe2Name, Probe2Name,
                                            SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                            SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                                            L"C:\\Windows\\System32\\svchost.exe",
                                            NULL, NULL, NULL, NULL, NULL);
            if (hNew)
            {
                ok(FALSE, "restricted MAXIMUM_ALLOWED handle created a service\n");
                hUnexpected = hNew;
            }
            else
            {
                Error = GetLastError();
                ok(Error == ERROR_ACCESS_DENIED,
                   "restricted CreateServiceW error %lu, expected ERROR_ACCESS_DENIED\n", Error);
            }

            /* ... nor delete or reconfigure an existing service through it */
            hService = OpenServiceW(hScm, ProbeName, MAXIMUM_ALLOWED);
            ok(hService != NULL, "restricted OpenServiceW failed, error %lu\n", GetLastError());
            if (hService)
            {
                BOOL Deleted = DeleteService(hService);
                Error = GetLastError();
                ok(!Deleted && Error == ERROR_ACCESS_DENIED,
                   "restricted DeleteService returned %d error %lu, expected failure with ERROR_ACCESS_DENIED\n",
                   Deleted, Error);
                CloseServiceHandle(hService);
            }
            CloseServiceHandle(hScm);
        }
    }

    ok(RevertToSelf(), "RevertToSelf failed, error %lu\n", GetLastError());
    CloseHandle(Restricted);
    CloseHandle(Token);

cleanup:
    /* Only remove services created by this invocation. Deletion walks the
     * notification list after the denied manager open above. */
    if (hUnexpected)
    {
        DeleteService(hUnexpected);
        CloseServiceHandle(hUnexpected);
    }
    ok(DeleteService(hProbe), "deleting the probe service failed, error %lu\n", GetLastError());
    CloseServiceHandle(hProbe);
    CloseServiceHandle(hAdminScm);
}

START_TEST(MaximumAllowedServiceAccess)
{
    static DECLSPEC_ALIGN(8) BYTE Buffer[128 * 1024];
    SERVICE_STATUS_PROCESS Status;
    SC_HANDLE hScm;
    SC_HANDLE hService;
    DWORD BytesNeeded = 0;
    DWORD ServicesReturned = 0;
    DWORD ResumeHandle = 0;
    BOOL Ret;

    /* PsService opens the manager with MAXIMUM_ALLOWED | SC_MANAGER_CONNECT. */
    hScm = OpenSCManagerW(NULL, NULL, MAXIMUM_ALLOWED | SC_MANAGER_CONNECT);
    ok(hScm != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (!hScm)
    {
        skip("No service control manager handle\n");
        return;
    }

    SetLastError(0xdeadbeef);
    Ret = EnumServicesStatusExW(hScm,
                                SC_ENUM_PROCESS_INFO,
                                SERVICE_KERNEL_DRIVER | SERVICE_FILE_SYSTEM_DRIVER |
                                    SERVICE_RECOGNIZER_DRIVER | SERVICE_WIN32,
                                SERVICE_STATE_ALL,
                                Buffer,
                                sizeof(Buffer),
                                &BytesNeeded,
                                &ServicesReturned,
                                &ResumeHandle,
                                NULL);
    ok(Ret, "EnumServicesStatusExW failed, error %lu\n", GetLastError());
    ok(ServicesReturned != 0, "EnumServicesStatusExW returned no services\n");

    hService = OpenServiceW(hScm, L"EventLog", MAXIMUM_ALLOWED);
    ok(hService != NULL, "OpenServiceW failed, error %lu\n", GetLastError());
    if (hService)
    {
        BytesNeeded = 0;
        Ret = QueryServiceStatusEx(hService,
                                   SC_STATUS_PROCESS_INFO,
                                   (LPBYTE)&Status,
                                   sizeof(Status),
                                   &BytesNeeded);
        ok(Ret, "QueryServiceStatusEx failed, error %lu\n", GetLastError());
        CloseServiceHandle(hService);
    }

    CloseServiceHandle(hScm);

    TestRestrictedMaximumAllowed();
}
