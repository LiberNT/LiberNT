/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for directory service binding and syntactical name cracking
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <ntdsapi.h>

#define UNTOUCHED ((PDS_NAME_RESULTW)(ULONG_PTR)0x5555)
#define NO_STRING ((PCWSTR)(ULONG_PTR)1)

typedef struct _CRACK_CASE
{
    DS_NAME_FLAGS Flags;
    DS_NAME_FORMAT Offered;
    DS_NAME_FORMAT Desired;
    PCWSTR Name;
    DWORD Error;
    DWORD Status;
    PCWSTR Domain;
    PCWSTR Result;
} CRACK_CASE;

#define SYN DS_NAME_FLAG_SYNTACTICAL_ONLY
#define FQDN DS_FQDN_1779_NAME
#define CANON DS_CANONICAL_NAME
#define CANONEX DS_CANONICAL_NAME_EX
#define NOMAP DS_NAME_ERROR_NO_SYNTACTICAL_MAPPING

static const CRACK_CASE Cases[] =
{
    { SYN, FQDN, CANON, L"CN=User,OU=Org,DC=example,DC=com", 0, 0, L"example.com", L"example.com/Org/User" },
    { SYN, FQDN, CANONEX, L"CN=User,OU=Org,DC=example,DC=com", 0, 0, L"example.com", L"example.com/Org\nUser" },
    { SYN, CANON, FQDN, L"example.com/Org/User", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, DS_NT4_ACCOUNT_NAME, L"CN=User,OU=Org,DC=example,DC=com", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANON, L"not a dn", 0, NOMAP, L"", L"" },
    { 0, FQDN, CANON, L"CN=User,OU=Org,DC=example,DC=com", ERROR_INVALID_PARAMETER, 0, NO_STRING, NO_STRING },
    { SYN, FQDN, CANON, L"CN=User,OU=Org", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANONEX, L"CN=User,OU=Org", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"DC=example,DC=com", 0, 0, L"example.com", L"example.com/" },
    { SYN, FQDN, CANONEX, L"DC=example,DC=com", 0, 0, L"example.com", L"example.com\n" },
    { SYN, FQDN, CANON, L"cn=User, ou=Org, dc=example, dc=com", 0, 0, L"example.com", L"example.com/Org/User" },
    { SYN, FQDN, CANONEX, L"cn=User, ou=Org, dc=example, dc=com", 0, 0, L"example.com", L"example.com/Org\nUser" },
    { SYN, FQDN, CANON, L"CN=Last\\, First,OU=Org,DC=example,DC=com", 0, 0, L"example.com",
      L"example.com/Org/Last, First" },
    { SYN, FQDN, CANONEX, L"CN=Last\\, First,OU=Org,DC=example,DC=com", 0, 0, L"example.com",
      L"example.com/Org\nLast, First" },
    { SYN, FQDN, CANON, L"CN=A/B,OU=Org,DC=example,DC=com", 0, 0, L"example.com", L"example.com/Org/A\\/B" },
    { SYN, FQDN, CANONEX, L"CN=A/B,OU=Org,DC=example,DC=com", 0, 0, L"example.com", L"example.com/Org\nA\\/B" },
    { SYN, FQDN, CANON, L"CN=User,DC=example", 0, 0, L"example", L"example/User" },
    { SYN, FQDN, CANONEX, L"CN=User,DC=example", 0, 0, L"example", L"example\nUser" },
    { SYN, FQDN, CANON, L"OU=Org,DC=sub,DC=example,DC=com", 0, 0, L"sub.example.com", L"sub.example.com/Org" },
    { SYN, FQDN, CANONEX, L"OU=Org,DC=sub,DC=example,DC=com", 0, 0, L"sub.example.com", L"sub.example.com\nOrg" },
    { SYN, FQDN, CANON, L"CN=User,O=Org,C=US,DC=example,DC=com", 0, 0, L"example.com", L"example.com/US/Org/User" },
    { SYN, FQDN, CANONEX, L"CN=User,O=Org,C=US,DC=example,DC=com", 0, 0, L"example.com",
      L"example.com/US/Org\nUser" },
    { SYN, FQDN, CANON, L"CN=User,OU=Org,DC=example,DC=com,", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANONEX, L"CN=User,OU=Org,DC=example,DC=com,", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANON, L"", ERROR_INVALID_PARAMETER, 0, NULL, NULL },
    { SYN, FQDN, CANON, L"CN=User", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"DC=com", 0, 0, L"com", L"com/" },
    { SYN, FQDN, CANONEX, L"DC=com", 0, 0, L"com", L"com\n" },
    { SYN, FQDN, CANON, L"CN=Us\\2Cer,DC=example,DC=com", 0, 0, L"example.com", L"example.com/Us,er" },
    { SYN, FQDN, CANON, L"CN=\"Quoted, Name\",DC=example,DC=com", 0, 0, L"example.com", L"example.com/Quoted, Name" },
    { SYN, FQDN, CANONEX, L"CN=\"Quoted, Name\",DC=example,DC=com", 0, 0, L"example.com",
      L"example.com\nQuoted, Name" },
    { SYN, FQDN, CANON, L"CN=User,OU=Org,DC=example,DC=com,CN=Tail", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=a\\\\b,DC=example,DC=com", 0, 0, L"example.com", L"example.com/a\\\\b" },
    { SYN, FQDN, CANONEX, L"CN=a\\\\b,DC=example,DC=com", 0, 0, L"example.com", L"example.com\na\\\\b" },
    { SYN, FQDN, CANON, L"CN=User ,DC=example,DC=com", 0, 0, L"example.com", L"example.com/User" },
    { SYN, CANON, CANON, L"example.com/Org/User", 0, NOMAP, L"", L"" },
    { SYN, FQDN, FQDN, L"CN=User,DC=example,DC=com", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANON, L"junk,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=A,,DC=com", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANON, L"CN=A,DC=x,OU=B,DC=com", 0, 0, L"com", L"com/B/x/A" },
    { SYN, FQDN, CANON, L"=x,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=A,DC=,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=A;DC=com", 0, 0, L"com", L"com/A" },
    { SYN, FQDN, CANON, L"CN=A+SN=B,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=A,DC=Example,DC=COM", 0, 0, L"Example.COM", L"Example.COM/A" },
    { SYN, FQDN, CANON, L" CN=A,DC=com", 0, 0, L"com", L"com/A" },
    { SYN, FQDN, CANON, L"CN = A,DC=com", 0, 0, L"com", L"com/A" },
    { SYN, FQDN, CANON, L"CN=A,DC = com", 0, 0, L"com", L"com/A" },
    { SYN, FQDN, CANON, L"CN=A,DC=com ", 0, 0, L"com", L"com/A" },
    { SYN, FQDN, CANON, L"CN=A,DC=co m", 0, 0, L"co m", L"co m/A" },
    { SYN, FQDN, CANON, L"CN=A,DC=x.y", 0, 0, L"x.y", L"x.y/A" },
    { SYN, FQDN, CANON, L"CN=A,DC=\\com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=A\\,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"CN=#0403,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"1.2.3=A,DC=com", 0, 0, L"com", L"com/A" },
    { SYN, FQDN, CANON, L"CN=A\",DC=com", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANON, L"CN=A,DC=com\\", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, CANON, L"CN=A,O=B,DC=com,DC=org", 0, 0, L"com.org", L"com.org/B/A" },
    { SYN, FQDN, CANON, L"CN=A\\zz,DC=com", 0, NOMAP, L"", L"" },
    { SYN, FQDN, CANON, L"cn=A,Dc=b,dC=c", 0, 0, L"b.c", L"b.c/A" },
    { SYN, FQDN, CANON, L"CN=\\C3\\A9,DC=com", 0, 0, L"com", L"com/\x00c3\x00a9" },
    { SYN, FQDN, CANON, L"CN=A\\0D,DC=com", 0, 0, L"com", L"com/A\r" },
    { SYN, DS_NT4_ACCOUNT_NAME, CANON, L"CN=User,DC=example,DC=com", 0, 0, L"example.com", L"example.com/User" },
    { SYN, DS_UNKNOWN_NAME, CANONEX, L"CN=User,DC=example,DC=com", 0, 0, L"example.com", L"example.com\nUser" },
    { SYN, CANON, CANONEX, L"CN=User,DC=example,DC=com", 0, 0, L"example.com", L"example.com\nUser" },
    { SYN, 0x7fff, CANON, L"CN=User,DC=example,DC=com", 0, 0, L"example.com", L"example.com/User" },
    { SYN, FQDN, DS_SERVICE_PRINCIPAL_NAME, L"CN=User,DC=a,DC=b", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, DS_DISPLAY_NAME, L"CN=User,DC=a,DC=b", 0, NOMAP, NULL, NULL },
    { SYN | DS_NAME_FLAG_GCVERIFY, FQDN, CANON, L"CN=User,DC=a,DC=b", ERROR_INVALID_PARAMETER, 0, NO_STRING,
      NO_STRING },
    { SYN | 0x1000, FQDN, CANON, L"CN=User,DC=a,DC=b", 0, 0, L"a.b", L"a.b/User" },
    { DS_NAME_FLAG_EVAL_AT_DC, FQDN, CANON, L"CN=User,DC=a,DC=b", ERROR_INVALID_PARAMETER, 0, NO_STRING,
      NO_STRING },
    { SYN | DS_NAME_FLAG_EVAL_AT_DC, FQDN, CANON, L"CN=User,DC=a,DC=b", ERROR_INVALID_PARAMETER, 0, NO_STRING,
      NO_STRING },
    { SYN, FQDN, 0x7fff, L"CN=User,DC=example,DC=com", 0, NOMAP, NULL, NULL },
    { SYN, FQDN, DS_USER_PRINCIPAL_NAME, L"CN=User,DC=example,DC=com", 0, NOMAP, NULL, NULL },
};

static
VOID
CheckString(
    _In_ ULONG Index,
    _In_ PCSTR What,
    _In_opt_ PCWSTR Actual,
    _In_opt_ PCWSTR Expected)
{
    if (Expected == NULL)
        ok(Actual == NULL, "case %lu: %s %ls\n", Index, What, Actual);
    else
        ok(Actual != NULL && !wcscmp(Actual, Expected), "case %lu: %s [%ls], expected [%ls]\n", Index, What,
           Actual ? Actual : L"(null)", Expected);
}

static
VOID
TestCrackNames(VOID)
{
    PDS_NAME_RESULTW Result;
    PDS_NAME_RESULTA ResultA = (PDS_NAME_RESULTA)(ULONG_PTR)0x5555;
    PCWSTR Two[2] = { L"CN=One,DC=a,DC=b", L"bad" };
    PCSTR NameA = "CN=User,OU=Org,DC=example,DC=com";
    PCWSTR Name;
    DWORD Error;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Result = UNTOUCHED;
        Name = Cases[Index].Name;
        Error = DsCrackNamesW(NULL, Cases[Index].Flags, Cases[Index].Offered, Cases[Index].Desired, 1, &Name, &Result);
        ok(Error == Cases[Index].Error, "case %lu: error %lu\n", Index, Error);
        if (Error != ERROR_SUCCESS)
        {
            ok(Result == (Cases[Index].Domain == NO_STRING ? UNTOUCHED : NULL), "case %lu: result %p\n", Index,
               Result);
            continue;
        }
        ok(Result != NULL && Result != UNTOUCHED, "case %lu: result %p\n", Index, Result);
        if (Result == NULL || Result == UNTOUCHED)
            continue;
        ok(Result->cItems == 1, "case %lu: count %lu\n", Index, Result->cItems);
        ok(Result->rItems[0].status == Cases[Index].Status, "case %lu: status %lu\n", Index, Result->rItems[0].status);
        CheckString(Index, "domain", Result->rItems[0].pDomain, Cases[Index].Domain);
        CheckString(Index, "name", Result->rItems[0].pName, Cases[Index].Result);
        DsFreeNameResultW(Result);
    }

    Result = UNTOUCHED;
    Error = DsCrackNamesW(NULL, SYN, FQDN, CANON, 2, Two, &Result);
    ok(Error == ERROR_SUCCESS, "two names: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(Result->cItems == 2, "two names: count %lu\n", Result->cItems);
        ok(Result->rItems[0].status == 0, "two names: status %lu\n", Result->rItems[0].status);
        CheckString(0, "first", Result->rItems[0].pName, L"a.b/One");
        ok(Result->rItems[1].status == NOMAP, "two names: status %lu\n", Result->rItems[1].status);
        CheckString(1, "second", Result->rItems[1].pName, L"");
        DsFreeNameResultW(Result);
    }
    Result = UNTOUCHED;
    Error = DsCrackNamesW(NULL, SYN, FQDN, CANON, 0, Two, &Result);
    ok(Error == ERROR_INVALID_PARAMETER, "no name: %lu\n", Error);
    ok(Result == UNTOUCHED, "no name: %p\n", Result);
    Error = DsCrackNamesW(NULL, SYN, FQDN, CANON, 1, NULL, &Result);
    ok(Error == ERROR_INVALID_PARAMETER, "no names: %lu\n", Error);
    ok(Result == UNTOUCHED, "no names: %p\n", Result);
    Error = DsCrackNamesW(NULL, SYN, FQDN, CANON, 1, Two, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "no result: %lu\n", Error);
    Two[1] = NULL;
    Error = DsCrackNamesW(NULL, SYN, FQDN, CANON, 2, Two, &Result);
    ok(Error == ERROR_INVALID_PARAMETER, "null name: %lu\n", Error);
    ok(Result == NULL, "null name: %p\n", Result);
    Error = DsCrackNamesW((HANDLE)(ULONG_PTR)0x1234, SYN, FQDN, CANON, 1, Two, &Result);
    ok(Error == ERROR_SUCCESS, "with a handle: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        CheckString(0, "with a handle", Result->rItems[0].pName, L"a.b/One");
        DsFreeNameResultW(Result);
    }

    Error = DsCrackNamesA(NULL, SYN, FQDN, CANONEX, 1, &NameA, &ResultA);
    ok(Error == ERROR_SUCCESS, "ANSI: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(ResultA->cItems == 1, "ANSI: count %lu\n", ResultA->cItems);
        ok(ResultA->rItems[0].status == 0, "ANSI: status %lu\n", ResultA->rItems[0].status);
        ok(ResultA->rItems[0].pDomain && !strcmp(ResultA->rItems[0].pDomain, "example.com"), "ANSI: domain %s\n",
           ResultA->rItems[0].pDomain);
        ok(ResultA->rItems[0].pName && !strcmp(ResultA->rItems[0].pName, "example.com/Org\nUser"), "ANSI: name %s\n",
           ResultA->rItems[0].pName);
        DsFreeNameResultA(ResultA);
    }

    DsFreeNameResultW(NULL);
    DsFreeNameResultA(NULL);
}

START_TEST(DsBind)
{
    HANDLE Handle;
    DWORD Error;

    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindW(NULL, NULL, &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN, "DsBindW: %lu\n", Error);
    ok(Handle == NULL, "DsBindW: %p\n", Handle);
    if (Error == ERROR_SUCCESS)
        DsUnBindW(&Handle);
    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindA(NULL, NULL, &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN, "DsBindA: %lu\n", Error);
    ok(Handle == NULL, "DsBindA: %p\n", Handle);
    if (Error == ERROR_SUCCESS)
        DsUnBindA(&Handle);
    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindW(NULL, L"example.invalid", &Handle);
    ok(Error == ERROR_NO_SUCH_DOMAIN, "DsBindW with a domain: %lu\n", Error);
    ok(Handle == NULL, "DsBindW with a domain: %p\n", Handle);
    Handle = (HANDLE)(ULONG_PTR)0x5555;
    Error = DsBindW(L"nosuchdc.invalid", NULL, &Handle);
    ok(Error == RPC_S_SERVER_UNAVAILABLE, "DsBindW with a controller: %lu\n", Error);
    ok(Handle == NULL, "DsBindW with a controller: %p\n", Handle);

    Error = DsUnBindW(NULL);
    ok(Error == ERROR_SUCCESS, "DsUnBindW: %lu\n", Error);
    Error = DsUnBindA(NULL);
    ok(Error == ERROR_SUCCESS, "DsUnBindA: %lu\n", Error);
    Handle = NULL;
    Error = DsUnBindW(&Handle);
    ok(Error == ERROR_SUCCESS, "DsUnBindW without a handle: %lu\n", Error);
    ok(Handle == NULL, "DsUnBindW without a handle: %p\n", Handle);
    Handle = NULL;
    Error = DsUnBindA(&Handle);
    ok(Error == ERROR_SUCCESS, "DsUnBindA without a handle: %lu\n", Error);
    ok(Handle == NULL, "DsUnBindA without a handle: %p\n", Handle);

    TestCrackNames();
}
