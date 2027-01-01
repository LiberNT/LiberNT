/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A URL is retrieved by the provider registered for exactly its scheme
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <strsafe.h>

static LONG Calls[2];
static WCHAR Seen[64];

static BOOL Record(LONG Provider, PCWSTR Url)
{
    Calls[Provider]++;
    StringCchCopyW(Seen, ARRAYSIZE(Seen), Url);
    SetLastError(ERROR_CANCELLED);
    return FALSE;
}

static BOOL WINAPI FirstProvider(PCWSTR Url, LPCSTR Oid, DWORD Flags, DWORD Timeout, PCRYPT_BLOB_ARRAY Object,
                                 PFN_FREE_ENCODED_OBJECT_FUNC *Free, void **FreeContext, HCRYPTASYNC Async,
                                 PCRYPT_CREDENTIALS Credentials, PCRYPT_RETRIEVE_AUX_INFO Info)
{
    return Record(0, Url);
}

static BOOL WINAPI SecondProvider(PCWSTR Url, LPCSTR Oid, DWORD Flags, DWORD Timeout, PCRYPT_BLOB_ARRAY Object,
                                  PFN_FREE_ENCODED_OBJECT_FUNC *Free, void **FreeContext, HCRYPTASYNC Async,
                                  PCRYPT_CREDENTIALS Credentials, PCRYPT_RETRIEVE_AUX_INFO Info)
{
    return Record(1, Url);
}

static void CheckProvider(PCWSTR Url, LONG First, LONG Second, DWORD Expected)
{
    void *Object = NULL;
    DWORD Error;
    BOOL Ret;

    Calls[0] = Calls[1] = 0;
    Seen[0] = 0;
    SetLastError(0xdeadbeef);
    Ret = CryptRetrieveObjectByUrlW(Url, CONTEXT_OID_CERTIFICATE, 0, 0, &Object, NULL, NULL, NULL, NULL);
    Error = GetLastError();
    ok(!Ret, "%ls: CryptRetrieveObjectByUrlW succeeded\n", Url);
    ok(Error == Expected, "%ls: error %lu, expected %lu\n", Url, Error, Expected);
    ok(Calls[0] == First && Calls[1] == Second, "%ls: %ld and %ld calls\n", Url, Calls[0], Calls[1]);
    if (First || Second)
        ok(!wcscmp(Seen, Url), "%ls: the provider was given %ls\n", Url, Seen);
}

START_TEST(SchemeProvider)
{
    static const CRYPT_OID_FUNC_ENTRY Entries[] =
    {
        { "lntx", (void *)FirstProvider },
        { "lntxy", (void *)SecondProvider },
        { "fil", (void *)SecondProvider },
    };
    BOOL Ret;

    Ret = CryptInstallOIDFunctionAddress(GetModuleHandleW(NULL), X509_ASN_ENCODING,
                                         SCHEME_OID_RETRIEVE_ENCODED_OBJECTW_FUNC, ARRAYSIZE(Entries), Entries, 0);
    ok(Ret, "CryptInstallOIDFunctionAddress failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    CheckProvider(L"lntx://host/object", 1, 0, ERROR_CANCELLED);
    CheckProvider(L"lntx:object", 1, 0, ERROR_CANCELLED);
    CheckProvider(L"LNTX://host/object", 1, 0, ERROR_CANCELLED);
    CheckProvider(L"lntxy://host/object", 0, 1, ERROR_CANCELLED);
    CheckProvider(L"lntxyz://host/object", 0, 0, ERROR_FILE_NOT_FOUND);
    CheckProvider(L"lnt://host/object", 0, 0, ERROR_FILE_NOT_FOUND);
    CheckProvider(L"lntz://host/object", 0, 0, ERROR_FILE_NOT_FOUND);
    CheckProvider(L"fil://host/object", 0, 1, ERROR_CANCELLED);
    CheckProvider(L"fi://host/object", 0, 0, ERROR_FILE_NOT_FOUND);
}
