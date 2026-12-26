/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the listing of saved credentials and the names that carry the kind of the credential
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <wincred.h>

#define GENERIC_NAME(Name) L"LegacyGeneric:target=" Name
#define DOMAIN_NAME(Name) L"Domain:target=" Name

static const struct { PCWSTR Name; DWORD Type, Persist; PCWSTR User; } Saved[] =
{
    { L"lnt-enum-both", CRED_TYPE_GENERIC, CRED_PERSIST_LOCAL_MACHINE, L"one" },
    { L"lnt-enum-both", CRED_TYPE_DOMAIN_PASSWORD, CRED_PERSIST_LOCAL_MACHINE, L"D\\two" },
    { L"lnt-enum-session", CRED_TYPE_GENERIC, CRED_PERSIST_SESSION, L"three" },
    { L"lnt-enum-plain", CRED_TYPE_DOMAIN_PASSWORD, CRED_PERSIST_ENTERPRISE, L"four" },
};

static BOOL
Write(PCWSTR Name, DWORD Type, DWORD Persist, PCWSTR User)
{
    CREDENTIALW Credential = { 0 };

    Credential.TargetName = (PWSTR)Name;
    Credential.Type = Type;
    Credential.Persist = Persist;
    Credential.UserName = (PWSTR)User;
    Credential.CredentialBlob = (PBYTE)L"pw";
    Credential.CredentialBlobSize = 2 * sizeof(WCHAR);
    SetLastError(0xdeadbeef);
    return CredWriteW(&Credential, 0);
}

/* Expected is a list of names, each ended by "|", in any order; credentials of others are left out */
#define CheckList(Filter, Flags, Expected) CheckList_(__LINE__, Filter, Flags, Expected)
static void
CheckList_(int Line, PCWSTR Filter, DWORD Flags, PCWSTR Expected)
{
    PCREDENTIALW *Credentials;
    WCHAR Name[128], Left[1024], *Found;
    DWORD Count = 0xdeadbeef, i;

    wcscpy(Left, Expected);
    if (!CredEnumerateW(Filter, Flags, &Count, &Credentials))
    {
        ok_(__FILE__, Line)(FALSE, "Listing failed: %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < Count; i++)
    {
        if (!wcsstr(Credentials[i]->TargetName, L"lnt-enum-"))
            continue;
        _snwprintf(Name, ARRAYSIZE(Name), L"%ls|", Credentials[i]->TargetName);
        Found = wcsstr(Left, Name);
        while (Found && Found != Left && Found[-1] != L'|')
            Found = wcsstr(Found + 1, Name);
        ok_(__FILE__, Line)(Found != NULL, "\"%ls\" is listed\n", Credentials[i]->TargetName);
        if (Found)
            memmove(Found, Found + wcslen(Name), (wcslen(Found + wcslen(Name)) + 1) * sizeof(WCHAR));
    }
    ok_(__FILE__, Line)(!Left[0], "Not listed: %ls\n", Left);
    CredFree(Credentials);
}

#define CheckNoList(Filter, Flags, Error) CheckNoList_(__LINE__, Filter, Flags, Error)
static void
CheckNoList_(int Line, PCWSTR Filter, DWORD Flags, DWORD Error)
{
    PCREDENTIALW *Credentials;
    DWORD Count = 0xdeadbeef;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = CredEnumerateW(Filter, Flags, &Count, &Credentials);
    ok_(__FILE__, Line)(!Ret && GetLastError() == Error, "%d, %lu instead of %lu\n", Ret, GetLastError(), Error);
    if (Ret)
        CredFree(Credentials);
}

#define CheckRead(Name, Type, Expected, User) CheckRead_(__LINE__, Name, Type, Expected, User)
static void
CheckRead_(int Line, PCWSTR Name, DWORD Type, PCWSTR Expected, PCWSTR User)
{
    PCREDENTIALW Credential;

    if (!CredReadW(Name, Type, 0, &Credential))
    {
        ok_(__FILE__, Line)(FALSE, "Reading \"%ls\" failed: %lu\n", Name, GetLastError());
        return;
    }
    ok_(__FILE__, Line)(!wcscmp(Credential->TargetName, Expected), "The name is \"%ls\"\n", Credential->TargetName);
    ok_(__FILE__, Line)(!wcscmp(Credential->UserName, User), "The user is \"%ls\"\n", Credential->UserName);
    CredFree(Credential);
}

static void
TestAnsi(void)
{
    PCREDENTIALA *Credentials;
    DWORD Count, i, Seen = 0;

    if (!CredEnumerateA(NULL, CRED_ENUMERATE_ALL_CREDENTIALS, &Count, &Credentials))
    {
        ok(FALSE, "Listing failed: %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < Count; i++)
    {
        if (!strcmp(Credentials[i]->TargetName, "LegacyGeneric:target=lnt-enum-both"))
            Seen |= 1;
        if (!strcmp(Credentials[i]->TargetName, "Domain:target=lnt-enum-both"))
            Seen |= 2;
    }
    ok(Seen == 3, "Seen: %lx\n", Seen);
    CredFree(Credentials);
}

static void
TestMissing(void)
{
    PCREDENTIALW Credential;
    DWORD Before = 0, After = 0, i;

    ok(!CredReadW(L"lnt-enum-none", CRED_TYPE_GENERIC, 0, &Credential) && GetLastError() == ERROR_NOT_FOUND,
       "Error %lu\n", GetLastError());
    GetProcessHandleCount(GetCurrentProcess(), &Before);
    for (i = 0; i < 100; i++)
        CredReadW(L"lnt-enum-none", CRED_TYPE_GENERIC, 0, &Credential);
    GetProcessHandleCount(GetCurrentProcess(), &After);
    ok(After < Before + 100, "100 misses left %lu handles open\n", After - Before);
}

START_TEST(CredEnumerate)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Saved); i++)
    {
        ok(Write(Saved[i].Name, Saved[i].Type, Saved[i].Persist, Saved[i].User), "%lu: error %lu\n", i, GetLastError());
        ok(GetLastError() == ERROR_SUCCESS, "%lu: error %lu after a credential was saved\n", i, GetLastError());
    }

    CheckList(NULL, 0, L"lnt-enum-both|lnt-enum-both|lnt-enum-session|lnt-enum-plain|");
    CheckList(L"lnt-enum-*", 0, L"lnt-enum-both|lnt-enum-both|lnt-enum-session|lnt-enum-plain|");
    CheckList(L"LNT-ENUM-BOTH", 0, L"lnt-enum-both|lnt-enum-both|");
    CheckList(L"*-enum-session", 0, L"lnt-enum-session|");
    CheckList(NULL, CRED_ENUMERATE_ALL_CREDENTIALS, GENERIC_NAME(L"lnt-enum-both|") DOMAIN_NAME(L"lnt-enum-both|")
              GENERIC_NAME(L"lnt-enum-session|") DOMAIN_NAME(L"lnt-enum-plain|"));
    CheckList(GENERIC_NAME(L"lnt-enum-both"), 0, GENERIC_NAME(L"lnt-enum-both|"));
    CheckList(DOMAIN_NAME(L"lnt-enum-*"), 0, DOMAIN_NAME(L"lnt-enum-both|") DOMAIN_NAME(L"lnt-enum-plain|"));
    CheckNoList(L"lnt-enum-*", CRED_ENUMERATE_ALL_CREDENTIALS, ERROR_INVALID_FLAGS);
    CheckNoList(L"*", CRED_ENUMERATE_ALL_CREDENTIALS, ERROR_INVALID_FLAGS);
    CheckNoList(NULL, 2, ERROR_INVALID_PARAMETER);
    CheckNoList(L"lnt-enum-none", 0, ERROR_NOT_FOUND);
    TestAnsi();

    CheckRead(L"lnt-enum-both", CRED_TYPE_GENERIC, L"lnt-enum-both", L"one");
    CheckRead(GENERIC_NAME(L"lnt-enum-both"), CRED_TYPE_GENERIC, GENERIC_NAME(L"lnt-enum-both"), L"one");
    CheckRead(L"legacygeneric:TARGET=lnt-enum-both", CRED_TYPE_GENERIC, GENERIC_NAME(L"lnt-enum-both"), L"one");
    CheckRead(DOMAIN_NAME(L"lnt-enum-both"), CRED_TYPE_DOMAIN_PASSWORD, DOMAIN_NAME(L"lnt-enum-both"), L"D\\two");

    ok(Write(GENERIC_NAME(L"lnt-enum-named"), CRED_TYPE_GENERIC, CRED_PERSIST_LOCAL_MACHINE, L"five"), "Error %lu\n",
       GetLastError());
    CheckRead(L"lnt-enum-named", CRED_TYPE_GENERIC, L"lnt-enum-named", L"five");
    ok(!Write(DOMAIN_NAME(L"lnt-enum-wrong"), CRED_TYPE_GENERIC, CRED_PERSIST_LOCAL_MACHINE, L"six") &&
       GetLastError() == ERROR_INVALID_PARAMETER, "Error %lu\n", GetLastError());
    ok(CredDeleteW(GENERIC_NAME(L"lnt-enum-named"), CRED_TYPE_GENERIC, 0), "Error %lu\n", GetLastError());
    CheckNoList(L"lnt-enum-named", 0, ERROR_NOT_FOUND);
    ok(!CredDeleteW(GENERIC_NAME(L"lnt-enum-named"), CRED_TYPE_GENERIC, 0) && GetLastError() == ERROR_NOT_FOUND,
       "Error %lu\n", GetLastError());

    TestMissing();
    for (i = 0; i < ARRAYSIZE(Saved); i++)
        ok(CredDeleteW(Saved[i].Name, Saved[i].Type, 0), "%lu: error %lu\n", i, GetLastError());
    CheckNoList(L"lnt-enum-*", 0, ERROR_NOT_FOUND);
}
