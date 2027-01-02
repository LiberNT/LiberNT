/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What SHCoCreateInstance answers for a class that is not registered or cannot be loaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wctype.h>
#include <hostcheck.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#ifndef STATUS_NO_MEMORY
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#endif
#define swprintf _snwprintf
#include "dll/win32/shell32/wine/shellole.c"

/* What the registry has below the class. Without a value the server is NULL */
static const struct
{
    BOOL server_key, without_com;
    const WCHAR *server;
    HRESULT expected;
    UINT com_calls;
} classes[] =
{
    { FALSE, FALSE, NULL, REGDB_E_CLASSNOTREG, 1 },
    { TRUE, FALSE, L"C:\\missing.dll", HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND), 1 },
    { TRUE, TRUE, L"C:\\missing.dll", HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND), 0 },
    { TRUE, TRUE, L"C:\\other.dll", CO_E_ERRORINDLL, 0 },
    { TRUE, TRUE, L"", REGDB_E_CLASSNOTREG, 0 },
    { TRUE, TRUE, NULL, REGDB_E_CLASSNOTREG, 0 },
    { TRUE, TRUE, L"C:\\good.dll", S_OK, 0 },
    { TRUE, FALSE, L"C:\\good.dll", S_OK, 1 },
};
static const WCHAR *long_server;
static UINT current, com_calls, open_keys, objects, modules;
static DWORD last_error;

static HRESULT WINAPI object_QueryInterface(IClassFactory *iface, REFIID iid, void **object) { *object = NULL; return E_NOINTERFACE; }
static ULONG WINAPI object_AddRef(IClassFactory *iface) { return ++objects; }
static ULONG WINAPI object_Release(IClassFactory *iface) { return --objects; }
static HRESULT WINAPI object_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **object)
{
    objects++;
    *object = iface;
    return S_OK;
}
static const IClassFactoryVtbl object_vtbl = { object_QueryInterface, object_AddRef, object_Release, object_CreateInstance };
static IClassFactory object = { (IClassFactoryVtbl *)&object_vtbl };

static HRESULT CALLBACK good_class(REFCLSID clsid, REFIID iid, void **factory)
{
    objects++;
    *factory = &object;
    return S_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **factory) { *factory = NULL; return CLASS_E_CLASSNOTAVAILABLE; }
int WINAPI SHStringFromGUIDW(REFGUID guid, LPWSTR text, int count) { return _snwprintf(text, count, L"{class}") + 1; }
LPWSTR WINAPI PathFindFileNameW(LPCWSTR path) { return (LPWSTR)(wcsrchr(path, '\\') ? wcsrchr(path, '\\') + 1 : path); }
int WINAPI lstrcmpiW(LPCWSTR first, LPCWSTR second) { return _wcsicmp(first, second); }
WINBASEAPI DWORD WINAPI GetLastError(VOID) { return last_error; }
WINBASEAPI VOID WINAPI AcquireSRWLockShared(PSRWLOCK lock) { }
WINBASEAPI VOID WINAPI ReleaseSRWLockShared(PSRWLOCK lock) { }
WINBASEAPI VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK lock) { }
WINBASEAPI VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK lock) { }
int __cdecl ros_dbg_log(enum __wine_debug_class class, struct __wine_debug_channel *channel, const char *name, const char *function,
                        const int line, const char *format, ...) { return 1; }
unsigned char __cdecl __wine_dbg_get_channel_flags(struct __wine_debug_channel *channel) { return 0; }
const char *shdebugstr_guid(const struct _GUID *id) { return ""; }

WINADVAPI LSTATUS WINAPI RegOpenKeyExW(HKEY parent, LPCWSTR name, DWORD options, REGSAM access, PHKEY key)
{
    HOST_CHECK(!wcscmp(name, L"CLSID\\{class}\\InprocServer32"));
    if (!classes[current].server_key)
        return ERROR_FILE_NOT_FOUND;
    open_keys++;
    *key = (HKEY)0x10;
    return ERROR_SUCCESS;
}
WINADVAPI LSTATUS WINAPI RegCloseKey(HKEY key) { open_keys--; return ERROR_SUCCESS; }
DWORD WINAPI SHQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPVOID data, LPDWORD size)
{
    if (name)
        return !wcscmp(name, L"LoadWithoutCOM") && classes[current].without_com ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    if (!classes[current].server)
        return ERROR_FILE_NOT_FOUND;
    if (*size < (wcslen(long_server ? long_server : classes[current].server) + 1) * sizeof(WCHAR))
        return ERROR_MORE_DATA;
    wcscpy(data, long_server ? long_server : classes[current].server);
    return ERROR_SUCCESS;
}
WINBASEAPI HMODULE WINAPI LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags)
{
    if (!wcscmp(name, L"C:\\other.dll") || !wcscmp(name, L"C:\\good.dll"))
    {
        modules++;
        return (HMODULE)(name[3] == 'g' ? 2 : 1);
    }
    last_error = *name ? ERROR_MOD_NOT_FOUND : ERROR_INVALID_PARAMETER;
    return NULL;
}
WINBASEAPI BOOL WINAPI FreeLibrary(HMODULE module) { modules--; last_error = ERROR_SUCCESS; return TRUE; }
WINBASEAPI FARPROC WINAPI GetProcAddress(HMODULE module, LPCSTR name) { return module == (HMODULE)2 ? (FARPROC)good_class : NULL; }
HRESULT WINAPI CoCreateInstance(REFCLSID clsid, IUnknown *outer, DWORD context, REFIID iid, void **result)
{
    com_calls++;
    *result = NULL;
    if (!classes[current].server)
        return REGDB_E_CLASSNOTREG;
    if (wcscmp(classes[current].server, L"C:\\good.dll"))
        return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    objects++;
    *result = &object;
    return S_OK;
}

int main(void)
{
    static const CLSID clsid = { 0x6e2b6d27, 0x6a1c, 0x4b5f, { 0x8b, 0x0e, 0x5b, 0x1d, 0x3c, 0x1f, 0x7b, 0x01 } };

    for (current = 0; current < ARRAY_SIZE(classes); current++)
    {
        IClassFactory *result = (IClassFactory *)1;
        HRESULT hr;

        com_calls = modules = 0;
        hr = SHCoCreateInstance(NULL, &clsid, NULL, &IID_IClassFactory, (void **)&result);
        HOST_CHECK_MSG(hr == classes[current].expected, "class %u: %x and not %x", current, (unsigned)hr,
                       (unsigned)classes[current].expected);
        HOST_CHECK(result == (SUCCEEDED(classes[current].expected) ? &object : NULL));
        HOST_CHECK_MSG(com_calls == classes[current].com_calls, "class %u: COM asked %u times", current, com_calls);
        HOST_CHECK(!open_keys && (!modules || result) && objects == !!result);
        if (result)
            IClassFactory_Release(result);
    }
    for (current = 1; current <= 2; current++)
    {
        WCHAR path[MAX_PATH + 1];
        void *result;
        UINT i;

        for (i = 0; i < MAX_PATH; i++) path[i] = 'q';
        path[MAX_PATH] = 0;
        long_server = path;
        com_calls = 0;
        HOST_CHECK(SHCoCreateInstance(NULL, &clsid, NULL, &IID_IClassFactory, &result) == HRESULT_FROM_WIN32(ERROR_MORE_DATA));
        HOST_CHECK(!result && !com_calls && !open_keys && !modules);
        path[MAX_PATH - 1] = 0;
        HOST_CHECK(SHCoCreateInstance(NULL, &clsid, NULL, &IID_IClassFactory, &result) == HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));
        HOST_CHECK(!result && com_calls == classes[current].com_calls && !open_keys && !modules);
        long_server = NULL;
    }
    HOST_CHECK(SHCoCreateInstance(NULL, NULL, NULL, &IID_IClassFactory, (void **)&(void *){ 0 }) == REGDB_E_CLASSNOTREG);
    HOST_CHECK(SHCoCreateInstance(NULL, &clsid, NULL, &IID_IClassFactory, NULL) == E_POINTER);
    return HOST_CHECK_DONE();
}
