/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the CNG configuration functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <bcrypt.h>

NTSTATUS WINAPI BCryptAddContextFunctionProvider(ULONG dwTable, LPCWSTR pszContext, ULONG dwInterface, LPCWSTR pszFunction, LPCWSTR pszProvider, ULONG dwPosition);
NTSTATUS WINAPI BCryptRemoveContextFunctionProvider(ULONG dwTable, LPCWSTR pszContext, ULONG dwInterface, LPCWSTR pszFunction, LPCWSTR pszProvider);

#define CONTEXT_NAME L"LiberNTConfigTest"
#define FUNCTION_A L"LiberNTFuncA"
#define FUNCTION_B L"LiberNTFuncB"

static const WCHAR *ProviderAlgorithms[] =
{
    BCRYPT_SHA256_ALGORITHM, BCRYPT_RSA_ALGORITHM, BCRYPT_AES_ALGORITHM,
    BCRYPT_ECDH_P256_ALGORITHM, BCRYPT_RNG_ALGORITHM, BCRYPT_MD5_ALGORITHM
};

static void
TestProviders(void)
{
    BCRYPT_PROVIDER_NAME *List = NULL;
    CRYPT_PROVIDERS *Registered = NULL;
    ULONG Count = 0, Size = 0, i;
    BOOL Found = FALSE;
    NTSTATUS Status;

    Status = BCryptEnumProviders(BCRYPT_SHA256_ALGORITHM, &Count, &List, 0);
    ok(Status == STATUS_SUCCESS && Count >= 1 && List, "BCryptEnumProviders(SHA256): %#lx, %lu\n", Status, Count);
    for (i = 0; List && i < Count; i++)
        if (!wcscmp(List[i].pszProviderName, MS_PRIMITIVE_PROVIDER)) Found = TRUE;
    ok(Found, "the primitive provider is not listed for SHA256\n");
    if (List) BCryptFreeBuffer(List);
    List = NULL;
    Status = BCryptEnumProviders(L"LiberNTNoSuchAlgorithm", &Count, &List, 0);
    ok(Status == STATUS_NOT_FOUND, "an unknown algorithm: %#lx\n", Status);
    Status = BCryptEnumProviders(NULL, &Count, &List, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "a NULL algorithm: %#lx\n", Status);

    for (i = 0; i < ARRAYSIZE(ProviderAlgorithms); i++)
    {
        List = NULL;
        Count = 0;
        Status = BCryptEnumProviders(ProviderAlgorithms[i], &Count, &List, 0);
        ok(Status == STATUS_SUCCESS && Count == 1 && List && !wcscmp(List[0].pszProviderName, MS_PRIMITIVE_PROVIDER),
           "BCryptEnumProviders(%ls): %#lx, %lu\n", ProviderAlgorithms[i], Status, Count);
        if (List) BCryptFreeBuffer(List);
    }

    Status = BCryptEnumRegisteredProviders(&Size, &Registered);
    ok(Status == STATUS_SUCCESS && Registered && Registered->cProviders >= 1, "BCryptEnumRegisteredProviders: %#lx\n", Status);
    Found = FALSE;
    for (i = 0; Registered && i < Registered->cProviders; i++)
        if (!wcscmp(Registered->rgpszProviders[i], MS_PRIMITIVE_PROVIDER)) Found = TRUE;
    ok(Found, "the primitive provider is not registered\n");
    if (Registered) BCryptFreeBuffer(Registered);
}

static void
TestContexts(void)
{
    CRYPT_CONTEXT_CONFIG Config = { CRYPT_EXCLUSIVE, 0 }, *QueryConfig = NULL;
    CRYPT_CONTEXT_FUNCTION_CONFIG FuncConfig = { CRYPT_EXCLUSIVE, 0 }, *QueryFuncConfig = NULL;
    CRYPT_CONTEXT_FUNCTIONS *Functions = NULL;
    CRYPT_CONTEXT_FUNCTION_PROVIDERS *Providers = NULL;
    UCHAR Value[4] = { 1, 2, 3, 4 }, *QueryValue = NULL;
    HANDLE Event = NULL;
    ULONG Size;
    NTSTATUS Status, ProviderStatus;

    BCryptDeleteContext(CRYPT_LOCAL, CONTEXT_NAME);
    Status = BCryptCreateContext(CRYPT_LOCAL, CONTEXT_NAME, &Config);
    if (Status == STATUS_ACCESS_DENIED)
    {
        skip("creating a CNG context needs administrator rights\n");
        return;
    }
    ok(Status == STATUS_SUCCESS, "BCryptCreateContext: %#lx\n", Status);
    BCryptDeleteContext(CRYPT_DOMAIN, CONTEXT_NAME);
    Status = BCryptCreateContext(CRYPT_DOMAIN, CONTEXT_NAME, &Config);
    ok(Status == STATUS_SUCCESS, "a domain context: %#lx\n", Status);
    if (Status == STATUS_SUCCESS)
        ok(BCryptDeleteContext(CRYPT_DOMAIN, CONTEXT_NAME) == STATUS_SUCCESS, "deleting the domain context failed\n");
    Status = BCryptCreateContext(3, CONTEXT_NAME, &Config);
    ok(Status == STATUS_INVALID_PARAMETER, "an unknown table: %#lx\n", Status);
    Status = BCryptRegisterConfigChangeNotify(&Event);
    ok(Status == STATUS_SUCCESS && Event, "BCryptRegisterConfigChangeNotify: %#lx\n", Status);

    Size = 0;
    Status = BCryptQueryContextConfiguration(CRYPT_LOCAL, CONTEXT_NAME, &Size, &QueryConfig);
    ok(Status == STATUS_SUCCESS && QueryConfig && QueryConfig->dwFlags == CRYPT_EXCLUSIVE && Size == sizeof(*QueryConfig),
       "BCryptQueryContextConfiguration: %#lx, %lu\n", Status, Size);
    if (QueryConfig) BCryptFreeBuffer(QueryConfig);
    QueryConfig = NULL;
    Config.dwFlags = 0;
    ok(BCryptConfigureContext(CRYPT_LOCAL, CONTEXT_NAME, &Config) == STATUS_SUCCESS, "BCryptConfigureContext failed\n");
    Status = BCryptQueryContextConfiguration(CRYPT_LOCAL, CONTEXT_NAME, &Size, &QueryConfig);
    ok(Status == STATUS_SUCCESS && QueryConfig && QueryConfig->dwFlags == 0, "flags after configuring: %#lx\n", Status);
    if (QueryConfig) BCryptFreeBuffer(QueryConfig);
    if (Event) ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the change event was not signaled\n");

    ok(BCryptAddContextFunction(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, CRYPT_PRIORITY_BOTTOM) == STATUS_SUCCESS, "adding function A failed\n");
    ok(BCryptAddContextFunction(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_B, CRYPT_PRIORITY_TOP) == STATUS_SUCCESS, "adding function B failed\n");
    Size = 0;
    Status = BCryptEnumContextFunctions(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, &Size, &Functions);
    ok(Status == STATUS_SUCCESS && Functions && Functions->cFunctions == 2, "BCryptEnumContextFunctions: %#lx, %lu\n", Status, Functions ? Functions->cFunctions : 0);
    if (Functions && Functions->cFunctions == 2)
        ok(!wcscmp(Functions->rgpszFunctions[0], FUNCTION_B) && !wcscmp(Functions->rgpszFunctions[1], FUNCTION_A), "the priority order is wrong\n");
    if (Functions) BCryptFreeBuffer(Functions);
    Functions = NULL;

    ProviderStatus = BCryptAddContextFunctionProvider(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, MS_PRIMITIVE_PROVIDER, CRYPT_PRIORITY_TOP);
    trace("BCryptAddContextFunctionProvider: %#lx\n", ProviderStatus);
    Size = 0;
    Status = BCryptEnumContextFunctionProviders(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, &Size, &Providers);
    if (ProviderStatus == STATUS_SUCCESS)
        ok(Status == STATUS_SUCCESS && Providers && Providers->cProviders == 1 && !wcscmp(Providers->rgpszProviders[0], MS_PRIMITIVE_PROVIDER),
           "BCryptEnumContextFunctionProviders: %#lx\n", Status);
    else
        ok(Status == STATUS_NOT_FOUND, "BCryptEnumContextFunctionProviders without a provider: %#lx\n", Status);
    if (Providers) BCryptFreeBuffer(Providers);
    Providers = NULL;

    ok(BCryptConfigureContextFunction(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, &FuncConfig) == STATUS_SUCCESS,
       "BCryptConfigureContextFunction failed\n");
    Size = 0;
    Status = BCryptQueryContextFunctionConfiguration(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, &Size, &QueryFuncConfig);
    ok(Status == STATUS_SUCCESS && QueryFuncConfig && QueryFuncConfig->dwFlags == CRYPT_EXCLUSIVE, "function configuration: %#lx\n", Status);
    if (QueryFuncConfig) BCryptFreeBuffer(QueryFuncConfig);

    ok(BCryptSetContextFunctionProperty(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, L"LiberNTProp", sizeof(Value), Value) == STATUS_SUCCESS,
       "BCryptSetContextFunctionProperty failed\n");
    Size = 0;
    Status = BCryptQueryContextFunctionProperty(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, L"LiberNTProp", &Size, &QueryValue);
    ok(Status == STATUS_SUCCESS && Size == sizeof(Value) && QueryValue && !memcmp(QueryValue, Value, sizeof(Value)), "property: %#lx, %lu\n", Status, Size);
    if (QueryValue) BCryptFreeBuffer(QueryValue);
    QueryValue = NULL;
    Status = BCryptQueryContextFunctionProperty(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, L"LiberNTMissing", &Size, &QueryValue);
    ok(Status == STATUS_NOT_FOUND, "a missing property: %#lx\n", Status);

    Status = BCryptRemoveContextFunctionProvider(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, MS_PRIMITIVE_PROVIDER);
    ok(Status == (ProviderStatus == STATUS_SUCCESS ? STATUS_SUCCESS : STATUS_NOT_FOUND), "removing the provider: %#lx\n", Status);
    Status = BCryptRemoveContextFunctionProvider(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, MS_PRIMITIVE_PROVIDER);
    ok(Status == STATUS_NOT_FOUND, "removing the provider twice: %#lx\n", Status);
    ok(BCryptRemoveContextFunction(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_B) == STATUS_SUCCESS, "removing function B failed\n");
    Status = BCryptRemoveContextFunction(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_B);
    ok(Status == STATUS_NOT_FOUND, "removing function B twice: %#lx\n", Status);

    ok(BCryptDeleteContext(CRYPT_LOCAL, CONTEXT_NAME) == STATUS_SUCCESS, "BCryptDeleteContext failed\n");
    Status = BCryptDeleteContext(CRYPT_LOCAL, CONTEXT_NAME);
    ok(Status == STATUS_NOT_FOUND, "deleting twice: %#lx\n", Status);
    Status = BCryptAddContextFunction(CRYPT_LOCAL, CONTEXT_NAME, BCRYPT_HASH_INTERFACE, FUNCTION_A, CRYPT_PRIORITY_TOP);
    ok(Status == STATUS_NOT_FOUND, "adding a function to a deleted context: %#lx\n", Status);

    if (Event)
    {
        ok(BCryptUnregisterConfigChangeNotify(Event) == STATUS_SUCCESS, "BCryptUnregisterConfigChangeNotify failed\n");
        Status = BCryptUnregisterConfigChangeNotify(Event);
        ok(Status != STATUS_SUCCESS, "unregistering twice succeeded\n");
    }
}

START_TEST(Configuration)
{
    TestProviders();
    TestContexts();
}
