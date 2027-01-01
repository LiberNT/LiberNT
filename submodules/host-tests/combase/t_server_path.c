/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which module COM loads for the server a class has in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wctype.h>
#include <hostcheck.h>

#define wcsdup _wcsdup
#define wcsicmp _wcsicmp
#include "dll/win32/combase/apartment.c"

#define SERVER_KEY ((HKEY)0x10)
#define MODULE ((HMODULE)0x20)
#define VARIABLE L"%SystemRoot%"
#define FOLDER L"C:\\Windows"

static DWORD value_type, value_size, last_error;
static const void *value;
static WCHAR loaded[2000];
static UINT loads, requests;

WINBASEAPI VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION section) { }
WINBASEAPI VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION section) { }
WINBASEAPI DWORD WINAPI GetLastError(VOID) { return last_error; }
int WINAPI lstrlenW(LPCWSTR text) { return (int)wcslen(text); }
LPWSTR WINAPI lstrcpynW(LPWSTR target, LPCWSTR source, int count)
{
    int i;

    for (i = 0; i < count - 1 && source[i]; i++) target[i] = source[i];
    target[i] = 0;
    return target;
}
int __cdecl ros_dbg_log(enum __wine_debug_class class, struct __wine_debug_channel *channel, const char *name, const char *function,
                        const int line, const char *format, ...) { return 1; }
unsigned char __cdecl __wine_dbg_get_channel_flags(struct __wine_debug_channel *channel) { return 0; }
const char *__cdecl wine_dbg_sprintf(const char *format, ...) { return ""; }
const char *__cdecl wine_dbgstr_wn(const WCHAR *text, int length) { return ""; }

WINBASEAPI DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR source, LPWSTR target, DWORD count)
{
    const WCHAR *variable = wcsstr(source, VARIABLE);
    WCHAR text[2000];
    DWORD length;

    wcscpy(text, source);
    if (variable)
    {
        wcscpy(text + (variable - source), FOLDER);
        wcscat(text, variable + wcslen(VARIABLE));
    }
    length = (DWORD)wcslen(text) + 1;
    if (length <= count) wcscpy(target, text);
    return length;
}
WINADVAPI LSTATUS WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    const DWORD room = *size;

    if (name || !value) return ERROR_FILE_NOT_FOUND;
    if (type) *type = value_type;
    *size = value_size;
    if (!data) return ERROR_SUCCESS;
    if (room < value_size) return ERROR_MORE_DATA;
    memcpy(data, value, value_size);
    return ERROR_SUCCESS;
}
WINADVAPI LSTATUS WINAPI RegGetValueW(HKEY key, LPCWSTR sub_key, LPCWSTR name, DWORD flags, LPDWORD type, PVOID data, LPDWORD size)
{
    WCHAR text[2000], expanded[2000];
    DWORD room = *size;

    HOST_CHECK(!sub_key && !name && flags == RRF_RT_REG_SZ);
    if (!value) return ERROR_FILE_NOT_FOUND;
    if (value_type != REG_SZ && value_type != REG_EXPAND_SZ) return ERROR_UNSUPPORTED_TYPE;
    memcpy(text, value, value_size);
    text[value_size / sizeof(WCHAR)] = 0;
    if (value_type == REG_EXPAND_SZ) ExpandEnvironmentStringsW(text, expanded, ARRAY_SIZE(expanded));
    else wcscpy(expanded, text);
    *size = (DWORD)(wcslen(expanded) + 1) * sizeof(WCHAR);
    if (!data) return ERROR_SUCCESS;
    if (room < *size) return ERROR_MORE_DATA;
    wcscpy(data, expanded);
    return ERROR_SUCCESS;
}

static HRESULT WINAPI class_object(REFCLSID clsid, REFIID iid, void **object)
{
    requests++;
    *object = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}
WINBASEAPI HMODULE WINAPI LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags)
{
    loads++;
    wcscpy(loaded, name);
    last_error = *name ? ERROR_MOD_NOT_FOUND : ERROR_INVALID_PARAMETER;
    return wcsstr(name, L"good.dll") ? MODULE : NULL;
}
WINBASEAPI BOOL WINAPI FreeLibrary(HMODULE module) { return TRUE; }
WINBASEAPI FARPROC WINAPI GetProcAddress(HMODULE module, LPCSTR name)
{
    return !strcmp(name, "DllGetClassObject") ? (FARPROC)class_object : NULL;
}
WINBASEAPI BOOL WINAPI ActivateActCtx(HANDLE context, ULONG_PTR *cookie) { return TRUE; }
WINBASEAPI BOOL WINAPI DeactivateActCtx(DWORD flags, ULONG_PTR cookie) { return TRUE; }
WINBASEAPI DWORD WINAPI SearchPathW(LPCWSTR path, LPCWSTR name, LPCWSTR extension, DWORD count, LPWSTR buffer, LPWSTR *part)
{
    if (wcscmp(name, L"good")) return 0;
    wcscpy(buffer, L"C:\\app\\good.dll");
    return (DWORD)wcslen(buffer);
}

static const CLSID clsid = { 0x6e2b6d27, 0x6a1c, 0x4b5f, { 0x8b, 0x0e, 0x5b, 0x1d, 0x3c, 0x1f, 0x7b, 0x01 } };

/* The module that is loaded, or NULL when the class counts as not registered. A class is asked in this apartment or for another one */
static void check_apartment(const struct class_reg_data *data, const char *name, const WCHAR *module, HRESULT expected, BOOL hosted)
{
    struct host_object_params params = { .regdata = *data, .clsid = clsid, .iid = IID_IClassFactory, .apartment_threaded = TRUE };
    struct apartment apt = { .main = TRUE };
    struct apartment_loaded_dll *entry, *next;
    void *object = NULL;
    HRESULT hr;

    list_init(&apt.loaded_dlls);
    loads = requests = 0;
    loaded[0] = 0;
    if (hosted) hr = apartment_hostobject(&apt, &params);
    else hr = apartment_get_inproc_class_object(&apt, data, &clsid, &IID_IClassFactory, CLSCTX_INPROC_SERVER, &object);
    HOST_CHECK_MSG(hr == expected, "%s: %x and not %x", name, (unsigned)hr, (unsigned)expected);
    HOST_CHECK_MSG(loads == !!module && !wcscmp(loaded, module ? module : L""), "%s: %u loads", name, loads);
    HOST_CHECK(requests == (expected == CLASS_E_CLASSNOTAVAILABLE));
    LIST_FOR_EACH_ENTRY_SAFE(entry, next, &apt.loaded_dlls, struct apartment_loaded_dll, entry)
    {
        list_remove(&entry->entry);
        list_remove(&entry->dll->entry);
        free(entry->dll->library_name);
        free(entry->dll);
        free(entry);
    }
}

static void check(const struct class_reg_data *data, const char *name, const WCHAR *module, HRESULT expected)
{
    check_apartment(data, name, module, expected, FALSE);
    check_apartment(data, name, module, expected, TRUE);
}

static void check_value(const char *name, DWORD type, const void *data, DWORD size, const WCHAR *module, HRESULT expected)
{
    const struct class_reg_data registry = { .origin = CLASS_REG_REGISTRY, .u.hkey = SERVER_KEY };
    void *copy = data ? malloc(size + 1) : NULL;

    if (data) memcpy(copy, data, size);
    value = copy;
    value_type = type;
    value_size = size;
    check(&registry, name, module, expected);
    free(copy);
}

int main(int argc, char **argv)
{
#define TEXT_OF(text) text, sizeof(text)
    static const UINT lengths[] = { 100, 258, 259, 260, 261, 262, 1000 };
    static const WCHAR good[] = L"good.dll";
    const HRESULT unknown = CLASS_E_CLASSNOTAVAILABLE, missing = HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    struct class_reg_data manifest = { .origin = CLASS_REG_ACTCTX };
    WCHAR path[1001];
    UINT i, k;

    if (argc < 2 || !strcmp(argv[1], "values"))
    {
        check_value("no value", REG_SZ, NULL, 0, NULL, REGDB_E_CLASSNOTREG);
        check_value("empty", REG_SZ, TEXT_OF(L""), NULL, REGDB_E_CLASSNOTREG);
        check_value("size 0", REG_SZ, L"", 0, NULL, REGDB_E_CLASSNOTREG);
        check_value("empty to expand", REG_EXPAND_SZ, TEXT_OF(L""), NULL, REGDB_E_CLASSNOTREG);
        check_value("empty quotes", REG_SZ, TEXT_OF(L"\"\""), NULL, REGDB_E_CLASSNOTREG);
        check_value("blank", REG_SZ, TEXT_OF(L" "), NULL, REGDB_E_CLASSNOTREG);
        check_value("number", REG_DWORD, L"ab", 4, NULL, REGDB_E_CLASSNOTREG);
        check_value("binary", REG_BINARY, TEXT_OF(L"good.dll"), NULL, REGDB_E_CLASSNOTREG);
        check_value("name", REG_SZ, good, sizeof(good), good, unknown);
        check_value("quoted", REG_SZ, TEXT_OF(L"\"good.dll\""), good, unknown);
        check_value("to expand", REG_EXPAND_SZ, TEXT_OF(VARIABLE L"\\good.dll"), FOLDER L"\\good.dll", unknown);
        check_value("quoted, to expand", REG_EXPAND_SZ, TEXT_OF(L"\"" VARIABLE L"\\good.dll\""), FOLDER L"\\good.dll", unknown);
        check_value("blanks around", REG_SZ, TEXT_OF(L"  good.dll "), good, unknown);
        check_value("blanks around quotes", REG_SZ, TEXT_OF(L" \"good.dll\"  "), good, unknown);
        check_value("blanks to expand", REG_EXPAND_SZ, TEXT_OF(L" " VARIABLE L"\\good.dll "), FOLDER L"\\good.dll", unknown);
        check_value("blank in quotes", REG_SZ, TEXT_OF(L"\" \""), L" ", missing);
        check_value("tab", REG_SZ, TEXT_OF(L"\tnone.dll"), L"\tnone.dll", missing);
        check_value("one quote", REG_SZ, TEXT_OF(L"\""), L"", HRESULT_FROM_WIN32(ERROR_INVALID_PARAMETER));
        check_value("open quote", REG_SZ, TEXT_OF(L"\"good.dll"), good, unknown);
        check_value("closing quote", REG_SZ, TEXT_OF(L"none.dll\""), L"none.dll\"", missing);
        check_value("double quotes", REG_SZ, TEXT_OF(L"\"\"none.dll\"\""), L"\"none.dll\"", missing);
        check_value("text after the quotes", REG_SZ, TEXT_OF(L"\"none.dll\" -x"), L"none.dll\" -x", missing);
        check_value("text before the quotes", REG_SZ, TEXT_OF(L"x\"none.dll\""), L"x\"none.dll\"", missing);
        check_value("zero inside", REG_SZ, TEXT_OF(L"good.dll\0abc"), good, unknown);
        check_value("several strings", REG_MULTI_SZ, TEXT_OF(L"good.dll\0"), NULL, REGDB_E_CLASSNOTREG);
        check_value("variable that stays", REG_SZ, TEXT_OF(VARIABLE L"\\none.dll"), VARIABLE L"\\none.dll", missing);

        manifest.u.actctx.module_name = L"good";
        manifest.u.actctx.threading_model = ThreadingModel_Both;
        check(&manifest, "manifest", L"C:\\app\\good.dll", unknown);
        manifest.u.actctx.module_name = L"none";
        check(&manifest, "manifest without the module", NULL, REGDB_E_CLASSNOTREG);
    }
    if (argc < 2 || !strcmp(argv[1], "unterminated"))
        check_value("without its end", REG_SZ, good, sizeof(good) - sizeof(WCHAR), good, unknown);
    for (i = 0; i < ARRAY_SIZE(lengths); i++)
    {
        if (argc > 1 && (UINT)atoi(argv[1]) != lengths[i]) continue;
        for (k = 0; k < lengths[i]; k++) path[k] = 'q';
        path[k] = 0;
        check_value("long name", REG_SZ, path, (lengths[i] + 1) * sizeof(WCHAR), path, missing);
        check_value("long name to expand", REG_EXPAND_SZ, path, (lengths[i] + 1) * sizeof(WCHAR), path, missing);
    }
    return HOST_CHECK_DONE();
}
