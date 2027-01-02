/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The scheme of a URL selects the reader that retrieves it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "dll/win32/cryptnet/cryptnet_main.c"
#include <stdlib.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s\n", Case, __LINE__, #e); } } while (0)

#define SLACK 32

static const char *Case = "";
static unsigned Checks, Failures, Allocations, FileOpens;
static DWORD Error;
static BOOL FailAllocation, FailConversion;
static unsigned Lookups, ProviderCalls;

void WINAPI SetLastError(DWORD Code)
{
    Error = Code;
}

DWORD WINAPI GetLastError(void)
{
    return Error;
}

LPVOID WINAPI CryptMemAlloc(ULONG Size)
{
    char *Block = FailAllocation ? NULL : malloc(Size + SLACK);

    if (!Block)
        return NULL;
    memset(Block, 'z', Size + SLACK);
    Block[Size + SLACK - 1] = 0;
    Allocations++;
    return Block;
}

VOID WINAPI CryptMemFree(LPVOID Block)
{
    if (Block)
        Allocations--;
    free(Block);
}

int WINAPI lstrlenW(LPCWSTR String)
{
    int Length = 0;

    while (String[Length])
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, int Size)
{
    int i;

    for (i = 0; i < Size - 1 && Source[i]; i++)
        Target[i] = Source[i];
    Target[i] = 0;
    return Target;
}

static BOOL IsScheme(const WCHAR *Url, DWORD Length, const char *Name)
{
    DWORD i;

    for (i = 0; i < Length && Name[i]; i++)
    {
        if ((Url[i] | 0x20) != Name[i])
            return FALSE;
    }
    return i == Length && !Name[i];
}

BOOL WINAPI InternetCrackUrlW(LPCWSTR Url, DWORD Size, DWORD Flags, LPURL_COMPONENTSW Components)
{
    DWORD Length = 0;

    while (Url[Length] && Url[Length] != ':')
        Length++;
    if (IsScheme(Url, Length, "file"))
        Components->nScheme = INTERNET_SCHEME_FILE;
    else if (IsScheme(Url, Length, "http"))
        Components->nScheme = INTERNET_SCHEME_HTTP;
    else
        Components->nScheme = INTERNET_SCHEME_UNKNOWN;
    if (Components->dwSchemeLength)
    {
        Components->lpszScheme = (LPWSTR)Url;
        Components->dwSchemeLength = Length;
    }
    if (Components->lpszUrlPath)
    {
        lstrcpynW(Components->lpszUrlPath, Url + Length + 3, Components->dwUrlPathLength);
        Components->dwUrlPathLength = lstrlenW(Components->lpszUrlPath);
    }
    return TRUE;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security,
                          DWORD Creation, DWORD Flags, HANDLE Template)
{
    FileOpens++;
    Error = ERROR_FILE_NOT_FOUND;
    return INVALID_HANDLE_VALUE;
}

int WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWSTR Source, int Length, LPSTR Target, int Size,
                               LPCSTR Default, LPBOOL Used)
{
    int i;

    if (!Target)
        return Length;
    if (FailConversion || Size < Length)
    {
        Error = ERROR_NO_UNICODE_TRANSLATION;
        return 0;
    }
    for (i = 0; i < Length; i++)
        Target[i] = (char)Source[i];
    return Length;
}

static BOOL WINAPI Provider(LPCWSTR Url, LPCSTR Oid, DWORD Flags, DWORD Timeout, PCRYPT_BLOB_ARRAY Object,
                            PFN_FREE_ENCODED_OBJECT_FUNC *Free, void **FreeContext, HCRYPTASYNC Async,
                            PCRYPT_CREDENTIALS Credentials, PCRYPT_RETRIEVE_AUX_INFO Info)
{
    ProviderCalls++;
    Error = ERROR_CANCELLED;
    return FALSE;
}

HCRYPTOIDFUNCSET WINAPI CryptInitOIDFunctionSet(LPCSTR Name, DWORD Flags)
{
    return (HCRYPTOIDFUNCSET)1;
}

BOOL WINAPI CryptGetOIDFunctionAddress(HCRYPTOIDFUNCSET Set, DWORD Encoding, LPCSTR Name, DWORD Flags, void **Function,
                                       HCRYPTOIDFUNCADDR *Handle)
{
    Lookups++;
    if (!strcmp(Name, "lntx"))
    {
        *Function = Provider;
        return TRUE;
    }
    Error = ERROR_FILE_NOT_FOUND;
    return FALSE;
}

static void Retrieve(const WCHAR *Url, DWORD Flags, DWORD Expected, unsigned Opens)
{
    void *Object = NULL;
    BOOL Ret;

    FileOpens = 0;
    Error = 0xdeadbeef;
    Ret = CryptRetrieveObjectByUrlW(Url, CONTEXT_OID_CERTIFICATE, Flags, 0, &Object, NULL, NULL, NULL, NULL);
    CHECK(!Ret);
    CHECK(Error == Expected);
    CHECK(FileOpens == Opens);
    CHECK(Allocations == 0);
}

static void TestFileReader(void)
{
    static const DWORD Refused[] = { 0, CRYPT_AIA_RETRIEVAL, CRYPT_CACHE_ONLY_RETRIEVAL, CRYPT_WIRE_ONLY_RETRIEVAL };
    static const DWORD Permitted[] = { CRYPT_ENABLE_FILE_RETRIEVAL,
                                       CRYPT_ENABLE_FILE_RETRIEVAL | CRYPT_AIA_RETRIEVAL,
                                       CRYPT_ENABLE_FILE_RETRIEVAL | CRYPT_CACHE_ONLY_RETRIEVAL };
    unsigned i;

    Case = "file without permission";
    for (i = 0; i < ARRAYSIZE(Refused); i++)
        Retrieve(L"file://C:\\a.cer", Refused[i], ERROR_NOT_SUPPORTED, 0);

    Case = "file with permission";
    for (i = 0; i < ARRAYSIZE(Permitted); i++)
        Retrieve(L"file://C:\\a.cer", Permitted[i], ERROR_FILE_NOT_FOUND, 1);
}

static void CheckProvider(const WCHAR *Url, DWORD Expected, unsigned Looked, unsigned Called)
{
    Lookups = ProviderCalls = 0;
    Retrieve(Url, 0, Expected, 0);
    CHECK(Lookups == Looked);
    CHECK(ProviderCalls == Called);
}

static void TestProviderName(void)
{
    Case = "the registered scheme";
    CheckProvider(L"lntx://host/a", ERROR_CANCELLED, 1, 1);

    Case = "a longer scheme";
    CheckProvider(L"lntxy://host/a", ERROR_FILE_NOT_FOUND, 1, 0);

    Case = "a shorter scheme";
    CheckProvider(L"lnt://host/a", ERROR_FILE_NOT_FOUND, 1, 0);

    Case = "the name is not converted";
    FailConversion = TRUE;
    CheckProvider(L"lntx://host/a", ERROR_NO_UNICODE_TRANSLATION, 0, 0);
    FailConversion = FALSE;

    Case = "no memory for the name";
    FailAllocation = TRUE;
    CheckProvider(L"lntx://host/a", ERROR_OUTOFMEMORY, 0, 0);
    FailAllocation = FALSE;
}

int main(void)
{
    TestFileReader();
    TestProviderName();

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
