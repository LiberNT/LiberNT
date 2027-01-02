/*
 * PROJECT:     LiberNT url
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Protocol handlers, URL translation and association dialogs
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include <stdarg.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winerror.h"
#include "winnls.h"
#include "objbase.h"
#include "shlobj.h"
#include "shlguid.h"
#include "shlwapi.h"
#include "shellapi.h"
#include "wininet.h"
#include "intshcut.h"
#include "mapi.h"
#include "commctrl.h"
#include "prsht.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(url);

static BOOL is_blank(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

static char *skip_blanks(char *p)
{
    while (is_blank(*p))
        p++;
    return p;
}

static char *skip_word(char *p)
{
    while (*p && !is_blank(*p))
        p++;
    return p;
}

static void remove_file_options(char *args)
{
    char *in = args, *out = args, *word;

    while (*in)
    {
        if (*in == '-' && (in == args || is_blank(in[-1])) && in[1] && strchr("fFdD-", in[1]))
        {
            word = skip_word(in);
            if (in[1] != '-' && word == in + 2)
                word = skip_word(skip_blanks(word));
            in = word;
        }
        else
        {
            *out++ = *in++;
        }
    }
    *out = 0;
}

static void remove_quotes(char *args)
{
    char *in, *out;

    for (in = out = args; *in; in++)
    {
        if (*in != '"')
            *out++ = *in;
    }
    *out = 0;
}

static char *skip_telnet_scheme(char *url)
{
    static const char *const schemes[] = { "telnet:", "rlogin:", "tn3270:" };
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(schemes); i++)
    {
        if (!StrCmpNIA(url, schemes[i], 7))
            return url + 7;
    }
    return url;
}

void WINAPI TelnetProtocolHandlerA(HWND hwnd, HINSTANCE inst, LPSTR url, INT show)
{
    char directory[MAX_PATH], *args, *p;
    UINT len;

    TRACE("(%p, %p, %s, %d)\n", hwnd, inst, debugstr_a(url), show);

    if (!url)
        return;

    args = skip_telnet_scheme(url);
    for (p = args; *p == '/' || *p == '\\'; p++);
    memmove(args, p, strlen(p) + 1);
    for (p = args + strlen(args); p > args && p[-1] == '/'; p--);
    *p = 0;

    if ((p = strchr(args, '@')))
        args = p + 1;
    remove_quotes(args);
    remove_file_options(args);
    if ((p = strchr(args, ':')))
        *p = ' ';
    remove_file_options(args);

    len = GetSystemWindowsDirectoryA(directory, ARRAYSIZE(directory));
    if (!len || len >= ARRAYSIZE(directory))
        return;
    ShellExecuteA(hwnd, NULL, "telnet.exe", args, directory, SW_SHOW);
}

void WINAPI OpenURLA(HWND hwnd, HINSTANCE instance, LPSTR url, INT show)
{
    ShellExecuteA(hwnd, NULL, url, NULL, NULL, show);
}

void WINAPI MailToProtocolHandlerA(HWND hwnd, HINSTANCE inst, LPSTR url, INT show)
{
    MapiRecipDesc recipient = { 0 };
    MapiMessage message = { 0 };
    LPMAPISENDMAIL send_mail;
    HMODULE mapi;

    TRACE("(%p, %p, %s, %d)\n", hwnd, inst, debugstr_a(url), show);

    if (!url || StrCmpNIA(url, "mailto:", 7))
        return;

    mapi = LoadLibraryExA("mapi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mapi)
        return;

    send_mail = (LPMAPISENDMAIL)GetProcAddress(mapi, "MAPISendMail");
    if (send_mail)
    {
        recipient.ulRecipClass = MAPI_TO;
        recipient.lpszName = url + 7;
        message.nRecipCount = 1;
        message.lpRecips = &recipient;
        send_mail(0, 0, &message, MAPI_LOGON_UI | MAPI_DIALOG, 0);
    }
    FreeLibrary(mapi);
}

static WCHAR *copy_string(const WCHAR *str)
{
    SIZE_T size = (lstrlenW(str) + 1) * sizeof(WCHAR);
    WCHAR *ret = LocalAlloc(LMEM_FIXED, size);

    if (ret)
        memcpy(ret, str, size);
    return ret;
}

static HRESULT translate_path(const WCHAR *path, WCHAR *out, DWORD len)
{
    WCHAR directory[MAX_PATH], full[MAX_PATH], canonical[MAX_PATH], *p;
    DWORD size;
    HRESULT hr;

    if (path[1] == ':' && IsCharAlphaW(path[0]))
    {
        if (lstrlenW(path) >= ARRAYSIZE(full))
            return URL_E_INVALID_SYNTAX;
        lstrcpyW(full, path);
    }
    else
    {
        size = GetCurrentDirectoryW(ARRAYSIZE(directory), directory);
        if (!size || size >= ARRAYSIZE(directory))
            return URL_E_INVALID_SYNTAX;
        if (*path == '\\')
        {
            if (!PathCombineW(full, directory, path))
                return URL_E_INVALID_SYNTAX;
        }
        else
        {
            if (!PathAddBackslashW(directory) || lstrlenW(directory) + lstrlenW(path) >= ARRAYSIZE(full))
                return URL_E_INVALID_SYNTAX;
            lstrcpyW(full, directory);
            lstrcatW(full, path);
        }
    }

    if (!PathCanonicalizeW(canonical, full))
        return URL_E_INVALID_SYNTAX;
    for (p = canonical; (p = StrChrW(p, '?')); p++)
        *p = 1;
    hr = UrlCreateFromPathW(canonical, out, &len, 0);
    for (p = out; SUCCEEDED(hr) && (p = StrStrW(p, L"%01")); p += 3)
        memcpy(p, L"%3F", 3 * sizeof(WCHAR));
    return hr;
}

static HRESULT translate_search(const WCHAR *url, WCHAR *out, DWORD len)
{
    HRESULT (WINAPI *get_class_object)(REFCLSID, REFIID, void **);
    IClassFactory *factory;
    IURLSearchHook *hook;
    HRESULT hr = E_FAIL;
    HMODULE ieframe;

    ieframe = LoadLibraryExW(L"ieframe.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ieframe)
        return hr;

    get_class_object = (void *)GetProcAddress(ieframe, "DllGetClassObject");
    if (get_class_object)
        hr = get_class_object(&CLSID_CURLSearchHook, &IID_IClassFactory, (void **)&factory);
    if (SUCCEEDED(hr))
    {
        hr = IClassFactory_CreateInstance(factory, NULL, &IID_IURLSearchHook, (void **)&hook);
        IClassFactory_Release(factory);
    }
    if (SUCCEEDED(hr))
    {
        lstrcpyW(out, L"?");
        lstrcatW(out, url + (*url == '?'));
        PathRemoveBlanksW(out + 1);
        hr = IURLSearchHook_Translate(hook, out, len);
        IURLSearchHook_Release(hook);
    }
    FreeLibrary(ieframe);
    return hr;
}

static HRESULT translate_url(const WCHAR *url, DWORD flags, WCHAR **ret)
{
    PARSEDURLW parsed = { sizeof(parsed) };
    DWORD size, len;
    WCHAR *buffer;
    HRESULT hr;

    if (SUCCEEDED(ParseURLW(url, &parsed)))
        return (*ret = copy_string(url)) ? S_OK : E_OUTOFMEMORY;

    size = lstrlenW(url);
    if (size > MAXLONG / 9 / sizeof(WCHAR) - INTERNET_MAX_URL_LENGTH)
        return E_OUTOFMEMORY;
    size = size * 9 + INTERNET_MAX_URL_LENGTH;
    if (!(buffer = LocalAlloc(LMEM_FIXED, size * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    *buffer = 0;

    if (*url == '\\' || (*url && (url[1] == ':' || url[1] == '|')))
    {
        hr = translate_path(url, buffer, size);
    }
    else if (flags & TRANSLATEURL_FL_GUESS_PROTOCOL)
    {
        len = size;
        hr = UrlApplySchemeW(url, buffer, &len, URL_APPLY_GUESSSCHEME);
        if (hr == S_FALSE && (flags & TRANSLATEURL_FL_USE_DEFAULT_PROTOCOL))
        {
            if (*url == '?' || *url == '.' || StrChrW(url, ' '))
                hr = translate_search(url, buffer, size);
            if (hr != S_OK)
            {
                len = size;
                hr = UrlApplySchemeW(url, buffer, &len, URL_APPLY_DEFAULT);
            }
        }
        if (hr == S_FALSE)
            hr = URL_E_INVALID_SYNTAX;
    }
    else
    {
        hr = S_OK;
    }

    if (SUCCEEDED(hr) && !(*ret = copy_string(buffer)))
        hr = E_OUTOFMEMORY;
    LocalFree(buffer);
    return hr;
}

HRESULT WINAPI TranslateURLW(LPCWSTR url, DWORD flags, LPWSTR *ret)
{
    TRACE("(%s, %#lx, %p)\n", debugstr_w(url), flags, ret);

    if (!ret)
        return E_INVALIDARG;
    return translate_url(url ? url : L"", flags, ret);
}

HRESULT WINAPI TranslateURLA(LPCSTR url, DWORD flags, LPSTR *ret)
{
    WCHAR *urlW, *retW;
    HRESULT hr;
    int len;

    TRACE("(%s, %#lx, %p)\n", debugstr_a(url), flags, ret);

    if (!ret)
        return E_INVALIDARG;
    *ret = NULL;
    if (!url)
        url = "";

    len = MultiByteToWideChar(CP_ACP, 0, url, -1, NULL, 0);
    if (!(urlW = LocalAlloc(LMEM_FIXED, len * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    MultiByteToWideChar(CP_ACP, 0, url, -1, urlW, len);
    hr = translate_url(urlW, flags, &retW);
    LocalFree(urlW);
    if (FAILED(hr))
        return hr;

    len = WideCharToMultiByte(CP_ACP, 0, retW, -1, NULL, 0, NULL, NULL);
    if ((*ret = LocalAlloc(LMEM_FIXED, len)))
        WideCharToMultiByte(CP_ACP, 0, retW, -1, *ret, len, NULL, NULL);
    else
        hr = E_OUTOFMEMORY;
    LocalFree(retW);
    return hr;
}

static HRESULT association_dialog_not_supported(void)
{
    SetLastError(ERROR_NOT_SUPPORTED);
    return E_NOTIMPL;
}

HRESULT WINAPI URLAssociationDialogA(HWND hwnd, DWORD flags, LPCSTR file, LPCSTR url, LPSTR app, UINT len)
{
    TRACE("(%p, %#lx, %s, %s, %p, %u)\n", hwnd, flags, debugstr_a(file), debugstr_a(url), app, len);
    return association_dialog_not_supported();
}

HRESULT WINAPI URLAssociationDialogW(HWND hwnd, DWORD flags, LPCWSTR file, LPCWSTR url, LPWSTR app, UINT len)
{
    TRACE("(%p, %#lx, %s, %s, %p, %u)\n", hwnd, flags, debugstr_w(file), debugstr_w(url), app, len);
    return association_dialog_not_supported();
}

HRESULT WINAPI MIMEAssociationDialogA(HWND hwnd, DWORD flags, LPCSTR file, LPCSTR type, LPSTR app, UINT len)
{
    TRACE("(%p, %#lx, %s, %s, %p, %u)\n", hwnd, flags, debugstr_a(file), debugstr_a(type), app, len);
    return association_dialog_not_supported();
}

HRESULT WINAPI MIMEAssociationDialogW(HWND hwnd, DWORD flags, LPCWSTR file, LPCWSTR type, LPWSTR app, UINT len)
{
    TRACE("(%p, %#lx, %s, %s, %p, %u)\n", hwnd, flags, debugstr_w(file), debugstr_w(type), app, len);
    return association_dialog_not_supported();
}

HRESULT WINAPI AddMIMEFileTypesPS(void *reserved, LPPROPSHEETHEADERA header)
{
    TRACE("(%p, %p)\n", reserved, header);
    return REGDB_E_CLASSNOTREG;
}

BOOL WINAPI AutodialHookCallback(DWORD opcode, LPCVOID param)
{
    TRACE("(%lu, %p)\n", opcode, param);
    return FALSE;
}

BOOL WINAPI InetIsOffline(DWORD flags)
{
    TRACE("(%#lx)\n", flags);
    return FALSE;
}
