/*
 * Copyright 2019 Hans Leidekker for CodeWeavers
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

#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "wincrypt.h"
#include "bcrypt.h"
#include "ncrypt.h"
#include "snmp.h"
#include "crypt32_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(crypt);

#ifdef __LIBERNT__
static HCRYPTPROV import_key( cert_store_data_t data, DWORD flags, DWORD *key_spec )
#else
static HCRYPTPROV import_key( cert_store_data_t data, DWORD flags )
#endif
{
    HCRYPTPROV prov = 0;
    HCRYPTKEY cryptkey;
    DWORD size, acquire_flags;
    void *key;
    struct import_store_key_params params = { data, NULL, &size };
    /* Use a unique container name per import. With a NULL container +
     * CRYPT_NEWKEYSET the CSP falls back to its per-user default container
     * ("<USERNAME>"), so a second PFX import overwrites the first import's
     * private key inside that shared container; any cert from the first
     * import still held will then dereference (via CRYPT_KEY_PROV_INFO)
     * to the second import's key. */
    WCHAR *container = CRYPT32_AllocateUniqueContainerName();

    if (!container) return 0;

    if (CRYPT32_CALL( import_store_key, &params ) != STATUS_BUFFER_TOO_SMALL) goto done;

    acquire_flags = (flags & CRYPT_MACHINE_KEYSET) | CRYPT_NEWKEYSET;
    if (!CryptAcquireContextW( &prov, container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, acquire_flags ))
    {
        WARN( "CryptAcquireContextW failed %08lx\n", GetLastError() );
        goto done;
    }

    params.buf = key = CryptMemAlloc( size );
    if (CRYPT32_CALL( import_store_key, &params ) ||
        !CryptImportKey( prov, key, size, 0, flags & CRYPT_EXPORTABLE, &cryptkey ))
    {
        WARN( "CryptImportKey failed %08lx\n", GetLastError() );
        CryptReleaseContext( prov, 0 );
        prov = 0;
        CryptMemFree( key );
        goto done;
    }
#ifdef __LIBERNT__
    *key_spec = ((BLOBHEADER *)key)->aiKeyAlg == CALG_RSA_SIGN ? AT_SIGNATURE : AT_KEYEXCHANGE;
#endif
    CryptDestroyKey( cryptkey );
    CryptMemFree( key );

done:
    CryptMemFree( container );
    return prov;
}

static NCRYPT_KEY_HANDLE import_key_cng( cert_store_data_t data, DWORD flags, WCHAR **name )
{
    NCRYPT_PROV_HANDLE provider;
    NCRYPT_KEY_HANDLE key = 0;
    NCryptBuffer name_buffer;
    NCryptBufferDesc params = { NCRYPTBUFFER_VERSION, 1, &name_buffer };
    DWORD size, policy = (flags & CRYPT_EXPORTABLE) ? NCRYPT_ALLOW_EXPORT_FLAG : 0;
    DWORD import_flags = NCRYPT_DO_NOT_FINALIZE_FLAG | ((flags & CRYPT_MACHINE_KEYSET) ? NCRYPT_MACHINE_KEY_FLAG : 0);
    struct import_store_key_params key_params = { data, NULL, &size };
    SECURITY_STATUS status;
    void *blob;

    *name = NULL;
    if (CRYPT32_CALL( import_store_key, &key_params ) != STATUS_BUFFER_TOO_SMALL) return 0;
    if (!(blob = CryptMemAlloc( size ))) return 0;
    key_params.buf = blob;
    if (CRYPT32_CALL( import_store_key, &key_params ))
    {
        CryptMemFree( blob );
        return 0;
    }
    if (!(flags & PKCS12_NO_PERSIST_KEY))
    {
        if (!(*name = CRYPT32_AllocateUniqueContainerName()))
        {
            CryptMemFree( blob );
            return 0;
        }
        name_buffer.cbBuffer = (lstrlenW( *name ) + 1) * sizeof(WCHAR);
        name_buffer.BufferType = NCRYPTBUFFER_PKCS_KEY_NAME;
        name_buffer.pvBuffer = *name;
    }

    status = NCryptOpenStorageProvider( &provider, MS_KEY_STORAGE_PROVIDER, 0 );
    if (!status)
    {
        status = NCryptImportKey( provider, 0, LEGACY_RSAPRIVATE_BLOB, *name ? &params : NULL, &key, blob, size,
                                  import_flags );
        NCryptFreeObject( provider );
    }
    CryptMemFree( blob );
    if (!status)
        status = NCryptSetProperty( key, NCRYPT_EXPORT_POLICY_PROPERTY, (BYTE *)&policy, sizeof(policy), 0 );
    if (!status)
        status = NCryptFinalizeKey( key, 0 );
    if (status)
    {
        WARN( "failed to import the key into the key storage provider %#lx\n", status );
        if (key) NCryptFreeObject( key );
        CryptMemFree( *name );
        *name = NULL;
        return 0;
    }
    return key;
}

static BOOL set_ncrypt_key_property( const void *ctx, NCRYPT_KEY_HANDLE key, const WCHAR *name )
{
    CRYPT_KEY_PROV_INFO prov_info;
    CERT_KEY_CONTEXT key_ctx;

    if (!name)
    {
        key_ctx.cbSize     = sizeof(key_ctx);
        key_ctx.hNCryptKey = key;
        key_ctx.dwKeySpec  = CERT_NCRYPT_KEY_SPEC;
        return CertSetCertificateContextProperty( ctx, CERT_KEY_CONTEXT_PROP_ID, 0, &key_ctx );
    }

    prov_info.pwszContainerName = (WCHAR *)name;
    prov_info.pwszProvName      = (WCHAR *)MS_KEY_STORAGE_PROVIDER;
    prov_info.dwProvType        = 0;
    prov_info.dwFlags           = 0;
    prov_info.cProvParam        = 0;
    prov_info.rgProvParam       = NULL;
    prov_info.dwKeySpec         = 0;
    return CertSetCertificateContextProperty( ctx, CERT_KEY_PROV_INFO_PROP_ID, 0, &prov_info );
}

#ifdef __LIBERNT__
static BOOL set_key_context( const void *ctx, HCRYPTPROV prov, DWORD key_spec )
#else
static BOOL set_key_context( const void *ctx, HCRYPTPROV prov )
#endif
{
    CERT_KEY_CONTEXT key_ctx;
    key_ctx.cbSize     = sizeof(key_ctx);
    key_ctx.hCryptProv = prov;
#ifdef __LIBERNT__
    key_ctx.dwKeySpec  = key_spec;
#else
    key_ctx.dwKeySpec  = AT_KEYEXCHANGE;
#endif
    return CertSetCertificateContextProperty( ctx, CERT_KEY_CONTEXT_PROP_ID, 0, &key_ctx );
}

static WCHAR *get_provider_property( HCRYPTPROV prov, DWORD prop_id, DWORD *len )
{
    DWORD size = 0;
    WCHAR *ret;
    char *str;

    CryptGetProvParam( prov, prop_id, NULL, &size, 0 );
    if (!size) return NULL;
    if (!(str = CryptMemAlloc( size ))) return NULL;
    CryptGetProvParam( prov, prop_id, (BYTE *)str, &size, 0 );

    *len = MultiByteToWideChar( CP_ACP, 0, str, -1, NULL, 0 );
    if ((ret = CryptMemAlloc( *len * sizeof(WCHAR) ))) MultiByteToWideChar( CP_ACP, 0, str, -1, ret, *len );
    CryptMemFree( str );
    return ret;
}

#ifdef __LIBERNT__
static BOOL set_key_prov_info( const void *ctx, HCRYPTPROV prov, DWORD key_spec )
#else
static BOOL set_key_prov_info( const void *ctx, HCRYPTPROV prov )
#endif
{
    CRYPT_KEY_PROV_INFO *prov_info;
    DWORD size, len_container, len_name;
    WCHAR *ptr, *container, *name;
    BOOL ret;

    if (!(container = get_provider_property( prov, PP_CONTAINER, &len_container ))) return FALSE;
    if (!(name = get_provider_property( prov, PP_NAME, &len_name )))
    {
        CryptMemFree( container );
        return FALSE;
    }
    if (!(prov_info = CryptMemAlloc( sizeof(*prov_info) + (len_container + len_name) * sizeof(WCHAR) )))
    {
        CryptMemFree( container );
        CryptMemFree( name );
        return FALSE;
    }

    ptr = (WCHAR *)(prov_info + 1);
    prov_info->pwszContainerName = ptr;
    lstrcpyW( prov_info->pwszContainerName, container );

    ptr += len_container;
    prov_info->pwszProvName = ptr;
    lstrcpyW( prov_info->pwszProvName, name );

    size = sizeof(prov_info->dwProvType);
    CryptGetProvParam( prov, PP_PROVTYPE, (BYTE *)&prov_info->dwProvType, &size, 0 );

    prov_info->dwFlags     = 0;
    prov_info->cProvParam  = 0;
    prov_info->rgProvParam = NULL;
#ifdef __LIBERNT__
    prov_info->dwKeySpec   = key_spec;
#else
    size = sizeof(prov_info->dwKeySpec);
    CryptGetProvParam( prov, PP_KEYSPEC, (BYTE *)&prov_info->dwKeySpec, &size, 0 );
#endif

    ret = CertSetCertificateContextProperty( ctx, CERT_KEY_PROV_INFO_PROP_ID, 0, prov_info );

    CryptMemFree( prov_info );
    CryptMemFree( name );
    CryptMemFree( container );
    return ret;
}

static BYTE *get_public_key( cert_store_data_t data, DWORD *len )
{
    struct import_store_key_params params;
    BLOBHEADER *hdr;
    RSAPUBKEY *rsa;
    BYTE *encoded = NULL;
    DWORD size;
    void *key;

    params.data = data;
    params.buf = NULL;
    params.buf_size = &size;
    if (CRYPT32_CALL( import_store_key, &params ) != STATUS_BUFFER_TOO_SMALL) return NULL;
    if (!(key = CryptMemAlloc( size ))) return NULL;
    params.buf = key;
    hdr = key;
    rsa = (RSAPUBKEY *)(hdr + 1);
    if (!CRYPT32_CALL( import_store_key, &params ) && size >= sizeof(*hdr) + sizeof(*rsa) &&
        size - sizeof(*hdr) - sizeof(*rsa) >= rsa->bitlen / 8)
    {
        hdr->bType = PUBLICKEYBLOB;
        rsa->magic = 0x31415352;
        if (!CryptEncodeObjectEx( X509_ASN_ENCODING, RSA_CSP_PUBLICKEYBLOB, key, CRYPT_ENCODE_ALLOC_FLAG, NULL,
                                  &encoded, len ))
            encoded = NULL;
    }
    SecureZeroMemory( key, size );
    CryptMemFree( key );
    return encoded;
}

static BOOL cert_has_public_key( const CERT_CONTEXT *ctx, const BYTE *key, DWORD len )
{
    const CRYPT_BIT_BLOB *pub = &ctx->pCertInfo->SubjectPublicKeyInfo.PublicKey;
    return !pub->cUnusedBits && pub->cbData == len && !memcmp( pub->pbData, key, len );
}

#ifdef __LIBERNT__
static BOOL set_key_property( const void *ctx, HCRYPTPROV prov, DWORD key_spec, NCRYPT_KEY_HANDLE ncrypt_key,
                              const WCHAR *key_name, DWORD flags )
{
    if (ncrypt_key) return set_ncrypt_key_property( ctx, ncrypt_key, key_name );
    if (!prov) return TRUE;
    if (flags & PKCS12_NO_PERSIST_KEY) return set_key_context( ctx, prov, key_spec );
    return set_key_prov_info( ctx, prov, key_spec );
#else
static BOOL set_key_property( const void *ctx, HCRYPTPROV prov, NCRYPT_KEY_HANDLE ncrypt_key, const WCHAR *key_name,
                              DWORD flags )
{
    if (ncrypt_key) return set_ncrypt_key_property( ctx, ncrypt_key, key_name );
    if (!prov) return TRUE;
    if (flags & PKCS12_NO_PERSIST_KEY) return set_key_context( ctx, prov );
    return set_key_prov_info( ctx, prov );
#endif
}

HCERTSTORE WINAPI PFXImportCertStore( CRYPT_DATA_BLOB *pfx, const WCHAR *password, DWORD flags )
{
#ifdef __LIBERNT__
    DWORD i = 0, size, public_key_len = 0, key_spec = 0;
#else
    DWORD i = 0, size, public_key_len = 0;
#endif
    unsigned int key_count = 0;
    BYTE *public_key = NULL;
    HCERTSTORE store = NULL;
    HCRYPTPROV prov = 0;
    NCRYPT_KEY_HANDLE ncrypt_key = 0;
    WCHAR *key_name = NULL;
    cert_store_data_t data = 0;
    struct open_cert_store_params open_params = { pfx, password, &data, &key_count };
    struct close_cert_store_params close_params;

    if (!pfx)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    if (flags & ~(CRYPT_EXPORTABLE|CRYPT_USER_KEYSET|CRYPT_MACHINE_KEYSET|PKCS12_NO_PERSIST_KEY|PKCS12_ALWAYS_CNG_KSP))
    {
        FIXME( "flags %08lx not supported\n", flags );
        return NULL;
    }
    if (CRYPT32_CALL( open_cert_store, &open_params )) return NULL;

    if (key_count)
    {
        if (flags & PKCS12_ALWAYS_CNG_KSP) ncrypt_key = import_key_cng( data, flags, &key_name );
#ifdef __LIBERNT__
        else prov = import_key( data, flags, &key_spec );
#else
        else prov = import_key( data, flags );
#endif
        if ((!prov && !ncrypt_key) || !(public_key = get_public_key( data, &public_key_len ))) goto error;
    }

    if (!(store = CertOpenStore( CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL )))
    {
        WARN( "CertOpenStore failed %08lx\n", GetLastError() );
        goto error;
    }

    for (;;)
    {
        const void *ctx = NULL;
        void *cert;
        struct import_store_cert_params import_params = { data, i, NULL, &size };

        if (CRYPT32_CALL( import_store_cert, &import_params ) != STATUS_BUFFER_TOO_SMALL) break;
        import_params.buf = cert = CryptMemAlloc( size );
        if (!CRYPT32_CALL( import_store_cert, &import_params ))
            ctx = CertCreateContext( CERT_STORE_CERTIFICATE_CONTEXT, X509_ASN_ENCODING, cert, size, 0, NULL );
        CryptMemFree( cert );
        if (!ctx)
        {
            WARN( "CertCreateContext failed %08lx\n", GetLastError() );
            goto error;
        }
        if (public_key && cert_has_public_key( ctx, public_key, public_key_len ) &&
#ifdef __LIBERNT__
            !set_key_property( ctx, prov, key_spec, ncrypt_key, key_name, flags ))
#else
            !set_key_property( ctx, prov, ncrypt_key, key_name, flags ))
#endif
        {
            WARN( "failed to set key property %08lx\n", GetLastError() );
            CertFreeCertificateContext( ctx );
            goto error;
        }
        if (!CertAddCertificateContextToStore( store, ctx, CERT_STORE_ADD_ALWAYS, NULL ))
        {
            WARN( "CertAddCertificateContextToStore failed %08lx\n", GetLastError() );
            CertFreeCertificateContext( ctx );
            goto error;
        }
        CertFreeCertificateContext( ctx );
        i++;
    }
    close_params.data = data;
    CRYPT32_CALL( close_cert_store, &close_params );
    if (key_name)
    {
        NCryptFreeObject( ncrypt_key );
        CryptMemFree( key_name );
    }
    LocalFree( public_key );
    return store;

error:
    if (prov) CryptReleaseContext( prov, 0 );
    if (ncrypt_key && key_name) NCryptDeleteKey( ncrypt_key, 0 );
    else if (ncrypt_key) NCryptFreeObject( ncrypt_key );
    CryptMemFree( key_name );
    LocalFree( public_key );
    CertCloseStore( store, 0 );
    close_params.data = data;
    CRYPT32_CALL( close_cert_store, &close_params );
    return NULL;
}

BOOL WINAPI PFXVerifyPassword( CRYPT_DATA_BLOB *pfx, const WCHAR *password, DWORD flags )
{
    FIXME( "(%p, %p, %08lx): stub\n", pfx, password, flags );
    return FALSE;
}

BOOL WINAPI PFXExportCertStore( HCERTSTORE store, CRYPT_DATA_BLOB *pfx, const WCHAR *password, DWORD flags )
{
    return PFXExportCertStoreEx( store, pfx, password, NULL, flags );
}

static void reverse_bytes( const BYTE *src, BYTE *dst, DWORD len )
{
    DWORD i;
    for (i = 0; i < len; i++) dst[i] = src[len - i - 1];
}

static BYTE *export_capi_key( HCRYPTPROV prov, DWORD key_spec, DWORD *out_size )
{
    HCRYPTKEY hkey;
    BYTE *capi_blob = NULL, *bcrypt_blob = NULL;
    DWORD capi_size, bitlen, mod_len, prime_len, pos, out_pos;
    BLOBHEADER *hdr;
    RSAPUBKEY *rsakey;
    BCRYPT_RSAKEY_BLOB *rsa_hdr;

    if (!CryptGetUserKey( prov, key_spec, &hkey ))
    {
        WARN( "CryptGetUserKey failed %08lx\n", GetLastError() );
        return NULL;
    }

    /* Query size. */
    capi_size = 0;
    if (!CryptExportKey( hkey, 0, PRIVATEKEYBLOB, 0, NULL, &capi_size ))
    {
        WARN( "CryptExportKey size query failed %08lx\n", GetLastError() );
        CryptDestroyKey( hkey );
        return NULL;
    }

    capi_blob = CryptMemAlloc( capi_size );
    if (!capi_blob)
    {
        CryptDestroyKey( hkey );
        return NULL;
    }

    if (!CryptExportKey( hkey, 0, PRIVATEKEYBLOB, 0, capi_blob, &capi_size ))
    {
        WARN( "CryptExportKey failed %08lx\n", GetLastError() );
        CryptMemFree( capi_blob );
        CryptDestroyKey( hkey );
        return NULL;
    }
    CryptDestroyKey( hkey );

    hdr = (BLOBHEADER *)capi_blob;
    rsakey = (RSAPUBKEY *)(hdr + 1);
    bitlen = rsakey->bitlen;
    mod_len = bitlen / 8;
    prime_len = bitlen / 16;

    /* Build BCRYPT_RSAFULLPRIVATE_BLOB. */
    *out_size = sizeof(BCRYPT_RSAKEY_BLOB) + sizeof(rsakey->pubexp) + mod_len * 2 + prime_len * 5;
    bcrypt_blob = CryptMemAlloc( *out_size );
    if (!bcrypt_blob)
    {
        CryptMemFree( capi_blob );
        return NULL;
    }

    rsa_hdr = (BCRYPT_RSAKEY_BLOB *)bcrypt_blob;
    rsa_hdr->Magic = BCRYPT_RSAFULLPRIVATE_MAGIC;
    rsa_hdr->BitLength = bitlen;
    rsa_hdr->cbPublicExp = sizeof(rsakey->pubexp);
    rsa_hdr->cbModulus = mod_len;
    rsa_hdr->cbPrime1 = prime_len;
    rsa_hdr->cbPrime2 = prime_len;

    out_pos = sizeof(BCRYPT_RSAKEY_BLOB);
    /* PublicExp (big-endian). */
    reverse_bytes( (const BYTE *)&rsakey->pubexp, bcrypt_blob + out_pos, sizeof(rsakey->pubexp) );
    out_pos += sizeof(rsakey->pubexp);

    /* CAPI data starts after BLOBHEADER + RSAPUBKEY. */
    pos = sizeof(BLOBHEADER) + sizeof(RSAPUBKEY);

    /* Modulus */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, mod_len );
    pos += mod_len; out_pos += mod_len;
    /* Prime1 */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, prime_len );
    pos += prime_len; out_pos += prime_len;
    /* Prime2 */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, prime_len );
    pos += prime_len; out_pos += prime_len;
    /* Exponent1 */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, prime_len );
    pos += prime_len; out_pos += prime_len;
    /* Exponent2 */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, prime_len );
    pos += prime_len; out_pos += prime_len;
    /* Coefficient */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, prime_len );
    pos += prime_len; out_pos += prime_len;
    /* PrivateExponent */
    reverse_bytes( capi_blob + pos, bcrypt_blob + out_pos, mod_len );

    CryptMemFree( capi_blob );
    return bcrypt_blob;
}

BOOL WINAPI PFXExportCertStoreEx( HCERTSTORE store, CRYPT_DATA_BLOB *pfx, const WCHAR *password, void *reserved,
                                  DWORD flags )
{
    const CERT_CONTEXT *cert;
    CERT_KEY_CONTEXT key_ctx;
    struct export_cert_store_params params;
    DWORD key_ctx_size, key_blob_size;
    BYTE *key_blob = NULL;
    SECURITY_STATUS sec_status;
    NTSTATUS status;
    BOOL ret = FALSE;

    TRACE( "(%p, %p, %p, %p, %08lx)\n", store, pfx, password, reserved, flags );

    if (!store || !pfx)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    /* Find the first certificate in the store (may be NULL for empty stores). */
    cert = CertEnumCertificatesInStore( store, NULL );

    /* Get the private key if EXPORT_PRIVATE_KEYS is requested. */
    if (cert && (flags & EXPORT_PRIVATE_KEYS))
    {
        key_ctx_size = sizeof(key_ctx);
        if (!CertGetCertificateContextProperty( cert, CERT_KEY_CONTEXT_PROP_ID, &key_ctx, &key_ctx_size ))
        {
            WARN( "no key context on certificate, error %08lx\n", GetLastError() );
            if (flags & REPORT_NOT_ABLE_TO_EXPORT_PRIVATE_KEY)
            {
                SetLastError( NTE_NOT_FOUND );
                CertFreeCertificateContext( cert );
                return FALSE;
            }
        }
        else if (key_ctx.dwKeySpec == CERT_NCRYPT_KEY_SPEC)
        {
            /* Query key blob size first. */
            sec_status = NCryptExportKey( key_ctx.hNCryptKey, 0, BCRYPT_RSAFULLPRIVATE_BLOB, NULL,
                                          NULL, 0, &key_blob_size, 0 );
            if (sec_status)
            {
                WARN( "NCryptExportKey size query failed %08lx\n", sec_status );
                SetLastError( sec_status );
                CertFreeCertificateContext( cert );
                return FALSE;
            }

            key_blob = CryptMemAlloc( key_blob_size );
            if (!key_blob)
            {
                SetLastError( ERROR_OUTOFMEMORY );
                CertFreeCertificateContext( cert );
                return FALSE;
            }

            sec_status = NCryptExportKey( key_ctx.hNCryptKey, 0, BCRYPT_RSAFULLPRIVATE_BLOB, NULL,
                                          key_blob, key_blob_size, &key_blob_size, 0 );
            if (sec_status)
            {
                WARN( "NCryptExportKey failed %08lx\n", sec_status );
                SetLastError( sec_status );
                CryptMemFree( key_blob );
                CertFreeCertificateContext( cert );
                return FALSE;
            }
        }
        else if (key_ctx.dwKeySpec == AT_KEYEXCHANGE || key_ctx.dwKeySpec == AT_SIGNATURE)
        {
            key_blob = export_capi_key( key_ctx.hCryptProv, key_ctx.dwKeySpec, &key_blob_size );
            if (!key_blob)
            {
                WARN( "failed to export CAPI key\n" );
                if (flags & REPORT_NOT_ABLE_TO_EXPORT_PRIVATE_KEY)
                {
                    SetLastError( NTE_NOT_FOUND );
                    CertFreeCertificateContext( cert );
                    return FALSE;
                }
            }
        }
        else
        {
            FIXME( "dwKeySpec %lu not supported\n", key_ctx.dwKeySpec );
            if (flags & REPORT_NOT_ABLE_TO_EXPORT_PRIVATE_KEY)
            {
                SetLastError( NTE_NOT_FOUND );
                CertFreeCertificateContext( cert );
                return FALSE;
            }
        }
    }

    params.cert_data     = cert ? cert->pbCertEncoded : NULL;
    params.cert_size     = cert ? cert->cbCertEncoded : 0;
    params.key_blob      = key_blob;
    params.key_blob_size = key_blob ? key_blob_size : 0;
    params.password      = password;
    params.pfx_data      = pfx->pbData;
    params.pfx_size      = &pfx->cbData;
    status = CRYPT32_CALL( export_cert_store, &params );
    if (status == STATUS_BUFFER_TOO_SMALL) status = STATUS_SUCCESS;
    else if (status) WARN( "unix export_cert_store failed %08lx\n", status );
    else ret = TRUE;

    CryptMemFree( key_blob );
    CertFreeCertificateContext( cert );
    SetLastError( RtlNtStatusToDosError( status ) );
    return ret;
}
