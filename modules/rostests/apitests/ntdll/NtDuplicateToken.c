/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Tests for the NtDuplicateToken API
 * COPYRIGHT:       Copyright 2021 George Bișoc <george.bisoc@reactos.org>
 *                  Copyright 2026 Rivaldo Freitas de Carvalho
 */

#include "precomp.h"
#include <sddl.h>

static
HANDLE
OpenTokenFromProcess(VOID)
{
    BOOL Success;
    HANDLE Token;

    Success = OpenProcessToken(GetCurrentProcess(),
                               TOKEN_READ | TOKEN_ADJUST_PRIVILEGES | TOKEN_ADJUST_GROUPS | TOKEN_DUPLICATE | TOKEN_QUERY,
                               &Token);
    if (!Success)
    {
        skip("OpenProcessToken() has failed to get the process' token (error code: %lu)!\n", GetLastError());
        return NULL;
    }

    return Token;
}

static
VOID
DisablePrivilege(
    _In_ HANDLE Token,
    _In_ LPCWSTR PrivilegeName)
{
    TOKEN_PRIVILEGES TokenPriv;
    LUID PrivLuid;
    BOOL Success;

    Success = LookupPrivilegeValueW(NULL, PrivilegeName, &PrivLuid);
    if (!Success)
    {
        skip("LookupPrivilegeValueW() has failed to locate the privilege value (error code: %lu)!\n", GetLastError());
        return;
    }

    TokenPriv.PrivilegeCount = 1;
    TokenPriv.Privileges[0].Luid = PrivLuid;
    TokenPriv.Privileges[0].Attributes = 0;

    Success = AdjustTokenPrivileges(Token,
                                    FALSE,
                                    &TokenPriv,
                                    0,
                                    NULL,
                                    NULL);
    if (!Success)
    {
        skip("AdjustTokenPrivileges() has failed to adjust privileges of token (error code: %lu)!\n", GetLastError());
        return;
    }
}

static
VOID
DuplicateTokenAsEffective(VOID)
{
    NTSTATUS Status;
    ULONG Size;
    HANDLE TokenHandle;
    HANDLE DuplicatedTokenHandle;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PTOKEN_STATISTICS TokenStats;

    /* Initialize the object attributes for token duplication */
    InitializeObjectAttributes(&ObjectAttributes,
                               NULL,
                               0,
                               NULL,
                               NULL);

    /* Get the token from process and begin the tests */
    TokenHandle = OpenTokenFromProcess();

    /* We give a bogus invalid handle */
    Status = NtDuplicateToken(NULL,
                              0,
                              NULL,
                              TRUE,
                              TokenPrimary,
                              NULL);
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    /*
     * Disable a privilege, the impersonation privilege for example.
     * Why we're doing this is because such privilege is enabled
     * by default and we'd want to know what the kernel does
     * at the moment of removing disabled privileges during making
     * the token effective, with this potential privilege being
     * disabled by ourselves.
     */
    DisablePrivilege(TokenHandle, L"SeImpersonatePrivilege");

    /* Query the total size of the token statistics structure */
    Status = NtQueryInformationToken(TokenHandle, TokenStatistics, NULL, 0, &Size);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
    {
        skip("Failed to query the total size for token statistics structure! (Status -> 0x%lx)\n", Status);
        return;
    }

    /* Total size queried, time to allocate our buffer based on that size */
    TokenStats = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (TokenStats == NULL)
    {
        skip("Failed to allocate our token statistics buffer!\n");
        return;
    }

    /* Time to query our token statistics, prior duplicating the token as effective */
    Status = NtQueryInformationToken(TokenHandle, TokenStatistics, TokenStats, Size, &Size);
    if (!NT_SUCCESS(Status))
    {
        skip("Failed to query the token statistics! (Status -> 0x%lx)\n", Status);
        return;
    }

    trace("Number of privileges of regular token -- %lu\n", TokenStats->PrivilegeCount);
    trace("Number of groups of regular token -- %lu\n", TokenStats->GroupCount);

    /* Duplicate the token as effective only */
    Status = NtDuplicateToken(TokenHandle,
                              0,
                              &ObjectAttributes,
                              TRUE,
                              TokenPrimary,
                              &DuplicatedTokenHandle);
    ok_hex(Status, STATUS_SUCCESS);

    /*
     * Query the token statistics again, but now this time of
     * the duplicated effective token. On this moment this token
     * should have the disabled privileges (including the one we
     * disabled ourselves) removed as well as the disabled groups
     * that the duplicated token includes, whatever that is.
     */
    Status = NtQueryInformationToken(DuplicatedTokenHandle, TokenStatistics, TokenStats, Size, &Size);
    if (!NT_SUCCESS(Status))
    {
        skip("Failed to query the token statistics! (Status -> 0x%lx)\n", Status);
        return;
    }

    trace("Number of privileges of effective only token -- %lu\n", TokenStats->PrivilegeCount);
    trace("Number of groups of effective only token -- %lu\n", TokenStats->GroupCount);

    /*
     * We finished our tests, free the memory
     * block and close the handles now.
     */
    RtlFreeHeap(RtlGetProcessHeap(), 0, TokenStats);
    CloseHandle(TokenHandle),
    CloseHandle(DuplicatedTokenHandle);
}

static const WCHAR DenyPipeName[] = L"\\\\.\\pipe\\NtDuplicateToken_DenyOnly";

typedef struct _DENY_PIPE_CLIENT
{
    HANDLE Token;
    DWORD Flags;
    DWORD Error;
} DENY_PIPE_CLIENT, *PDENY_PIPE_CLIENT;

static
BOOL
FindGroup(
    _In_ HANDLE Token,
    _In_ PSID Group,
    _Out_ PDWORD Attributes)
{
    PTOKEN_GROUPS Groups;
    DWORD Size = 0, i;
    BOOL Found = FALSE;

    *Attributes = 0;
    GetTokenInformation(Token, TokenGroups, NULL, 0, &Size);
    Groups = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Groups == NULL) return FALSE;

    if (GetTokenInformation(Token, TokenGroups, Groups, Size, &Size))
    {
        for (i = 0; i < Groups->GroupCount && !Found; i++)
        {
            if (!EqualSid(Groups->Groups[i].Sid, Group)) continue;
            *Attributes = Groups->Groups[i].Attributes;
            Found = TRUE;
        }
    }

    HeapFree(GetProcessHeap(), 0, Groups);
    return Found;
}

/* The group must still be there for deny only, and its deny ACE must still apply */
static
VOID
CheckDenyOnly(
    _In_ PCSTR Name,
    _In_ HANDLE Token,
    _In_ PSID Users,
    _In_ PSECURITY_DESCRIPTOR Descriptor)
{
    GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    PRIVILEGE_SET Privileges;
    DWORD Size = sizeof(Privileges), Granted = 0, Attributes;
    BOOL Allowed = TRUE, Success;

    Success = FindGroup(Token, Users, &Attributes);
    ok(Success && (Attributes & (SE_GROUP_ENABLED | SE_GROUP_USE_FOR_DENY_ONLY)) == SE_GROUP_USE_FOR_DENY_ONLY,
       "%s: group found %d, attributes 0x%lx\n", Name, Success, Attributes);

    Success = AccessCheck(Descriptor, Token, FILE_READ_DATA, &Mapping, &Privileges, &Size, &Granted, &Allowed);
    ok(Success, "%s: AccessCheck failed with %lu\n", Name, GetLastError());
    ok(Success && !Allowed, "%s: the deny ACE did not apply\n", Name);
}

static
DWORD
WINAPI
DenyPipeClientThread(
    _In_ PVOID Parameter)
{
    PDENY_PIPE_CLIENT Client = Parameter;
    HANDLE Pipe;
    DWORD Bytes;
    CHAR Byte = 'x';

    if (!SetThreadToken(NULL, Client->Token))
    {
        Client->Error = GetLastError();
        return 0;
    }

    Pipe = CreateFileW(DenyPipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, Client->Flags, NULL);
    if (Pipe == INVALID_HANDLE_VALUE)
    {
        Client->Error = GetLastError();
    }
    else
    {
        if (!WriteFile(Pipe, &Byte, 1, &Bytes, NULL)) Client->Error = GetLastError();

        /* Stay connected until the server disconnects */
        ReadFile(Pipe, &Byte, 1, &Bytes, NULL);
        CloseHandle(Pipe);
    }

    RevertToSelf();
    return 0;
}

/* Waits for a pipe request, but not forever: the client may have failed */
static
BOOL
FinishPipeIo(
    _In_ HANDLE Pipe,
    _In_ BOOL Success,
    _Inout_ LPOVERLAPPED Overlapped)
{
    DWORD Error, Bytes;

    if (Success) return TRUE;

    Error = GetLastError();
    if (Error == ERROR_PIPE_CONNECTED) return TRUE;
    if (Error != ERROR_IO_PENDING) return FALSE;

    if (WaitForSingleObject(Overlapped->hEvent, 10000) != WAIT_OBJECT_0) CancelIo(Pipe);
    return GetOverlappedResult(Pipe, Overlapped, &Bytes, TRUE);
}

/* The token a pipe server impersonates comes from a client that holds the deny-only group */
static
VOID
TestDenyOnlyPipe(
    _In_ PCSTR Name,
    _In_ DWORD Flags,
    _In_ HANDLE Token,
    _In_ PSID Users,
    _In_ PSECURITY_DESCRIPTOR Descriptor)
{
    DENY_PIPE_CLIENT Client = { Token, Flags, ERROR_SUCCESS };
    OVERLAPPED Overlapped = { 0 };
    HANDLE Pipe, Thread = NULL, ClientToken = NULL;
    BOOL Success, Opened;
    CHAR Byte;

    Pipe = CreateNamedPipeW(DenyPipeName,
                            PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED,
                            PIPE_TYPE_BYTE | PIPE_WAIT, 1, 512, 512, 0, NULL);
    ok(Pipe != INVALID_HANDLE_VALUE, "%s: CreateNamedPipeW failed with %lu\n", Name, GetLastError());
    if (Pipe == INVALID_HANDLE_VALUE) return;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Overlapped.hEvent != NULL) Thread = CreateThread(NULL, 0, DenyPipeClientThread, &Client, 0, NULL);
    ok(Thread != NULL, "%s: no client thread, error %lu\n", Name, GetLastError());

    if (Thread != NULL)
    {
        Success = FinishPipeIo(Pipe, ConnectNamedPipe(Pipe, &Overlapped), &Overlapped) &&
                  FinishPipeIo(Pipe, ReadFile(Pipe, &Byte, 1, NULL, &Overlapped), &Overlapped);
        ok(Success, "%s: the client did not write, error %lu\n", Name, GetLastError());

        if (Success)
        {
            Success = ImpersonateNamedPipeClient(Pipe);
            Opened = Success && OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &ClientToken);
            RevertToSelf();
            ok(Success, "%s: ImpersonateNamedPipeClient failed\n", Name);
            ok(Opened, "%s: OpenThreadToken failed\n", Name);
            if (Opened)
            {
                CheckDenyOnly(Name, ClientToken, Users, Descriptor);
                CloseHandle(ClientToken);
            }
        }
    }

    DisconnectNamedPipe(Pipe);
    CloseHandle(Pipe);
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        ok(Client.Error == ERROR_SUCCESS, "%s: the client failed with %lu\n", Name, Client.Error);
        CloseHandle(Thread);
    }
    if (Overlapped.hEvent != NULL) CloseHandle(Overlapped.hEvent);
}

static
VOID
TestDenyOnlyCopies(
    _In_ HANDLE Token,
    _In_ PSID Users,
    _In_ PSECURITY_DESCRIPTOR Descriptor)
{
    SECURITY_QUALITY_OF_SERVICE Qos = { sizeof(Qos), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE };
    OBJECT_ATTRIBUTES ObjectAttributes;
    BOOLEAN EffectiveOnly;
    HANDLE Copy;
    NTSTATUS Status;

    CheckDenyOnly("limited token", Token, Users, Descriptor);

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Qos;
    for (EffectiveOnly = FALSE; EffectiveOnly <= TRUE; EffectiveOnly++)
    {
        Status = NtDuplicateToken(Token, TOKEN_QUERY, &ObjectAttributes, EffectiveOnly, TokenImpersonation, &Copy);
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) continue;

        CheckDenyOnly(EffectiveOnly ? "effective-only copy" : "full copy", Copy, Users, Descriptor);
        NtClose(Copy);
    }

    TestDenyOnlyPipe("pipe client, full token",
                     SECURITY_SQOS_PRESENT | SECURITY_IMPERSONATION,
                     Token, Users, Descriptor);
    TestDenyOnlyPipe("pipe client, effective only",
                     SECURITY_SQOS_PRESENT | SECURITY_IMPERSONATION | SECURITY_EFFECTIVE_ONLY,
                     Token, Users, Descriptor);
    TestDenyOnlyPipe("pipe client, no quality of service", 0, Token, Users, Descriptor);
}

/* A group used for deny only is not enabled, but it still takes part in access checks */
static
VOID
DuplicateDenyOnlyGroup(VOID)
{
    BYTE UsersBuffer[SECURITY_MAX_SID_SIZE];
    PSID Users = UsersBuffer;
    DWORD Size = sizeof(UsersBuffer), Attributes;
    SID_AND_ATTRIBUTES Disable = { Users, 0 };
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    HANDLE Process = NULL, Restricted = NULL, Limited = NULL;
    BOOL Success;

    Success = CreateWellKnownSid(WinBuiltinUsersSid, NULL, Users, &Size) &&
              ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:SYG:SYD:(D;;FA;;;BU)(A;;FA;;;WD)",
                                                                   SDDL_REVISION_1, &Descriptor, NULL) &&
              OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &Process);
    ok(Success, "Setup failed with %lu\n", GetLastError());

    if (Success && (!FindGroup(Process, Users, &Attributes) || !(Attributes & SE_GROUP_ENABLED)))
    {
        skip("BUILTIN\\Users is not an enabled group of this process\n");
    }
    else if (Success)
    {
        Success = CreateRestrictedToken(Process, 0, 1, &Disable, 0, NULL, 0, NULL, &Restricted) &&
                  DuplicateTokenEx(Restricted, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_IMPERSONATE, NULL,
                                   SecurityImpersonation, TokenImpersonation, &Limited);
        ok(Success, "No token with a deny-only group, error %lu\n", GetLastError());
        if (Success) TestDenyOnlyCopies(Limited, Users, Descriptor);
    }

    if (Limited != NULL) CloseHandle(Limited);
    if (Restricted != NULL) CloseHandle(Restricted);
    if (Process != NULL) CloseHandle(Process);
    LocalFree(Descriptor);
}

static
void
DuplicateWithBadLevel(VOID)
{
    static const LONG Levels[] = { -1, 0, 3, 4, 0x7FFFFFFF };
    SECURITY_QUALITY_OF_SERVICE Quality = { sizeof(Quality) };
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Process, Token;
    NTSTATUS Status;
    ULONG Index;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Quality;
    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE, &Process);
    ok(Status == STATUS_SUCCESS, "NtOpenProcessToken failed with %lx\n", Status);
    for (Index = 0; Index < RTL_NUMBER_OF(Levels); Index++)
    {
        NTSTATUS Expected = Levels[Index] >= 0 && Levels[Index] <= 3 ? STATUS_SUCCESS : STATUS_BAD_IMPERSONATION_LEVEL;

        Quality.ImpersonationLevel = Levels[Index];
        Status = NtDuplicateToken(Process, TOKEN_QUERY, &Attributes, FALSE, TokenImpersonation, &Token);
        ok(Status == Expected, "Level %ld: %lx\n", Levels[Index], Status);
        if (NT_SUCCESS(Status))
            NtClose(Token);
        Status = NtDuplicateToken(Process, TOKEN_QUERY, &Attributes, FALSE, TokenPrimary, &Token);
        ok(Status == Expected, "Primary, level %ld: %lx\n", Levels[Index], Status);
        if (NT_SUCCESS(Status))
            NtClose(Token);
        Status = NtDuplicateToken((HANDLE)0x1234, TOKEN_QUERY, &Attributes, FALSE, TokenImpersonation, &Token);
        ok(Status == (NT_SUCCESS(Expected) ? STATUS_INVALID_HANDLE : Expected), "Bad handle, level %ld: %lx\n", Levels[Index],
           Status);
    }
    NtClose(Process);
}

START_TEST(NtDuplicateToken)
{
    DuplicateWithBadLevel();
    DuplicateTokenAsEffective();
    DuplicateDenyOnlyGroup();
}
