/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test credential protection, best-credential lookup, target information and rename
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <wincred.h>

static void
TestProtect(void)
{
    WCHAR Plain[] = L"correct horse battery staple";
    WCHAR Protected[512], Unprotected[64];
    CHAR PlainA[] = "ansi secret", ProtectedA[512], UnprotectedA[64];
    CRED_PROTECTION_TYPE Type, Expected;
    DWORD Size;
    BOOL Ret;

    Size = 0;
    SetLastError(0xdeadbeef);
    Ret = CredProtectW(FALSE, Plain, ARRAYSIZE(Plain), NULL, &Size, NULL);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "size query: %d, %lu\n", Ret, GetLastError());
    ok(Size > ARRAYSIZE(Plain) && Size <= ARRAYSIZE(Protected), "size query: %lu characters\n", Size);

    Size = ARRAYSIZE(Protected);
    Type = (CRED_PROTECTION_TYPE)0xdeadbeef;
    Ret = CredProtectW(FALSE, Plain, ARRAYSIZE(Plain), Protected, &Size, &Type);
    ok(Ret, "CredProtectW failed: %lu\n", GetLastError());
    if (!Ret)
        return;
    ok(Type == CredUserProtection || Type == CredTrustedProtection, "protection type %d\n", Type);
    Expected = Type;
    ok(Size == (DWORD)lstrlenW(Protected) + 1, "size %lu for a %d character string\n", Size, lstrlenW(Protected));
    ok(wcsstr(Protected, L"horse") == NULL, "the protected string contains the plain text\n");

    ok(CredIsProtectedW(Protected, &Type) && Type == Expected, "CredIsProtectedW(protected): %d\n", Type);
    ok(CredIsProtectedW(Plain, &Type) && Type == CredUnprotected, "CredIsProtectedW(plain): %d\n", Type);

    Size = 0;
    SetLastError(0xdeadbeef);
    Ret = CredUnprotectW(FALSE, Protected, lstrlenW(Protected) + 1, NULL, &Size);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size == ARRAYSIZE(Plain),
       "unprotect size query: %d, %lu, %lu\n", Ret, GetLastError(), Size);
    Size = ARRAYSIZE(Unprotected);
    Ret = CredUnprotectW(FALSE, Protected, lstrlenW(Protected) + 1, Unprotected, &Size);
    ok(Ret && !lstrcmpW(Unprotected, Plain) && Size == ARRAYSIZE(Plain), "round trip: %d %ls %lu\n", Ret, Ret ? Unprotected : L"", Size);

    Size = ARRAYSIZE(Unprotected);
    SetLastError(0xdeadbeef);
    Ret = CredUnprotectW(FALSE, Plain, ARRAYSIZE(Plain), Unprotected, &Size);
    ok(Ret && !lstrcmpW(Unprotected, Plain), "unprotecting plain text: %d, %lu\n", Ret, GetLastError());

    Size = ARRAYSIZE(Unprotected);
    SetLastError(0xdeadbeef);
    Ret = CredProtectW(FALSE, Protected, lstrlenW(Protected) + 1, Unprotected, &Size, &Type);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "protecting twice: %d, %lu\n", Ret, GetLastError());

    Size = ARRAYSIZE(ProtectedA);
    Ret = CredProtectA(FALSE, PlainA, sizeof(PlainA), ProtectedA, &Size, &Type);
    ok(Ret && Type == Expected, "CredProtectA: %d, %lu\n", Ret, GetLastError());
    if (Ret)
    {
        ok(CredIsProtectedA(ProtectedA, &Type) && Type == Expected, "CredIsProtectedA: %d\n", Type);
        Size = sizeof(UnprotectedA);
        Ret = CredUnprotectA(FALSE, ProtectedA, lstrlenA(ProtectedA) + 1, UnprotectedA, &Size);
        ok(Ret && !lstrcmpA(UnprotectedA, PlainA) && Size == sizeof(PlainA), "ANSI round trip: %d %s %lu\n", Ret, Ret ? UnprotectedA : "", Size);
    }
}

static BOOL
WriteCredential(DWORD Type, LPWSTR Target, LPWSTR User)
{
    CREDENTIALW Credential = { 0 };
    BYTE Blob[] = { 's', 0, 'e', 0, 'c', 0 };

    Credential.Type = Type;
    Credential.TargetName = Target;
    Credential.UserName = User;
    Credential.CredentialBlob = Blob;
    Credential.CredentialBlobSize = sizeof(Blob);
    Credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&Credential, 0);
}

static void
TestFindBest(void)
{
    WCHAR Exact[] = L"LiberNTBestExact", Wildcard[] = L"*.libernt-best.example", Narrow[] = L"*.inner.libernt-best.example";
    WCHAR User[] = L"LiberNTUser";
    PCREDENTIALW Found;
    BOOL Ret;

    if (!WriteCredential(CRED_TYPE_GENERIC, Exact, User))
    {
        skip("CredWriteW failed: %lu\n", GetLastError());
        return;
    }
    Found = NULL;
    SetLastError(0xdeadbeef);
    Ret = CredFindBestCredentialW(Exact, CRED_TYPE_GENERIC, 0, &Found);
    if (!Ret && GetLastError() == ERROR_INVALID_PARAMETER)
    {
        skip("CredFindBestCredentialW is not available here: %lu\n", GetLastError());
        CredDeleteW(Exact, CRED_TYPE_GENERIC, 0);
        return;
    }
    ok(Ret && Found && !lstrcmpW(Found->TargetName, Exact), "exact generic credential not found: %lu\n", GetLastError());
    if (Found)
        CredFree(Found);
    CredDeleteW(Exact, CRED_TYPE_GENERIC, 0);

    Found = (PCREDENTIALW)0xdeadbeef;
    SetLastError(0xdeadbeef);
    Ret = CredFindBestCredentialW(L"LiberNTBestMissing", CRED_TYPE_GENERIC, 0, &Found);
    ok(!Ret && GetLastError() == ERROR_NOT_FOUND, "missing credential: %d, %lu\n", Ret, GetLastError());

    if (!WriteCredential(CRED_TYPE_DOMAIN_PASSWORD, Wildcard, User))
    {
        skip("writing a wildcard domain credential failed: %lu\n", GetLastError());
        return;
    }
    if (WriteCredential(CRED_TYPE_DOMAIN_PASSWORD, Narrow, User))
    {
        Found = NULL;
        Ret = CredFindBestCredentialW(L"host.inner.libernt-best.example", CRED_TYPE_DOMAIN_PASSWORD, 0, &Found);
        ok(Ret && Found && !lstrcmpW(Found->TargetName, Narrow), "the longest wildcard was not chosen: %d %ls\n", Ret, Found ? Found->TargetName : L"");
        if (Found)
            CredFree(Found);
        CredDeleteW(Narrow, CRED_TYPE_DOMAIN_PASSWORD, 0);
    }
    Found = NULL;
    Ret = CredFindBestCredentialW(L"host.libernt-best.example", CRED_TYPE_DOMAIN_PASSWORD, 0, &Found);
    ok(Ret && Found && !lstrcmpW(Found->TargetName, Wildcard), "wildcard credential not found: %d, %lu\n", Ret, GetLastError());
    if (Found)
        CredFree(Found);
    CredDeleteW(Wildcard, CRED_TYPE_DOMAIN_PASSWORD, 0);
}

static void
TestTargetInfoAndRename(void)
{
    PCREDENTIAL_TARGET_INFORMATIONW Info = (PCREDENTIAL_TARGET_INFORMATIONW)0xdeadbeef;
    CREDENTIAL_TARGET_INFORMATIONW Target = { 0 };
    CREDENTIALW Credential = { 0 };
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = CredGetTargetInfoW(L"LiberNTNoSuchTarget", 0, &Info);
    ok(!Ret && GetLastError() == ERROR_NOT_FOUND, "CredGetTargetInfoW: %d, %lu\n", Ret, GetLastError());

    SetLastError(0xdeadbeef);
    Ret = CredRenameW(L"LiberNTOld", L"LiberNTNew", CRED_TYPE_GENERIC, 0);
    ok(!Ret && GetLastError() == ERROR_NOT_SUPPORTED, "CredRenameW: %d, %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = CredRenameA("LiberNTOld", "LiberNTNew", CRED_TYPE_GENERIC, 0);
    ok(!Ret && GetLastError() == ERROR_NOT_SUPPORTED, "CredRenameA: %d, %lu\n", Ret, GetLastError());

    Credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    Credential.TargetName = L"libernt-domain.example";
    SetLastError(0xdeadbeef);
    Ret = CredWriteDomainCredentialsW(NULL, &Credential, 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "CredWriteDomainCredentialsW(NULL target): %d, %lu\n", Ret, GetLastError());
    Target.TargetName = L"libernt-domain.example";
    SetLastError(0xdeadbeef);
    Ret = CredWriteDomainCredentialsW(&Target, NULL, 0);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "CredWriteDomainCredentialsW(NULL credential): %d, %lu\n", Ret, GetLastError());
}

START_TEST(CredProtect)
{
    TestProtect();
    TestFindBest();
    TestTargetInfoAndRename();
}
