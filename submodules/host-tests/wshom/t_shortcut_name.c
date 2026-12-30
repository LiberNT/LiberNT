/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A script names a shortcut relative to the directory that is current when it creates the shortcut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wctype.h>
#include <hostcheck.h>

static unsigned short *copy_text(const unsigned short *text)
{
    size_t size = 0;
    unsigned short *copy;

    if (!text)
        return NULL;
    while (text[size++])
        ;
    copy = malloc(size * sizeof(*copy));
    memcpy(copy, text, size * sizeof(*copy));
    return copy;
}

#define wcsdup copy_text
#define _wcsdup copy_text
#define wcsicmp _wcsicmp

#include "dll/win32/wshom.ocx/shell.c"

static WCHAR current[MAX_PATH], loaded[0x1000], saved[0x1000];
static UINT saves, loads, links;
static BOOL grows;

/* Joins a relative name to the current directory, as the path of a link that a script asks for */
WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR name, DWORD count, LPWSTR buffer, LPWSTR *file)
{
    static WCHAR text[0x2000];
    DWORD length;

    if (!name || !*name)
        return 0;
    if (name[1] == ':')
        text[0] = 0;
    else
        wcscpy(text, current);
    if (text[0] && name[0] != '\\')
        wcscat(text, L"\\");
    wcscat(text, name[0] == '.' && name[1] == '\\' ? name + 2 : name);
    length = wcslen(text);
    /* Another thread chooses a longer directory between the two calls */
    if (grows)
        wcscat(current, L"\\longer");
    if (length >= count)
        return length + 1;
    wcscpy(buffer, text);
    return length;
}

static HRESULT WINAPI file_QueryInterface(IPersistFile *iface, REFIID iid, void **object) { *object = NULL; return E_NOINTERFACE; }
static ULONG WINAPI file_AddRef(IPersistFile *iface) { return ++links; }
static ULONG WINAPI file_Release(IPersistFile *iface) { return --links; }
static HRESULT WINAPI file_GetClassID(IPersistFile *iface, CLSID *clsid) { return E_NOTIMPL; }
static HRESULT WINAPI file_IsDirty(IPersistFile *iface) { return S_FALSE; }
static HRESULT WINAPI file_Load(IPersistFile *iface, LPCOLESTR name, DWORD mode)
{
    loads++;
    wcscpy(loaded, name);
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}
static HRESULT WINAPI file_Save(IPersistFile *iface, LPCOLESTR name, BOOL remember)
{
    /* The link object takes full names only */
    if (name[1] != ':')
        return E_INVALIDARG;
    saves++;
    wcscpy(saved, name);
    return S_OK;
}
static HRESULT WINAPI file_SaveCompleted(IPersistFile *iface, LPCOLESTR name) { return S_OK; }
static HRESULT WINAPI file_GetCurFile(IPersistFile *iface, LPOLESTR *name) { return E_NOTIMPL; }

static const IPersistFileVtbl file_vtbl =
{
    file_QueryInterface, file_AddRef, file_Release, file_GetClassID, file_IsDirty, file_Load, file_Save, file_SaveCompleted,
    file_GetCurFile
};
static IPersistFile file = { (IPersistFileVtbl *)&file_vtbl };

static HRESULT WINAPI link_QueryInterface(IShellLinkW *iface, REFIID iid, void **object)
{
    *object = IsEqualIID(iid, &IID_IPersistFile) ? &file : NULL;
    if (!*object)
        return E_NOINTERFACE;
    links++;
    return S_OK;
}
static ULONG WINAPI link_AddRef(IShellLinkW *iface) { return ++links; }
static ULONG WINAPI link_Release(IShellLinkW *iface) { return --links; }

static const IShellLinkWVtbl link_vtbl = { link_QueryInterface, link_AddRef, link_Release };
static IShellLinkW shell_link = { (IShellLinkWVtbl *)&link_vtbl };

HRESULT WINAPI CoCreateInstance(REFCLSID clsid, IUnknown *outer, DWORD context, REFIID iid, void **object)
{
    HOST_CHECK(IsEqualCLSID(clsid, &CLSID_ShellLink) && IsEqualIID(iid, &IID_IShellLinkW));
    links++;
    *object = &shell_link;
    return S_OK;
}

BSTR WINAPI SysAllocString(const OLECHAR *text) { return copy_text(text); }
void WINAPI SysFreeString(BSTR text) { free(text); }
void init_classinfo(const GUID *guid, IUnknown *outer, struct provideclassinfo *classinfo) { }
int __cdecl ros_dbg_log(enum __wine_debug_class class, struct __wine_debug_channel *channel, const char *name, const char *function,
                        const int line, const char *format, ...) { return 1; }
unsigned char __cdecl __wine_dbg_get_channel_flags(struct __wine_debug_channel *channel) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *text, int count) { return ""; }
const char *wine_dbg_sprintf(const char *format, ...) { return ""; }

/* The current directory is another one when the link is saved */
static void check_name(const WCHAR *name, const WCHAR *expected)
{
    IDispatch *object = NULL;
    IWshShortcut *shortcut;
    BSTR full = NULL;
    HRESULT hr;

    loads = saves = 0;
    loaded[0] = saved[0] = 0;
    wcscpy(current, L"C:\\scripts");
    hr = WshShell3_CreateShortcut(&WshShell3.IWshShell3_iface, (BSTR)name, &object);
    HOST_CHECK(hr == S_OK && object);
    if (!object)
        return;
    shortcut = (IWshShortcut *)object;
    HOST_CHECK(loads == 1 && !wcscmp(loaded, expected));
    wcscpy(current, L"C:\\elsewhere");
    hr = IWshShortcut_get_FullName(shortcut, &full);
    HOST_CHECK(hr == S_OK && full && !wcscmp(full, expected));
    SysFreeString(full);
    hr = IWshShortcut_Save(shortcut);
    HOST_CHECK_MSG(hr == S_OK, "save %x", (unsigned)hr);
    HOST_CHECK(saves == 1 && !wcscmp(saved, expected));
    HOST_CHECK(!IWshShortcut_Release(shortcut) && !links);
}

int main(void)
{
    static WCHAR name[600], expected[620];
    IDispatch *object = NULL;
    IWshShortcut *shortcut;

    check_name(L"script.lnk", L"C:\\scripts\\script.lnk");
    check_name(L".\\script.lnk", L"C:\\scripts\\script.lnk");
    check_name(L"D:\\folder\\script.lnk", L"D:\\folder\\script.lnk");

    /* A name is not limited to MAX_PATH */
    for (UINT i = 0; i < 590; i++)
        name[i] = 'a' + i % 26;
    wcscat(name, L".lnk");
    wcscpy(expected, L"C:\\scripts\\");
    wcscat(expected, name);
    check_name(name, expected);

    /* No name and no shortcut without one */
    HOST_CHECK(FAILED(WshShell3_CreateShortcut(&WshShell3.IWshShell3_iface, (BSTR)L"", &object)) && !object && !links);
    HOST_CHECK(FAILED(WshShell3_CreateShortcut(&WshShell3.IWshShell3_iface, NULL, &object)) && !object && !links);

    /* The name is a whole one or none when the directory changes in between */
    wcscpy(current, L"C:\\scripts");
    grows = TRUE;
    loaded[0] = 0;
    if (SUCCEEDED(WshShell3_CreateShortcut(&WshShell3.IWshShell3_iface, (BSTR)L"script.lnk", &object)))
    {
        HOST_CHECK(wcslen(loaded) > 11 && !wcscmp(loaded + wcslen(loaded) - 11, L"\\script.lnk"));
        IDispatch_Release(object);
    }
    HOST_CHECK(!links);

    shortcut = NULL;
    grows = FALSE;
    HOST_CHECK(WshShell3_CreateShortcut(&WshShell3.IWshShell3_iface, (BSTR)L"a.lnk", (IDispatch **)&shortcut) == S_OK);
    HOST_CHECK(IWshShortcut_get_FullName(shortcut, NULL) == E_POINTER);
    IWshShortcut_Release(shortcut);
    return HOST_CHECK_DONE();
}
