/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests service control manager handles opened with MAXIMUM_ALLOWED
 */

#include "precomp.h"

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
}
