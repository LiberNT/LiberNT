/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the sechost exports shared with advapi32 and LookupAccountNameLocal
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <pseh/pseh2.h>
#include <ntsecapi.h>

#ifndef SECRET_ALL_ACCESS
#define SECRET_SET_VALUE   0x00000001L
#define SECRET_QUERY_VALUE 0x00000002L
#define SECRET_ALL_ACCESS  (STANDARD_RIGHTS_REQUIRED | SECRET_SET_VALUE | SECRET_QUERY_VALUE)
#endif

typedef BOOL (WINAPI *PFN_LOOKUP_LOCAL_W)(LPCWSTR, PSID, LPDWORD, LPWSTR, LPDWORD, PSID_NAME_USE);
typedef BOOL (WINAPI *PFN_LOOKUP_LOCAL_A)(LPCSTR, PSID, LPDWORD, LPSTR, LPDWORD, PSID_NAME_USE);
typedef NTSTATUS (WINAPI *PFN_CREATE_SECRET)(LSA_HANDLE, PLSA_UNICODE_STRING, ACCESS_MASK, PLSA_HANDLE);
typedef NTSTATUS (WINAPI *PFN_OPEN_SECRET)(LSA_HANDLE, PLSA_UNICODE_STRING, ACCESS_MASK, PLSA_HANDLE);
typedef NTSTATUS (WINAPI *PFN_QUERY_SECRET)(LSA_HANDLE, PLSA_UNICODE_STRING *, PLARGE_INTEGER, PLSA_UNICODE_STRING *, PLARGE_INTEGER);
typedef NTSTATUS (WINAPI *PFN_DELETE)(LSA_HANDLE);

static void
TestSameFunction(HMODULE Sechost, HMODULE Advapi, const char *Name)
{
    FARPROC FromSechost = GetProcAddress(Sechost, Name);
    FARPROC FromAdvapi = GetProcAddress(Advapi, Name);

    ok(FromSechost != NULL, "sechost does not export %s\n", Name);
    ok(FromSechost == FromAdvapi, "%s: sechost %p, advapi32 %p\n", Name, FromSechost, FromAdvapi);
}

static void
TestBothExport(HMODULE Sechost, HMODULE Advapi, const char *Name)
{
    ok(GetProcAddress(Sechost, Name) != NULL, "sechost does not export %s\n", Name);
    ok(GetProcAddress(Advapi, Name) != NULL, "advapi32 does not export %s\n", Name);
}

static void
TestLookupLocal(HMODULE Sechost)
{
    PFN_LOOKUP_LOCAL_W pLookupW = (PFN_LOOKUP_LOCAL_W)GetProcAddress(Sechost, "LookupAccountNameLocalW");
    PFN_LOOKUP_LOCAL_A pLookupA = (PFN_LOOKUP_LOCAL_A)GetProcAddress(Sechost, "LookupAccountNameLocalA");
    BYTE Expected[SECURITY_MAX_SID_SIZE], Sid[SECURITY_MAX_SID_SIZE];
    DWORD ExpectedSize = sizeof(Expected), SidSize, DomainSize;
    WCHAR Domain[64];
    CHAR DomainA[64];
    SID_NAME_USE Use;
    BOOL Ret;

    if (!pLookupW || !pLookupA)
        return;
    CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Expected, &ExpectedSize);

    SidSize = 0;
    DomainSize = 0;
    SetLastError(0xdeadbeef);
    Ret = pLookupW(L"Administrators", NULL, &SidSize, NULL, &DomainSize, &Use);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "size query: %d, %lu\n", Ret, GetLastError());
    ok(SidSize == ExpectedSize, "size query: SID size %lu, expected %lu\n", SidSize, ExpectedSize);
    ok(DomainSize > 1, "size query: domain size %lu\n", DomainSize);

    SidSize = sizeof(Sid);
    DomainSize = ARRAYSIZE(Domain);
    Ret = pLookupW(L"Administrators", Sid, &SidSize, Domain, &DomainSize, &Use);
    ok(Ret, "LookupAccountNameLocalW failed: %lu\n", GetLastError());
    ok(Ret && EqualSid(Sid, Expected), "the Administrators SID differs\n");
    ok(Use == SidTypeAlias, "use %d\n", Use);
    ok(DomainSize == (DWORD)lstrlenW(Domain), "domain length %lu for %ls\n", DomainSize, Domain);

    SidSize = sizeof(Sid);
    DomainSize = ARRAYSIZE(DomainA);
    Ret = pLookupA("Administrators", Sid, &SidSize, DomainA, &DomainSize, &Use);
    ok(Ret && EqualSid(Sid, Expected), "LookupAccountNameLocalA: %d, %lu\n", Ret, GetLastError());

    SidSize = sizeof(Sid);
    DomainSize = ARRAYSIZE(Domain);
    SetLastError(0xdeadbeef);
    Ret = pLookupW(L"LiberNTNoSuchAccount", Sid, &SidSize, Domain, &DomainSize, &Use);
    ok(!Ret && GetLastError() == ERROR_NONE_MAPPED, "unknown account: %d, %lu\n", Ret, GetLastError());
}

static void
InitLsaString(PLSA_UNICODE_STRING String, PWSTR Text)
{
    String->Buffer = Text;
    String->Length = (USHORT)(lstrlenW(Text) * sizeof(WCHAR));
    String->MaximumLength = String->Length + sizeof(WCHAR);
}

static void
TestSecret(HMODULE Sechost)
{
    PFN_CREATE_SECRET pCreate = (PFN_CREATE_SECRET)GetProcAddress(Sechost, "LsaCreateSecret");
    PFN_OPEN_SECRET pOpen = (PFN_OPEN_SECRET)GetProcAddress(Sechost, "LsaOpenSecret");
    PFN_QUERY_SECRET pQuery = (PFN_QUERY_SECRET)GetProcAddress(Sechost, "LsaQuerySecret");
    PFN_DELETE pDelete = (PFN_DELETE)GetProcAddress(Sechost, "LsaDelete");
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };
    WCHAR NameText[] = L"L$LiberNTSechostTest", ValueText[] = L"secret value";
    static const BYTE BlobBytes[] = { 0x00, 0xff, 0x7f };
    LSA_UNICODE_STRING Name, Value, Blob, *Current = NULL, *Old = NULL;
    LSA_HANDLE Policy, Secret;
    NTSTATUS Status;

    if (!pCreate || !pOpen || !pQuery || !pDelete)
        return;
    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_CREATE_SECRET, &Policy);
    if (Status != STATUS_SUCCESS)
    {
        skip("LsaOpenPolicy(POLICY_CREATE_SECRET) failed: 0x%lx\n", Status);
        return;
    }
    InitLsaString(&Name, NameText);
    InitLsaString(&Value, ValueText);

    if (pOpen(Policy, &Name, DELETE, &Secret) == STATUS_SUCCESS)
        pDelete(Secret);

    Status = pCreate(Policy, &Name, SECRET_ALL_ACCESS, &Secret);
    ok(Status == STATUS_SUCCESS, "LsaCreateSecret returned 0x%lx\n", Status);
    if (Status == STATUS_SUCCESS)
    {
        ok(LsaSetSecret(Secret, &Value, NULL) == STATUS_SUCCESS, "LsaSetSecret failed\n");
        Status = pQuery(Secret, &Current, NULL, NULL, NULL);
        ok(Status == STATUS_SUCCESS, "LsaQuerySecret returned 0x%lx\n", Status);
        ok(Current && Current->Length == Value.Length && !memcmp(Current->Buffer, ValueText, Value.Length),
           "the secret value did not round-trip\n");
        if (Current)
            LsaFreeMemory(Current);
        Current = NULL;
        Blob.Buffer = (PWSTR)BlobBytes;
        Blob.Length = Blob.MaximumLength = sizeof(BlobBytes);
        ok(LsaSetSecret(Secret, &Blob, NULL) == STATUS_SUCCESS, "LsaSetSecret of a binary value failed\n");
        Status = pQuery(Secret, &Current, NULL, &Old, NULL);
        ok(Status == STATUS_SUCCESS, "LsaQuerySecret of a binary value returned 0x%lx\n", Status);
        ok(Current && Current->Length == sizeof(BlobBytes) && !memcmp(Current->Buffer, BlobBytes, sizeof(BlobBytes)),
           "the binary value did not round-trip: length %u\n", Current ? Current->Length : 0);
        ok(Old && Old->Length == Value.Length && !memcmp(Old->Buffer, ValueText, Value.Length),
           "the replaced value did not become the old value: length %u\n", Old ? Old->Length : 0xffff);
        if (Current)
            LsaFreeMemory(Current);
        if (Old)
            LsaFreeMemory(Old);
        Status = pDelete(Secret);
        ok(Status == STATUS_SUCCESS, "LsaDelete returned 0x%lx\n", Status);
        Status = pOpen(Policy, &Name, SECRET_QUERY_VALUE, &Secret);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "opening the deleted secret returned 0x%lx\n", Status);
        if (Status == STATUS_SUCCESS)
            LsaClose(Secret);
    }
    LsaClose(Policy);
}

#define EXCEPTION_STUB_ENTRY 0x80000100

typedef DWORD (WINAPI *FN_I_QueryTagInformation)(PVOID, ULONG, PVOID);
typedef NTSTATUS (WINAPI *FN_LsaLookupUserAccountType)(PSID, PULONG);

static void
TestNoStubs(HMODULE Sechost)
{
    FN_LsaLookupUserAccountType pLsaLookupUserAccountType;
    FN_I_QueryTagInformation pI_QueryTagInformation;
    BYTE UserBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    DWORD Code, Error, Length;
    ULONG AccountType = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Token;

    pI_QueryTagInformation = (FN_I_QueryTagInformation)GetProcAddress(Sechost, "I_QueryTagInformation");
    ok(pI_QueryTagInformation != NULL, "I_QueryTagInformation is not exported\n");
    if (pI_QueryTagInformation)
    {
        Code = 0;
        Error = ERROR_SUCCESS;
        _SEH2_TRY
        {
            Error = pI_QueryTagInformation(NULL, 1, NULL);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Code = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok_hex(Code, 0);
        ok(Error != ERROR_SUCCESS, "I_QueryTagInformation accepted a NULL query\n");
    }

    pLsaLookupUserAccountType = (FN_LsaLookupUserAccountType)GetProcAddress(Sechost, "LsaLookupUserAccountType");
    if (pLsaLookupUserAccountType &&
        OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        ok(GetTokenInformation(Token, TokenUser, User, sizeof(UserBuffer), &Length),
           "TokenUser query failed: %lu\n", GetLastError());
        CloseHandle(Token);

        Code = 0;
        _SEH2_TRY
        {
            Status = pLsaLookupUserAccountType(User->User.Sid, &AccountType);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Code = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok(Code != EXCEPTION_STUB_ENTRY, "LsaLookupUserAccountType is an unimplemented stub\n");
        trace("LsaLookupUserAccountType: exception 0x%lx, status 0x%lx, type %lu\n", Code, Status, AccountType);
    }
    else
    {
        trace("LsaLookupUserAccountType is not exported\n");
    }
}

START_TEST(SechostExports)
{
    static const char *Both[] =
    {
        "LsaCreateSecret", "LsaDelete", "LsaOpenSecret", "LsaQuerySecret",
    };
    HMODULE Sechost = LoadLibraryW(L"sechost.dll");
    HMODULE Advapi = GetModuleHandleW(L"advapi32.dll");
    ULONG Index;

    ok(Sechost != NULL, "sechost.dll did not load\n");
    if (!Sechost)
        return;
    for (Index = 0; Index < ARRAYSIZE(Both); Index++)
        TestBothExport(Sechost, Advapi, Both[Index]);
    TestSameFunction(Sechost, Advapi, "I_QueryTagInformation");
    ok(GetProcAddress(Sechost, "LookupAccountNameLocalA") != NULL, "sechost does not export LookupAccountNameLocalA\n");
    ok(GetProcAddress(Sechost, "LookupAccountNameLocalW") != NULL, "sechost does not export LookupAccountNameLocalW\n");
    TestLookupLocal(Sechost);
    TestSecret(Sechost);
    TestNoStubs(Sechost);
}
