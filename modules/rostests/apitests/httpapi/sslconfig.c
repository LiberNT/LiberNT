/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the HTTP Server API certificate bindings
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include "httpapi_config.h"
#include <rpc.h>
#include <wincrypt.h>

static const GUID app_id = {0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};
static WCHAR container[64];
static BYTE hash[20];
static ULONG (WINAPI *update)(HANDLE, HTTP_SERVICE_CONFIG_ID, void *, ULONG, OVERLAPPED *);

static const CERT_CONTEXT *create_certificate(HCERTSTORE store)
{
    CRYPT_KEY_PROV_INFO info = {(WCHAR *)container, NULL, PROV_RSA_FULL, CRYPT_MACHINE_KEYSET, 0, NULL, AT_KEYEXCHANGE};
    const CERT_CONTEXT *created, *stored = NULL;
    WCHAR subject[ARRAYSIZE(container) + 3];
    BYTE encoded[256];
    CERT_NAME_BLOB name = {sizeof(encoded), encoded};
    BOOL added = FALSE;
    RPC_STATUS status;
    UUID uuid;
    DWORD size = sizeof(hash);
    HCRYPTPROV provider;
    HCRYPTKEY key;

    status = UuidCreate(&uuid);
    ok(status == RPC_S_OK, "UuidCreate returned %ld\n", status);
    if (status != RPC_S_OK)
        return NULL;
    swprintf(container, ARRAYSIZE(container), L"httpapi_apitest_%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", uuid.Data1, uuid.Data2, uuid.Data3,
             uuid.Data4[0], uuid.Data4[1], uuid.Data4[2], uuid.Data4[3], uuid.Data4[4], uuid.Data4[5], uuid.Data4[6],
             uuid.Data4[7]);
    swprintf(subject, ARRAYSIZE(subject), L"CN=%ls", container);
    if (!CryptAcquireContextW(&provider, container, NULL, PROV_RSA_FULL, CRYPT_MACHINE_KEYSET | CRYPT_NEWKEYSET))
        return NULL;
    if (CryptGenKey(provider, AT_KEYEXCHANGE, 2048 << 16, &key))
    {
        CryptDestroyKey(key);
        if (CertStrToNameW(X509_ASN_ENCODING, subject, CERT_X500_NAME_STR, NULL, encoded, &name.cbData, NULL) &&
            (created = CertCreateSelfSignCertificate(provider, &name, 0, &info, NULL, NULL, NULL, NULL)))
        {
            added = CertAddCertificateContextToStore(store, created, CERT_STORE_ADD_NEW, &stored);
            CertFreeCertificateContext(created);
        }
    }
    CryptReleaseContext(provider, 0);
    if (added && !CertGetCertificateContextProperty(stored, CERT_SHA1_HASH_PROP_ID, hash, &size))
    {
        CertDeleteCertificateFromStore(stored);
        added = FALSE;
    }
    if (!added)
        CryptAcquireContextW(&provider, container, NULL, PROV_RSA_FULL, CRYPT_MACHINE_KEYSET | CRYPT_DELETEKEYSET);
    return added ? stored : NULL;
}

static void init_param(HTTP_SERVICE_CONFIG_SSL_PARAM *param)
{
    memset(param, 0, sizeof(*param));
    param->SslHashLength = sizeof(hash);
    param->pSslHash = hash;
    param->AppId = app_id;
    param->pSslCertStoreName = L"MY";
}

static void check_param(const char *name, const HTTP_SERVICE_CONFIG_SSL_PARAM *param, DWORD mode, DWORD flags,
                        const BYTE *expected_hash)
{
    ok(param->SslHashLength == sizeof(hash), "%s: hash length %lu\n", name, param->SslHashLength);
    ok(param->pSslHash == expected_hash, "%s: hash at %p, expected %p\n", name, param->pSslHash, expected_hash);
    if (param->SslHashLength == sizeof(hash) && param->pSslHash == expected_hash)
        ok(!memcmp(param->pSslHash, hash, sizeof(hash)), "%s: wrong hash\n", name);
    ok(!memcmp(&param->AppId, &app_id, sizeof(app_id)), "%s: wrong application\n", name);
    ok(param->pSslCertStoreName && !wcscmp(param->pSslCertStoreName, L"MY"), "%s: store %ls\n", name,
       param->pSslCertStoreName ? param->pSslCertStoreName : L"(null)");
    ok(param->DefaultCertCheckMode == mode, "%s: check mode %lu\n", name, param->DefaultCertCheckMode);
    ok(param->DefaultFlags == flags, "%s: flags %#lx\n", name, param->DefaultFlags);
    ok(!param->pDefaultSslCtlIdentifier, "%s: CTL %ls\n", name, param->pDefaultSslCtlIdentifier);
}

static void test_address_binding(void)
{
    static const WCHAR key4[] = L"SslBindingInfo\\127.0.0.1:59983", key6[] = L"SslBindingInfo\\[fe80::1%3]:59983";
    SOCKADDR_IN in = {AF_INET, _byteswap_ushort(59983)};
    SOCKADDR_IN6 in6 = {AF_INET6, _byteswap_ushort(59983)};
    HTTP_SERVICE_CONFIG_SSL_QUERY query = {HttpServiceConfigQueryExact, {(SOCKADDR *)&in}};
    HTTP_SERVICE_CONFIG_SSL_SET set, *result;
    DECLSPEC_ALIGN(8) BYTE buffer[1024], data[64], bad[21] = {1};
    ULONG ret, length, size;
    BOOL found = FALSE;
    DWORD value;

    if (has_key(key4) || has_key(key6))
    {
        skip("An address is already bound\n");
        return;
    }
    result = (HTTP_SERVICE_CONFIG_SSL_SET *)buffer;
    in.sin_addr.s_addr = 0x0100007f;
    set.KeyDesc.pIpPort = (SOCKADDR *)&in;
    init_param(&set.ParamDesc);
    size = sizeof(set) + sizeof(SOCKADDR_STORAGE) + sizeof(hash) + sizeof(L"MY");

    set.ParamDesc.pSslHash = bad;
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_NO_SUCH_LOGON_SESSION);
    set.ParamDesc.SslHashLength = sizeof(bad);
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    set.ParamDesc.SslHashLength = 0;
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_NO_SUCH_LOGON_SESSION);
    init_param(&set.ParamDesc);
    set.ParamDesc.pSslHash = NULL;
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_NOACCESS);
    init_param(&set.ParamDesc);
    set.ParamDesc.pSslCertStoreName = L"httpapi_no_such_store";
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_NO_SUCH_LOGON_SESSION);
    init_param(&set.ParamDesc);
    set.ParamDesc.pDefaultSslCtlIdentifier = L"httpapi_no_such_ctl";
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_NO_SUCH_LOGON_SESSION);
    init_param(&set.ParamDesc);
    in.sin_port = 0;
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    in.sin_port = _byteswap_ushort(59983);
    set.KeyDesc.pIpPort = NULL;
    ok_refused(HttpServiceConfigSSLCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    set.KeyDesc.pIpPort = (SOCKADDR *)&in;

    ok_ret(delete_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set)), ERROR_FILE_NOT_FOUND);
    if (update)
        ok_ret(update(NULL, HttpServiceConfigSSLCertInfo, &set, sizeof(set), NULL), ERROR_FILE_NOT_FOUND);
    ret = set_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set));
    ok(ret == NO_ERROR, "IPv4 binding returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    ok_ret(set_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set)), ERROR_ALREADY_EXISTS);
    ok(get_parameter(key4, L"SslCertHash", REG_BINARY, data, sizeof(data)) == sizeof(hash) &&
       !memcmp(data, hash, sizeof(hash)), "wrong hash in the registry\n");
    ok(get_parameter(key4, L"AppId", REG_BINARY, data, sizeof(data)) == sizeof(app_id), "no AppId in the registry\n");
    ok(get_parameter(key4, L"DefaultFlags", REG_DWORD, data, sizeof(data)) == ~0u, "zero flags were written\n");

    ok_ret(query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), NULL, 0, &length), ERROR_INSUFFICIENT_BUFFER);
    ok(length == size, "length %lu, expected %lu\n", length, size);
    ok_ret(query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, size - 1, &length), ERROR_MORE_DATA);
    ok(length == size, "length %lu, expected %lu\n", length, size);
    ret = query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret == NO_ERROR)
    {
        ok(result->KeyDesc.pIpPort == (SOCKADDR *)(result + 1), "address at %p\n", result->KeyDesc.pIpPort);
        ok(!memcmp(result + 1, &in, FIELD_OFFSET(SOCKADDR_IN, sin_zero)), "wrong address\n");
        check_param("IPv4", &result->ParamDesc, 0, 0, (BYTE *)(result + 1) + sizeof(SOCKADDR_STORAGE));
    }

    if (update)
    {
        set.ParamDesc.DefaultCertCheckMode = 1;
        set.ParamDesc.DefaultFlags = HTTP_SERVICE_CONFIG_SSL_FLAG_NEGOTIATE_CLIENT_CERT;
        ok_ret(update(NULL, HttpServiceConfigSSLCertInfo, &set, sizeof(set), NULL), NO_ERROR);
        ok_ret(update(NULL, HttpServiceConfigSSLCertInfo, &set, sizeof(set) - 1, NULL), ERROR_INVALID_PARAMETER);
        ok_ret(update(NULL, HttpServiceConfigTimeout, &set, sizeof(set), NULL), ERROR_INVALID_PARAMETER);
        ret = query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length);
        ok(ret == NO_ERROR, "query returned %lu\n", ret);
        if (ret == NO_ERROR)
            check_param("updated", &result->ParamDesc, 1, HTTP_SERVICE_CONFIG_SSL_FLAG_NEGOTIATE_CLIENT_CERT,
                        (BYTE *)(result + 1) + sizeof(SOCKADDR_STORAGE));
    }

    query.QueryDesc = HttpServiceConfigQueryNext;
    for (; !(ret = query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length)); query.dwToken++)
    {
        if (result->KeyDesc.pIpPort && !memcmp(result->KeyDesc.pIpPort, &in, FIELD_OFFSET(SOCKADDR_IN, sin_zero)))
            found = TRUE;
    }
    ok(ret == ERROR_NO_MORE_ITEMS, "enumeration ended with %lu\n", ret);
    ok(found, "the binding was not enumerated\n");
    ok_ret(set_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set) + 1), ERROR_ALREADY_EXISTS);
    ok_ret(set_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set) - 1), ERROR_INVALID_PARAMETER);
    ok_ret(delete_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set) - 1), ERROR_INVALID_PARAMETER);
    ok_ret(delete_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set)), NO_ERROR);
    ok_ret(delete_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set)), ERROR_FILE_NOT_FOUND);

    init_param(&set.ParamDesc);
    set.ParamDesc.DefaultFlags = 1;
    set.ParamDesc.DefaultCertCheckMode = 5;
    set.ParamDesc.DefaultRevocationFreshnessTime = 11;
    set.ParamDesc.DefaultRevocationUrlRetrievalTimeout = 22;
    set.ParamDesc.pDefaultSslCtlStoreName = L"Root";
    set.KeyDesc.pIpPort = query.KeyDesc.pIpPort = (SOCKADDR *)&in6;
    query.QueryDesc = HttpServiceConfigQueryExact;
    in6.sin6_addr.s6_addr[0] = 0xfe;
    in6.sin6_addr.s6_addr[1] = 0x80;
    in6.sin6_addr.s6_addr[15] = 1;
    in6.sin6_scope_id = 3;
    ret = set_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set));
    ok(ret == NO_ERROR, "IPv6 binding returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    value = 0;
    get_parameter(key6, L"DefaultSslRevocationFreshnessTime", REG_DWORD, &value, sizeof(value));
    ok(value == 11, "freshness time %lu in the registry\n", value);
    ret = query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "IPv6 query returned %lu\n", ret);
    if (ret == NO_ERROR)
    {
        ok(result->KeyDesc.pIpPort == (SOCKADDR *)(result + 1), "IPv6 address at %p\n", result->KeyDesc.pIpPort);
        ok(!memcmp(result + 1, &in6, sizeof(in6)), "wrong IPv6 address\n");
        check_param("IPv6", &result->ParamDesc, 5, 1, (BYTE *)(result + 1) + sizeof(SOCKADDR_STORAGE));
        ok(result->ParamDesc.DefaultRevocationFreshnessTime == 11, "freshness time %lu\n",
           result->ParamDesc.DefaultRevocationFreshnessTime);
        ok(result->ParamDesc.DefaultRevocationUrlRetrievalTimeout == 22, "retrieval timeout %lu\n",
           result->ParamDesc.DefaultRevocationUrlRetrievalTimeout);
        ok(result->ParamDesc.pDefaultSslCtlStoreName && !wcscmp(result->ParamDesc.pDefaultSslCtlStoreName, L"Root"),
           "wrong CTL store\n");
    }
    ok_ret(delete_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set)), NO_ERROR);
}

static void test_sni_hosts(void)
{
    static const WCHAR *const invalid[] = {NULL, L"", L"a b", L"*", L"127.0.0.1", L"a.*.com", L"x."};
    HTTP_SERVICE_CONFIG_SSL_SNI_SET set;
    SOCKADDR_IN *in = (SOCKADDR_IN *)&set.KeyDesc.IpPort;
    ULONG i;

    memset(&set, 0, sizeof(set));
    init_param(&set.ParamDesc);
    in->sin_family = AF_INET;
    in->sin_port = _byteswap_ushort(59983);
    for (i = 0; i < ARRAYSIZE(invalid); i++)
    {
        set.KeyDesc.Host = (WCHAR *)invalid[i];
        winetest_push_context("host %lu", i);
        ok_refused(HttpServiceConfigSslSniCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
}

static void test_damaged_binding(void)
{
    SOCKADDR_IN in = {AF_INET, _byteswap_ushort(59986)};
    HTTP_SERVICE_CONFIG_SSL_QUERY query = {HttpServiceConfigQueryExact, {(SOCKADDR *)&in}};
    DECLSPEC_ALIGN(8) BYTE buffer[1024] = {1};
    DWORD disposition;
    ULONG length;
    HKEY key;

    in.sin_addr.s_addr = 0x0100007f;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, PARAMETERS_KEY L"\\SslBindingInfo\\127.0.0.1:59986", 0, NULL, 0,
                        KEY_ALL_ACCESS, NULL, &key, &disposition))
    {
        ok(0, "cannot create a binding key\n");
        return;
    }
    if (disposition != REG_CREATED_NEW_KEY)
    {
        skip("The binding already exists\n");
        RegCloseKey(key);
        return;
    }
    ok_ret(RegSetValueExW(key, L"AppId", 0, REG_BINARY, (const BYTE *)&app_id, sizeof(app_id)), ERROR_SUCCESS);
    ok_ret(query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length), ERROR_FILE_NOT_FOUND);
    ok(length == 0, "length %lu\n", length);
    ok_ret(RegDeleteValueW(key, L"AppId"), ERROR_SUCCESS);
    ok_ret(RegSetValueExW(key, L"SslCertHash", 0, REG_BINARY, buffer, sizeof(hash)), ERROR_SUCCESS);
    ok_ret(query_config(HttpServiceConfigSSLCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length), ERROR_FILE_NOT_FOUND);
    ok_ret(RegDeleteKeyW(key, L""), ERROR_SUCCESS);
    RegCloseKey(key);
}

static void test_sni_binding(void)
{
    static const WCHAR *const valid[] = {L"*.example.test", L"localhost", L"a_b.test", L"*.127.0.0.1", L"*.1"};
    static const WCHAR *const used[] = {L"*.example.test", L"localhost", L"a_b.test", L"*.127.0.0.1", L"*.1",
                                        L"www.example.test"};
    HTTP_SERVICE_CONFIG_SSL_SNI_QUERY query;
    HTTP_SERVICE_CONFIG_SSL_SNI_SET set, *result;
    SOCKADDR_IN *in = (SOCKADDR_IN *)&set.KeyDesc.IpPort;
    DECLSPEC_ALIGN(8) BYTE buffer[1024];
    ULONG ret, length, i, size, hash_offset;

    for (i = 0; i < ARRAYSIZE(used); i++)
    {
        if (has_host_binding(L"SslSniBindingInfo", used[i], 59983))
        {
            skip("%ls is already bound\n", used[i]);
            return;
        }
    }
    result = (HTTP_SERVICE_CONFIG_SSL_SNI_SET *)buffer;
    memset(&set, 0, sizeof(set));
    init_param(&set.ParamDesc);
    in->sin_family = AF_INET;
    in->sin_port = _byteswap_ushort(59983);

    for (i = 0; i < ARRAYSIZE(valid); i++)
    {
        set.KeyDesc.Host = (WCHAR *)valid[i];
        ret = set_config(HttpServiceConfigSslSniCertInfo, &set, sizeof(set));
        ok(ret == NO_ERROR, "host %ls returned %lu\n", valid[i], ret);
        if (ret != NO_ERROR)
            continue;
        ret = delete_config(HttpServiceConfigSslSniCertInfo, &set, sizeof(set));
        ok(ret == NO_ERROR, "deleting host %ls returned %lu\n", valid[i], ret);
    }

    set.KeyDesc.Host = L"www.example.test";
    set.ParamDesc.pSslCertStoreName = NULL;
    ok_refused(HttpServiceConfigSslSniCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    init_param(&set.ParamDesc);
    in->sin_addr.s_addr = 0x0100007f;
    ok_refused(HttpServiceConfigSslSniCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    in->sin_addr.s_addr = 0;
    ret = set_config(HttpServiceConfigSslSniCertInfo, &set, sizeof(set));
    ok(ret == NO_ERROR, "SNI binding returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    ok(has_host_binding(L"SslSniBindingInfo", L"www.example.test", 59983), "no SNI binding in the registry\n");
    set.KeyDesc.Host = L"WWW.example.test";
    ok_ret(set_config(HttpServiceConfigSslSniCertInfo, &set, sizeof(set)), ERROR_ALREADY_EXISTS);

    memset(&query, 0, sizeof(query));
    query.KeyDesc = set.KeyDesc;
    query.KeyDesc.Host = L"www.example.test";
    hash_offset = (sizeof(set) + sizeof(L"www.example.test") + sizeof(void *) - 1) & ~(sizeof(void *) - 1);
    size = hash_offset + sizeof(hash) + sizeof(L"MY");
    ok_ret(query_config(HttpServiceConfigSslSniCertInfo, &query, sizeof(query), NULL, 0, &length), ERROR_INSUFFICIENT_BUFFER);
    ok(length == size, "length %lu, expected %lu\n", length, size);
    ret = query_config(HttpServiceConfigSslSniCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret == NO_ERROR)
    {
        ok(result->KeyDesc.Host == (WCHAR *)(result + 1), "host at %p\n", result->KeyDesc.Host);
        ok(!wcscmp((WCHAR *)(result + 1), L"www.example.test"), "wrong host\n");
        ok(((SOCKADDR_IN *)&result->KeyDesc.IpPort)->sin_port == in->sin_port, "wrong port\n");
        check_param("SNI", &result->ParamDesc, 0, 0, buffer + hash_offset);
    }
    ok_ret(delete_config(HttpServiceConfigSslSniCertInfo, &set, sizeof(set)), NO_ERROR);
    ok_ret(delete_config(HttpServiceConfigSslSniCertInfo, &set, sizeof(set)), ERROR_FILE_NOT_FOUND);
    ok_ret(query_config(HttpServiceConfigSslSniCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length), ERROR_FILE_NOT_FOUND);
}

static void test_central_store_binding(void)
{
    HTTP_SERVICE_CONFIG_SSL_CCS_QUERY query;
    HTTP_SERVICE_CONFIG_SSL_CCS_SET set, *result;
    SOCKADDR_IN *in = (SOCKADDR_IN *)&set.KeyDesc.LocalAddress;
    DECLSPEC_ALIGN(8) BYTE buffer[1024];
    ULONG ret, length;

    if (has_key(L"SslCcsBindingInfo\\59983"))
    {
        skip("The port is already bound\n");
        return;
    }
    result = (HTTP_SERVICE_CONFIG_SSL_CCS_SET *)buffer;
    memset(&set, 0, sizeof(set));
    in->sin_family = AF_INET;
    in->sin_port = _byteswap_ushort(59983);
    set.ParamDesc.AppId = app_id;
    ret = set_config(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set));
    ok(ret == NO_ERROR, "central store binding returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    ok_ret(set_config(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set)), ERROR_ALREADY_EXISTS);
    ok(get_parameter(L"SslCcsBindingInfo\\59983", L"AppId", REG_BINARY, buffer, sizeof(buffer)) == sizeof(app_id),
       "no AppId in the registry\n");
    memset(&query, 0, sizeof(query));
    query.KeyDesc = set.KeyDesc;
    ret = query_config(HttpServiceConfigSslCcsCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret == NO_ERROR)
    {
        ok(length == sizeof(set), "length %lu\n", length);
        ok(!memcmp(&result->ParamDesc.AppId, &app_id, sizeof(app_id)), "wrong application\n");
        ok(!result->ParamDesc.SslHashLength && !result->ParamDesc.pSslCertStoreName, "unexpected certificate\n");
    }
    ok_ret(delete_config(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set)), NO_ERROR);
    ok_ret(delete_config(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set)), ERROR_FILE_NOT_FOUND);
    set.ParamDesc.DefaultFlags = 1;
    ok_refused(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    init_param(&set.ParamDesc);
    ok_refused(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    memset(&set.ParamDesc, 0, sizeof(set.ParamDesc));
    in->sin_port = 0;
    ok_refused(HttpServiceConfigSslCcsCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
}

static void test_scoped_store_binding(void)
{
    static const WCHAR *const valid[] = {L"*.scoped.test", L"localhost", L"*.127.0.0.1", L"*.1", L"*.256.1.1.1"};
    static const WCHAR *const used[] = {L"*.scoped.test", L"localhost", L"*.127.0.0.1", L"*.1", L"*.256.1.1.1",
                                        L"www.scoped.test"};
    static const WCHAR *const invalid[] = {NULL, L"", L"a b", L"*", L"127.0.0.1", L"1", L"a.*.com", L"x.",
                                           L"*.127.0.0.1:80", L"*.::1", L"*.[::1]", L"*.127.0.0.1."};
    HTTP_SERVICE_CONFIG_SSL_SNI_QUERY query;
    HTTP_SERVICE_CONFIG_SSL_SNI_QUERY_EX query_ex;
    HTTP_SERVICE_CONFIG_SSL_SNI_SET set, *result;
    HTTP_SERVICE_CONFIG_SSL_SNI_SET_EX set_ex, *result_ex;
    SOCKADDR_IN *in = (SOCKADDR_IN *)&set.KeyDesc.IpPort;
    DECLSPEC_ALIGN(8) BYTE buffer[1024];
    ULONG ret, length, i;

    for (i = 0; i < ARRAYSIZE(used); i++)
    {
        if (has_host_binding(L"SslScopedCcsBindingInfo", used[i], 59983))
        {
            skip("%ls is already bound\n", used[i]);
            return;
        }
    }
    result = (HTTP_SERVICE_CONFIG_SSL_SNI_SET *)buffer;
    result_ex = (HTTP_SERVICE_CONFIG_SSL_SNI_SET_EX *)buffer;
    memset(&set, 0, sizeof(set));
    in->sin_family = AF_INET;
    in->sin_port = _byteswap_ushort(59983);
    set.ParamDesc.AppId = app_id;

    for (i = 0; i < ARRAYSIZE(invalid); i++)
    {
        set.KeyDesc.Host = (WCHAR *)invalid[i];
        winetest_push_context("host %lu", i);
        ok_refused(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAYSIZE(valid); i++)
    {
        set.KeyDesc.Host = (WCHAR *)valid[i];
        ret = set_config(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set));
        ok(ret == NO_ERROR, "host %ls returned %lu\n", valid[i], ret);
        if (ret != NO_ERROR)
            continue;
        ret = delete_config(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set));
        ok(ret == NO_ERROR, "deleting host %ls returned %lu\n", valid[i], ret);
    }

    set.KeyDesc.Host = (WCHAR *)L"www.scoped.test";
    set.ParamDesc.pSslCertStoreName = (WCHAR *)L"MY";
    ok_refused(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    set.ParamDesc.pSslCertStoreName = NULL;
    set.ParamDesc.pSslHash = hash;
    set.ParamDesc.SslHashLength = sizeof(hash);
    ok_refused(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    set.ParamDesc.pSslHash = NULL;
    set.ParamDesc.SslHashLength = 0;
    set.ParamDesc.DefaultFlags = HTTP_SERVICE_CONFIG_SSL_FLAG_NEGOTIATE_CLIENT_CERT;
    set.ParamDesc.DefaultCertCheckMode = 1;
    ret = set_config(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set));
    ok(ret == NO_ERROR, "scoped central store binding returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    ok(has_host_binding(L"SslScopedCcsBindingInfo", L"www.scoped.test", 59983), "no scoped binding in the registry\n");
    set.KeyDesc.Host = (WCHAR *)L"WWW.scoped.test";
    ok_ret(set_config(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set)), ERROR_ALREADY_EXISTS);

    memset(&query, 0, sizeof(query));
    query.KeyDesc = set.KeyDesc;
    ret = query_config(HttpServiceConfigSslScopedCcsCertInfo, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret == NO_ERROR)
    {
        ok(result->KeyDesc.Host && !wcscmp(result->KeyDesc.Host, L"www.scoped.test"), "wrong host\n");
        ok(!memcmp(&result->ParamDesc.AppId, &app_id, sizeof(app_id)), "wrong application\n");
        ok(result->ParamDesc.DefaultFlags == set.ParamDesc.DefaultFlags, "flags %#lx\n", result->ParamDesc.DefaultFlags);
        ok(result->ParamDesc.DefaultCertCheckMode == 1, "mode %#lx\n", result->ParamDesc.DefaultCertCheckMode);
        ok(!result->ParamDesc.SslHashLength && !result->ParamDesc.pSslCertStoreName, "unexpected certificate\n");
    }

    memset(&set_ex, 0, sizeof(set_ex));
    set_ex.KeyDesc = set.KeyDesc;
    set_ex.ParamDesc.ParamType = ExParamTypeHttp2Window;
    set_ex.ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize = 0x12345;
    if (update)
    {
        ok_ret(update(NULL, HttpServiceConfigSslScopedCcsCertInfoEx, &set_ex, sizeof(set_ex), NULL), NO_ERROR);
        memset(&query_ex, 0, sizeof(query_ex));
        query_ex.KeyDesc = set.KeyDesc;
        query_ex.ParamType = ExParamTypeHttp2Window;
        ret = query_config(HttpServiceConfigSslScopedCcsCertInfoEx, &query_ex, sizeof(query_ex), buffer, sizeof(buffer), &length);
        ok(ret == NO_ERROR, "extended query returned %lu\n", ret);
        if (ret == NO_ERROR)
            ok(result_ex->ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize == 0x12345, "window %#lx\n",
               result_ex->ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize);
    }
    ok_ret(delete_config(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set)), NO_ERROR);
    ok_ret(delete_config(HttpServiceConfigSslScopedCcsCertInfo, &set, sizeof(set)), ERROR_FILE_NOT_FOUND);
}

static void test_extended_parameters(void)
{
    SOCKADDR_IN in = {AF_INET, _byteswap_ushort(59983)};
    HTTP_SERVICE_CONFIG_SSL_SET set;
    HTTP_SERVICE_CONFIG_SSL_SET_EX set_ex, *result;
    HTTP_SERVICE_CONFIG_SSL_QUERY_EX query;
    DECLSPEC_ALIGN(8) BYTE buffer[1024];
    ULONG length, ret;

    if (!update)
        return;
    if (has_key(L"SslBindingInfo\\0.0.0.0:59983"))
    {
        skip("The address is already bound\n");
        return;
    }
    result = (HTTP_SERVICE_CONFIG_SSL_SET_EX *)buffer;
    set.KeyDesc.pIpPort = (SOCKADDR *)&in;
    init_param(&set.ParamDesc);
    memset(&set_ex, 0, sizeof(set_ex));
    memcpy(&set_ex.KeyDesc.IpPort, &in, sizeof(in));
    set_ex.ParamDesc.ParamType = ExParamTypeHttp2Window;
    set_ex.ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize = 0x12345;
    memset(&query, 0, sizeof(query));
    query.KeyDesc = set_ex.KeyDesc;

    ok_ret(update(NULL, HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex), NULL), ERROR_FILE_NOT_FOUND);
    ok_ret(query_config(HttpServiceConfigSslCertInfoEx, &query, sizeof(query), buffer, sizeof(buffer), &length), ERROR_FILE_NOT_FOUND);
    ret = set_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set));
    ok(ret == NO_ERROR, "binding returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    ok_ret(set_config(HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex)), ERROR_INSUFFICIENT_BUFFER);
    ok_ret(delete_config(HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex)), ERROR_INVALID_PARAMETER);
    ok_ret(query_config(HttpServiceConfigSslCertInfoEx, &query, sizeof(query), buffer, 20, &length), ERROR_INSUFFICIENT_BUFFER);
    ok(length == sizeof(set_ex), "length %lu\n", length);
    ret = query_config(HttpServiceConfigSslCertInfoEx, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret == NO_ERROR)
        ok(result->ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize == 0x100000, "default window %#lx\n",
           result->ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize);
    ok_ret(update(NULL, HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex), NULL), NO_ERROR);
    set.ParamDesc.DefaultFlags = 1;
    ok_ret(update(NULL, HttpServiceConfigSSLCertInfo, &set, sizeof(set), NULL), NO_ERROR);
    ret = query_config(HttpServiceConfigSslCertInfoEx, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret == NO_ERROR)
        ok(result->ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize == 0x12345, "window %#lx\n",
           result->ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize);
    set_ex.ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize = 0;
    ok_ret(update(NULL, HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex), NULL), ERROR_INVALID_PARAMETER);
    set_ex.ParamDesc.Http2WindowSizeParam.Http2ReceiveWindowSize = 0x80000000;
    ok_ret(update(NULL, HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex), NULL), ERROR_INVALID_PARAMETER);
    query.ParamType = ExParamTypeHttp2SettingsLimits;
    ret = query_config(HttpServiceConfigSslCertInfoEx, &query, sizeof(query), buffer, sizeof(buffer), &length);
    ok(ret == NO_ERROR, "limits query returned %lu\n", ret);
    if (ret == NO_ERROR)
        ok(result->ParamDesc.Http2SettingsLimitsParam.Http2MaxSettingsPerFrame == 0x2aaaaa &&
           result->ParamDesc.Http2SettingsLimitsParam.Http2MaxSettingsPerMinute == 0xffffffff, "limits %#lx %#lx\n",
           result->ParamDesc.Http2SettingsLimitsParam.Http2MaxSettingsPerFrame,
           result->ParamDesc.Http2SettingsLimitsParam.Http2MaxSettingsPerMinute);
    query.ParamType = ExParamTypeMax;
    ok_ret(query_config(HttpServiceConfigSslCertInfoEx, &query, sizeof(query), buffer, sizeof(buffer), &length), ERROR_NOT_FOUND);
    set_ex.ParamDesc.ParamType = ExParamTypeMax;
    ok_ret(update(NULL, HttpServiceConfigSslCertInfoEx, &set_ex, sizeof(set_ex), NULL), ERROR_INVALID_PARAMETER);
    ok_ret(delete_config(HttpServiceConfigSSLCertInfo, &set, sizeof(set)), NO_ERROR);
}

START_TEST(sslconfig)
{
    HTTPAPI_VERSION version = HTTPAPI_VERSION_2;
    const CERT_CONTEXT *certificate;
    HCRYPTPROV provider;
    HCERTSTORE store;
    HANDLE mutex;
    ULONG ret;

    if (!is_administrator())
    {
        skip("Not running as an administrator\n");
        return;
    }
    update = get_httpapi("HttpUpdateServiceConfiguration");
    ret = HttpInitialize(version, HTTP_INITIALIZE_CONFIG, NULL);
    ok(ret == NO_ERROR, "HttpInitialize returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    if (!(mutex = lock_configuration()))
    {
        HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL);
        return;
    }
    test_sni_hosts();
    test_central_store_binding();
    test_scoped_store_binding();
    test_damaged_binding();

    store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, L"MY");
    if (!store || !(certificate = create_certificate(store)))
    {
        ok(0, "Cannot create a machine certificate, error %#lx\n", GetLastError());
        if (store)
            CertCloseStore(store, 0);
        unlock_configuration(mutex);
        HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL);
        return;
    }
    test_address_binding();
    test_sni_binding();
    test_extended_parameters();
    HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL);

    ok(CertDeleteCertificateFromStore(certificate), "the certificate was kept, error %#lx\n", GetLastError());
    CertCloseStore(store, 0);
    ok(CryptAcquireContextW(&provider, container, NULL, PROV_RSA_FULL, CRYPT_MACHINE_KEYSET | CRYPT_DELETEKEYSET),
       "the key was kept, error %#lx\n", GetLastError());
    unlock_configuration(mutex);
}
