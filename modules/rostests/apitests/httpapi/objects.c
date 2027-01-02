/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for server session and URL group properties and for the request functions
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include "httpapi_config.h"
#include <pseh/pseh2.h>

typedef ULONG (WINAPI *SET_PROPERTY)(ULONGLONG, HTTP_SERVER_PROPERTY, void *, ULONG);
typedef ULONG (WINAPI *QUERY_PROPERTY)(ULONGLONG, HTTP_SERVER_PROPERTY, void *, ULONG, ULONG *);

static void test_object(const char *name, ULONGLONG id, BOOL group, SET_PROPERTY set, QUERY_PROPERTY query)
{
    static const ULONG sizes[] =
    {
        [HttpServerAuthenticationProperty] = sizeof(HTTP_SERVER_AUTHENTICATION_INFO),
        [HttpServerQosProperty] = sizeof(HTTP_QOS_SETTING_INFO),
        [HttpServerTimeoutsProperty] = sizeof(HTTP_TIMEOUT_LIMIT_INFO),
        [HttpServerStateProperty] = sizeof(HTTP_STATE_INFO),
        [HttpServerExtendedAuthenticationProperty] = sizeof(HTTP_SERVER_AUTHENTICATION_INFO),
        [HttpServerChannelBindProperty] = sizeof(HTTP_CHANNEL_BIND_INFO),
    };
    HTTP_SERVER_AUTHENTICATION_INFO auth;
    HTTP_CHANNEL_BIND_INFO bind;
    HTTP_LOGGING_INFO logging;
    HTTP_PROTECTION_LEVEL_INFO level = {{1}, HttpProtectionLevelUnrestricted};
    struct { HTTP_QOS_SETTING_INFO info; HTTP_BANDWIDTH_LIMIT_INFO limit; } qos;
    HTTP_BANDWIDTH_LIMIT_INFO bandwidth = {{1}, 12345};
    WCHAR realm[] = L"realm";
    BYTE data[256] = {0};
    ULONG i, ret, length;

    for (i = 0; i < ARRAYSIZE(sizes); i++)
    {
        if (!sizes[i])
            continue;
        ret = set(id, i, NULL, sizeof(data));
        ok(ret == ERROR_INVALID_PARAMETER, "%s: property %lu: NULL set returned %lu\n", name, i, ret);
        ret = set(id, i, data, 0);
        ok(ret == ERROR_INVALID_PARAMETER, "%s: property %lu: empty set returned %lu\n", name, i, ret);
        ret = set(id, i, data, sizes[i] - 1);
        ok(ret == ERROR_INSUFFICIENT_BUFFER, "%s: property %lu: short set returned %lu\n", name, i, ret);
        length = 0xdeadbeef;
        ret = query(id, i, NULL, 0, &length);
        ok(ret == ERROR_MORE_DATA, "%s: property %lu: NULL query returned %lu\n", name, i, ret);
        ok(length == sizes[i], "%s: property %lu: length %lu, expected %lu\n", name, i, length, sizes[i]);
        length = 0xdeadbeef;
        ret = query(id, i, NULL, sizeof(data), &length);
        ok(ret == ERROR_NOACCESS, "%s: property %lu: bad query returned %lu\n", name, i, ret);
        ok(length == 0, "%s: property %lu: bad query length %lu\n", name, i, length);
    }

    memset(&auth, 0, sizeof(auth));
    ok_ret(set(id, HttpServerAuthenticationProperty, &auth, sizeof(auth)), NO_ERROR);
    memset(&auth, 0xcc, sizeof(auth));
    ok_ret(query(id, HttpServerAuthenticationProperty, &auth, sizeof(auth), &length), NO_ERROR);
    ok(!auth.Flags.Present && !auth.AuthSchemes, "%s: schemes %#lx\n", name, auth.AuthSchemes);
    memset(&auth, 0, sizeof(auth));
    auth.Flags.Present = 1;
    auth.AuthSchemes = 0x20;
    ok_ret(set(id, HttpServerAuthenticationProperty, &auth, sizeof(auth)), ERROR_INVALID_PARAMETER);
    auth.AuthSchemes = 0;
    auth.ExFlags = 4;
    ok_ret(set(id, HttpServerExtendedAuthenticationProperty, &auth, sizeof(auth)), ERROR_INVALID_PARAMETER);

    memset(&auth, 0, sizeof(auth));
    auth.AuthSchemes = HTTP_AUTH_ENABLE_BASIC;
    auth.BasicParams.Realm = realm;
    auth.BasicParams.RealmLength = sizeof(realm) - sizeof(WCHAR);
    ok_ret(set(id, HttpServerAuthenticationProperty, &auth, sizeof(auth)), NO_ERROR);
    memset(&auth, 0xcc, sizeof(auth));
    ok_ret(query(id, HttpServerAuthenticationProperty, &auth, sizeof(auth), &length), NO_ERROR);
    ok(!auth.AuthSchemes && !auth.BasicParams.Realm && !auth.BasicParams.RealmLength, "%s: realm %p was kept\n", name,
       auth.BasicParams.Realm);
    memset(&auth, 0, sizeof(auth));
    auth.Flags.Present = 1;
    auth.BasicParams.Realm = realm;
    auth.BasicParams.RealmLength = sizeof(realm) - sizeof(WCHAR);
    ok_ret(set(id, HttpServerAuthenticationProperty, &auth, sizeof(auth)), ERROR_INVALID_PARAMETER);

    memset(&logging, 0, sizeof(logging));
    ok_ret(set(id, HttpServerLoggingProperty, &logging, sizeof(logging)), NO_ERROR);
    ok_ret(set(id, HttpServerLoggingProperty, &logging, sizeof(logging) - 1), ERROR_INVALID_PARAMETER);

    memset(&bind, 0, sizeof(bind));
    bind.ServiceNames = (void *)realm;
    ok_ret(set(id, HttpServerChannelBindProperty, &bind, sizeof(bind)), NO_ERROR);
    ok_ret(query(id, HttpServerChannelBindProperty, &bind, sizeof(bind), &length), NO_ERROR);
    ok(!bind.ServiceNames, "%s: service names %p were kept\n", name, bind.ServiceNames);
    bind.Hardening = HttpAuthenticationHardeningStrict + 1;
    ok_ret(set(id, HttpServerChannelBindProperty, &bind, sizeof(bind)), ERROR_INVALID_PARAMETER);

    ret = set(id, HttpServerProtectionLevelProperty, &level, sizeof(level));
    ok(ret == (group ? NO_ERROR : ERROR_INVALID_PARAMETER), "%s: protection level returned %lu\n", name, ret);
    if (group)
    {
        level.Level = HttpProtectionLevelRestricted;
        ok_ret(set(id, HttpServerProtectionLevelProperty, &level, sizeof(level)), ERROR_NOT_SUPPORTED);
        level.Level = HttpProtectionLevelRestricted + 1;
        ok_ret(set(id, HttpServerProtectionLevelProperty, &level, sizeof(level)), ERROR_INVALID_PARAMETER);
    }

    qos.info.QosType = HttpQosSettingTypeBandwidth;
    qos.info.QosSetting = &bandwidth;
    ok_ret(set(id, HttpServerQosProperty, &qos.info, sizeof(qos.info)), NO_ERROR);
    length = 0xdeadbeef;
    qos.info.QosSetting = NULL;
    ok_ret(query(id, HttpServerQosProperty, &qos, sizeof(qos.info), &length), ERROR_MORE_DATA);
    ok(length == sizeof(qos), "%s: QoS length %lu\n", name, length);
    memset(&qos.limit, 0, sizeof(qos.limit));
    ret = query(id, HttpServerQosProperty, &qos, sizeof(qos), &length);
    ok(ret == NO_ERROR, "%s: QoS query returned %lu\n", name, ret);
    if (ret == NO_ERROR)
    {
        ok(qos.info.QosSetting == &qos.limit, "%s: setting at %p, expected %p\n", name, qos.info.QosSetting, &qos.limit);
        ok(qos.limit.Flags.Present && qos.limit.MaxBandwidth == 12345, "%s: bandwidth %lu\n", name, qos.limit.MaxBandwidth);
    }
    qos.info.QosType = HttpQosSettingTypeFlowRate;
    ok_ret(query(id, HttpServerQosProperty, &qos, sizeof(qos), &length), ERROR_INVALID_PARAMETER);

    ok_ret(set(id, 4, data, sizeof(data)), ERROR_INVALID_PARAMETER);
    ok_ret(set(id, 100, data, sizeof(data)), ERROR_INVALID_PARAMETER);
    ok_ret(query(id, HttpServerLoggingProperty, data, sizeof(data), &length), ERROR_INVALID_PARAMETER);
}

static HANDLE create_queue(HTTPAPI_VERSION version)
{
    HANDLE queue = NULL;
    ULONG ret;

    ret = HttpCreateRequestQueue(version, NULL, NULL, 0, &queue);
    ok(ret == NO_ERROR, "HttpCreateRequestQueue returned %lu\n", ret);
    return ret == NO_ERROR ? queue : NULL;
}

static void test_find(HTTPAPI_VERSION version, HTTP_SERVER_SESSION_ID session)
{
    static const struct { const WCHAR *url; ULONG result; } urls[] =
    {
        {L"http://localhost:59984/find%lu/", NO_ERROR},
        {L"http://localhost:59984/FIND%lu", NO_ERROR},
        {L"http://localhost:59984/find%lu/child/", ERROR_FILE_NOT_FOUND},
        {L"http://localhost:59984/", ERROR_FILE_NOT_FOUND},
        {L"bad", ERROR_INVALID_PARAMETER},
    };
    WCHAR url[64], name[64];
    ULONG (WINAPI *find)(const WCHAR *, HANDLE, HTTP_URL_GROUP_ID *) = get_httpapi("HttpFindUrlGroupId");
    HTTP_URL_GROUP_ID group, found;
    HTTP_BINDING_INFO binding = {{1}};
    HANDLE queue, other;
    ULONG i, ret;

    if (!find)
        return;
    ret = HttpCreateUrlGroup(session, &group, 0);
    ok(ret == NO_ERROR, "HttpCreateUrlGroup returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    queue = create_queue(version);
    other = create_queue(version);
    if (!queue || !other)
        goto done;
    swprintf(name, ARRAYSIZE(name), urls[0].url, GetCurrentProcessId());
    ret = HttpAddUrlToUrlGroup(group, name, 0, 0);
    ok(ret == NO_ERROR, "HttpAddUrlToUrlGroup returned %lu\n", ret);
    if (ret != NO_ERROR)
        goto done;
    ok_ret(find(name, queue, &found), ERROR_ACCESS_DENIED);
    binding.RequestQueueHandle = queue;
    ret = HttpSetUrlGroupProperty(group, HttpServerBindingProperty, &binding, sizeof(binding));
    ok(ret == NO_ERROR, "HttpSetUrlGroupProperty returned %lu\n", ret);
    if (ret != NO_ERROR)
        goto done;
    for (i = 0; i < ARRAYSIZE(urls); i++)
    {
        found = 0xdeadbeef;
        swprintf(url, ARRAYSIZE(url), urls[i].url, GetCurrentProcessId());
        ret = find(url, queue, &found);
        ok(ret == urls[i].result, "URL %lu returned %lu\n", i, ret);
        ok(found == (ret ? 0 : group), "URL %lu: wrong group %I64x\n", i, found);
    }
    ok_ret(find(name, other, &found), ERROR_ACCESS_DENIED);
    ok_ret(find(name, NULL, &found), ERROR_INVALID_PARAMETER);
    ok_ret(find(name, (HANDLE)0x1230, &found), ERROR_INVALID_HANDLE);
    ok_ret(find(name, queue, NULL), ERROR_INVALID_PARAMETER);
    ok_ret(find(NULL, queue, &found), ERROR_INVALID_PARAMETER);
done:
    ok_ret(HttpCloseUrlGroup(group), NO_ERROR);
    if (queue)
        HttpCloseRequestQueue(queue);
    if (other)
        HttpCloseRequestQueue(other);
}

static void test_request_functions(HTTPAPI_VERSION version)
{
    ULONG (WINAPI *extension)(HTTPAPI_VERSION, ULONG, void *, ULONG) = get_httpapi("HttpGetExtension");
    BOOL (WINAPI *supported)(HTTP_FEATURE_ID) = get_httpapi("HttpIsFeatureSupported");
    ULONG (WINAPI *push)(HANDLE, HTTP_REQUEST_ID, HTTP_VERB, const WCHAR *, const char *, HTTP_REQUEST_HEADERS *) =
            get_httpapi("HttpDeclarePush");
    ULONG (WINAPI *delegate)(HANDLE, HANDLE, HTTP_REQUEST_ID, HTTP_URL_GROUP_ID, ULONG,
                             HTTP_DELEGATE_REQUEST_PROPERTY_INFO *) = get_httpapi("HttpDelegateRequestEx");
    ULONG (WINAPI *query)(HANDLE, HTTP_OPAQUE_ID, HTTP_REQUEST_PROPERTY, const void *, ULONG, void *, ULONG, ULONG *,
                          OVERLAPPED *) = get_httpapi("HttpQueryRequestProperty");
    ULONG (WINAPI *set)(HANDLE, HTTP_OPAQUE_ID, HTTP_REQUEST_PROPERTY, void *, ULONG, OVERLAPPED *) =
            get_httpapi("HttpSetRequestProperty");
    BYTE buffer[64];
    HANDLE queue;
    ULONG size;

    if (!(queue = create_queue(version)))
        return;
    if (extension)
        ok_ret(extension(version, 0, buffer, sizeof(buffer)), ERROR_INVALID_PARAMETER);
    if (supported)
    {
        ok(!supported(HttpFeatureUnknown), "the unknown feature is supported\n");
        ok(!supported(1000), "feature 1000 is supported\n");
    }
    if (push)
    {
        ok_ret(push(queue, 1, HttpVerbPOST, L"/a", NULL, NULL), ERROR_INVALID_PARAMETER);
        ok_ret(push(queue, 1, HttpVerbGET, NULL, NULL, NULL), ERROR_INVALID_PARAMETER);
    }
    if (delegate)
        ok_ret(delegate(queue, queue, 0, 1, 0, NULL), ERROR_INVALID_PARAMETER);
    if (query)
        ok_ret(query(queue, 1, HttpRequestPropertyStreamError, NULL, 0, buffer, sizeof(buffer), &size, NULL), ERROR_INVALID_PARAMETER);
    if (set)
        ok_ret(set(queue, 1, HttpRequestPropertyIsb, buffer, sizeof(buffer), NULL), ERROR_INVALID_PARAMETER);
    HttpCloseRequestQueue(queue);
}

static void test_cache_arguments(HTTPAPI_VERSION version)
{
    ULONG (WINAPI *add)(HANDLE, const WCHAR *, HTTP_DATA_CHUNK *, HTTP_CACHE_POLICY *, OVERLAPPED *) =
            get_httpapi("HttpAddFragmentToCache");
    ULONG (WINAPI *flush)(HANDLE, const WCHAR *, ULONG, OVERLAPPED *) = get_httpapi("HttpFlushResponseCache");
    ULONG (WINAPI *certificate)(HANDLE, HTTP_CONNECTION_ID, ULONG, HTTP_SSL_CLIENT_CERT_INFO *, ULONG, ULONG *,
                                OVERLAPPED *) = get_httpapi("HttpReceiveClientCertificate");
    HTTP_CACHE_POLICY policy = {HttpCachePolicyUserInvalidates};
    HTTP_SSL_CLIENT_CERT_INFO info;
    ULONG results[5] = {0}, size, i;
    HANDLE queue;

    if (!add || !flush || !certificate || !(queue = create_queue(version)))
        return;
    _SEH2_TRY
    {
        results[0] = add(queue, L"http://localhost:59984/", NULL, &policy, NULL);
        results[1] = flush(queue, NULL, 0, NULL);
        results[2] = flush(queue, L"http://localhost:59984/", 2, NULL);
        results[3] = certificate(queue, 1, 0, NULL, 0, &size, NULL);
        results[4] = certificate(queue, 1, 4, &info, sizeof(info), &size, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ok(0, "exception %#lx\n", _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    for (i = 0; i < ARRAYSIZE(results); i++)
        ok(results[i] == ERROR_INVALID_PARAMETER, "call %lu returned %lu\n", i, results[i]);
    HttpCloseRequestQueue(queue);
}

static void test_ordinary_user(HTTPAPI_VERSION version)
{
    SID_IDENTIFIER_AUTHORITY authority = {SECURITY_NT_AUTHORITY};
    SID_AND_ATTRIBUTES disabled = {0};
    HANDLE token = NULL, restricted = NULL;
    SC_HANDLE manager, service;
    BOOL member = TRUE, ret;

    ret = AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                   &disabled.Sid);
    ok(ret, "AllocateAndInitializeSid failed, error %lu\n", GetLastError());
    if (!ret)
        return;
    ret = OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_IMPERSONATE | TOKEN_QUERY, &token);
    ok(ret, "OpenProcessToken failed, error %lu\n", GetLastError());
    if (ret)
    {
        ret = CreateRestrictedToken(token, 0, 1, &disabled, 0, NULL, 0, NULL, &restricted);
        ok(ret, "CreateRestrictedToken failed, error %lu\n", GetLastError());
        CloseHandle(token);
    }
    if (ret)
    {
        ret = ImpersonateLoggedOnUser(restricted);
        ok(ret, "ImpersonateLoggedOnUser failed, error %lu\n", GetLastError());
        CloseHandle(restricted);
    }
    if (ret)
    {
        ok(CheckTokenMembership(NULL, disabled.Sid, &member) && !member, "still an administrator, error %lu\n", GetLastError());
        manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
        ok(manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
        service = manager ? OpenServiceW(manager, L"http", SERVICE_CHANGE_CONFIG) : NULL;
        ok(!service && GetLastError() == ERROR_ACCESS_DENIED, "the service can be changed, error %lu\n", GetLastError());
        if (service)
            CloseServiceHandle(service);
        if (manager)
            CloseServiceHandle(manager);
        ok_ret(HttpInitialize(version, HTTP_INITIALIZE_SERVER, NULL), NO_ERROR);
        ok_ret(HttpTerminate(HTTP_INITIALIZE_SERVER, NULL), NO_ERROR);
        ok(RevertToSelf(), "RevertToSelf failed, error %lu\n", GetLastError());
    }
    FreeSid(disabled.Sid);
}

START_TEST(objects)
{
    HTTPAPI_VERSION version = HTTPAPI_VERSION_2;
    HTTP_SERVER_SESSION_ID session;
    HTTP_URL_GROUP_ID group;
    HANDLE queue;
    ULONG ret;

    ok_ret(HttpCreateServerSession(version, &session, 0), ERROR_INVALID_HANDLE);
    ok_ret(HttpCreateRequestQueue(version, NULL, NULL, 0, &queue), ERROR_DLL_INIT_FAILED);
    ret = HttpInitialize(version, HTTP_INITIALIZE_SERVER, NULL);
    ok(ret == NO_ERROR, "HttpInitialize returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    test_ordinary_user(version);
    ret = HttpCreateServerSession(version, &session, 0);
    ok(ret == NO_ERROR, "HttpCreateServerSession returned %lu\n", ret);
    if (ret != NO_ERROR)
    {
        HttpTerminate(HTTP_INITIALIZE_SERVER, NULL);
        return;
    }
    test_object("session", session, FALSE, HttpSetServerSessionProperty, HttpQueryServerSessionProperty);
    ret = HttpCreateUrlGroup(session, &group, 0);
    ok(ret == NO_ERROR, "HttpCreateUrlGroup returned %lu\n", ret);
    if (ret == NO_ERROR)
        test_object("group", group, TRUE, HttpSetUrlGroupProperty, HttpQueryUrlGroupProperty);
    test_find(version, session);
    test_request_functions(version);
    test_cache_arguments(version);
    HttpCloseServerSession(session);
    HttpTerminate(HTTP_INITIALIZE_SERVER, NULL);
}
