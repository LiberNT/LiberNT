/*
 * HTTPAPI URL prefixes
 *
 * Copyright 2027 Piery Garot
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "httpapi_private.h"
#include "ip2string.h"

WINE_DEFAULT_DEBUG_CHANNEL(http);

#define MAX_HOST_LENGTH 255
#define MAX_LABEL_LENGTH 63
#define MAX_SEGMENT_LENGTH 259
#define MAX_URL_LENGTH 16383

enum host_type
{
    HOST_NAME,
    HOST_WILDCARD,
    HOST_IPV4,
    HOST_IPV6,
};

static BOOL is_host_char(WCHAR ch)
{
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           ch >= 0x80 || wcschr(L"!$&'()-_~", ch);
}

static BOOL is_path_char(WCHAR ch)
{
    return ch >= ' ' && (ch < 0x7f || ch > 0x9f) && !wcschr(L"#%*?\\", ch);
}

static BOOL check_host_name(const WCHAR *name, ULONG length, BOOL *numeric)
{
    ULONG i, label = 0;

    *numeric = TRUE;
    if (!length || length > MAX_HOST_LENGTH)
        return FALSE;
    for (i = 0; i < length; i++)
    {
        if (name[i] == '.')
        {
            if (!label)
                return FALSE;
            label = 0;
            continue;
        }
        if (!name[i] || !is_host_char(name[i]) || (!label && name[i] == '-') || ++label > MAX_LABEL_LENGTH)
            return FALSE;
        if (name[i] < '0' || name[i] > '9')
            *numeric = FALSE;
    }
    return label != 0;
}

static BOOL is_host_name(const WCHAR *name, ULONG length, BOOL allow_numeric)
{
    BOOL numeric;

    return check_host_name(name, length, &numeric) && (allow_numeric || !numeric);
}

static BOOL needs_idn(const WCHAR *host)
{
    const WCHAR *p;

    for (p = host; *p; p++)
    {
        if (*p >= 0x80 || ((p == host || p[-1] == '.') && !wcsnicmp(p, L"xn--", 4)))
            return TRUE;
    }
    return FALSE;
}

static ULONG canonicalize_host(const WCHAR *string, ULONG length, BOOL prepare, enum host_type *type, WCHAR *host)
{
    WCHAR ascii[MAX_HOST_LENGTH + 1], unicode[MAX_HOST_LENGTH + 1];
    IN6_ADDR address6;
    IN_ADDR address;
    ULONG scope, size = MAX_HOST_LENGTH + 1;
    BOOL numeric;
    USHORT port;

    if (!length || length > MAX_HOST_LENGTH)
        return ERROR_INVALID_PARAMETER;
    memcpy(host, string, length * sizeof(WCHAR));
    host[length] = 0;

    if (!wcscmp(host, L"+") || !wcscmp(host, L"*"))
    {
        *type = HOST_WILDCARD;
        return ERROR_SUCCESS;
    }
    if (host[0] == '[')
    {
        *type = HOST_IPV6;
        if (length < 3 || host[length - 1] != ']')
            return ERROR_INVALID_PARAMETER;
        host[length - 1] = 0;
        memmove(host, host + 1, (length - 1) * sizeof(WCHAR));
        if (RtlIpv6StringToAddressExW(host, &address6, &scope, &port) || port)
            return ERROR_INVALID_PARAMETER;
        host[0] = '[';
        wcscpy(RtlIpv6AddressToStringW(&address6, host + 1), L"]");
        return ERROR_SUCCESS;
    }
    if (!RtlIpv4StringToAddressExW(host, TRUE, &address, &port) && !port)
    {
        *type = HOST_IPV4;
        if (!RtlIpv4AddressToStringExW(&address, 0, ascii, &size) && !wcscmp(ascii, host))
            return ERROR_SUCCESS;
        return ERROR_INVALID_PARAMETER;
    }

    *type = HOST_NAME;
    if (!is_host_name(host, length, FALSE))
        return ERROR_INVALID_PARAMETER;
    if (!needs_idn(host))
        return ERROR_SUCCESS;
    if (!IdnToAscii(0, host, -1, ascii, ARRAYSIZE(ascii)) ||
        !IdnToUnicode(0, ascii, -1, unicode, ARRAYSIZE(unicode)) ||
        (wcscmp(unicode, L"*") && !check_host_name(unicode, wcslen(unicode), &numeric)))
        return ERROR_INVALID_PARAMETER;
    if (prepare)
        wcscpy(host, unicode);
    else if (CompareStringOrdinal(host, -1, unicode, -1, TRUE) != CSTR_EQUAL)
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

static ULONG canonicalize_path(const WCHAR *path, BOOL prepare, WCHAR *canonical)
{
    WCHAR *out = canonical;
    const WCHAR *end;
    ULONG length;
    BOOL last;

    *out++ = '/';
    for (;;)
    {
        for (end = path; is_path_char(*end) && *end != '/'; end++) ;
        if (*end && *end != '/' && !(prepare && (*end == '\\' || *end == '?')))
            return ERROR_INVALID_PARAMETER;
        length = end - path;
        last = !*end || *end == '?';
        if (length > MAX_SEGMENT_LENGTH)
            return ERROR_INVALID_PARAMETER;

        if (!length)
        {
            if (!prepare && !last)
                return ERROR_INVALID_PARAMETER;
        }
        else if (length == 1 && path[0] == '.')
        {
            if (!prepare && !last)
                return ERROR_INVALID_PARAMETER;
        }
        else if (length == 2 && path[0] == '.' && path[1] == '.')
        {
            if (!prepare || out == canonical + 1)
                return ERROR_INVALID_PARAMETER;
            for (out--; out[-1] != '/'; out--) ;
        }
        else
        {
            memcpy(out, path, length * sizeof(WCHAR));
            out += length;
            if (!last || !prepare)
                *out++ = '/';
        }
        if (last)
            break;
        path = end + 1;
    }
    *out = 0;
    return ERROR_SUCCESS;
}

ULONG canonicalize_url(const WCHAR *url, BOOL prepare, WCHAR **canonical)
{
    WCHAR host[MAX_HOST_LENGTH + 1], address[MAX_HOST_LENGTH + 1];
    enum host_type type, address_type;
    const WCHAR *end;
    ULONG port = 0, ret;
    size_t size;
    BOOL secure;
    WCHAR *out;

    *canonical = NULL;
    address[0] = 0;
    if (wcslen(url) > MAX_URL_LENGTH)
        return ERROR_INVALID_PARAMETER;
    if (!wcsnicmp(url, L"http://", 7))
        secure = FALSE;
    else if (!wcsnicmp(url, L"https://", 8))
        secure = TRUE;
    else
        return ERROR_INVALID_PARAMETER;
    url += secure ? 8 : 7;

    if (*url == '[')
        end = url + wcscspn(url, L"]") + 1;
    else
        end = url + wcscspn(url, L":/\\?");
    if (end > url + wcslen(url))
        return ERROR_INVALID_PARAMETER;
    if ((ret = canonicalize_host(url, end - url, prepare, &type, host)))
        return ret;
    url = end;

    if (*url == ':')
    {
        url++;
        if (*url < '1' || *url > '9')
            return ERROR_INVALID_PARAMETER;
        for (; *url >= '0' && *url <= '9' && port <= USHRT_MAX; url++)
            port = port * 10 + *url - '0';
        if (port > USHRT_MAX)
            return ERROR_INVALID_PARAMETER;
        if (*url == ':')
        {
            url++;
            end = url + wcscspn(url, L"/\\?");
            if ((ret = canonicalize_host(url, end - url, prepare, &address_type, address)))
                return ret;
            if ((address_type != HOST_IPV4 && address_type != HOST_IPV6) ||
                (type == HOST_WILDCARD && !prepare) ||
                ((type == HOST_IPV4 || type == HOST_IPV6) && type != address_type))
                return ERROR_INVALID_PARAMETER;
            if (type != HOST_NAME)
                address[0] = 0;
            url = end;
        }
    }
    else if (prepare)
    {
        port = secure ? 443 : 80;
    }
    else
    {
        return ERROR_INVALID_PARAMETER;
    }

    if (*url == '/' || (prepare && *url == '\\'))
        url++;
    else if (*url || !prepare)
        return ERROR_INVALID_PARAMETER;

    size = wcslen(host) + wcslen(address) + wcslen(url) + ARRAYSIZE(L"https://:65535://");
    if (!(*canonical = HeapAlloc(GetProcessHeap(), 0, size * sizeof(WCHAR))))
        return ERROR_OUTOFMEMORY;
    out = *canonical + swprintf(*canonical, size, L"%s://%s:%u%s%s", secure ? L"https" : L"http", host, port,
                                address[0] ? L":" : L"", address);
    ret = canonicalize_path(url, prepare, out);
    if (!ret && !prepare && (!wcscmp(host, L"0.0.0.0") || !wcscmp(host, L"[::]")))
        ret = ERROR_NOT_SUPPORTED;
    if (ret)
    {
        HeapFree(GetProcessHeap(), 0, *canonical);
        *canonical = NULL;
    }
    return ret;
}

/***********************************************************************
 *        HttpPrepareUrl     (HTTPAPI.@)
 */
ULONG WINAPI HttpPrepareUrl(void *reserved, ULONG flags, const WCHAR *url, WCHAR **prepared)
{
    TRACE("reserved %p, flags %#lx, url %s, prepared %p.\n", reserved, flags, debugstr_w(url), prepared);

    if (reserved || flags || !url || !prepared)
        return ERROR_INVALID_PARAMETER;
    *prepared = NULL;
    if (!is_server_initialized())
        return ERROR_INVALID_HANDLE;
    return canonicalize_url(url, TRUE, prepared);
}
