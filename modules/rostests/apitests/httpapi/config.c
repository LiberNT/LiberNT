/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the cache, setting and timeout configuration
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include "httpapi_config.h"

static void check_cache(ULONG key, ULONG size, ULONG expected)
{
    HTTP_SERVICE_CONFIG_CACHE_SET set = {key, size};
    ULONG value = 0, length, ret;

    ret = set_config(HttpServiceConfigCache, &set, sizeof(set));
    ok(ret == NO_ERROR, "key %lu: setting %#lx returned %lu\n", key, size, ret);
    ret = query_config(HttpServiceConfigCache, &key, sizeof(key), &value, sizeof(value), &length);
    ok(ret == NO_ERROR && value == expected, "key %lu: %#lx became %#lx (%lu)\n", key, size, value, ret);
}

static void test_cache(void)
{
    static const struct { ULONG value, expected; } values[] =
    {
        {1, 0x1000}, {0x17ff, 0x1000}, {0x1800, 0x2000}, {0x2001, 0x2000}, {0x5ffff, 0x40000}, {0x60000, 0x80000},
        {0xffffff, 0x1000000}, {0x1000001, 0x1000000}, {0xffffffff, 0x1000000},
    };
    static const WCHAR *const names[] = {L"UriMaxUriBytes", L"UriCacheRangeChunk"};
    static const ULONG defaults[] = {0x40000, 0x10000};
    HTTP_SERVICE_CONFIG_CACHE_SET set;
    ULONG key, value, length, ret, i;
    HKEY registry;

    if (has_parameter(NULL, names[0]) || has_parameter(NULL, names[1]))
    {
        skip("The cache is configured\n");
    }
    else
    {
        for (key = 0; key < 2; key++)
        {
            value = 0;
            ret = query_config(HttpServiceConfigCache, &key, sizeof(key), &value, sizeof(value), &length);
            ok(ret == NO_ERROR && value == defaults[key], "key %lu: default query returned %lu, %#lx\n", key, ret, value);
            ok(length == sizeof(value), "key %lu: length %lu\n", key, length);
        }
        check_cache(1, 0x80000, 0x40000);
        for (key = 0; key < 2; key++)
        {
            for (i = 0; i < ARRAYSIZE(values); i++)
                check_cache(key, values[i].value, values[i].expected);
            ok(get_parameter(NULL, names[key], REG_DWORD, &value, sizeof(value)) == sizeof(value) && value == 0x1000000,
               "%ls is not in the registry\n", names[key]);
            set.KeyDesc = key;
            set.ParamDesc = 0;
            ok_ret(set_config(HttpServiceConfigCache, &set, sizeof(set)), ERROR_INVALID_PARAMETER);
            ok_ret(delete_config(HttpServiceConfigCache, &set, sizeof(set)), ERROR_INVALID_PARAMETER);
        }
        check_cache(0, 0x1000, 0x1000);
        key = 1;
        ok_ret(query_config(HttpServiceConfigCache, &key, sizeof(key), &value, sizeof(value), &length), NO_ERROR);
        ok(value == 0x1000000, "the chunk size became %#lx\n", value);
        check_cache(1, 0x2000, 0x1000);

        for (key = 0; key < 2; key++)
            check_cache(key, defaults[key], defaults[key]);
        ret = RegOpenKeyExW(HKEY_LOCAL_MACHINE, PARAMETERS_KEY, 0, KEY_SET_VALUE, &registry);
        ok(ret == ERROR_SUCCESS, "cannot open the parameters, error %lu\n", ret);
        if (ret == ERROR_SUCCESS)
        {
            for (key = 0; key < 2; key++)
                ok_ret(RegDeleteValueW(registry, names[key]), ERROR_SUCCESS);
            RegCloseKey(registry);
        }
    }

    key = 0;
    ok_ret(query_config(HttpServiceConfigCache, &key, sizeof(key), NULL, 0, &length), ERROR_MORE_DATA);
    ok(length == sizeof(value), "length %lu\n", length);
    ok_ret(query_config(HttpServiceConfigCache, &key, sizeof(key) - 1, &value, sizeof(value), &length), ERROR_INVALID_PARAMETER);
    ok_ret(query_config(HttpServiceConfigCache, &key, sizeof(key) + 1, &value, sizeof(value), &length), ERROR_INVALID_PARAMETER);
    key = 2;
    ok_ret(query_config(HttpServiceConfigCache, &key, sizeof(key), &value, sizeof(value), &length), ERROR_INVALID_PARAMETER);
    set.KeyDesc = 2;
    set.ParamDesc = 0x1000;
    ok_ret(set_config(HttpServiceConfigCache, &set, sizeof(set)), ERROR_INVALID_PARAMETER);
    ok_ret(set_config(HttpServiceConfigCache, &set, sizeof(set) - 1), ERROR_INSUFFICIENT_BUFFER);
    ok_ret(set_config(HttpServiceConfigCache, NULL, sizeof(set)), ERROR_NOACCESS);
}

static void test_setting(void)
{
    HTTP_SERVICE_CONFIG_SETTING_SET set = {HttpTlsThrottle, 0x7fffffff};
    ULONG key = HttpTlsThrottle, value = 0xdeadbeef, length, ret;

    ret = query_config(HttpServiceConfigSetting, &key, sizeof(key), &value, sizeof(value), &length);
    ok(ret == NO_ERROR, "query returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    if (has_parameter(NULL, L"AscThrottleLimit"))
    {
        skip("The setting is %#lx\n", value);
        return;
    }
    ok(value == 0, "default value %#lx\n", value);
    ok_ret(set_config(HttpServiceConfigSetting, &set, sizeof(set)), NO_ERROR);
    ok_ret(query_config(HttpServiceConfigSetting, &key, sizeof(key), &value, sizeof(value), &length), NO_ERROR);
    ok(value == 0x7fffffff, "value %#lx\n", value);
    ok(get_parameter(NULL, L"AscThrottleLimit", REG_DWORD, &value, sizeof(value)) == sizeof(value), "not in the registry\n");
    ok_ret(delete_config(HttpServiceConfigSetting, &set, sizeof(set)), NO_ERROR);
    ok_ret(delete_config(HttpServiceConfigSetting, &set, sizeof(set)), ERROR_FILE_NOT_FOUND);
    set.ParamDesc = 0x80000000;
    ok_refused(HttpServiceConfigSetting, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    set.ParamDesc = 1;
    set.KeyDesc = HttpNone;
    ok_refused(HttpServiceConfigSetting, &set, sizeof(set), ERROR_INVALID_PARAMETER);
    ok_ret(delete_config(HttpServiceConfigSetting, &set, sizeof(set)), ERROR_INVALID_PARAMETER);
}

static void test_refused_settings(void)
{
    SOCKADDR_IN in = {AF_INET};
    HTTP_SERVICE_CONFIG_IP_LISTEN_PARAM listen = {sizeof(in), (SOCKADDR *)&in};
    HTTP_SERVICE_CONFIG_URLACL_SET acl = {{(WCHAR *)L"http://+:59987/refused/"}, {(WCHAR *)L"D:(A;;GX;;;WD)"}};
    ULONG ret;

    in.sin_addr.s_addr = 0x0200007f;
    if (has_parameter(NULL, L"ListenOnlyList"))
    {
        skip("The machine has a listen list\n");
    }
    else
    {
        ret = set_config(HttpServiceConfigIPListenList, &listen, sizeof(listen));
        ok(ret == NO_ERROR || ret == ERROR_CALL_NOT_IMPLEMENTED, "listen list returned %lu\n", ret);
        ok(has_parameter(NULL, L"ListenOnlyList") == (ret == NO_ERROR), "listen list returned %lu but its value disagrees\n", ret);
        if (ret == NO_ERROR || ret == ERROR_CALL_NOT_IMPLEMENTED)
            ok_ret(delete_config(HttpServiceConfigIPListenList, &listen, sizeof(listen)), ret);
        ok(!has_parameter(NULL, L"ListenOnlyList"), "the listen list was kept\n");
    }

    if (has_parameter(L"UrlAclInfo", acl.KeyDesc.pUrlPrefix))
    {
        skip("The URL is already reserved\n");
        return;
    }
    ret = set_config(HttpServiceConfigUrlAclInfo, &acl, sizeof(acl));
    ok(ret == NO_ERROR || ret == ERROR_CALL_NOT_IMPLEMENTED, "reservation returned %lu\n", ret);
    ok(has_parameter(L"UrlAclInfo", acl.KeyDesc.pUrlPrefix) == (ret == NO_ERROR), "reservation returned %lu but its value disagrees\n", ret);
    if (ret == NO_ERROR || ret == ERROR_CALL_NOT_IMPLEMENTED)
        ok_ret(delete_config(HttpServiceConfigUrlAclInfo, &acl, sizeof(acl)), ret);
    ok(!has_parameter(L"UrlAclInfo", acl.KeyDesc.pUrlPrefix), "the reservation was kept\n");
}

static void test_arguments(void)
{
    static const ULONG sizes[] = {ERROR_INSUFFICIENT_BUFFER, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER,
                                  ERROR_INSUFFICIENT_BUFFER, ERROR_INSUFFICIENT_BUFFER, ERROR_INVALID_PARAMETER,
                                  ERROR_INVALID_PARAMETER, ERROR_INSUFFICIENT_BUFFER, ERROR_INSUFFICIENT_BUFFER,
                                  ERROR_INSUFFICIENT_BUFFER, ERROR_INSUFFICIENT_BUFFER, ERROR_INVALID_PARAMETER,
                                  ERROR_INSUFFICIENT_BUFFER};
    OVERLAPPED overlapped = {0};
    BYTE data[1024] = {0};
    ULONG id, ret;

    for (id = 0; id < ARRAYSIZE(sizes); id++)
    {
        if (id == HttpServiceConfigIPListenList || id == HttpServiceConfigUrlAclInfo)
            continue;
        ret = set_config(id, NULL, 0);
        ok(ret == ERROR_INVALID_PARAMETER, "id %lu: set without data returned %lu\n", id, ret);
        ret = set_config(id, data, 1);
        ok(ret == sizes[id], "id %lu: one-byte set returned %lu\n", id, ret);
        ret = set_config(id, data, sizeof(data));
        ok(ret == ERROR_INVALID_PARAMETER, "id %lu: zero set returned %lu\n", id, ret);
        ret = HttpSetServiceConfiguration((HANDLE)1, id, data, sizeof(data), NULL);
        ok(ret == ERROR_INVALID_PARAMETER, "id %lu: set with a handle returned %lu\n", id, ret);
        ret = HttpSetServiceConfiguration(NULL, id, data, sizeof(data), &overlapped);
        ok(ret == ERROR_INVALID_PARAMETER, "id %lu: overlapped set returned %lu\n", id, ret);
        ret = HttpDeleteServiceConfiguration((HANDLE)1, id, data, sizeof(data), NULL);
        ok(ret == ERROR_INVALID_PARAMETER, "id %lu: delete with a handle returned %lu\n", id, ret);
        ret = HttpQueryServiceConfiguration((HANDLE)1, id, data, sizeof(data), NULL, 0, NULL, NULL);
        ok(ret == ERROR_INVALID_PARAMETER, "id %lu: query with a handle returned %lu\n", id, ret);
    }
    ok_ret(set_config(13, data, sizeof(data)), ERROR_INVALID_PARAMETER);
    ok_ret(delete_config(13, data, sizeof(data)), ERROR_INVALID_PARAMETER);
    ok_ret(HttpQueryServiceConfiguration(NULL, 13, data, sizeof(data), NULL, 0, NULL, NULL), ERROR_INVALID_PARAMETER);
}

static void test_initialization(void)
{
    HTTPAPI_VERSION version = HTTPAPI_VERSION_2;
    HTTP_SERVICE_CONFIG_TIMEOUT_KEY key = HeaderWaitTimeout;
    HTTP_SERVER_SESSION_ID session = 0;
    USHORT seconds;
    HANDLE queue = NULL;
    ULONG length;

    ok_ret(query_config(HttpServiceConfigTimeout, &key, sizeof(key), &seconds, sizeof(seconds), &length), ERROR_INVALID_HANDLE);
    ok_ret(HttpCreateServerSession(version, &session, 0), ERROR_INVALID_HANDLE);
    ok_ret(HttpCreateRequestQueue(version, NULL, NULL, 0, &queue), ERROR_DLL_INIT_FAILED);

    ok_ret(HttpInitialize(version, HTTP_INITIALIZE_CONFIG, NULL), NO_ERROR);
    ok_ret(HttpInitialize(version, HTTP_INITIALIZE_CONFIG, NULL), NO_ERROR);
    ok_ret(HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL), NO_ERROR);
    ok_ret(query_config(HttpServiceConfigTimeout, &key, sizeof(key), &seconds, sizeof(seconds), &length), NO_ERROR);
    ok_ret(HttpCreateServerSession(version, &session, 0), ERROR_INVALID_HANDLE);
    ok_ret(HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL), NO_ERROR);
    ok_ret(query_config(HttpServiceConfigTimeout, &key, sizeof(key), &seconds, sizeof(seconds), &length), ERROR_INVALID_HANDLE);

    ok_ret(HttpInitialize(version, HTTP_INITIALIZE_SERVER | HTTP_INITIALIZE_CONFIG, NULL), NO_ERROR);
    ok_ret(HttpTerminate(HTTP_INITIALIZE_SERVER, NULL), NO_ERROR);
    ok_ret(query_config(HttpServiceConfigTimeout, &key, sizeof(key), &seconds, sizeof(seconds), &length), NO_ERROR);
    ok_ret(HttpCreateServerSession(version, &session, 0), ERROR_INVALID_HANDLE);
}

START_TEST(config)
{
    HANDLE mutex;

    test_initialization();
    test_arguments();
    if (!is_administrator())
    {
        skip("Not running as an administrator\n");
        HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL);
        return;
    }
    if (!(mutex = lock_configuration()))
    {
        HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL);
        return;
    }
    test_refused_settings();
    test_cache();
    test_setting();
    unlock_configuration(mutex);
    HttpTerminate(HTTP_INITIALIZE_CONFIG, NULL);
}
