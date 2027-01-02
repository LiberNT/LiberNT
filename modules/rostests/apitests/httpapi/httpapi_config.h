/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for the HTTP Server API tests
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#pragma once

#include <apitest.h>
#define HTTPAPI_LINKAGE
#include <http.h>

#define PARAMETERS_KEY L"SYSTEM\\CurrentControlSet\\Services\\HTTP\\Parameters"

static inline void *get_httpapi(const char *name)
{
    void *proc = (void *)GetProcAddress(GetModuleHandleW(L"httpapi.dll"), name);

    ok(proc != NULL, "%s is missing\n", name);
    return proc;
}

static inline ULONG set_config(HTTP_SERVICE_CONFIG_ID id, void *config, ULONG length)
{
    return HttpSetServiceConfiguration(NULL, id, config, length, NULL);
}

static inline ULONG delete_config(HTTP_SERVICE_CONFIG_ID id, void *config, ULONG length)
{
    return HttpDeleteServiceConfiguration(NULL, id, config, length, NULL);
}

static inline ULONG query_config(HTTP_SERVICE_CONFIG_ID id, void *query, ULONG query_length, void *buffer,
                                 ULONG length, ULONG *needed)
{
    *needed = 0xdeadbeef;
    return HttpQueryServiceConfiguration(NULL, id, query, query_length, buffer, length, needed, NULL);
}

static inline DWORD get_parameter(const WCHAR *key, const WCHAR *name, DWORD type, void *data, DWORD size)
{
    WCHAR path[512] = PARAMETERS_KEY;
    DWORD found = 0;

    if (key)
    {
        wcscat(path, L"\\");
        wcscat(path, key);
    }
    if (RegGetValueW(HKEY_LOCAL_MACHINE, path, name, RRF_RT_ANY | RRF_NOEXPAND, &found, data, &size) || found != type)
        return ~0u;
    return size;
}

static inline BOOL has_parameter(const WCHAR *key, const WCHAR *name)
{
    WCHAR path[512] = PARAMETERS_KEY;

    if (key)
    {
        wcscat(path, L"\\");
        wcscat(path, key);
    }
    return RegGetValueW(HKEY_LOCAL_MACHINE, path, name, RRF_RT_ANY | RRF_NOEXPAND, NULL, NULL, NULL) !=
           ERROR_FILE_NOT_FOUND;
}

static inline BOOL has_key(const WCHAR *name)
{
    WCHAR path[512] = PARAMETERS_KEY L"\\";
    HKEY key;
    LONG ret;

    wcscat(path, name);
    ret = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key);
    if (!ret)
        RegCloseKey(key);
    if (ret != ERROR_SUCCESS && ret != ERROR_FILE_NOT_FOUND)
        ok(0, "cannot open %ls, error %ld\n", name, ret);
    return ret != ERROR_FILE_NOT_FOUND;
}

static inline BOOL has_host_binding(const WCHAR *class, const WCHAR *host, USHORT port)
{
    WCHAR path[512] = PARAMETERS_KEY L"\\", subkey[256], found[300], expected[300];
    DWORD index, length, size;
    BOOL match = FALSE;
    HKEY key;
    LONG ret;

    swprintf(expected, ARRAYSIZE(expected), L"%ls:%u", host, port);
    wcscat(path, class);
    ret = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key);
    if (ret == ERROR_FILE_NOT_FOUND)
        return FALSE;
    if (ret)
    {
        ok(0, "cannot open %ls, error %ld\n", class, ret);
        return TRUE;
    }
    for (index = 0; !match; index++)
    {
        length = ARRAYSIZE(subkey);
        if ((ret = RegEnumKeyExW(key, index, subkey, &length, NULL, NULL, NULL, NULL)))
            break;
        size = sizeof(found);
        match = !RegGetValueW(key, subkey, L"HostnamePort", RRF_RT_REG_SZ, NULL, found, &size) && !_wcsicmp(found, expected);
    }
    if (!match && ret != ERROR_NO_MORE_ITEMS)
        ok(0, "cannot enumerate %ls, error %ld\n", class, ret);
    RegCloseKey(key);
    return match || ret != ERROR_NO_MORE_ITEMS;
}

static inline HANDLE lock_configuration(void)
{
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Global\\httpapi_apitest_configuration");
    DWORD ret;

    ok(mutex != NULL, "cannot create the mutex, error %lu\n", GetLastError());
    if (!mutex)
        return NULL;
    ret = WaitForSingleObject(mutex, 60000);
    if (ret == WAIT_ABANDONED)
        trace("Another run ended without releasing the configuration\n");
    ok(ret == WAIT_OBJECT_0 || ret == WAIT_ABANDONED, "another run holds the configuration, wait returned %lu\n", ret);
    if (ret == WAIT_OBJECT_0 || ret == WAIT_ABANDONED)
        return mutex;
    CloseHandle(mutex);
    return NULL;
}

static inline void unlock_configuration(HANDLE mutex)
{
    ok(ReleaseMutex(mutex), "cannot release the mutex, error %lu\n", GetLastError());
    CloseHandle(mutex);
}

static inline BOOL is_administrator(void)
{
    SID_IDENTIFIER_AUTHORITY authority = {SECURITY_NT_AUTHORITY};
    BOOL ret, member = FALSE;
    SID *sid;

    ret = AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                   (void **)&sid);
    ok(ret, "AllocateAndInitializeSid failed, error %lu\n", GetLastError());
    if (!ret)
        return FALSE;
    ret = CheckTokenMembership(NULL, sid, &member);
    ok(ret, "CheckTokenMembership failed, error %lu\n", GetLastError());
    FreeSid(sid);
    return ret && member;
}

#define ok_refused(id, config, length, expected) \
do \
{ \
    ULONG ret_ = set_config(id, config, length); \
    ok(ret_ == (expected), "setting " #id " returned %lu, expected %lu\n", ret_, (ULONG)(expected)); \
    if (ret_ == NO_ERROR) \
        ok(0, "deleting it returned %lu\n", delete_config(id, config, length)); \
} while (0)

#define ok_ret(expression, expected) \
do \
{ \
    ULONG ret_ = (expression); \
    ok(ret_ == (expected), #expression " returned %lu, expected %lu\n", ret_, (ULONG)(expected)); \
} while (0)
