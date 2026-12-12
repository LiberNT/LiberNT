/*
 * Copyright (C) 2006 Dmitry Timoshkov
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

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "windows.h"
#include "winerror.h"
#include "winuser.h"
#include "ntdsapi.h"
#ifdef __REACTOS__
#include "dsparse.h"
#include "rpc.h"
#define SECURITY_WIN32
#include "sspi.h"
#include "dsgetdc.h"
#include "lmcons.h"
#include "lmapibuf.h"
#endif
#include "winternl.h"
#include "inaddr.h"
#include "in6addr.h"
#include "ip2string.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ntdsapi);

static inline LPWSTR strdupAtoW(LPCSTR str)
{
    LPWSTR ret = NULL;
    DWORD len;

    if (!str) return ret;
    len = MultiByteToWideChar(CP_ACP, 0, str, -1, NULL, 0);
    ret = malloc(len * sizeof(WCHAR));
    if (ret)
        MultiByteToWideChar(CP_ACP, 0, str, -1, ret, len);
    return ret;
}


/***********************************************************************
 *             DsBindA (NTDSAPI.@)
 */
#ifndef __REACTOS__
DWORD WINAPI DsBindA(LPCSTR controller, LPCSTR domain, HANDLE *handle)
 {
    FIXME("(%s,%s, %p): stub!\n", debugstr_a(controller), debugstr_a(domain), handle);
    return ERROR_CALL_NOT_IMPLEMENTED;
}

/***********************************************************************
 *             DsBindW (NTDSAPI.@)
 */
DWORD WINAPI DsBindW(LPCWSTR controller, LPCWSTR domain, HANDLE *handle)
 {
    FIXME("(%s,%s, %p): stub!\n", debugstr_w(controller), debugstr_w(domain), handle);
    return ERROR_CALL_NOT_IMPLEMENTED;
}
#endif

/***********************************************************************
 *             DsMakeSpnW (NTDSAPI.@)
 */
DWORD WINAPI DsMakeSpnW(LPCWSTR svc_class, LPCWSTR svc_name,
                        LPCWSTR inst_name, USHORT inst_port,
                        LPCWSTR ref, DWORD *spn_length, LPWSTR spn)
{
    DWORD new_spn_length;
    INT len;
    LPWSTR p;

    TRACE("(%s,%s,%s,%d,%s,%p,%p)\n", debugstr_w(svc_class),
            debugstr_w(svc_name), debugstr_w(inst_name), inst_port,
            debugstr_w(ref), spn_length, spn);

    if (!svc_class || !svc_name)
        return ERROR_INVALID_PARAMETER;

    new_spn_length = lstrlenW(svc_class) + 1 /* for '/' */ + 1 /* for terminating '\0' */;
    if (inst_name)
        new_spn_length += lstrlenW(inst_name);
    else
        new_spn_length += lstrlenW(svc_name);
    if (inst_port)
    {
        USHORT n = inst_port;
        new_spn_length += 1 /* for ':' */;
        do
        {
            n /= 10;
            new_spn_length++;
        } while (n != 0);
    }
    if (inst_name)
        new_spn_length += 1 /* for '/' */ + lstrlenW(svc_name);
    if (ref)
    {
        ULONG scope_id;
        IN6_ADDR ip6;
        IN_ADDR ip4;
        USHORT port;

        if (RtlIpv4StringToAddressExW(svc_name, TRUE, &ip4, &port) &&
                RtlIpv6StringToAddressExW(svc_name, &ip6, &scope_id, &port))
            ref = NULL;

        if (ref)
            new_spn_length += 1 + lstrlenW(ref);
    }

    if (*spn_length < new_spn_length)
    {
        *spn_length = new_spn_length;
        return ERROR_BUFFER_OVERFLOW;
    }
    *spn_length = new_spn_length;

    p = spn;
    len = lstrlenW(svc_class);
    memcpy(p, svc_class, len * sizeof(WCHAR));
    p += len;
    *p = '/';
    p++;
    if (inst_name)
    {
        len = lstrlenW(inst_name);
        memcpy(p, inst_name, len * sizeof(WCHAR));
        p += len;
        *p = '\0';
    }
    else
    {
        len = lstrlenW(svc_name);
        memcpy(p, svc_name, len * sizeof(WCHAR));
        p += len;
        *p = '\0';
    }

    if (inst_port)
    {
        *p = ':';
        p++;
        wsprintfW(p, L"%u", inst_port);
        p += lstrlenW(p);
    }

    if (inst_name)
    {
        *p = '/';
        p++;
        len = lstrlenW(svc_name);
        memcpy(p, svc_name, len * sizeof(WCHAR));
        p += len;
        *p = '\0';
    }

    if (ref)
    {
        *p = '/';
        p++;
        len = lstrlenW(ref);
        memcpy(p, ref, len * sizeof(WCHAR));
        p += len;
        *p = '\0';
    }

    TRACE("spn = %s\n", debugstr_w(spn));

    return ERROR_SUCCESS;
}

#ifdef __REACTOS__
struct spn_parts
{
    DWORD start[3];
    DWORD len[3];
    BOOL has_port;
    USHORT port;
};

enum { SPN_CLASS, SPN_NAME, SPN_INSTANCE };

static DWORD parse_spn(const WCHAR *spn, DWORD len, struct spn_parts *parts)
{
    DWORD first, second, end, i;
    ULONG port = 0;

    for (first = 0; first < len && spn[first] != '/'; first++)
        ;
    if (first == len)
        return ERROR_INVALID_PARAMETER;
    for (second = first + 1; second < len && spn[second] != '/'; second++)
        ;
    for (i = second + 1; i < len; i++)
    {
        if (spn[i] == '/')
            return ERROR_INVALID_PARAMETER;
    }
    parts->start[SPN_CLASS] = 0;
    parts->len[SPN_CLASS] = first;
    parts->start[SPN_INSTANCE] = first + 1;
    for (end = first + 1; end < second && spn[end] != ':'; end++)
        ;
    parts->len[SPN_INSTANCE] = end - parts->start[SPN_INSTANCE];
    parts->has_port = end < second;
    for (i = end + 1; parts->has_port && i < second && spn[i] >= '0' && spn[i] <= '9'; i++)
        port = port * 10 + (spn[i] - '0');
    parts->port = (USHORT)port;
    if (second < len)
    {
        parts->start[SPN_NAME] = second + 1;
        parts->len[SPN_NAME] = len - parts->start[SPN_NAME];
    }
    else
    {
        parts->start[SPN_NAME] = parts->start[SPN_INSTANCE];
        parts->len[SPN_NAME] = parts->len[SPN_INSTANCE];
    }
    return ERROR_SUCCESS;
}

/* The counted forms report one more character for the piece that ends the string */
static DWORD spn_part_size(const struct spn_parts *parts, int part, DWORD total, BOOL counted)
{
    DWORD size = parts->len[part] + 1;

    if (counted && parts->start[part] + parts->len[part] == total)
        size++;
    return size;
}

static DWORD crack_spn(const void *spn, BOOL ansi, DWORD total, BOOL counted, DWORD **sizes, void **outs,
                       USHORT *port)
{
    struct spn_parts parts;
    BOOL overflow = FALSE;
    WCHAR *wide = NULL;
    DWORD ret, i, need;
    int part;

    if (ansi)
    {
        if (!(wide = malloc(total * sizeof(WCHAR))))
            return ERROR_NOT_ENOUGH_MEMORY;
        for (i = 0; i < total; i++)
            wide[i] = (unsigned char)((const char *)spn)[i];
    }
    ret = parse_spn(ansi ? wide : spn, total, &parts);
    free(wide);
    if (ret)
        return ret;
    for (part = SPN_CLASS; part <= SPN_INSTANCE; part++)
    {
        if (!sizes[part] || !outs[part])
            continue;
        need = spn_part_size(&parts, part, total, counted);
        if (*sizes[part] < need)
        {
            *sizes[part] = need;
            overflow = TRUE;
            continue;
        }
        if (ansi)
        {
            memcpy(outs[part], (const char *)spn + parts.start[part], parts.len[part]);
            ((char *)outs[part])[parts.len[part]] = 0;
        }
        else
        {
            memcpy(outs[part], (const WCHAR *)spn + parts.start[part], parts.len[part] * sizeof(WCHAR));
            ((WCHAR *)outs[part])[parts.len[part]] = 0;
        }
        *sizes[part] = need;
    }
    if (port && (!counted || parts.has_port))
        *port = parts.port;
    return overflow && !counted ? ERROR_BUFFER_OVERFLOW : ERROR_SUCCESS;
}

DWORD WINAPI DsCrackSpn2W(LPCWSTR spn, DWORD len, DWORD *class_size, LPWSTR class_name, DWORD *name_size,
                          LPWSTR name, DWORD *instance_size, LPWSTR instance, USHORT *port)
{
    DWORD *sizes[3] = { class_size, name_size, instance_size };
    void *outs[3] = { class_name, name, instance };

    TRACE("(%s, %lu, %p, %p, %p, %p, %p, %p, %p)\n", debugstr_wn(spn, len), len, class_size, class_name, name_size,
          name, instance_size, instance, port);

    if (!spn || !len)
        return ERROR_INVALID_PARAMETER;
    return crack_spn(spn, FALSE, len, TRUE, sizes, outs, port);
}

DWORD WINAPI DsCrackSpnW(LPCWSTR spn, DWORD *class_size, LPWSTR class_name, DWORD *name_size, LPWSTR name,
                         DWORD *instance_size, LPWSTR instance, USHORT *port)
{
    DWORD *sizes[3] = { class_size, name_size, instance_size };
    void *outs[3] = { class_name, name, instance };

    TRACE("(%s, %p, %p, %p, %p, %p, %p, %p)\n", debugstr_w(spn), class_size, class_name, name_size, name,
          instance_size, instance, port);

    if (!spn || !*spn)
        return ERROR_INVALID_PARAMETER;
    return crack_spn(spn, FALSE, lstrlenW(spn), FALSE, sizes, outs, port);
}

DWORD WINAPI DsCrackSpn2A(LPCSTR spn, DWORD len, DWORD *class_size, LPSTR class_name, DWORD *name_size, LPSTR name,
                          DWORD *instance_size, LPSTR instance, USHORT *port)
{
    DWORD *sizes[3] = { class_size, name_size, instance_size };
    void *outs[3] = { class_name, name, instance };

    TRACE("(%s, %lu, %p, %p, %p, %p, %p, %p, %p)\n", debugstr_an(spn, len), len, class_size, class_name, name_size,
          name, instance_size, instance, port);

    if (!spn || !len)
        return ERROR_INVALID_PARAMETER;
    return crack_spn(spn, TRUE, len, TRUE, sizes, outs, port);
}

DWORD WINAPI DsCrackSpnA(LPCSTR spn, DWORD *class_size, LPSTR class_name, DWORD *name_size, LPSTR name,
                         DWORD *instance_size, LPSTR instance, USHORT *port)
{
    DWORD *sizes[3] = { class_size, name_size, instance_size };
    void *outs[3] = { class_name, name, instance };

    TRACE("(%s, %p, %p, %p, %p, %p, %p, %p)\n", debugstr_a(spn), class_size, class_name, name_size, name,
          instance_size, instance, port);

    if (!spn || !*spn)
        return ERROR_INVALID_PARAMETER;
    return crack_spn(spn, TRUE, lstrlenA(spn), FALSE, sizes, outs, port);
}
#endif

/***********************************************************************
 *             DsMakeSpnA (NTDSAPI.@)
 *
 * See DsMakeSpnW.
 */
DWORD WINAPI DsMakeSpnA(LPCSTR svc_class, LPCSTR svc_name,
                        LPCSTR inst_name, USHORT inst_port,
                        LPCSTR ref, DWORD *spn_length, LPSTR spn)
{
    WCHAR *svc_classW, *svc_nameW, *inst_nameW, *refW, *spnW;
    DWORD len, lenW = 0, ret;

    svc_classW = strdupAtoW(svc_class);
    svc_nameW = strdupAtoW(svc_name);
    inst_nameW = strdupAtoW(inst_name);
    refW = strdupAtoW(ref);

    ret = DsMakeSpnW(svc_classW, svc_nameW, inst_nameW, inst_port, refW, &lenW, NULL);
    if (ret == ERROR_BUFFER_OVERFLOW)
    {
        spnW = malloc(lenW * sizeof(WCHAR));
        ret = DsMakeSpnW(svc_classW, svc_nameW, inst_nameW, inst_port, refW, &lenW, spnW);
        if (!ret)
        {
            len = WideCharToMultiByte(CP_ACP, 0, spnW, lenW, NULL, 0, NULL, NULL);
            if (len > *spn_length) ret = ERROR_BUFFER_OVERFLOW;
            else WideCharToMultiByte(CP_ACP, 0, spnW, lenW, spn, *spn_length, NULL, NULL);
            if (!len) ret = GetLastError();
            else *spn_length = len;
        }
        free(spnW);
    }
    free(refW);
    free(inst_nameW);
    free(svc_nameW);
    free(svc_classW);
    return ret;
}

/***********************************************************************
 *             DsMakeSpnA (NTDSAPI.@)
 */
#ifndef __REACTOS__
DWORD WINAPI DsGetSpnA(DS_SPN_NAME_TYPE ServType, LPCSTR Servlass, LPCSTR ServName,
                       USHORT InstPort, USHORT nInstanceNames,
                       LPCSTR *pInstanceNames, const USHORT *pInstancePorts,
                       DWORD *pSpn, LPSTR **pszSpn)
{
    FIXME("(%d,%s,%s,%d,%d,%p,%p,%p,%p): stub!\n", ServType,
            debugstr_a(Servlass), debugstr_a(ServName), InstPort,
            nInstanceNames, pInstanceNames, pInstancePorts, pSpn, pszSpn);

    return ERROR_CALL_NOT_IMPLEMENTED;
}
#endif

/***********************************************************************
 *             DsServerRegisterSpnA (NTDSAPI.@)
 */
DWORD WINAPI DsServerRegisterSpnA(DS_SPN_WRITE_OP operation, LPCSTR ServiceClass, LPCSTR UserObjectDN)
{
    FIXME("(%d,%s,%s): stub!\n", operation,
            debugstr_a(ServiceClass), debugstr_a(UserObjectDN));
    return ERROR_CALL_NOT_IMPLEMENTED;
}

/***********************************************************************
 *             DsServerRegisterSpnW (NTDSAPI.@)
 */
DWORD WINAPI DsServerRegisterSpnW(DS_SPN_WRITE_OP operation, LPCWSTR ServiceClass, LPCWSTR UserObjectDN)
{
    FIXME("(%d,%s,%s): stub!\n", operation,
            debugstr_w(ServiceClass), debugstr_w(UserObjectDN));
    return ERROR_CALL_NOT_IMPLEMENTED;
}

/***********************************************************************
 *             DsClientMakeSpnForTargetServerW (NTDSAPI.@)
 */
#ifndef __REACTOS__
DWORD WINAPI DsClientMakeSpnForTargetServerW(LPCWSTR class, LPCWSTR name, DWORD *buflen, LPWSTR buf)
{
    DWORD len;
    WCHAR *p;

    TRACE("(%s,%s,%p,%p)\n", debugstr_w(class), debugstr_w(name), buflen, buf);

    if (!class || !name || !buflen) return ERROR_INVALID_PARAMETER;

    len = lstrlenW(class) + 1 + lstrlenW(name) + 1;
    if (*buflen < len)
    {
        *buflen = len;
        return ERROR_BUFFER_OVERFLOW;
    }
    *buflen = len;

    memcpy(buf, class, lstrlenW(class) * sizeof(WCHAR));
    p = buf + lstrlenW(class);
    *p++ = '/';
    memcpy(p, name, lstrlenW(name) * sizeof(WCHAR));
    buf[len - 1] = 0;

    return ERROR_SUCCESS;
}
#endif

/***********************************************************************
 *             DsCrackNamesA (NTDSAPI.@)
 */
#ifndef __REACTOS__
DWORD WINAPI DsCrackNamesA(HANDLE handle, DS_NAME_FLAGS flags, DS_NAME_FORMAT offered, DS_NAME_FORMAT desired,
                   DWORD num, const CHAR **names, PDS_NAME_RESULTA *result)
{
    FIXME("(%p %u %u %u %lu %p %p stub\n", handle, flags, offered, desired, num, names, result);
    return ERROR_CALL_NOT_IMPLEMENTED;
}

/***********************************************************************
 *             DsCrackNamesW (NTDSAPI.@)
 */
DWORD WINAPI DsCrackNamesW(HANDLE handle, DS_NAME_FLAGS flags, DS_NAME_FORMAT offered, DS_NAME_FORMAT desired,
                   DWORD num, const WCHAR **names, PDS_NAME_RESULTW *result)
{
    FIXME("(%p %u %u %u %lu %p %p stub\n", handle, flags, offered, desired, num, names, result);
    return ERROR_CALL_NOT_IMPLEMENTED;
}
#endif
#ifdef __REACTOS__

static BOOL is_rdn_space(WCHAR c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

DWORD WINAPI DsGetRdnW(LPCWCH *dn, DWORD *dn_len, LPCWCH *key, DWORD *key_len, LPCWCH *val, DWORD *val_len)
{
    LPCWCH p, end, key_end, val_end;

    TRACE("(%p %p %p %p %p %p)\n", dn, dn_len, key, key_len, val, val_len);

    if (!dn || !dn_len || !key || !key_len || !val || !val_len || (*dn_len && !*dn))
        return ERROR_INVALID_PARAMETER;

    p = *dn;
    end = p + *dn_len;
    while (p < end && is_rdn_space(*p)) p++;
    if (p < end && (*p == ',' || *p == ';')) p++;
    while (p < end && is_rdn_space(*p)) p++;

    *key_len = 0;
    *val_len = 0;
    if (p == end)
    {
        *dn = end;
        *dn_len = 0;
        return ERROR_SUCCESS;
    }

    *key = p;
    while (p < end && *p != '=' && *p != ',' && *p != ';') p++;
    if (p == end || *p != '=')
        return ERROR_DS_NAME_UNPARSEABLE;
    key_end = p;
    while (key_end > *key && is_rdn_space(key_end[-1])) key_end--;
    if (key_end == *key)
        return ERROR_DS_NAME_UNPARSEABLE;

    p++;
    while (p < end && is_rdn_space(*p)) p++;
    *val = p;
    if (p < end && *p == '"')
    {
        for (p++; p < end && *p != '"'; p++)
        {
            if (*p == '\\' && ++p == end)
                return ERROR_DS_NAME_UNPARSEABLE;
        }
        if (p == end)
            return ERROR_DS_NAME_UNPARSEABLE;
        val_end = ++p;
    }
    else
    {
        val_end = p;
        while (p < end && *p != ',' && *p != ';')
        {
            if (*p == '\\')
            {
                if (++p == end)
                    return ERROR_DS_NAME_UNPARSEABLE;
                val_end = p + 1;
            }
            else if (!is_rdn_space(*p))
            {
                val_end = p + 1;
            }
            p++;
        }
    }
    while (p < end && is_rdn_space(*p)) p++;
    if (p < end && *p != ',' && *p != ';')
        return ERROR_DS_NAME_UNPARSEABLE;

    *key_len = (DWORD)(key_end - *key);
    *val_len = (DWORD)(val_end - *val);
    *dn_len = (DWORD)(end - p);
    *dn = p;
    return ERROR_SUCCESS;
}

static const RPC_CLIENT_INTERFACE drsuapi_interface =
{
    sizeof(RPC_CLIENT_INTERFACE),
    {{0xe3514235, 0x4b06, 0x11d1, {0xab, 0x04, 0x00, 0xc0, 0x4f, 0xc2, 0xdc, 0xd2}}, {4, 0}},
    {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}},
    0, 0, 0, 0, 0, 0
};

DWORD WINAPI DsBindW(LPCWSTR controller, LPCWSTR domain, HANDLE *handle)
{
    PDOMAIN_CONTROLLER_INFOW info = NULL;
    RPC_WSTR string_binding = NULL;
    RPC_BINDING_HANDLE binding = NULL;
    DWORD error;

    TRACE("(%s, %s, %p)\n", debugstr_w(controller), debugstr_w(domain), handle);

    if (!handle)
        return ERROR_INVALID_PARAMETER;
    *handle = NULL;

    if (!controller)
    {
        error = DsGetDcNameW(NULL, domain, NULL, NULL, DS_DIRECTORY_SERVICE_REQUIRED | DS_RETURN_DNS_NAME, &info);
        if (error != ERROR_SUCCESS)
            return error;
        controller = info->DomainControllerName;
    }
    while (*controller == '\\')
        controller++;

    error = RpcStringBindingComposeW(NULL, (RPC_WSTR)L"ncacn_ip_tcp", (RPC_WSTR)controller, NULL, NULL,
                                     &string_binding);
    if (error == RPC_S_OK)
        error = RpcBindingFromStringBindingW(string_binding, &binding);
    if (error == RPC_S_OK)
        error = RpcEpResolveBinding(binding, (RPC_IF_HANDLE)&drsuapi_interface);
    if (error == RPC_S_OK)
    {
        FIXME("binding to the directory service of %s is not implemented\n", debugstr_w(controller));
        error = ERROR_CALL_NOT_IMPLEMENTED;
    }

    if (binding)
        RpcBindingFree(&binding);
    if (string_binding)
        RpcStringFreeW(&string_binding);
    if (info)
        NetApiBufferFree(info);
    return error;
}

DWORD WINAPI DsBindA(LPCSTR controller, LPCSTR domain, HANDLE *handle)
{
    LPWSTR controllerW = NULL, domainW = NULL;
    DWORD error = ERROR_NOT_ENOUGH_MEMORY;

    TRACE("(%s, %s, %p)\n", debugstr_a(controller), debugstr_a(domain), handle);

    if (controller && !(controllerW = strdupAtoW(controller)))
        goto done;
    if (domain && !(domainW = strdupAtoW(domain)))
        goto done;
    error = DsBindW(controllerW, domainW, handle);

done:
    free(controllerW);
    free(domainW);
    return error;
}

static WCHAR *copy_credential_string(WCHAR **cursor, const WCHAR *str, ULONG *length)
{
    WCHAR *copy;

    *length = 0;
    if (!str)
        return NULL;
    *length = lstrlenW(str);
    copy = *cursor;
    memcpy(copy, str, (*length + 1) * sizeof(WCHAR));
    *cursor += *length + 1;
    return copy;
}

DWORD WINAPI DsMakePasswordCredentialsW(LPCWSTR user, LPCWSTR domain, LPCWSTR password,
                                       RPC_AUTH_IDENTITY_HANDLE *identity)
{
    SEC_WINNT_AUTH_IDENTITY_W *id;
    WCHAR *cursor;
    SIZE_T size;

    TRACE("(%s, %s, %p, %p)\n", debugstr_w(user), debugstr_w(domain), password, identity);

    if (!identity)
        return STATUS_INVALID_PARAMETER;
    if (!user && !domain && !password)
    {
        *identity = NULL;
        return ERROR_SUCCESS;
    }
    if (!user)
        return ERROR_INVALID_PARAMETER;

    size = sizeof(*id) + (lstrlenW(user) + 1) * sizeof(WCHAR);
    if (domain)
        size += (lstrlenW(domain) + 1) * sizeof(WCHAR);
    if (password)
        size += (lstrlenW(password) + 1) * sizeof(WCHAR);
    if (!(id = calloc(1, size)))
        return ERROR_NOT_ENOUGH_MEMORY;
    cursor = (WCHAR *)(id + 1);
    id->User = (unsigned short *)copy_credential_string(&cursor, user, &id->UserLength);
    id->Domain = (unsigned short *)copy_credential_string(&cursor, domain, &id->DomainLength);
    id->Password = (unsigned short *)copy_credential_string(&cursor, password, &id->PasswordLength);
    id->Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
    *identity = id;
    return ERROR_SUCCESS;
}

DWORD WINAPI DsMakePasswordCredentialsA(LPCSTR user, LPCSTR domain, LPCSTR password,
                                       RPC_AUTH_IDENTITY_HANDLE *identity)
{
    WCHAR *userW = NULL, *domainW = NULL, *passwordW = NULL;
    DWORD error = ERROR_NOT_ENOUGH_MEMORY;

    TRACE("(%s, %s, %p, %p)\n", debugstr_a(user), debugstr_a(domain), password, identity);

    if ((user && !(userW = strdupAtoW(user))) || (domain && !(domainW = strdupAtoW(domain))) ||
        (password && !(passwordW = strdupAtoW(password))))
        goto done;
    error = DsMakePasswordCredentialsW(userW, domainW, passwordW, identity);

done:
    free(userW);
    free(domainW);
    if (passwordW)
    {
        SecureZeroMemory(passwordW, lstrlenW(passwordW) * sizeof(WCHAR));
        free(passwordW);
    }
    return error;
}

VOID WINAPI DsFreePasswordCredentials(RPC_AUTH_IDENTITY_HANDLE identity)
{
    SEC_WINNT_AUTH_IDENTITY_W *id = identity;

    TRACE("(%p)\n", identity);

    if (!id)
        return;
    if (id->Password)
        SecureZeroMemory(id->Password, id->PasswordLength * sizeof(WCHAR));
    free(id);
}

DWORD WINAPI DsUnBindW(HANDLE *handle)
{
    TRACE("(%p)\n", handle);

    if (!handle || !*handle)
        return ERROR_SUCCESS;
    /* TODO: release the directory service binding once DsBindW creates one */
    return ERROR_INVALID_HANDLE;
}

DWORD WINAPI DsUnBindA(HANDLE *handle)
{
    return DsUnBindW(handle);
}

static void free_name_result_items(DWORD count, DS_NAME_RESULT_ITEMW *items)
{
    DWORD i;

    for (i = 0; i < count; i++)
    {
        free(items[i].pDomain);
        free(items[i].pName);
    }
    free(items);
}

void WINAPI DsFreeNameResultW(DS_NAME_RESULTW *result)
{
    TRACE("(%p)\n", result);

    if (!result)
        return;
    free_name_result_items(result->cItems, result->rItems);
    free(result);
}

void WINAPI DsFreeNameResultA(DS_NAME_RESULTA *result)
{
    TRACE("(%p)\n", result);

    if (!result)
        return;
    free_name_result_items(result->cItems, (DS_NAME_RESULT_ITEMW *)result->rItems);
    free(result);
}

static int hex_digit(WCHAR c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static BOOL is_rdn_special(WCHAR c)
{
    return c == ',' || c == '=' || c == '+' || c == '<' || c == '>' || c == '#' || c == ';' || c == '"' ||
           c == '\\' || c == ' ';
}

static WCHAR *unescape_rdn_value(LPCWCH val, DWORD len)
{
    WCHAR *out, *o;
    DWORD i = 0;
    BOOL quoted = FALSE;

    if (!len || val[0] == '#')
        return NULL;
    if (val[0] == '"')
    {
        if (len < 2 || val[len - 1] != '"')
            return NULL;
        quoted = TRUE;
        i = 1;
        len--;
    }
    if (!(out = malloc((len + 1) * sizeof(WCHAR))))
        return NULL;
    o = out;
    while (i < len)
    {
        if (val[i] == '\\' && i + 2 < len && hex_digit(val[i + 1]) >= 0 && hex_digit(val[i + 2]) >= 0)
        {
            *o++ = (WCHAR)(hex_digit(val[i + 1]) * 16 + hex_digit(val[i + 2]));
            i += 3;
            continue;
        }
        if (val[i] == '\\')
        {
            if (i + 1 >= len || (!quoted && !is_rdn_special(val[i + 1])))
                goto fail;
            *o++ = val[i + 1];
            i += 2;
            continue;
        }
        if (!quoted && (val[i] == '+' || val[i] == '"'))
            goto fail;
        *o++ = val[i++];
    }
    if (o == out)
        goto fail;
    *o = 0;
    return out;

fail:
    free(out);
    return NULL;
}

static DWORD split_dn(LPCWSTR dn, LPCWCH **starts, DWORD **lens, DWORD *count)
{
    DWORD len = lstrlenW(dn), i, n = 0, start = 0;
    BOOL quoted = FALSE;

    *starts = malloc((len + 1) * sizeof(**starts));
    *lens = malloc((len + 1) * sizeof(**lens));
    if (!*starts || !*lens)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (i = 0; i <= len; i++)
    {
        if (i < len && dn[i] == '\\')
        {
            if (++i == len)
                return ERROR_DS_NAME_UNPARSEABLE;
            continue;
        }
        if (i < len && dn[i] == '"')
        {
            quoted = !quoted;
            continue;
        }
        if (i == len || (!quoted && (dn[i] == ',' || dn[i] == ';')))
        {
            DWORD b = start, e = i;

            while (b < e && is_rdn_space(dn[b])) b++;
            while (e > b && is_rdn_space(dn[e - 1])) e--;
            if (b == e)
                return ERROR_DS_NAME_UNPARSEABLE;
            (*starts)[n] = dn + start;
            (*lens)[n] = i - start;
            n++;
            start = i + 1;
        }
    }
    if (quoted)
        return ERROR_DS_NAME_UNPARSEABLE;
    *count = n;
    return ERROR_SUCCESS;
}

static WCHAR *append_canonical(WCHAR *out, const WCHAR *value)
{
    for (; *value; value++)
    {
        if (*value == '/' || *value == '\\')
            *out++ = '\\';
        *out++ = *value;
    }
    return out;
}

static DWORD crack_fqdn_to_canonical(LPCWSTR dn, BOOL ex, WCHAR **domain_out, WCHAR **name_out)
{
    LPCWCH *starts = NULL, key, val, cur;
    DWORD *lens = NULL, count = 0, i, first_dc, total = 0, key_len, val_len, cur_len, error;
    WCHAR **values = NULL, *domain = NULL, *name = NULL, *p;
    BOOL *is_dc = NULL;

    *domain_out = NULL;
    *name_out = NULL;

    error = split_dn(dn, &starts, &lens, &count);
    if (error == ERROR_NOT_ENOUGH_MEMORY)
        goto done;
    if (error != ERROR_SUCCESS)
    {
        error = DS_NAME_ERROR_NO_SYNTACTICAL_MAPPING;
        goto done;
    }

    values = calloc(count, sizeof(*values));
    is_dc = calloc(count, sizeof(*is_dc));
    if (!values || !is_dc)
    {
        error = ERROR_NOT_ENOUGH_MEMORY;
        goto done;
    }
    error = DS_NAME_ERROR_NO_SYNTACTICAL_MAPPING;
    for (i = 0; i < count; i++)
    {
        cur = starts[i];
        cur_len = lens[i];
        if (DsGetRdnW(&cur, &cur_len, &key, &key_len, &val, &val_len) != ERROR_SUCCESS || !key_len || cur_len)
            goto empty;
        if (!(values[i] = unescape_rdn_value(val, val_len)))
            goto empty;
        is_dc[i] = key_len == 2 && !wcsnicmp(key, L"DC", 2);
        total += lstrlenW(values[i]) * 2 + 2;
    }
    for (first_dc = count; first_dc > 0 && is_dc[first_dc - 1]; first_dc--);
    if (first_dc == count)
        goto empty;

    domain = malloc((total + 1) * sizeof(WCHAR));
    name = malloc((total + 2) * sizeof(WCHAR));
    if (!domain || !name)
    {
        error = ERROR_NOT_ENOUGH_MEMORY;
        goto done;
    }
    for (p = domain, i = first_dc; i < count; i++)
    {
        if (i != first_dc)
            *p++ = '.';
        lstrcpyW(p, values[i]);
        p += lstrlenW(values[i]);
    }
    *p = 0;
    lstrcpyW(name, domain);
    p = name + lstrlenW(name);
    if (!first_dc)
        *p++ = ex ? '\n' : '/';
    for (i = first_dc; i-- > 0;)
    {
        *p++ = (ex && i == 0) ? '\n' : '/';
        p = append_canonical(p, values[i]);
    }
    *p = 0;
    *domain_out = domain;
    *name_out = name;
    domain = name = NULL;
    error = DS_NAME_NO_ERROR;
    goto done;

empty:
    if (!(*domain_out = calloc(1, sizeof(WCHAR))) || !(*name_out = calloc(1, sizeof(WCHAR))))
    {
        free(*domain_out);
        *domain_out = NULL;
        error = ERROR_NOT_ENOUGH_MEMORY;
    }

done:
    if (values)
        for (i = 0; i < count; i++)
            free(values[i]);
    free(values);
    free(is_dc);
    free(starts);
    free(lens);
    free(domain);
    free(name);
    return error;
}

DWORD WINAPI DsCrackNamesW(HANDLE handle, DS_NAME_FLAGS flags, DS_NAME_FORMAT offered, DS_NAME_FORMAT desired,
                           DWORD num, const WCHAR **names, PDS_NAME_RESULTW *result)
{
    DS_NAME_RESULTW *res;
    DWORD i, error;

    TRACE("(%p %u %u %u %lu %p %p)\n", handle, flags, offered, desired, num, names, result);

    if (!num || !names || !result)
        return ERROR_INVALID_PARAMETER;
    if (!(flags & DS_NAME_FLAG_SYNTACTICAL_ONLY))
    {
        if (!handle)
            return ERROR_INVALID_PARAMETER;
        /* TODO: crack names through the directory service binding */
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    if (flags & (DS_NAME_FLAG_EVAL_AT_DC | DS_NAME_FLAG_GCVERIFY))
        return ERROR_INVALID_PARAMETER;

    *result = NULL;
    for (i = 0; i < num; i++)
    {
        if (!names[i] || !names[i][0])
            return ERROR_INVALID_PARAMETER;
    }

    if (!(res = malloc(sizeof(*res))))
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!(res->rItems = calloc(num, sizeof(*res->rItems))))
    {
        free(res);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    res->cItems = num;
    for (i = 0; i < num; i++)
    {
        if (desired != DS_CANONICAL_NAME && desired != DS_CANONICAL_NAME_EX)
        {
            res->rItems[i].status = DS_NAME_ERROR_NO_SYNTACTICAL_MAPPING;
            continue;
        }
        error = crack_fqdn_to_canonical(names[i], desired == DS_CANONICAL_NAME_EX, &res->rItems[i].pDomain,
                                        &res->rItems[i].pName);
        if (error == ERROR_NOT_ENOUGH_MEMORY)
        {
            DsFreeNameResultW(res);
            return error;
        }
        res->rItems[i].status = error;
    }
    *result = res;
    return ERROR_SUCCESS;
}

static char *strdupWtoA(const WCHAR *str)
{
    char *ret;
    int len;

    if (!str)
        return NULL;
    len = WideCharToMultiByte(CP_ACP, 0, str, -1, NULL, 0, NULL, NULL);
    if ((ret = malloc(len)))
        WideCharToMultiByte(CP_ACP, 0, str, -1, ret, len, NULL, NULL);
    return ret;
}

DWORD WINAPI DsCrackNamesA(HANDLE handle, DS_NAME_FLAGS flags, DS_NAME_FORMAT offered, DS_NAME_FORMAT desired,
                           DWORD num, const CHAR **names, PDS_NAME_RESULTA *result)
{
    DS_NAME_RESULTW unset, *resW = &unset;
    DS_NAME_RESULTA *resA;
    WCHAR **namesW;
    DWORD i, error;

    TRACE("(%p %u %u %u %lu %p %p)\n", handle, flags, offered, desired, num, names, result);

    if (!num || !names || !result)
        return ERROR_INVALID_PARAMETER;
    if (!(namesW = calloc(num, sizeof(*namesW))))
        return ERROR_NOT_ENOUGH_MEMORY;
    for (i = 0; i < num; i++)
    {
        if (names[i] && !(namesW[i] = strdupAtoW(names[i])))
        {
            error = ERROR_NOT_ENOUGH_MEMORY;
            goto done;
        }
    }

    error = DsCrackNamesW(handle, flags, offered, desired, num, (const WCHAR **)namesW, &resW);
    if (error != ERROR_SUCCESS)
    {
        if (!resW)
            *result = NULL;
        resW = NULL;
        goto done;
    }

    *result = NULL;
    if (!(resA = malloc(sizeof(*resA))) || !(resA->rItems = calloc(num, sizeof(*resA->rItems))))
    {
        free(resA);
        error = ERROR_NOT_ENOUGH_MEMORY;
        goto done;
    }
    resA->cItems = num;
    for (i = 0; i < num; i++)
    {
        resA->rItems[i].status = resW->rItems[i].status;
        resA->rItems[i].pDomain = strdupWtoA(resW->rItems[i].pDomain);
        resA->rItems[i].pName = strdupWtoA(resW->rItems[i].pName);
        if ((resW->rItems[i].pDomain && !resA->rItems[i].pDomain) || (resW->rItems[i].pName && !resA->rItems[i].pName))
        {
            DsFreeNameResultA(resA);
            error = ERROR_NOT_ENOUGH_MEMORY;
            goto done;
        }
    }
    *result = resA;

done:
    DsFreeNameResultW(resW);
    for (i = 0; i < num; i++)
        free(namesW[i]);
    free(namesW);
    return error;
}
static BOOL spn_component_valid(const WCHAR *component)
{
    return component && *component && !wcschr(component, '/');
}

static BOOL is_ip_address(const WCHAR *name)
{
    const WCHAR *terminator;
    IN_ADDR ip4;
    IN6_ADDR ip6;

    if (!RtlIpv4StringToAddressW(name, TRUE, &terminator, &ip4) && !*terminator)
        return TRUE;
    return !RtlIpv6StringToAddressW(name, &terminator, &ip6) && !*terminator;
}

DWORD WINAPI DsClientMakeSpnForTargetServerW(LPCWSTR class, LPCWSTR name, DWORD *buflen, LPWSTR buf)
{
    DWORD class_len, name_len, len;

    TRACE("(%s,%s,%p,%p)\n", debugstr_w(class), debugstr_w(name), buflen, buf);

    if (!class || !name || !buflen || !spn_component_valid(class) || wcschr(name, '/'))
        return ERROR_INVALID_PARAMETER;
    if (is_ip_address(name))
    {
        FIXME("resolving the address %s to a host name is not implemented\n", debugstr_w(name));
        return ERROR_INVALID_PARAMETER;
    }
    if (!wcschr(name, '.'))
        return ERROR_INVALID_DOMAINNAME;
    /* FIXME: the host name is used as given instead of being made canonical through DNS */
    class_len = lstrlenW(class);
    name_len = lstrlenW(name);
    if (name[name_len - 1] == '.')
        name_len--;
    len = class_len + 1 + name_len + 1;
    if (!buf || *buflen < len)
    {
        *buflen = len;
        return ERROR_BUFFER_OVERFLOW;
    }
    memcpy(buf, class, class_len * sizeof(WCHAR));
    buf[class_len] = '/';
    memcpy(buf + class_len + 1, name, name_len * sizeof(WCHAR));
    buf[len - 1] = 0;
    *buflen = len;
    return ERROR_SUCCESS;
}

DWORD WINAPI DsClientMakeSpnForTargetServerA(LPCSTR class, LPCSTR name, DWORD *buflen, LPSTR buf)
{
    WCHAR *classW = NULL, *nameW = NULL, *spnW = NULL;
    DWORD lenW = 0, len, error;

    TRACE("(%s,%s,%p,%p)\n", debugstr_a(class), debugstr_a(name), buflen, buf);

    if (!class || !name || !buflen)
        return ERROR_INVALID_PARAMETER;
    error = ERROR_NOT_ENOUGH_MEMORY;
    if (!(classW = strdupAtoW(class)) || !(nameW = strdupAtoW(name)))
        goto done;
    error = DsClientMakeSpnForTargetServerW(classW, nameW, &lenW, NULL);
    if (error != ERROR_BUFFER_OVERFLOW)
        goto done;
    error = ERROR_NOT_ENOUGH_MEMORY;
    if (!(spnW = malloc(lenW * sizeof(WCHAR))))
        goto done;
    error = DsClientMakeSpnForTargetServerW(classW, nameW, &lenW, spnW);
    if (error != ERROR_SUCCESS)
        goto done;
    len = WideCharToMultiByte(CP_ACP, 0, spnW, -1, NULL, 0, NULL, NULL);
    if (!buf || *buflen < len)
    {
        *buflen = len;
        error = ERROR_BUFFER_OVERFLOW;
        goto done;
    }
    WideCharToMultiByte(CP_ACP, 0, spnW, -1, buf, len, NULL, NULL);
    *buflen = len;
done:
    free(classW);
    free(nameW);
    free(spnW);
    return error;
}

static DWORD get_local_spn_instance(BOOL netbios, WCHAR **name)
{
    COMPUTER_NAME_FORMAT format = netbios ? ComputerNameNetBIOS : ComputerNameDnsFullyQualified;
    DWORD len = 0;

    GetComputerNameExW(format, NULL, &len);
    if (!len)
        return GetLastError();
    if (!(*name = malloc(len * sizeof(WCHAR))))
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!GetComputerNameExW(format, *name, &len))
    {
        free(*name);
        *name = NULL;
        return GetLastError();
    }
    return ERROR_SUCCESS;
}

DWORD WINAPI DsGetSpnW(DS_SPN_NAME_TYPE type, LPCWSTR service_class, LPCWSTR service_name, USHORT port,
                       USHORT count, LPCWSTR *instances, const USHORT *ports, DWORD *spn_count, LPWSTR **spns)
{
    BOOL host = type == DS_SPN_DNS_HOST || type == DS_SPN_DN_HOST || type == DS_SPN_NB_HOST;
    WCHAR *local = NULL, *next, number[8];
    DWORD error, total, i;
    SIZE_T size;
    LPWSTR *array;

    TRACE("(%d,%s,%s,%u,%u,%p,%p,%p,%p)\n", type, debugstr_w(service_class), debugstr_w(service_name), port, count,
          instances, ports, spn_count, spns);

    if (!spn_count || !spns || (ULONG)type > DS_SPN_SERVICE || !spn_component_valid(service_class))
        return ERROR_INVALID_PARAMETER;
    if (host ? service_name != NULL : !spn_component_valid(service_name))
        return ERROR_INVALID_PARAMETER;
    if (count && !instances)
        return ERROR_INVALID_PARAMETER;
    for (i = 0; i < count; i++)
    {
        if (!instances[i] || wcschr(instances[i], '/'))
            return ERROR_INVALID_PARAMETER;
    }
    if (!count && (error = get_local_spn_instance(type == DS_SPN_NB_HOST || type == DS_SPN_NB_DOMAIN, &local)))
        return error;

    total = count ? count : 1;
    size = total * sizeof(LPWSTR);
    for (i = 0; i < total; i++)
    {
        size += (lstrlenW(service_class) + 1 + lstrlenW(count ? instances[i] : local) + ARRAYSIZE(number) +
                 (host ? 0 : 1 + lstrlenW(service_name)) + 1) * sizeof(WCHAR);
    }
    if (!(array = malloc(size)))
    {
        free(local);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    next = (WCHAR *)(array + total);
    for (i = 0; i < total; i++)
    {
        USHORT instance_port = count ? (ports ? ports[i] : 0) : port;

        array[i] = next;
        lstrcpyW(next, service_class);
        lstrcatW(next, L"/");
        lstrcatW(next, count ? instances[i] : local);
        if (instance_port)
        {
            swprintf(number, ARRAYSIZE(number), L":%u", instance_port);
            lstrcatW(next, number);
        }
        if (!host)
        {
            lstrcatW(next, L"/");
            lstrcatW(next, service_name);
        }
        next += lstrlenW(next) + 1;
    }
    free(local);
    *spn_count = total;
    *spns = array;
    return ERROR_SUCCESS;
}

void WINAPI DsFreeSpnArrayW(DWORD count, LPWSTR *spns)
{
    TRACE("(%lu,%p)\n", count, spns);
    free(spns);
}

void WINAPI DsFreeSpnArrayA(DWORD count, LPSTR *spns)
{
    TRACE("(%lu,%p)\n", count, spns);
    free(spns);
}

DWORD WINAPI DsGetSpnA(DS_SPN_NAME_TYPE type, LPCSTR service_class, LPCSTR service_name, USHORT port,
                       USHORT count, LPCSTR *instances, const USHORT *ports, DWORD *spn_count, LPSTR **spns)
{
    WCHAR *classW = NULL, *nameW = NULL, **instancesW = NULL;
    LPWSTR *spnsW = NULL;
    DWORD error = ERROR_NOT_ENOUGH_MEMORY, countW = 0, i;
    SIZE_T size;
    LPSTR *array, next;

    TRACE("(%d,%s,%s,%u,%u,%p,%p,%p,%p)\n", type, debugstr_a(service_class), debugstr_a(service_name), port, count,
          instances, ports, spn_count, spns);

    if (!spn_count || !spns || !service_class || (count && !instances))
        return ERROR_INVALID_PARAMETER;
    if (!(classW = strdupAtoW(service_class)) || (service_name && !(nameW = strdupAtoW(service_name))))
        goto done;
    if (count && !(instancesW = calloc(count, sizeof(*instancesW))))
        goto done;
    for (i = 0; i < count; i++)
    {
        if (instances[i] && !(instancesW[i] = strdupAtoW(instances[i])))
            goto done;
    }
    error = DsGetSpnW(type, classW, nameW, port, count, (LPCWSTR *)instancesW, ports, &countW, &spnsW);
    if (error)
        goto done;
    size = countW * sizeof(LPSTR);
    for (i = 0; i < countW; i++)
        size += WideCharToMultiByte(CP_ACP, 0, spnsW[i], -1, NULL, 0, NULL, NULL);
    error = ERROR_NOT_ENOUGH_MEMORY;
    if (!(array = malloc(size)))
        goto done;
    next = (LPSTR)(array + countW);
    for (i = 0; i < countW; i++)
    {
        array[i] = next;
        next += WideCharToMultiByte(CP_ACP, 0, spnsW[i], -1, next, size - (next - (LPSTR)array), NULL, NULL);
    }
    *spn_count = countW;
    *spns = array;
    error = ERROR_SUCCESS;
done:
    DsFreeSpnArrayW(countW, spnsW);
    if (instancesW)
    {
        for (i = 0; i < count; i++)
            free(instancesW[i]);
        free(instancesW);
    }
    free(classW);
    free(nameW);
    return error;
}
static BOOL is_rdn_escaped_special(WCHAR c)
{
    return c == ',' || c == '+' || c == '"' || c == '\\' || c == '<' || c == '>' || c == ';' || c == '=' || c == '#';
}

DWORD WINAPI DsQuoteRdnValueW(DWORD len, LPCWCH value, DWORD *quoted_len, LPWCH quoted)
{
    DWORD i, needed = 0;
    LPWCH out;

    TRACE("(%lu,%s,%p,%p)\n", len, debugstr_wn(value, len), quoted_len, quoted);

    if (!len || !value || !quoted_len || !quoted)
        return ERROR_INVALID_PARAMETER;
    for (i = 0; i < len; i++)
    {
        if ((value[i] == ' ' && (!i || i == len - 1)) || is_rdn_escaped_special(value[i]))
            needed += 2;
        else if (value[i] == '\n' || value[i] == '\r')
            needed += 3;
        else
            needed++;
    }
    if (*quoted_len < needed)
    {
        *quoted_len = needed;
        return ERROR_BUFFER_OVERFLOW;
    }
    out = quoted;
    for (i = 0; i < len; i++)
    {
        if ((value[i] == ' ' && (!i || i == len - 1)) || is_rdn_escaped_special(value[i]))
        {
            *out++ = '\\';
            *out++ = value[i];
        }
        else if (value[i] == '\n' || value[i] == '\r')
        {
            *out++ = '\\';
            *out++ = '0';
            *out++ = value[i] == '\n' ? 'A' : 'D';
        }
        else
        {
            *out++ = value[i];
        }
    }
    *quoted_len = needed;
    return ERROR_SUCCESS;
}

static DWORD unquote_rdn_value(LPCWCH value, DWORD len, WCHAR *out, DWORD *out_len)
{
    DWORD i = 0, start, count = 0;
    BOOL quoted;

    while (i < len && value[i] == ' ') i++;
    if (i == len)
        return ERROR_INVALID_PARAMETER;
    start = i;
    quoted = value[i] == '"';
    if (quoted)
        i++;
    else if (value[i] == '#')
        return ERROR_INVALID_PARAMETER;
    while (i < len)
    {
        WCHAR c = value[i];

        if (quoted && c == '"')
            break;
        if (c == '\\')
        {
            if (i + 2 < len && hex_digit(value[i + 1]) >= 0 && hex_digit(value[i + 2]) >= 0)
            {
                out[count++] = (WCHAR)(hex_digit(value[i + 1]) * 16 + hex_digit(value[i + 2]));
                i += 3;
                continue;
            }
            if (i + 1 >= len)
                return ERROR_INVALID_PARAMETER;
            if (value[i + 1] == ' ')
            {
                if (!quoted && i != start && i + 2 != len)
                    return ERROR_INVALID_PARAMETER;
            }
            else if (!is_rdn_escaped_special(value[i + 1]))
            {
                return ERROR_INVALID_PARAMETER;
            }
            out[count++] = value[i + 1];
            i += 2;
            continue;
        }
        if (!quoted && is_rdn_escaped_special(c) && c != '#')
            return ERROR_INVALID_PARAMETER;
        out[count++] = c;
        i++;
    }
    if (quoted)
    {
        if (i == len)
            return ERROR_INVALID_PARAMETER;
        for (i++; i < len && value[i] == ' '; i++);
        if (i != len)
            return ERROR_INVALID_PARAMETER;
    }
    if (!count)
        return ERROR_INVALID_PARAMETER;
    *out_len = count;
    return ERROR_SUCCESS;
}

DWORD WINAPI DsUnquoteRdnValueW(DWORD len, LPCWCH value, DWORD *unquoted_len, LPWCH unquoted)
{
    WCHAR *buffer;
    DWORD count, error;

    TRACE("(%lu,%s,%p,%p)\n", len, debugstr_wn(value, len), unquoted_len, unquoted);

    if (!len || !value || !unquoted_len || !unquoted)
        return ERROR_INVALID_PARAMETER;
    if (!(buffer = malloc(len * sizeof(WCHAR))))
        return ERROR_NOT_ENOUGH_MEMORY;
    error = unquote_rdn_value(value, len, buffer, &count);
    if (!error)
    {
        if (*unquoted_len < count)
        {
            error = ERROR_BUFFER_OVERFLOW;
        }
        else
        {
            memcpy(unquoted, buffer, count * sizeof(WCHAR));
        }
        *unquoted_len = count;
    }
    free(buffer);
    return error;
}

static WCHAR *strndupAtoW(LPCCH str, DWORD len, DWORD *lenW)
{
    WCHAR *ret;

    *lenW = MultiByteToWideChar(CP_ACP, 0, str, len, NULL, 0);
    if (!(ret = malloc((*lenW + 1) * sizeof(WCHAR))))
        return NULL;
    MultiByteToWideChar(CP_ACP, 0, str, len, ret, *lenW);
    ret[*lenW] = 0;
    return ret;
}

static DWORD rdn_value_to_ansi(const WCHAR *value, DWORD len, DWORD *out_len, LPCH out)
{
    DWORD needed = len ? WideCharToMultiByte(CP_ACP, 0, value, len, NULL, 0, NULL, NULL) : 0;

    if (*out_len < needed)
    {
        *out_len = needed;
        return ERROR_BUFFER_OVERFLOW;
    }
    if (needed)
        WideCharToMultiByte(CP_ACP, 0, value, len, out, needed, NULL, NULL);
    *out_len = needed;
    return ERROR_SUCCESS;
}

DWORD WINAPI DsQuoteRdnValueA(DWORD len, LPCCH value, DWORD *quoted_len, LPCH quoted)
{
    WCHAR *valueW, *quotedW;
    DWORD lenW, quotedW_len, error;

    TRACE("(%lu,%s,%p,%p)\n", len, debugstr_an(value, len), quoted_len, quoted);

    if (!len || !value || !quoted_len || !quoted)
        return ERROR_INVALID_PARAMETER;
    if (!(valueW = strndupAtoW(value, len, &lenW)))
        return ERROR_NOT_ENOUGH_MEMORY;
    quotedW_len = lenW * 3;
    if (!(quotedW = malloc(quotedW_len * sizeof(WCHAR))))
    {
        free(valueW);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    error = DsQuoteRdnValueW(lenW, valueW, &quotedW_len, quotedW);
    if (!error)
        error = rdn_value_to_ansi(quotedW, quotedW_len, quoted_len, quoted);
    free(quotedW);
    free(valueW);
    return error;
}

DWORD WINAPI DsUnquoteRdnValueA(DWORD len, LPCCH value, DWORD *unquoted_len, LPCH unquoted)
{
    WCHAR *valueW, *unquotedW;
    DWORD lenW, count, error;

    TRACE("(%lu,%s,%p,%p)\n", len, debugstr_an(value, len), unquoted_len, unquoted);

    if (!len || !value || !unquoted_len || !unquoted)
        return ERROR_INVALID_PARAMETER;
    if (!(valueW = strndupAtoW(value, len, &lenW)))
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!(unquotedW = malloc((lenW + 1) * sizeof(WCHAR))))
    {
        free(valueW);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    error = lenW ? unquote_rdn_value(valueW, lenW, unquotedW, &count) : ERROR_INVALID_PARAMETER;
    if (!error)
        error = rdn_value_to_ansi(unquotedW, count, unquoted_len, unquoted);
    free(unquotedW);
    free(valueW);
    return error;
}

#define MANGLED_RDN_SUFFIX_LENGTH 41

BOOL WINAPI DsCrackUnquotedMangledRdnW(LPCWSTR rdn, DWORD len, GUID *guid, DS_MANGLE_FOR *type)
{
    const WCHAR *suffix;
    WCHAR text[37];
    GUID parsed;

    TRACE("(%s,%lu,%p,%p)\n", debugstr_wn(rdn, len), len, guid, type);

    if (type)
        *type = DS_MANGLE_UNKNOWN;
    if (!rdn || len <= MANGLED_RDN_SUFFIX_LENGTH)
        return FALSE;
    suffix = rdn + len - MANGLED_RDN_SUFFIX_LENGTH;
    if (suffix[0] != '\n' || suffix[4] != ':')
        return FALSE;
    memcpy(text, suffix + 5, 36 * sizeof(WCHAR));
    text[36] = 0;
    if (UuidFromStringW((RPC_WSTR)text, &parsed) != RPC_S_OK)
        return FALSE;
    if (guid)
        *guid = parsed;
    if (type && !memcmp(suffix + 1, L"DEL", 3 * sizeof(WCHAR)))
        *type = DS_MANGLE_OBJECT_RDN_FOR_DELETION;
    else if (type && !memcmp(suffix + 1, L"CNF", 3 * sizeof(WCHAR)))
        *type = DS_MANGLE_OBJECT_RDN_FOR_NAME_CONFLICT;
    return TRUE;
}

BOOL WINAPI DsCrackUnquotedMangledRdnA(LPCSTR rdn, DWORD len, GUID *guid, DS_MANGLE_FOR *type)
{
    WCHAR *rdnW;
    DWORD lenW;
    BOOL ret;

    if (!rdn || !(rdnW = strndupAtoW(rdn, len, &lenW)))
        return FALSE;
    ret = DsCrackUnquotedMangledRdnW(rdnW, lenW, guid, type);
    free(rdnW);
    return ret;
}

BOOL WINAPI DsIsMangledRdnValueW(LPCWSTR rdn, DWORD len, DS_MANGLE_FOR desired)
{
    DS_MANGLE_FOR type;
    WCHAR *unquoted;
    DWORD count;
    BOOL ret;

    TRACE("(%s,%lu,%d)\n", debugstr_wn(rdn, len), len, desired);

    if (!rdn || !len)
        return FALSE;
    if (!(unquoted = malloc(len * sizeof(WCHAR))))
        return FALSE;
    if (unquote_rdn_value(rdn, len, unquoted, &count))
        ret = DsCrackUnquotedMangledRdnW(rdn, len, NULL, &type);
    else
        ret = DsCrackUnquotedMangledRdnW(unquoted, count, NULL, &type);
    free(unquoted);
    return ret && type == desired;
}

BOOL WINAPI DsIsMangledRdnValueA(LPCSTR rdn, DWORD len, DS_MANGLE_FOR desired)
{
    WCHAR *rdnW;
    DWORD lenW;
    BOOL ret;

    if (!rdn || !(rdnW = strndupAtoW(rdn, len, &lenW)))
        return FALSE;
    ret = DsIsMangledRdnValueW(rdnW, lenW, desired);
    free(rdnW);
    return ret;
}

BOOL WINAPI DsIsMangledDnW(LPCWSTR dn, DS_MANGLE_FOR desired)
{
    LPCWCH rest, key, value;
    DWORD rest_len, key_len, value_len;

    TRACE("(%s,%d)\n", debugstr_w(dn), desired);

    if (!dn)
        return FALSE;
    rest = dn;
    rest_len = lstrlenW(dn);
    if (!rest_len || DsGetRdnW(&rest, &rest_len, &key, &key_len, &value, &value_len) || !value_len)
        return FALSE;
    return DsIsMangledRdnValueW(value, value_len, desired);
}

BOOL WINAPI DsIsMangledDnA(LPCSTR dn, DS_MANGLE_FOR desired)
{
    WCHAR *dnW;
    BOOL ret;

    if (!dn || !(dnW = strdupAtoW(dn)))
        return FALSE;
    ret = DsIsMangledDnW(dnW, desired);
    free(dnW);
    return ret;
}
#endif
