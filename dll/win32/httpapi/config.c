/*
 * HTTPAPI service configuration
 *
 * Copyright 2009 Austin English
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

#include <stdlib.h>
#include "httpapi_private.h"
#include "ip2string.h"
#include "wincrypt.h"

WINE_DEFAULT_DEBUG_CHANNEL(http);

#define HTTP_DEFAULT_TIMEOUT_SECONDS 120
#define HTTP_MIN_CACHE_SIZE 0x1000
#define HTTP_MAX_CACHE_SIZE 0x1000000
#define HTTP_DEFAULT_CACHE_RESPONSE_SIZE 0x40000
#define HTTP_DEFAULT_CACHE_CHUNK_SIZE 0x10000
#define HTTP_DEFAULT_WINDOW_SIZE 0x100000
#define HTTP_DEFAULT_SETTINGS_PER_FRAME 0x2aaaaa
#define CERT_HASH_SIZE 20
#define MAX_HOST_LENGTH 255
#define MAX_BINDING_LENGTH (MAX_HOST_LENGTH + sizeof(":65535"))

typedef struct
{
    ULONG count[2];
    ULONG state[4];
    BYTE buffer[64];
    BYTE digest[16];
}
MD5_CTX;

void WINAPI MD5Init(MD5_CTX *ctx);
void WINAPI MD5Update(MD5_CTX *ctx, const void *data, ULONG length);
void WINAPI MD5Final(MD5_CTX *ctx);
NTSYSAPI WCHAR NTAPI RtlDowncaseUnicodeChar(WCHAR ch);

static SRWLOCK config_lock = SRWLOCK_INIT;

static ULONG open_parameters(const WCHAR *subkey, REGSAM access, HKEY *key)
{
    static const WCHAR parameters[] = L"SYSTEM\\CurrentControlSet\\Services\\HTTP\\Parameters";
    WCHAR path[ARRAYSIZE(parameters) + 32];

    if (!is_config_initialized())
        return ERROR_INVALID_HANDLE;

    wcscpy(path, parameters);
    if (subkey)
    {
        wcscat(path, L"\\");
        wcscat(path, subkey);
    }
    if (access & KEY_WRITE & ~READ_CONTROL)
        return RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, access, NULL, key, NULL);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, access, key);
}

static ULONG read_value(HKEY key, const WCHAR *name, DWORD expected_type, void **data, DWORD *size)
{
    DWORD type;
    ULONG ret;

    *data = NULL;
    if ((ret = RegGetValueW(key, NULL, name, RRF_RT_ANY | RRF_NOEXPAND, &type, NULL, size)))
        return ret;
    do
    {
        free(*data);
        if (!(*data = calloc(1, *size + 3 * sizeof(WCHAR))))
            return ERROR_OUTOFMEMORY;
        ret = RegGetValueW(key, NULL, name, RRF_RT_ANY | RRF_NOEXPAND, &type, *data, size);
    } while (ret == ERROR_MORE_DATA);
    if (!ret && type != expected_type)
        ret = ERROR_BADDB;
    if (ret)
    {
        free(*data);
        *data = NULL;
    }
    return ret;
}

static DWORD read_dword(HKEY key, const WCHAR *name, DWORD default_value)
{
    DWORD value, size = sizeof(value);

    if (RegGetValueW(key, NULL, name, RRF_RT_REG_DWORD, NULL, &value, &size))
        return default_value;
    return value;
}

static ULONG set_parameter(const WCHAR *name, DWORD value)
{
    HKEY key;
    ULONG ret;

    if ((ret = open_parameters(NULL, KEY_SET_VALUE, &key)))
        return ret;
    ret = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);
    return ret;
}

static ULONG delete_parameter(const WCHAR *name)
{
    HKEY key;
    ULONG ret;

    if ((ret = open_parameters(NULL, KEY_SET_VALUE, &key)))
        return ret;
    ret = RegDeleteValueW(key, name);
    RegCloseKey(key);
    return ret;
}

static ULONG query_parameter(const WCHAR *name, DWORD *value)
{
    HKEY key;
    ULONG ret;

    if ((ret = open_parameters(NULL, KEY_QUERY_VALUE, &key)))
        return ret == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : ret;
    *value = read_dword(key, name, *value);
    RegCloseKey(key);
    return ERROR_SUCCESS;
}

static ULONG check_config(const void *config, ULONG length, ULONG size)
{
    if (!length)
        return ERROR_INVALID_PARAMETER;
    if (length < size)
        return ERROR_INSUFFICIENT_BUFFER;
    return config ? ERROR_SUCCESS : ERROR_NOACCESS;
}

static ULONG return_data(const void *data, ULONG size, void *buffer, ULONG length, ULONG *needed)
{
    *needed = size;
    if (!buffer || length < size)
        return ERROR_MORE_DATA;
    memcpy(buffer, data, size);
    return ERROR_SUCCESS;
}

static ULONG format_address(const SOCKADDR *address, BOOL with_port, WCHAR *string)
{
    ULONG length = INET6_ADDRSTRLEN;

    if (address && address->sa_family == AF_INET)
    {
        const SOCKADDR_IN *in = (const SOCKADDR_IN *)address;
        if (!RtlIpv4AddressToStringExW(&in->sin_addr, with_port ? in->sin_port : 0, string, &length))
            return ERROR_SUCCESS;
    }
    else if (address && address->sa_family == AF_INET6)
    {
        const SOCKADDR_IN6 *in6 = (const SOCKADDR_IN6 *)address;
        if (!RtlIpv6AddressToStringExW(&in6->sin6_addr, in6->sin6_scope_id,
                                       with_port ? in6->sin6_port : 0, string, &length))
            return ERROR_SUCCESS;
    }
    return ERROR_INVALID_PARAMETER;
}

static BOOL parse_address(const WCHAR *string, SOCKADDR_STORAGE *address)
{
    SOCKADDR_IN *in = (SOCKADDR_IN *)address;
    SOCKADDR_IN6 *in6 = (SOCKADDR_IN6 *)address;

    memset(address, 0, sizeof(*address));
    if (!RtlIpv4StringToAddressExW(string, TRUE, &in->sin_addr, &in->sin_port))
    {
        address->ss_family = AF_INET;
        return TRUE;
    }
    memset(address, 0, sizeof(*address));
    if (!RtlIpv6StringToAddressExW(string, &in6->sin6_addr, &in6->sin6_scope_id, &in6->sin6_port))
    {
        address->ss_family = AF_INET6;
        return TRUE;
    }
    return FALSE;
}

static ULONG unsupported_config(HTTP_SERVICE_CONFIG_ID type)
{
    FIXME("Unhandled configuration type %d.\n", type);
    return ERROR_CALL_NOT_IMPLEMENTED;
}

enum binding_type
{
    BINDING_IP,
    BINDING_SNI,
    BINDING_CCS,
    BINDING_SCOPED_CCS,
};

struct binding_class
{
    const WCHAR *key;
    ULONG set_size, set_param;
    ULONG query_size, query_key, query_token;
    ULONG set_ex_size, set_ex_param;
    ULONG query_ex_size, query_ex_key, query_ex_token, query_ex_type;
};

#define BINDING_CLASS(key, name) \
{ \
    key, \
    sizeof(HTTP_SERVICE_CONFIG_SSL_##name##SET), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##SET, ParamDesc), \
    sizeof(HTTP_SERVICE_CONFIG_SSL_##name##QUERY), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##QUERY, KeyDesc), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##QUERY, dwToken), \
    sizeof(HTTP_SERVICE_CONFIG_SSL_##name##SET_EX), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##SET_EX, ParamDesc), \
    sizeof(HTTP_SERVICE_CONFIG_SSL_##name##QUERY_EX), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##QUERY_EX, KeyDesc), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##QUERY_EX, dwToken), \
    FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_##name##QUERY_EX, ParamType), \
}

static const struct binding_class binding_classes[] =
{
    BINDING_CLASS(L"SslBindingInfo", ),
    BINDING_CLASS(L"SslSniBindingInfo", SNI_),
    BINDING_CLASS(L"SslCcsBindingInfo", CCS_),
    BINDING_CLASS(L"SslScopedCcsBindingInfo", SNI_),
};

static const struct
{
    const WCHAR *name;
    ULONG offset;
}
binding_dwords[] =
{
    {L"DefaultSslCertCheckMode", FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, DefaultCertCheckMode)},
    {L"DefaultSslRevocationFreshnessTime",
            FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, DefaultRevocationFreshnessTime)},
    {L"DefaultSslRevocationUrlRetrievalTimeout",
            FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, DefaultRevocationUrlRetrievalTimeout)},
    {L"DefaultFlags", FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, DefaultFlags)},
},
binding_strings[] =
{
    {L"SslCertStoreName", FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, pSslCertStoreName)},
    {L"DefaultSslCtlIdentifier", FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, pDefaultSslCtlIdentifier)},
    {L"DefaultSslCtlStoreName", FIELD_OFFSET(HTTP_SERVICE_CONFIG_SSL_PARAM, pDefaultSslCtlStoreName)},
};

static BOOL has_host_name(enum binding_type type)
{
    return type == BINDING_SNI || type == BINDING_SCOPED_CCS;
}

static BOOL get_binding_type(HTTP_SERVICE_CONFIG_ID id, enum binding_type *type, BOOL *extended)
{
    *extended = FALSE;
    switch (id)
    {
        case HttpServiceConfigSslCertInfoEx: *extended = TRUE; /* fall through */
        case HttpServiceConfigSSLCertInfo: *type = BINDING_IP; return TRUE;
        case HttpServiceConfigSslSniCertInfoEx: *extended = TRUE; /* fall through */
        case HttpServiceConfigSslSniCertInfo: *type = BINDING_SNI; return TRUE;
        case HttpServiceConfigSslCcsCertInfoEx: *extended = TRUE; /* fall through */
        case HttpServiceConfigSslCcsCertInfo: *type = BINDING_CCS; return TRUE;
        case HttpServiceConfigSslScopedCcsCertInfoEx: *extended = TRUE; /* fall through */
        case HttpServiceConfigSslScopedCcsCertInfo: *type = BINDING_SCOPED_CCS; return TRUE;
        default: return FALSE;
    }
}

static ULONG format_binding(enum binding_type type, BOOL extended, const void *key_desc, WCHAR *name)
{
    const HTTP_SERVICE_CONFIG_SSL_SNI_KEY *sni = key_desc;
    const SOCKADDR_IN *in = key_desc;
    const SOCKADDR *address = key_desc;
    const WCHAR *host;
    ULONG length;

    if (type == BINDING_IP)
    {
        if (!extended)
            address = ((const HTTP_SERVICE_CONFIG_SSL_KEY *)key_desc)->pIpPort;
        if (!address || !((const SOCKADDR_IN *)address)->sin_port)
            return ERROR_INVALID_PARAMETER;
        return format_address(address, TRUE, name);
    }

    if (in->sin_family != AF_INET || in->sin_addr.s_addr || !in->sin_port)
        return ERROR_INVALID_PARAMETER;
    if (type == BINDING_CCS)
    {
        swprintf(name, MAX_BINDING_LENGTH, L"%u", _byteswap_ushort(in->sin_port));
        return ERROR_SUCCESS;
    }

    if (!(host = sni->Host) || (length = wcslen(host)) > MAX_HOST_LENGTH)
        return ERROR_INVALID_PARAMETER;
    if (host[0] == '*' && host[1] == '.')
        host += 2;
    if (!is_host_name(host, wcslen(host), host != sni->Host))
        return ERROR_INVALID_PARAMETER;
    swprintf(name, MAX_BINDING_LENGTH, L"%s:%u", sni->Host, _byteswap_ushort(in->sin_port));
    return ERROR_SUCCESS;
}

static ULONG find_binding(HKEY root, enum binding_type type, const WCHAR *name, REGSAM access, WCHAR *subkey, HKEY *key)
{
    WCHAR found[MAX_BINDING_LENGTH + 1];
    DWORD index, length, size;
    ULONG ret;

    if (!has_host_name(type))
    {
        wcscpy(subkey, name);
        return RegOpenKeyExW(root, name, 0, access, key);
    }

    for (index = 0; ; index++)
    {
        length = MAX_BINDING_LENGTH;
        if ((ret = RegEnumKeyExW(root, index, subkey, &length, NULL, NULL, NULL, NULL)))
            return ret == ERROR_NO_MORE_ITEMS ? ERROR_FILE_NOT_FOUND : ret;
        memset(found, 0, sizeof(found));
        size = MAX_BINDING_LENGTH * sizeof(WCHAR);
        if (!RegGetValueW(root, subkey, L"HostnamePort", RRF_RT_REG_SZ, NULL, found, &size) &&
            CompareStringOrdinal(found, -1, name, -1, TRUE) == CSTR_EQUAL)
            return RegOpenKeyExW(root, subkey, 0, access, key);
    }
}

static void get_binding_subkey(const WCHAR *name, WCHAR *subkey)
{
    MD5_CTX ctx;
    WCHAR ch;
    GUID id;

    MD5Init(&ctx);
    for (; *name; name++)
    {
        ch = RtlDowncaseUnicodeChar(*name);
        MD5Update(&ctx, &ch, sizeof(ch));
    }
    MD5Final(&ctx);
    memcpy(&id, ctx.digest, sizeof(id));
    swprintf(subkey, MAX_BINDING_LENGTH, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
             id.Data1, id.Data2, id.Data3, id.Data4[0], id.Data4[1], id.Data4[2], id.Data4[3],
             id.Data4[4], id.Data4[5], id.Data4[6], id.Data4[7]);
}

static BOOL find_ctl(HCERTSTORE store, const WCHAR *identifier)
{
    ULONG size = wcslen(identifier) * sizeof(WCHAR);
    const CTL_CONTEXT *ctl = NULL;

    while ((ctl = CertEnumCTLsInStore(store, ctl)))
    {
        const CRYPT_DATA_BLOB *id = &ctl->pCtlInfo->ListIdentifier;

        if ((id->cbData == size || id->cbData == size + sizeof(WCHAR)) && !memcmp(id->pbData, identifier, size))
        {
            CertFreeCTLContext(ctl);
            return TRUE;
        }
    }
    return FALSE;
}

static HCERTSTORE open_machine_store(const WCHAR *name)
{
    return CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE |
                         CERT_STORE_OPEN_EXISTING_FLAG | CERT_STORE_READONLY_FLAG, name);
}

static ULONG check_certificate(const HTTP_SERVICE_CONFIG_SSL_PARAM *param)
{
    CRYPT_HASH_BLOB hash = {param->SslHashLength, param->pSslHash};
    const CERT_CONTEXT *cert;
    HCERTSTORE store;
    DWORD size;
    BOOL found = FALSE;

    if (param->SslHashLength > CERT_HASH_SIZE)
        return ERROR_INVALID_PARAMETER;
    if (param->SslHashLength && !param->pSslHash)
        return ERROR_NOACCESS;

    if (param->SslHashLength == CERT_HASH_SIZE &&
        (store = open_machine_store(param->pSslCertStoreName ? param->pSslCertStoreName : L"MY")))
    {
        if ((cert = CertFindCertificateInStore(store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0,
                                               CERT_FIND_SHA1_HASH, &hash, NULL)))
        {
            found = CertGetCertificateContextProperty(cert, CERT_KEY_PROV_INFO_PROP_ID, NULL, &size);
            CertFreeCertificateContext(cert);
        }
        CertCloseStore(store, 0);
    }
    if (found && (param->pDefaultSslCtlStoreName || param->pDefaultSslCtlIdentifier))
    {
        found = FALSE;
        if (param->pDefaultSslCtlStoreName && (store = open_machine_store(param->pDefaultSslCtlStoreName)))
        {
            found = !param->pDefaultSslCtlIdentifier || find_ctl(store, param->pDefaultSslCtlIdentifier);
            CertCloseStore(store, 0);
        }
    }
    return found ? ERROR_SUCCESS : ERROR_NO_SUCH_LOGON_SESSION;
}

static ULONG check_binding_param(enum binding_type type, const HTTP_SERVICE_CONFIG_SSL_PARAM *param)
{
    if (type == BINDING_SCOPED_CCS)
        return param->SslHashLength || param->pSslCertStoreName ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
    if (type == BINDING_SNI && !param->pSslCertStoreName)
        return ERROR_INVALID_PARAMETER;
    if (type != BINDING_CCS)
        return check_certificate(param);
    if (param->SslHashLength || param->pSslCertStoreName || param->DefaultCertCheckMode ||
        param->DefaultRevocationFreshnessTime || param->DefaultRevocationUrlRetrievalTimeout ||
        param->pDefaultSslCtlIdentifier || param->pDefaultSslCtlStoreName || param->DefaultFlags)
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

static ULONG write_optional_value(HKEY key, const WCHAR *name, DWORD type, const void *data, DWORD size)
{
    ULONG ret;

    if (data)
        return RegSetValueExW(key, name, 0, type, data, size);
    ret = RegDeleteValueW(key, name);
    return ret == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : ret;
}

static ULONG write_binding(HKEY key, const HTTP_SERVICE_CONFIG_SSL_PARAM *param)
{
    ULONG ret, i;

    ret = RegSetValueExW(key, L"SslCertHash", 0, REG_BINARY, param->pSslHash, param->SslHashLength);
    if (!ret)
        ret = RegSetValueExW(key, L"AppId", 0, REG_BINARY, (const BYTE *)&param->AppId, sizeof(param->AppId));
    for (i = 0; i < ARRAYSIZE(binding_dwords) && !ret; i++)
    {
        const DWORD *value = (const DWORD *)((const BYTE *)param + binding_dwords[i].offset);
        ret = write_optional_value(key, binding_dwords[i].name, REG_DWORD, *value ? value : NULL, sizeof(*value));
    }
    for (i = 0; i < ARRAYSIZE(binding_strings) && !ret; i++)
    {
        const WCHAR *value = *(const WCHAR *const *)((const BYTE *)param + binding_strings[i].offset);
        ret = write_optional_value(key, binding_strings[i].name, REG_SZ, value,
                                   value ? (wcslen(value) + 1) * sizeof(WCHAR) : 0);
    }
    return ret;
}

static ULONG set_binding(enum binding_type type, const void *config, ULONG length)
{
    const struct binding_class *class = &binding_classes[type];
    WCHAR name[MAX_BINDING_LENGTH], subkey[MAX_BINDING_LENGTH];
    const HTTP_SERVICE_CONFIG_SSL_PARAM *param;
    DWORD disposition;
    HKEY root, key;
    ULONG ret;

    if (!config || length < class->set_size)
        return ERROR_INVALID_PARAMETER;
    param = (const void *)((const BYTE *)config + class->set_param);
    if ((ret = format_binding(type, FALSE, config, name)) || (ret = check_binding_param(type, param)) ||
        (ret = open_parameters(class->key, KEY_READ | KEY_WRITE, &root)))
        return ret;

    ret = find_binding(root, type, name, KEY_QUERY_VALUE, subkey, &key);
    if (!ret)
    {
        RegCloseKey(key);
        ret = ERROR_ALREADY_EXISTS;
    }
    else if (ret == ERROR_FILE_NOT_FOUND)
    {
        if (has_host_name(type))
            get_binding_subkey(name, subkey);
        ret = RegCreateKeyExW(root, subkey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, &disposition);
        if (!ret && disposition == REG_OPENED_EXISTING_KEY)
        {
            RegCloseKey(key);
            ret = ERROR_ALREADY_EXISTS;
        }
        else if (!ret)
        {
            if (has_host_name(type))
                ret = RegSetValueExW(key, L"HostnamePort", 0, REG_SZ, (const BYTE *)name,
                                     (wcslen(name) + 1) * sizeof(WCHAR));
            if (!ret)
                ret = write_binding(key, param);
            RegCloseKey(key);
            if (ret)
                RegDeleteKeyW(root, subkey);
        }
    }
    RegCloseKey(root);
    return ret;
}

static ULONG set_binding_ex(enum binding_type type, const void *config, ULONG length)
{
    WCHAR name[MAX_BINDING_LENGTH];

    if (!config || !length)
        return ERROR_INVALID_PARAMETER;
    if (length >= binding_classes[type].set_ex_size && format_binding(type, TRUE, config, name))
        return ERROR_INVALID_PARAMETER;
    return ERROR_INSUFFICIENT_BUFFER;
}

static ULONG delete_binding(enum binding_type type, const void *config, ULONG length)
{
    const struct binding_class *class = &binding_classes[type];
    WCHAR name[MAX_BINDING_LENGTH], subkey[MAX_BINDING_LENGTH];
    HKEY root, key;
    ULONG ret;

    if (!config || length < class->set_size)
        return ERROR_INVALID_PARAMETER;
    if ((ret = format_binding(type, FALSE, config, name)) ||
        (ret = open_parameters(class->key, KEY_READ, &root)))
        return ret;
    if (!(ret = find_binding(root, type, name, KEY_QUERY_VALUE, subkey, &key)))
    {
        RegCloseKey(key);
        ret = RegDeleteKeyW(root, subkey);
    }
    RegCloseKey(root);
    return ret;
}

static ULONG write_binding_ex(HKEY key, const HTTP_SERVICE_CONFIG_SSL_PARAM_EX *param)
{
    const HTTP2_SETTINGS_LIMITS_PARAM *limits = &param->Http2SettingsLimitsParam;
    DWORD value;
    ULONG ret;

    if (param->ParamType == ExParamTypeHttp2Window)
    {
        value = param->Http2WindowSizeParam.Http2ReceiveWindowSize;
        return RegSetValueExW(key, L"Http2WindowSizeTls", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    }
    value = limits->Http2MaxSettingsPerFrame;
    ret = RegSetValueExW(key, L"Http2MaxSettingsPerFrame", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    value = limits->Http2MaxSettingsPerMinute;
    if (!ret)
        ret = RegSetValueExW(key, L"Http2MaxSettingsPerMinute", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    return ret;
}

static ULONG check_binding_param_ex(const HTTP_SERVICE_CONFIG_SSL_PARAM_EX *param)
{
    ULONG window = param->Http2WindowSizeParam.Http2ReceiveWindowSize;

    if ((ULONG)param->ParamType >= ExParamTypeMax ||
        (param->ParamType == ExParamTypeHttp2Window && (!window || window > MAXLONG)))
        return ERROR_INVALID_PARAMETER;
    if (param->ParamType > ExParamTypeHttp2SettingsLimits)
    {
        FIXME("Unhandled extended parameter %u.\n", param->ParamType);
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
    return ERROR_SUCCESS;
}

static ULONG update_binding(enum binding_type type, BOOL extended, const void *config, ULONG length)
{
    const struct binding_class *class = &binding_classes[type];
    WCHAR name[MAX_BINDING_LENGTH], subkey[MAX_BINDING_LENGTH];
    const void *param;
    HKEY root, key;
    ULONG ret;

    if (!config || length < (extended ? class->set_ex_size : class->set_size))
        return ERROR_INVALID_PARAMETER;
    param = (const BYTE *)config + (extended ? class->set_ex_param : class->set_param);
    if ((ret = format_binding(type, extended, config, name)) ||
        (ret = extended ? check_binding_param_ex(param) : check_binding_param(type, param)) ||
        (ret = open_parameters(class->key, KEY_READ, &root)))
        return ret;
    if (!(ret = find_binding(root, type, name, KEY_QUERY_VALUE | KEY_SET_VALUE, subkey, &key)))
    {
        ret = extended ? write_binding_ex(key, param) : write_binding(key, param);
        RegCloseKey(key);
    }
    RegCloseKey(root);
    return ret;
}

static BOOL get_binding_address(enum binding_type type, HKEY key, const WCHAR *subkey,
                                SOCKADDR_STORAGE *address, WCHAR *host)
{
    SOCKADDR_IN *in = (SOCKADDR_IN *)address;
    DWORD size = MAX_BINDING_LENGTH * sizeof(WCHAR);
    WCHAR *port;

    memset(host, 0, (MAX_BINDING_LENGTH + 1) * sizeof(WCHAR));
    if (type == BINDING_IP)
        return parse_address(subkey, address);

    memset(address, 0, sizeof(*address));
    in->sin_family = AF_INET;
    if (type == BINDING_CCS)
    {
        in->sin_port = _byteswap_ushort((USHORT)wcstoul(subkey, NULL, 10));
        return TRUE;
    }
    if (RegGetValueW(key, NULL, L"HostnamePort", RRF_RT_REG_SZ, NULL, host, &size) || !(port = wcsrchr(host, ':')))
        return FALSE;
    *port++ = 0;
    in->sin_port = _byteswap_ushort((USHORT)wcstoul(port, NULL, 10));
    return TRUE;
}

static void *append_data(BYTE *buffer, ULONG length, ULONG *offset, const void *data, ULONG size)
{
    void *ret = buffer + *offset;

    if (buffer && *offset <= length && size <= length - *offset)
        memcpy(ret, data, size);
    *offset += size;
    return ret;
}

static ULONG build_binding_key(enum binding_type type, BOOL extended, const SOCKADDR_STORAGE *address,
                               const WCHAR *host, BYTE *buffer, ULONG length, ULONG offset)
{
    HTTP_SERVICE_CONFIG_SSL_SNI_KEY *sni = (HTTP_SERVICE_CONFIG_SSL_SNI_KEY *)buffer;
    void *data;

    if (type == BINDING_IP && !extended)
    {
        data = append_data(buffer, length, &offset, address, sizeof(*address));
        if (buffer)
            ((HTTP_SERVICE_CONFIG_SSL_KEY *)buffer)->pIpPort = data;
        return offset;
    }
    if (buffer)
        memcpy(buffer, address, sizeof(*address));
    if (has_host_name(type))
    {
        data = append_data(buffer, length, &offset, host, (wcslen(host) + 1) * sizeof(WCHAR));
        if (buffer)
            sni->Host = data;
    }
    return offset;
}

static ULONG build_binding(const struct binding_class *class, enum binding_type type, HKEY key,
                           const SOCKADDR_STORAGE *address, const WCHAR *host, BYTE *buffer, ULONG length,
                           ULONG *needed)
{
    HTTP_SERVICE_CONFIG_SSL_PARAM *param = (HTTP_SERVICE_CONFIG_SSL_PARAM *)(buffer + class->set_param);
    void *data, *copy;
    DWORD size;
    ULONG ret, i;
    GUID app_id;

    *needed = class->set_size;
    if (buffer)
        memset(buffer, 0, class->set_size);
    *needed = build_binding_key(type, FALSE, address, host, buffer, length, *needed);

    if ((ret = read_value(key, L"SslCertHash", REG_BINARY, &data, &size)))
        return ret == ERROR_FILE_NOT_FOUND ? ERROR_BADDB : ret;
    *needed = (*needed + sizeof(void *) - 1) & ~(sizeof(void *) - 1);
    copy = append_data(buffer, length, needed, data, size);
    free(data);
    if (buffer)
    {
        param->SslHashLength = size;
        param->pSslHash = copy;
    }
    size = sizeof(app_id);
    if (RegGetValueW(key, NULL, L"AppId", RRF_RT_REG_BINARY, NULL, &app_id, &size) || size != sizeof(app_id))
        return ERROR_BADDB;
    if (buffer)
    {
        param->AppId = app_id;
        for (i = 0; i < ARRAYSIZE(binding_dwords); i++)
            *(DWORD *)((BYTE *)param + binding_dwords[i].offset) = read_dword(key, binding_dwords[i].name, 0);
    }
    for (i = 0; i < ARRAYSIZE(binding_strings); i++)
    {
        ret = read_value(key, binding_strings[i].name, REG_SZ, &data, &size);
        if (ret == ERROR_FILE_NOT_FOUND)
            continue;
        if (ret)
            return ret;
        copy = append_data(buffer, length, needed, data, (wcslen(data) + 1) * sizeof(WCHAR));
        free(data);
        if (buffer)
            *(void **)((BYTE *)param + binding_strings[i].offset) = copy;
    }
    return ERROR_SUCCESS;
}

static ULONG build_binding_ex(const struct binding_class *class, enum binding_type type, HKEY key,
                              HTTP_SSL_SERVICE_CONFIG_EX_PARAM_TYPE param_type, const SOCKADDR_STORAGE *address,
                              const WCHAR *host, BYTE *buffer, ULONG length, ULONG *needed)
{
    HTTP_SERVICE_CONFIG_SSL_PARAM_EX *param = (HTTP_SERVICE_CONFIG_SSL_PARAM_EX *)(buffer + class->set_ex_param);

    if (buffer)
        memset(buffer, 0, class->set_ex_size);
    *needed = build_binding_key(type, TRUE, address, host, buffer, length, class->set_ex_size);
    if (!buffer)
        return ERROR_SUCCESS;
    param->ParamType = param_type;
    if (param_type == ExParamTypeHttp2Window)
    {
        param->Http2WindowSizeParam.Http2ReceiveWindowSize =
                read_dword(key, L"Http2WindowSizeTls", HTTP_DEFAULT_WINDOW_SIZE);
    }
    else
    {
        param->Http2SettingsLimitsParam.Http2MaxSettingsPerFrame =
                read_dword(key, L"Http2MaxSettingsPerFrame", HTTP_DEFAULT_SETTINGS_PER_FRAME);
        param->Http2SettingsLimitsParam.Http2MaxSettingsPerMinute =
                read_dword(key, L"Http2MaxSettingsPerMinute", ~0u);
    }
    return ERROR_SUCCESS;
}

static ULONG query_binding(enum binding_type type, BOOL extended, const BYTE *query, ULONG query_length,
                           void *buffer, ULONG length, ULONG *needed)
{
    const struct binding_class *class = &binding_classes[type];
    WCHAR name[MAX_BINDING_LENGTH], subkey[MAX_BINDING_LENGTH], host[MAX_BINDING_LENGTH + 1];
    HTTP_SSL_SERVICE_CONFIG_EX_PARAM_TYPE param_type = ExParamTypeHttp2Window;
    HTTP_SERVICE_CONFIG_QUERY_TYPE query_type;
    SOCKADDR_STORAGE address;
    DWORD subkey_length = MAX_BINDING_LENGTH;
    HKEY root, key;
    ULONG ret;

    if (!query || query_length != (extended ? class->query_ex_size : class->query_size))
        return ERROR_INVALID_PARAMETER;
    query_type = *(const HTTP_SERVICE_CONFIG_QUERY_TYPE *)query;
    if (query_type == HttpServiceConfigQueryExact)
    {
        if ((ret = format_binding(type, extended,
                                  query + (extended ? class->query_ex_key : class->query_key), name)))
            return ret;
    }
    else if (query_type != HttpServiceConfigQueryNext)
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (extended)
    {
        param_type = *(const HTTP_SSL_SERVICE_CONFIG_EX_PARAM_TYPE *)(query + class->query_ex_type);
        if ((ULONG)param_type >= ExParamTypeMax)
            return ERROR_NOT_FOUND;
        if (param_type > ExParamTypeHttp2SettingsLimits)
        {
            FIXME("Unhandled extended parameter %u.\n", param_type);
            return ERROR_CALL_NOT_IMPLEMENTED;
        }
    }

    ret = open_parameters(class->key, KEY_READ, &root);
    if (ret == ERROR_FILE_NOT_FOUND && query_type == HttpServiceConfigQueryNext)
        return ERROR_NO_MORE_ITEMS;
    if (ret)
        return ret;
    if (query_type == HttpServiceConfigQueryExact)
        ret = find_binding(root, type, name, KEY_QUERY_VALUE, subkey, &key);
    else if (!(ret = RegEnumKeyExW(root, *(const DWORD *)(query + (extended ? class->query_ex_token :
                                   class->query_token)), subkey, &subkey_length, NULL, NULL, NULL, NULL)))
        ret = RegOpenKeyExW(root, subkey, 0, KEY_QUERY_VALUE, &key);
    RegCloseKey(root);
    if (ret)
        return ret;

    if (!get_binding_address(type, key, subkey, &address, host))
        ret = ERROR_BADDB;
    else if (extended)
        ret = build_binding_ex(class, type, key, param_type, &address, host, NULL, 0, needed);
    else
        ret = build_binding(class, type, key, &address, host, NULL, 0, needed);
    if (!ret)
    {
        if (!buffer || (extended && length < *needed))
            ret = ERROR_INSUFFICIENT_BUFFER;
        else if (length < *needed)
            ret = ERROR_MORE_DATA;
        else if (extended)
            ret = build_binding_ex(class, type, key, param_type, &address, host, buffer, length, needed);
        else if (!(ret = build_binding(class, type, key, &address, host, buffer, length, needed)) &&
                 length < *needed)
            ret = ERROR_MORE_DATA;
    }
    RegCloseKey(key);
    if (ret == ERROR_BADDB && query_type == HttpServiceConfigQueryExact)
        ret = ERROR_FILE_NOT_FOUND;
    return ret;
}

static const WCHAR *get_timeout_name(ULONG key)
{
    switch (key)
    {
        case IdleConnectionTimeout: return L"IdleConnectionTimeout";
        case HeaderWaitTimeout: return L"HeaderWaitTimeout";
        default: return NULL;
    }
}

static const WCHAR *get_cache_name(ULONG key)
{
    switch (key)
    {
        case MaxCacheResponseSize: return L"UriMaxUriBytes";
        case CacheRangeChunkSize: return L"UriCacheRangeChunk";
        default: return NULL;
    }
}

static const WCHAR *get_setting_name(ULONG key)
{
    return key == HttpTlsThrottle ? L"AscThrottleLimit" : NULL;
}

static ULONG set_timeout(const HTTP_SERVICE_CONFIG_TIMEOUT_SET *set, ULONG length)
{
    const WCHAR *name;
    ULONG ret;

    if ((ret = check_config(set, length, sizeof(*set))))
        return ret;
    if (!(name = get_timeout_name(set->KeyDesc)) || !set->ParamDesc)
        return ERROR_INVALID_PARAMETER;
    return set_parameter(name, set->ParamDesc);
}

static ULONG delete_timeout(const HTTP_SERVICE_CONFIG_TIMEOUT_SET *set, ULONG length)
{
    const WCHAR *name;
    ULONG ret;

    if ((ret = check_config(set, length, sizeof(*set))))
        return ret;
    if (!(name = get_timeout_name(set->KeyDesc)))
        return ERROR_INVALID_PARAMETER;
    return delete_parameter(name);
}

static ULONG query_timeout(const ULONG *query, ULONG query_length, void *buffer, ULONG length, ULONG *needed)
{
    HTTP_SERVICE_CONFIG_TIMEOUT_PARAM seconds;
    DWORD value = HTTP_DEFAULT_TIMEOUT_SECONDS;
    const WCHAR *name;
    ULONG ret;

    if (!query || query_length != sizeof(*query) || !(name = get_timeout_name(*query)))
        return ERROR_INVALID_PARAMETER;
    if ((ret = query_parameter(name, &value)))
        return ret;
    seconds = value && value <= USHRT_MAX ? value : HTTP_DEFAULT_TIMEOUT_SECONDS;
    return return_data(&seconds, sizeof(seconds), buffer, length, needed);
}

static DWORD round_cache_size(DWORD value)
{
    DWORD size;

    value = max(HTTP_MIN_CACHE_SIZE, min(value, HTTP_MAX_CACHE_SIZE));
    for (size = HTTP_MIN_CACHE_SIZE; value >= size + size / 2; size *= 2) ;
    return size;
}

static ULONG set_cache(const HTTP_SERVICE_CONFIG_CACHE_SET *set, ULONG length)
{
    DWORD size, maximum = HTTP_DEFAULT_CACHE_RESPONSE_SIZE;
    const WCHAR *name;
    ULONG ret;

    if ((ret = check_config(set, length, sizeof(*set))))
        return ret;
    if (!(name = get_cache_name(set->KeyDesc)) || !set->ParamDesc)
        return ERROR_INVALID_PARAMETER;
    size = round_cache_size(set->ParamDesc);
    if (set->KeyDesc == CacheRangeChunkSize)
    {
        if ((ret = query_parameter(get_cache_name(MaxCacheResponseSize), &maximum)))
            return ret;
        size = min(size, round_cache_size(maximum));
    }
    return set_parameter(name, size);
}

static ULONG query_cache(const ULONG *query, ULONG query_length, void *buffer, ULONG length, ULONG *needed)
{
    const WCHAR *name;
    DWORD value;
    ULONG ret;

    if (!query || query_length != sizeof(*query) || !(name = get_cache_name(*query)))
        return ERROR_INVALID_PARAMETER;
    value = *query == MaxCacheResponseSize ? HTTP_DEFAULT_CACHE_RESPONSE_SIZE : HTTP_DEFAULT_CACHE_CHUNK_SIZE;
    if ((ret = query_parameter(name, &value)))
        return ret;
    return return_data(&value, sizeof(value), buffer, length, needed);
}

static ULONG set_setting(const HTTP_SERVICE_CONFIG_SETTING_SET *set, ULONG length)
{
    const WCHAR *name;
    ULONG ret;

    if ((ret = check_config(set, length, sizeof(*set))))
        return ret;
    if (!(name = get_setting_name(set->KeyDesc)) || set->ParamDesc > MAXLONG)
        return ERROR_INVALID_PARAMETER;
    return set_parameter(name, set->ParamDesc);
}

static ULONG delete_setting(const HTTP_SERVICE_CONFIG_SETTING_SET *set, ULONG length)
{
    const WCHAR *name;
    ULONG ret;

    if ((ret = check_config(set, length, sizeof(*set))))
        return ret;
    if (!(name = get_setting_name(set->KeyDesc)))
        return ERROR_INVALID_PARAMETER;
    return delete_parameter(name);
}

static ULONG query_setting(const ULONG *query, ULONG query_length, void *buffer, ULONG length, ULONG *needed)
{
    const WCHAR *name;
    DWORD value = 0;
    ULONG ret;

    if (!query || query_length != sizeof(*query) || !(name = get_setting_name(*query)))
        return ERROR_INVALID_PARAMETER;
    if ((ret = query_parameter(name, &value)))
        return ret;
    return return_data(&value, sizeof(value), buffer, length, needed);
}

/***********************************************************************
 *        HttpDeleteServiceConfiguration     (HTTPAPI.@)
 *
 * Remove configuration record from HTTP Server API configuration store
 *
 * PARAMS
 *   handle     [I] reserved, must be 0
 *   type       [I] configuration record type
 *   config     [I] buffer which contains configuration record information
 *   length     [I] length of configuration record buffer
 *   overlapped [I] reserved, must be NULL
 *
 * RETURNS
 *   NO_ERROR if function succeeds, or error code if function fails
 *
 */
ULONG WINAPI HttpDeleteServiceConfiguration( HANDLE handle, HTTP_SERVICE_CONFIG_ID type,
                 PVOID config, ULONG length, LPOVERLAPPED overlapped )
{
    enum binding_type binding;
    BOOL extended;
    ULONG ret;

    TRACE("handle %p, type %d, config %p, length %lu, overlapped %p.\n",
          handle, type, config, length, overlapped);

    if (handle || overlapped)
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&config_lock);
    if (get_binding_type(type, &binding, &extended))
        ret = extended ? ERROR_INVALID_PARAMETER : delete_binding(binding, config, length);
    else if (type == HttpServiceConfigIPListenList || type == HttpServiceConfigUrlAclInfo)
        ret = unsupported_config(type);
    else if (type == HttpServiceConfigTimeout)
        ret = delete_timeout(config, length);
    else if (type == HttpServiceConfigSetting)
        ret = delete_setting(config, length);
    else
        ret = ERROR_INVALID_PARAMETER;
    ReleaseSRWLockExclusive(&config_lock);
    return ret;
}

/***********************************************************************
 *        HttpQueryServiceConfiguration     (HTTPAPI.@)
 *
 * Retrieves configuration records from HTTP Server API configuration store
 *
 * PARAMS
 *   handle     [ I] reserved, must be 0
 *   type       [ I] configuration records type
 *   query      [ I] buffer which contains query data used to retrieve records
 *   query_len  [ I] length of query buffer
 *   buffer     [IO] buffer to store query results
 *   buffer_len [ I] length of output buffer
 *   data_len   [ O] optional pointer to a buffer which receives query result length
 *   overlapped [ I] reserved, must be NULL
 *
 * RETURNS
 *   NO_ERROR if function succeeds, or error code if function fails
 *
 */
ULONG WINAPI HttpQueryServiceConfiguration( HANDLE handle, HTTP_SERVICE_CONFIG_ID type,
                 PVOID query, ULONG query_len, PVOID buffer, ULONG buffer_len,
                 PULONG data_len, LPOVERLAPPED overlapped )
{
    enum binding_type binding;
    ULONG ret, needed = 0;
    BOOL extended;

    TRACE("handle %p, type %d, query %p, query_len %lu, buffer %p, buffer_len %lu, data_len %p, overlapped %p.\n",
          handle, type, query, query_len, buffer, buffer_len, data_len, overlapped);

    if (handle || overlapped)
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockShared(&config_lock);
    if (get_binding_type(type, &binding, &extended))
        ret = query_binding(binding, extended, query, query_len, buffer, buffer_len, &needed);
    else if (type == HttpServiceConfigIPListenList || type == HttpServiceConfigUrlAclInfo)
        ret = unsupported_config(type);
    else if (type == HttpServiceConfigTimeout)
        ret = query_timeout(query, query_len, buffer, buffer_len, &needed);
    else if (type == HttpServiceConfigCache)
        ret = query_cache(query, query_len, buffer, buffer_len, &needed);
    else if (type == HttpServiceConfigSetting)
        ret = query_setting(query, query_len, buffer, buffer_len, &needed);
    else
        ret = ERROR_INVALID_PARAMETER;
    ReleaseSRWLockShared(&config_lock);

    if (data_len)
        *data_len = !ret || ret == ERROR_MORE_DATA || ret == ERROR_INSUFFICIENT_BUFFER ? needed : 0;
    return ret;
}

/***********************************************************************
 *        HttpSetServiceConfiguration     (HTTPAPI.@)
 *
 * Add configuration record to HTTP Server API configuration store
 *
 * PARAMS
 *   handle     [I] reserved, must be 0
 *   type       [I] configuration record type
 *   config     [I] buffer which contains configuration record information
 *   length     [I] length of configuration record buffer
 *   overlapped [I] reserved, must be NULL
 *
 * RETURNS
 *   NO_ERROR if function succeeds, or error code if function fails
 *
 */
ULONG WINAPI HttpSetServiceConfiguration( HANDLE handle, HTTP_SERVICE_CONFIG_ID type,
                 PVOID config, ULONG length, LPOVERLAPPED overlapped )
{
    enum binding_type binding;
    BOOL extended;
    ULONG ret;

    TRACE("handle %p, type %d, config %p, length %lu, overlapped %p.\n",
          handle, type, config, length, overlapped);

    if (handle || overlapped)
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&config_lock);
    if (get_binding_type(type, &binding, &extended))
        ret = extended ? set_binding_ex(binding, config, length) : set_binding(binding, config, length);
    else if (type == HttpServiceConfigIPListenList || type == HttpServiceConfigUrlAclInfo)
        ret = unsupported_config(type);
    else if (type == HttpServiceConfigTimeout)
        ret = set_timeout(config, length);
    else if (type == HttpServiceConfigCache)
        ret = set_cache(config, length);
    else if (type == HttpServiceConfigSetting)
        ret = set_setting(config, length);
    else
        ret = ERROR_INVALID_PARAMETER;
    ReleaseSRWLockExclusive(&config_lock);
    if (!ret && type != HttpServiceConfigTimeout)
        FIXME("Configuration %d is stored but http.sys does not apply it.\n", type);
    return ret;
}

/***********************************************************************
 *        HttpUpdateServiceConfiguration     (HTTPAPI.@)
 */
ULONG WINAPI HttpUpdateServiceConfiguration(HANDLE handle, HTTP_SERVICE_CONFIG_ID type, void *config,
        ULONG length, OVERLAPPED *overlapped)
{
    enum binding_type binding;
    BOOL extended;
    ULONG ret;

    TRACE("handle %p, type %d, config %p, length %lu, overlapped %p.\n",
          handle, type, config, length, overlapped);

    if (handle || overlapped || !get_binding_type(type, &binding, &extended))
        return ERROR_INVALID_PARAMETER;

    AcquireSRWLockExclusive(&config_lock);
    ret = update_binding(binding, extended, config, length);
    ReleaseSRWLockExclusive(&config_lock);
    if (!ret)
        FIXME("Configuration %d is stored but http.sys does not apply it.\n", type);
    return ret;
}
