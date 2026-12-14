#include <apitest.h>
#include <authz.h>

static BOOL
QueryAuditPrivilege(BOOL *Enabled)
{
    TOKEN_PRIVILEGES *Privileges;
    LUID AuditLuid;
    HANDLE Token;
    DWORD Size = 0;
    DWORD i;
    BOOL Result = FALSE;

    *Enabled = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;

    if (!LookupPrivilegeValueW(NULL, L"SeAuditPrivilege", &AuditLuid))
    {
        CloseHandle(Token);
        return FALSE;
    }

    if (GetTokenInformation(Token, TokenPrivileges, NULL, 0, &Size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !Size)
    {
        CloseHandle(Token);
        return FALSE;
    }
    Privileges = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Privileges == NULL)
    {
        CloseHandle(Token);
        return FALSE;
    }

    if (GetTokenInformation(Token, TokenPrivileges, Privileges, Size, &Size))
    {
        Result = TRUE;
        for (i = 0; i < Privileges->PrivilegeCount; i++)
        {
            if (Privileges->Privileges[i].Luid.LowPart == AuditLuid.LowPart &&
                Privileges->Privileges[i].Luid.HighPart == AuditLuid.HighPart)
            {
                *Enabled = (Privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED) != 0;
                break;
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, Privileges);
    CloseHandle(Token);
    return Result;
}

START_TEST(ResourceManager)
{
    AUTHZ_RESOURCE_MANAGER_HANDLE Manager = NULL;
    BOOL AuditEnabled;
    DWORD Error;
    BOOL Success;

    Manager = NULL;
    Success = AuthzInitializeResourceManager(AUTHZ_RM_FLAG_NO_AUDIT,
                                             NULL,
                                             NULL,
                                             NULL,
                                             L"apitest",
                                             &Manager);
    ok(Success, "AuthzInitializeResourceManager(NO_AUDIT) failed, gle=%lu\n", GetLastError());
    ok(Manager != NULL, "NO_AUDIT returned no resource manager handle\n");
    if (Manager)
        ok(AuthzFreeResourceManager(Manager), "AuthzFreeResourceManager failed\n");

    if (!QueryAuditPrivilege(&AuditEnabled))
    {
        skip("Cannot determine the audit privilege state\n");
        return;
    }

    Manager = NULL;
    SetLastError(ERROR_SUCCESS);
    Success = AuthzInitializeResourceManager(0,
                                             NULL,
                                             NULL,
                                             NULL,
                                             L"apitest",
                                             &Manager);
    Error = GetLastError();
    if (AuditEnabled)
    {
        ok(Success, "AuthzInitializeResourceManager(0) failed with SeAuditPrivilege enabled, gle=%lu\n", GetLastError());
        ok(Manager != NULL, "auditing initialization returned no resource manager handle\n");
        if (Manager)
            ok(AuthzFreeResourceManager(Manager), "AuthzFreeResourceManager failed\n");
    }
    else
    {
        ok(!Success, "AuthzInitializeResourceManager(0) succeeded without SeAuditPrivilege enabled\n");
        ok(Manager == NULL, "failed auditing initialization returned a handle\n");
        ok(Error == ERROR_PRIVILEGE_NOT_HELD,
           "expected ERROR_PRIVILEGE_NOT_HELD, got gle=%lu\n", Error);
    }
}
