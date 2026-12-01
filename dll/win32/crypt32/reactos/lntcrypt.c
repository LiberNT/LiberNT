/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     PKCS #8 key export and import, async parameter handles, CTL subject lookup and OID function enumeration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wincrypt.h>
#include <wine/debug.h>
#include <wine/list.h>
#include <crypt32_private.h>

WINE_DEFAULT_DEBUG_CHANNEL(crypt);

#define ASYNC_SIGNATURE 0x43535941

BOOL WINAPI CryptExportPKCS8(HCRYPTPROV hCryptProv, DWORD dwKeySpec, LPSTR pszPrivateKeyObjId, DWORD dwFlags,
                             void *pvAuxInfo, BYTE *pbPrivateKeyBlob, DWORD *pcbPrivateKeyBlob)
{
    CRYPT_PRIVATE_KEY_INFO info;
    HCRYPTKEY key = 0;
    BYTE *blob = NULL, *rsa = NULL;
    DWORD blobSize = 0, rsaSize = 0;
    BOOL ret = FALSE;

    TRACE("%Ix %lu %s %#lx %p %p %p\n", hCryptProv, dwKeySpec, debugstr_a(pszPrivateKeyObjId), dwFlags, pvAuxInfo,
          pbPrivateKeyBlob, pcbPrivateKeyBlob);

    if (!hCryptProv || !pszPrivateKeyObjId || !pcbPrivateKeyBlob || pvAuxInfo)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (strcmp(pszPrivateKeyObjId, szOID_RSA_RSA))
    {
        SetLastError(NTE_BAD_ALGID);
        return FALSE;
    }

    if (!CryptGetUserKey(hCryptProv, dwKeySpec, &key)) return FALSE;
    if (CryptExportKey(key, 0, PRIVATEKEYBLOB, 0, NULL, &blobSize) &&
        (blob = CryptMemAlloc(blobSize)) &&
        CryptExportKey(key, 0, PRIVATEKEYBLOB, 0, blob, &blobSize) &&
        CryptEncodeObjectEx(X509_ASN_ENCODING, PKCS_RSA_PRIVATE_KEY, blob, CRYPT_ENCODE_ALLOC_FLAG, NULL, &rsa, &rsaSize))
    {
        memset(&info, 0, sizeof(info));
        info.Version = 0;
        info.Algorithm.pszObjId = szOID_RSA_RSA;
        info.PrivateKey.cbData = rsaSize;
        info.PrivateKey.pbData = rsa;
        ret = CryptEncodeObject(X509_ASN_ENCODING, PKCS_PRIVATE_KEY_INFO, &info, pbPrivateKeyBlob, pcbPrivateKeyBlob);
        LocalFree(rsa);
    }
    if (blob)
    {
        SecureZeroMemory(blob, blobSize);
        CryptMemFree(blob);
    }
    CryptDestroyKey(key);
    return ret;
}

BOOL WINAPI CryptImportPKCS8(CRYPT_PKCS8_IMPORT_PARAMS sPrivateKeyAndParams, DWORD dwFlags,
                             HCRYPTPROV *phCryptProv, void *pvAuxInfo)
{
    CRYPT_PRIVATE_KEY_INFO *info = NULL;
    BLOBHEADER *blob = NULL;
    HCRYPTPROV prov = 0;
    HCRYPTKEY key = 0;
    DWORD size = 0, blobSize = 0;
    BOOL ret = FALSE;

    TRACE("%p %lu %#lx %p %p\n", sPrivateKeyAndParams.PrivateKey.pbData, sPrivateKeyAndParams.PrivateKey.cbData,
          dwFlags, phCryptProv, pvAuxInfo);

    if (phCryptProv) *phCryptProv = 0;
    if (!sPrivateKeyAndParams.PrivateKey.pbData || !sPrivateKeyAndParams.PrivateKey.cbData || pvAuxInfo)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, PKCS_PRIVATE_KEY_INFO, sPrivateKeyAndParams.PrivateKey.pbData,
                             sPrivateKeyAndParams.PrivateKey.cbData, CRYPT_DECODE_ALLOC_FLAG, NULL, &info, &size))
    {
        if (sPrivateKeyAndParams.pDecryptPrivateKeyFunc)
            FIXME("encrypted PKCS #8 private keys are not supported\n");
        return FALSE;
    }
    if (!info->Algorithm.pszObjId || strcmp(info->Algorithm.pszObjId, szOID_RSA_RSA))
    {
        SetLastError(NTE_BAD_ALGID);
        goto done;
    }
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, PKCS_RSA_PRIVATE_KEY, info->PrivateKey.pbData, info->PrivateKey.cbData,
                             CRYPT_DECODE_ALLOC_FLAG, NULL, &blob, &blobSize))
        goto done;

    if (sPrivateKeyAndParams.pResolvehCryptProvFunc)
    {
        if (!sPrivateKeyAndParams.pResolvehCryptProvFunc(info, &prov, sPrivateKeyAndParams.pVoidResolveFunc))
            goto done;
    }
    else if (!CryptAcquireContextW(&prov, NULL, MS_ENHANCED_PROV_W, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
        goto done;

    ret = CryptImportKey(prov, (BYTE *)blob, blobSize, 0, dwFlags & (CRYPT_EXPORTABLE | CRYPT_USER_PROTECTED), &key);
    if (ret)
    {
        CryptDestroyKey(key);
        if (phCryptProv)
        {
            *phCryptProv = prov;
            prov = 0;
        }
    }

done:
    if (prov) CryptReleaseContext(prov, 0);
    if (blob)
    {
        SecureZeroMemory(blob, blobSize);
        LocalFree(blob);
    }
    LocalFree(info);
    return ret;
}

struct async_param
{
    struct list entry;
    LPSTR oid;
    LPVOID value;
    PFN_CRYPT_ASYNC_PARAM_FREE_FUNC free_func;
};

struct async_handle
{
    DWORD signature;
    CRITICAL_SECTION cs;
    struct list params;
};

static struct async_handle *get_async(HCRYPTASYNC handle)
{
    struct async_handle *async = handle;

    if (!async || async->signature != ASYNC_SIGNATURE)
    {
        SetLastError(E_INVALIDARG);
        return NULL;
    }
    return async;
}

static struct async_param *find_param(struct async_handle *async, LPCSTR oid)
{
    struct async_param *param;

    LIST_FOR_EACH_ENTRY(param, &async->params, struct async_param, entry)
        if (!strcmp(param->oid, oid)) return param;
    return NULL;
}

BOOL WINAPI CryptCreateAsyncHandle(DWORD dwFlags, PHCRYPTASYNC phAsync)
{
    TRACE("%#lx %p\n", dwFlags, phAsync);

    if (!phAsync)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    *phAsync = NULL;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

BOOL WINAPI CryptSetAsyncParam(HCRYPTASYNC hAsync, LPSTR pszParamOid, LPVOID pvParam,
                               PFN_CRYPT_ASYNC_PARAM_FREE_FUNC pfnFree)
{
    struct async_handle *async = get_async(hAsync);
    struct async_param *param;
    PFN_CRYPT_ASYNC_PARAM_FREE_FUNC old_free = NULL;
    LPVOID old_value = NULL;
    LPSTR old_oid = NULL;

    TRACE("%p %s %p %p\n", hAsync, debugstr_a(pszParamOid), pvParam, pfnFree);

    if (!async) return FALSE;
    if (!pszParamOid)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    EnterCriticalSection(&async->cs);
    if ((param = find_param(async, pszParamOid)))
    {
        old_free = param->free_func;
        old_value = param->value;
        old_oid = param->oid;
        param->value = pvParam;
        param->free_func = pfnFree;
    }
    else
    {
        if (!(param = CryptMemAlloc(sizeof(*param))) || !(param->oid = CryptMemAlloc(strlen(pszParamOid) + 1)))
        {
            CryptMemFree(param);
            LeaveCriticalSection(&async->cs);
            SetLastError(E_OUTOFMEMORY);
            return FALSE;
        }
        strcpy(param->oid, pszParamOid);
        param->value = pvParam;
        param->free_func = pfnFree;
        list_add_tail(&async->params, &param->entry);
    }
    LeaveCriticalSection(&async->cs);
    if (old_free && old_value != pvParam) old_free(old_oid, old_value);
    return TRUE;
}

BOOL WINAPI CryptGetAsyncParam(HCRYPTASYNC hAsync, LPSTR pszParamOid, LPVOID *ppvParam,
                               PFN_CRYPT_ASYNC_PARAM_FREE_FUNC *ppfnFree)
{
    struct async_handle *async = get_async(hAsync);
    struct async_param *param;

    TRACE("%p %s %p %p\n", hAsync, debugstr_a(pszParamOid), ppvParam, ppfnFree);

    if (!async) return FALSE;
    if (!pszParamOid || !ppvParam)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    EnterCriticalSection(&async->cs);
    param = find_param(async, pszParamOid);
    if (param)
    {
        *ppvParam = param->value;
        if (ppfnFree) *ppfnFree = param->free_func;
    }
    LeaveCriticalSection(&async->cs);
    if (!param)
    {
        SetLastError(CRYPT_E_NOT_FOUND);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI CryptCloseAsyncHandle(HCRYPTASYNC hAsync)
{
    struct async_handle *async = get_async(hAsync);
    struct async_param *param, *next;

    TRACE("%p\n", hAsync);

    if (!async) return FALSE;
    async->signature = 0;
    LIST_FOR_EACH_ENTRY_SAFE(param, next, &async->params, struct async_param, entry)
    {
        list_remove(&param->entry);
        if (param->free_func) param->free_func(param->oid, param->value);
        CryptMemFree(param->oid);
        CryptMemFree(param);
    }
    DeleteCriticalSection(&async->cs);
    CryptMemFree(async);
    return TRUE;
}

PCTL_ENTRY WINAPI CertFindSubjectInCTL(DWORD dwEncodingType, DWORD dwSubjectType, void *pvSubject,
                                       PCCTL_CONTEXT pCtlContext, DWORD dwFlags)
{
    CRYPT_DATA_BLOB identifier;
    BYTE hash[20];
    DWORD i;

    TRACE("%#lx %lu %p %p %#lx\n", dwEncodingType, dwSubjectType, pvSubject, pCtlContext, dwFlags);

    if (!pvSubject || !pCtlContext)
    {
        SetLastError(E_INVALIDARG);
        return NULL;
    }

    if (dwSubjectType == CTL_ANY_SUBJECT_TYPE)
    {
        const CTL_ANY_SUBJECT_INFO *any = pvSubject;
        const char *ctlAlg = pCtlContext->pCtlInfo->SubjectAlgorithm.pszObjId;

        if (any->SubjectAlgorithm.pszObjId && ctlAlg && strcmp(any->SubjectAlgorithm.pszObjId, ctlAlg))
        {
            SetLastError(CRYPT_E_NOT_FOUND);
            return NULL;
        }
        identifier = any->SubjectIdentifier;
    }
    else if (dwSubjectType == CTL_CERT_SUBJECT_TYPE)
    {
        PCCERT_CONTEXT cert = pvSubject;
        const char *ctlAlg = pCtlContext->pCtlInfo->SubjectAlgorithm.pszObjId;
        DWORD prop = CERT_SHA1_HASH_PROP_ID, size = sizeof(hash);

        if (ctlAlg && !strcmp(ctlAlg, szOID_RSA_MD5)) prop = CERT_MD5_HASH_PROP_ID;
        else if (ctlAlg && strcmp(ctlAlg, szOID_OIWSEC_sha1))
        {
            SetLastError(CRYPT_E_NOT_FOUND);
            return NULL;
        }
        if (!CertGetCertificateContextProperty(cert, prop, hash, &size)) return NULL;
        identifier.cbData = size;
        identifier.pbData = hash;
    }
    else
    {
        SetLastError(E_INVALIDARG);
        return NULL;
    }

    for (i = 0; i < pCtlContext->pCtlInfo->cCTLEntry; i++)
    {
        PCTL_ENTRY entry = &pCtlContext->pCtlInfo->rgCTLEntry[i];

        if (entry->SubjectIdentifier.cbData == identifier.cbData &&
            !memcmp(entry->SubjectIdentifier.pbData, identifier.pbData, identifier.cbData))
            return entry;
    }
    SetLastError(CRYPT_E_NOT_FOUND);
    return NULL;
}

#define OID_ROOT L"Software\\Microsoft\\Cryptography\\OID"

static BOOL enum_oid_values(HKEY oidKey, DWORD encoding, LPCSTR func, LPCSTR oid, void *arg, PFN_CRYPT_ENUM_OID_FUNC callback,
                            BOOL *stop)
{
    DWORD count = 0, maxName = 0, maxData = 0, i, nameLen, dataLen, type;
    DWORD *types = NULL, *sizes = NULL;
    LPWSTR *names = NULL;
    BYTE **datas = NULL;
    BOOL ret = TRUE;

    if (RegQueryInfoKeyW(oidKey, NULL, NULL, NULL, NULL, NULL, NULL, &count, &maxName, &maxData, NULL, NULL))
        return TRUE;
    if (count)
    {
        types = CryptMemAlloc(count * sizeof(DWORD));
        sizes = CryptMemAlloc(count * sizeof(DWORD));
        names = CryptMemAlloc(count * sizeof(LPWSTR));
        datas = CryptMemAlloc(count * sizeof(BYTE *));
        if (!types || !sizes || !names || !datas)
        {
            ret = FALSE;
            SetLastError(E_OUTOFMEMORY);
            goto done;
        }
        memset(names, 0, count * sizeof(LPWSTR));
        memset(datas, 0, count * sizeof(BYTE *));
        for (i = 0; i < count; i++)
        {
            names[i] = CryptMemAlloc((maxName + 1) * sizeof(WCHAR));
            datas[i] = CryptMemAlloc(maxData ? maxData : 1);
            if (!names[i] || !datas[i])
            {
                ret = FALSE;
                SetLastError(E_OUTOFMEMORY);
                goto done;
            }
            nameLen = maxName + 1;
            dataLen = maxData;
            if (RegEnumValueW(oidKey, i, names[i], &nameLen, NULL, &type, datas[i], &dataLen))
            {
                count = i;
                break;
            }
            types[i] = type;
            sizes[i] = dataLen;
        }
    }
    if (!callback(encoding, func, oid, count, types, (LPCWSTR const *)names, (const BYTE * const *)datas, sizes, arg))
        *stop = TRUE;

done:
    if (names) for (i = 0; i < count; i++) CryptMemFree(names[i]);
    if (datas) for (i = 0; i < count; i++) CryptMemFree(datas[i]);
    CryptMemFree(types);
    CryptMemFree(sizes);
    CryptMemFree(names);
    CryptMemFree(datas);
    return ret;
}

static BOOL parse_encoding_key(LPCWSTR name, DWORD *encoding)
{
    static const WCHAR prefix[] = L"EncodingType ";
    WCHAR *end;

    if (_wcsnicmp(name, prefix, ARRAY_SIZE(prefix) - 1)) return FALSE;
    *encoding = wcstoul(name + ARRAY_SIZE(prefix) - 1, &end, 10);
    return end != name + ARRAY_SIZE(prefix) - 1 && !*end;
}

BOOL WINAPI CryptEnumOIDFunction(DWORD dwEncodingType, LPCSTR pszFuncName, LPCSTR pszOID, DWORD dwFlags,
                                 void *pvArg, PFN_CRYPT_ENUM_OID_FUNC pfnEnumOIDFunc)
{
    WCHAR encName[64], funcNameW[256], oidNameW[256];
    char funcName[256], oidName[256];
    HKEY root, encKey, funcKey, oidKey;
    DWORD e, f, o, len, encoding;
    BOOL ret = TRUE, stop = FALSE;

    TRACE("%#lx %s %s %#lx %p %p\n", dwEncodingType, debugstr_a(pszFuncName), debugstr_a(pszOID), dwFlags, pvArg,
          pfnEnumOIDFunc);

    if (!pfnEnumOIDFunc)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (IS_INTOID(pszOID))
    {
        if (pszOID) snprintf(oidName, sizeof(oidName), "#%u", (unsigned)(ULONG_PTR)pszOID);
    }
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, OID_ROOT, 0, KEY_READ, &root)) return TRUE;

    for (e = 0; ret && !stop; e++)
    {
        len = ARRAY_SIZE(encName);
        if (RegEnumKeyExW(root, e, encName, &len, NULL, NULL, NULL, NULL)) break;
        if (!parse_encoding_key(encName, &encoding)) continue;
        if (dwEncodingType != CRYPT_MATCH_ANY_ENCODING_TYPE &&
            GET_CERT_ENCODING_TYPE(encoding) != GET_CERT_ENCODING_TYPE(dwEncodingType) &&
            encoding != dwEncodingType)
            continue;
        if (RegOpenKeyExW(root, encName, 0, KEY_READ, &encKey)) continue;

        for (f = 0; ret && !stop; f++)
        {
            len = ARRAY_SIZE(funcNameW);
            if (RegEnumKeyExW(encKey, f, funcNameW, &len, NULL, NULL, NULL, NULL)) break;
            WideCharToMultiByte(CP_ACP, 0, funcNameW, -1, funcName, sizeof(funcName), NULL, NULL);
            if (pszFuncName && _stricmp(funcName, pszFuncName)) continue;
            if (RegOpenKeyExW(encKey, funcNameW, 0, KEY_READ, &funcKey)) continue;

            for (o = 0; ret && !stop; o++)
            {
                char current[256];

                len = ARRAY_SIZE(oidNameW);
                if (RegEnumKeyExW(funcKey, o, oidNameW, &len, NULL, NULL, NULL, NULL)) break;
                WideCharToMultiByte(CP_ACP, 0, oidNameW, -1, current, sizeof(current), NULL, NULL);
                if (pszOID && _stricmp(current, IS_INTOID(pszOID) ? oidName : pszOID)) continue;
                if (RegOpenKeyExW(funcKey, oidNameW, 0, KEY_READ, &oidKey)) continue;
                ret = enum_oid_values(oidKey, encoding, funcName, current, pvArg, pfnEnumOIDFunc, &stop);
                RegCloseKey(oidKey);
            }
            RegCloseKey(funcKey);
        }
        RegCloseKey(encKey);
    }
    RegCloseKey(root);
    return ret;
}
