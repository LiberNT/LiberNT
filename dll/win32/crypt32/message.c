/*
 * Copyright 2007 Juan Lang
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
#include "wincrypt.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(crypt);

HCERTSTORE WINAPI CryptGetMessageCertificates(DWORD dwMsgAndCertEncodingType,
 HCRYPTPROV_LEGACY hCryptProv, DWORD dwFlags, const BYTE* pbSignedBlob,
 DWORD cbSignedBlob)
{
    CRYPT_DATA_BLOB blob = { cbSignedBlob, (LPBYTE)pbSignedBlob };

    TRACE("(%08lx, %Id, %ld08x %p, %ld)\n", dwMsgAndCertEncodingType, hCryptProv,
     dwFlags, pbSignedBlob, cbSignedBlob);

    return CertOpenStore(CERT_STORE_PROV_PKCS7, dwMsgAndCertEncodingType,
     hCryptProv, dwFlags, &blob);
}

LONG WINAPI CryptGetMessageSignerCount(DWORD dwMsgEncodingType,
 const BYTE *pbSignedBlob, DWORD cbSignedBlob)
{
    HCRYPTMSG msg;
    LONG count = -1;

    TRACE("(%08lx, %p, %ld)\n", dwMsgEncodingType, pbSignedBlob, cbSignedBlob);

    msg = CryptMsgOpenToDecode(dwMsgEncodingType, 0, 0, 0, NULL, NULL);
    if (msg)
    {
        if (CryptMsgUpdate(msg, pbSignedBlob, cbSignedBlob, TRUE))
        {
            DWORD size = sizeof(count);

            CryptMsgGetParam(msg, CMSG_SIGNER_COUNT_PARAM, 0, &count, &size);
        }
        CryptMsgClose(msg);
    }
    return count;
}

static CERT_INFO *CRYPT_GetSignerCertInfoFromMsg(HCRYPTMSG msg,
 DWORD dwSignerIndex)
{
    CERT_INFO *certInfo = NULL;
    DWORD size;

    if (CryptMsgGetParam(msg, CMSG_SIGNER_CERT_INFO_PARAM, dwSignerIndex, NULL,
     &size))
    {
        certInfo = CryptMemAlloc(size);
        if (certInfo)
        {
            if (!CryptMsgGetParam(msg, CMSG_SIGNER_CERT_INFO_PARAM,
             dwSignerIndex, certInfo, &size))
            {
                CryptMemFree(certInfo);
                certInfo = NULL;
            }
        }
    }
    else
        SetLastError(CRYPT_E_UNEXPECTED_MSG_TYPE);
    return certInfo;
}

static PCCERT_CONTEXT WINAPI CRYPT_DefaultGetSignerCertificate(void *pvGetArg,
 DWORD dwCertEncodingType, PCERT_INFO pSignerId, HCERTSTORE hMsgCertStore)
{
#ifdef __REACTOS__
    if (GET_CERT_ENCODING_TYPE(dwCertEncodingType) != X509_ASN_ENCODING)
    {
        SetLastError(CRYPT_E_NOT_FOUND);
        return NULL;
    }
#endif
    return CertFindCertificateInStore(hMsgCertStore, dwCertEncodingType, 0,
     CERT_FIND_SUBJECT_CERT, pSignerId, NULL);
}

static inline PCCERT_CONTEXT CRYPT_GetSignerCertificate(HCRYPTMSG msg,
 PCRYPT_VERIFY_MESSAGE_PARA pVerifyPara, PCERT_INFO certInfo, HCERTSTORE store)
{
    PFN_CRYPT_GET_SIGNER_CERTIFICATE getCert;

    if (pVerifyPara->pfnGetSignerCertificate)
        getCert = pVerifyPara->pfnGetSignerCertificate;
    else
        getCert = CRYPT_DefaultGetSignerCertificate;
    return getCert(pVerifyPara->pvGetArg,
     pVerifyPara->dwMsgAndCertEncodingType, certInfo, store);
}

BOOL WINAPI CryptVerifyDetachedMessageSignature(
 PCRYPT_VERIFY_MESSAGE_PARA pVerifyPara, DWORD dwSignerIndex,
 const BYTE *pbDetachedSignBlob, DWORD cbDetachedSignBlob, DWORD cToBeSigned,
 const BYTE *rgpbToBeSigned[], DWORD rgcbToBeSigned[],
 PCCERT_CONTEXT *ppSignerCert)
{
    BOOL ret = FALSE;
    HCRYPTMSG msg;

    TRACE("(%p, %ld, %p, %ld, %ld, %p, %p, %p)\n", pVerifyPara, dwSignerIndex,
     pbDetachedSignBlob, cbDetachedSignBlob, cToBeSigned, rgpbToBeSigned,
     rgcbToBeSigned, ppSignerCert);

    if (ppSignerCert)
        *ppSignerCert = NULL;
    if (!pVerifyPara ||
     pVerifyPara->cbSize != sizeof(CRYPT_VERIFY_MESSAGE_PARA) ||
     GET_CMSG_ENCODING_TYPE(pVerifyPara->dwMsgAndCertEncodingType) !=
     PKCS_7_ASN_ENCODING)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    msg = CryptMsgOpenToDecode(pVerifyPara->dwMsgAndCertEncodingType,
     CMSG_DETACHED_FLAG, 0, pVerifyPara->hCryptProv, NULL, NULL);
    if (msg)
    {
        ret = CryptMsgUpdate(msg, pbDetachedSignBlob, cbDetachedSignBlob, TRUE);
        if (ret)
        {
            DWORD i;

            for (i = 0; ret && i < cToBeSigned; i++)
                ret = CryptMsgUpdate(msg, rgpbToBeSigned[i], rgcbToBeSigned[i],
                 i == cToBeSigned - 1);
        }
        if (ret)
        {
            CERT_INFO *certInfo = CRYPT_GetSignerCertInfoFromMsg(msg,
             dwSignerIndex);

            ret = FALSE;
            if (certInfo)
            {
                HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_MSG,
                 pVerifyPara->dwMsgAndCertEncodingType,
                 pVerifyPara->hCryptProv, 0, msg);

                if (store)
                {
                    PCCERT_CONTEXT cert = CRYPT_GetSignerCertificate(
                     msg, pVerifyPara, certInfo, store);

                    if (cert)
                    {
                        ret = CryptMsgControl(msg, 0,
                         CMSG_CTRL_VERIFY_SIGNATURE, cert->pCertInfo);
                        if (ret && ppSignerCert)
                            *ppSignerCert = cert;
                        else
                            CertFreeCertificateContext(cert);
                    }
                    else
                        SetLastError(CRYPT_E_NOT_FOUND);
                    CertCloseStore(store, 0);
                }
                CryptMemFree(certInfo);
            }
        }
        CryptMsgClose(msg);
    }
    TRACE("returning %d\n", ret);
    return ret;
}

BOOL WINAPI CryptVerifyMessageSignature(PCRYPT_VERIFY_MESSAGE_PARA pVerifyPara,
 DWORD dwSignerIndex, const BYTE* pbSignedBlob, DWORD cbSignedBlob,
 BYTE* pbDecoded, DWORD* pcbDecoded, PCCERT_CONTEXT* ppSignerCert)
{
    BOOL ret = FALSE;
    HCRYPTMSG msg;

    TRACE("(%p, %ld, %p, %ld, %p, %p, %p)\n",
     pVerifyPara, dwSignerIndex, pbSignedBlob, cbSignedBlob,
     pbDecoded, pcbDecoded, ppSignerCert);

    if (ppSignerCert)
        *ppSignerCert = NULL;
    if (!pVerifyPara ||
     pVerifyPara->cbSize != sizeof(CRYPT_VERIFY_MESSAGE_PARA) ||
     GET_CMSG_ENCODING_TYPE(pVerifyPara->dwMsgAndCertEncodingType) !=
     PKCS_7_ASN_ENCODING)
    {
        if(pcbDecoded)
            *pcbDecoded = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    msg = CryptMsgOpenToDecode(pVerifyPara->dwMsgAndCertEncodingType, 0, 0,
     pVerifyPara->hCryptProv, NULL, NULL);
    if (msg)
    {
        ret = CryptMsgUpdate(msg, pbSignedBlob, cbSignedBlob, TRUE);
        if (ret && pcbDecoded)
            ret = CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, pbDecoded,
             pcbDecoded);
#ifdef __REACTOS__
        if (ret && pcbDecoded && !pbDecoded && !ppSignerCert)
        {
            DWORD type = 0, size = sizeof(type);

            if (CryptMsgGetParam(msg, CMSG_TYPE_PARAM, 0, &type, &size) &&
             type == CMSG_SIGNED)
            {
                CryptMsgClose(msg);
                return TRUE;
            }
        }
#endif
        if (ret)
        {
            CERT_INFO *certInfo = CRYPT_GetSignerCertInfoFromMsg(msg,
             dwSignerIndex);

            ret = FALSE;
            if (certInfo)
            {
                HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_MSG,
                 pVerifyPara->dwMsgAndCertEncodingType,
                 pVerifyPara->hCryptProv, 0, msg);

                if (store)
                {
                    PCCERT_CONTEXT cert = CRYPT_GetSignerCertificate(
                     msg, pVerifyPara, certInfo, store);

                    if (cert)
                    {
                        ret = CryptMsgControl(msg, 0,
                         CMSG_CTRL_VERIFY_SIGNATURE, cert->pCertInfo);
                        if (ret && ppSignerCert)
                            *ppSignerCert = cert;
                        else
                            CertFreeCertificateContext(cert);
                    }
                    CertCloseStore(store, 0);
                }
            }
            CryptMemFree(certInfo);
        }
        CryptMsgClose(msg);
    }
    if(!ret && pcbDecoded)
        *pcbDecoded = 0;
    TRACE("returning %d\n", ret);
    return ret;
}

BOOL WINAPI CryptHashMessage(PCRYPT_HASH_MESSAGE_PARA pHashPara,
 BOOL fDetachedHash, DWORD cToBeHashed, const BYTE *rgpbToBeHashed[],
 DWORD rgcbToBeHashed[], BYTE *pbHashedBlob, DWORD *pcbHashedBlob,
 BYTE *pbComputedHash, DWORD *pcbComputedHash)
{
    DWORD i, flags;
    BOOL ret = FALSE;
    HCRYPTMSG msg;
    CMSG_HASHED_ENCODE_INFO info;

    TRACE("(%p, %d, %ld, %p, %p, %p, %p, %p, %p)\n", pHashPara, fDetachedHash,
     cToBeHashed, rgpbToBeHashed, rgcbToBeHashed, pbHashedBlob, pcbHashedBlob,
     pbComputedHash, pcbComputedHash);

    if (pHashPara->cbSize != sizeof(CRYPT_HASH_MESSAGE_PARA))
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    /* Native seems to ignore any encoding type other than the expected
     * PKCS_7_ASN_ENCODING
     */
    if (GET_CMSG_ENCODING_TYPE(pHashPara->dwMsgEncodingType) !=
     PKCS_7_ASN_ENCODING)
        return TRUE;
    /* Native also seems to do nothing if the output parameter isn't given */
    if (!pcbHashedBlob)
        return TRUE;

    flags = fDetachedHash ? CMSG_DETACHED_FLAG : 0;
    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    info.hCryptProv = pHashPara->hCryptProv;
    info.HashAlgorithm = pHashPara->HashAlgorithm;
    info.pvHashAuxInfo = pHashPara->pvHashAuxInfo;
    msg = CryptMsgOpenToEncode(pHashPara->dwMsgEncodingType, flags, CMSG_HASHED,
     &info, NULL, NULL);
#ifdef __REACTOS__
    if (msg && !pbHashedBlob && !pcbComputedHash)
    {
        DWORD size = 0;

        CryptMsgClose(msg);
        for (i = 0; i < cToBeHashed; i++)
            size += rgcbToBeHashed[i];
        size = CryptMsgCalculateEncodedLength(pHashPara->dwMsgEncodingType,
         flags, CMSG_HASHED, &info, NULL, size);
        *pcbHashedBlob = size;
        return size != 0;
    }
#endif
    if (msg)
    {
        for (i = 0, ret = TRUE; ret && i < cToBeHashed; i++)
            ret = CryptMsgUpdate(msg, rgpbToBeHashed[i], rgcbToBeHashed[i], i == cToBeHashed - 1);
#ifdef __REACTOS__
        if (!cToBeHashed)
            ret = CryptMsgUpdate(msg, NULL, 0, TRUE);
#endif
        if (ret)
        {
            ret = CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, pbHashedBlob,
             pcbHashedBlob);
            if (ret && pcbComputedHash)
                ret = CryptMsgGetParam(msg, CMSG_COMPUTED_HASH_PARAM, 0,
                 pbComputedHash, pcbComputedHash);
        }
        CryptMsgClose(msg);
    }
#ifdef __REACTOS__
    if (!ret && GetLastError() != ERROR_MORE_DATA)
        *pcbHashedBlob = 0;
#endif
    return ret;
}

BOOL WINAPI CryptVerifyDetachedMessageHash(PCRYPT_HASH_MESSAGE_PARA pHashPara,
 BYTE *pbDetachedHashBlob, DWORD cbDetachedHashBlob, DWORD cToBeHashed,
 const BYTE *rgpbToBeHashed[], DWORD rgcbToBeHashed[], BYTE *pbComputedHash,
 DWORD *pcbComputedHash)
{
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %ld, %ld, %p, %p, %p, %p)\n", pHashPara, pbDetachedHashBlob,
     cbDetachedHashBlob, cToBeHashed, rgpbToBeHashed, rgcbToBeHashed,
     pbComputedHash, pcbComputedHash);

    if (pHashPara->cbSize != sizeof(CRYPT_HASH_MESSAGE_PARA))
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (GET_CMSG_ENCODING_TYPE(pHashPara->dwMsgEncodingType) !=
     PKCS_7_ASN_ENCODING)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    msg = CryptMsgOpenToDecode(pHashPara->dwMsgEncodingType, CMSG_DETACHED_FLAG,
     0, pHashPara->hCryptProv, NULL, NULL);
    if (msg)
    {
        DWORD i;

        ret = CryptMsgUpdate(msg, pbDetachedHashBlob, cbDetachedHashBlob, TRUE);
        if (ret)
        {
            if (cToBeHashed)
            {
                for (i = 0; ret && i < cToBeHashed; i++)
                {
                    ret = CryptMsgUpdate(msg, rgpbToBeHashed[i],
                     rgcbToBeHashed[i], i == cToBeHashed - 1);
                }
            }
            else
                ret = CryptMsgUpdate(msg, NULL, 0, TRUE);
        }
        if (ret)
        {
#ifdef __REACTOS__
            if (cToBeHashed || pcbComputedHash)
                ret = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_HASH, NULL);
#else
            ret = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_HASH, NULL);
#endif
            if (ret && pcbComputedHash)
                ret = CryptMsgGetParam(msg, CMSG_COMPUTED_HASH_PARAM, 0,
                 pbComputedHash, pcbComputedHash);
        }
        CryptMsgClose(msg);
    }
#ifdef __REACTOS__
    if (!ret && pcbComputedHash && GetLastError() != ERROR_MORE_DATA)
        *pcbComputedHash = 0;
#endif
    return ret;
}

BOOL WINAPI CryptVerifyMessageHash(PCRYPT_HASH_MESSAGE_PARA pHashPara,
 BYTE *pbHashedBlob, DWORD cbHashedBlob, BYTE *pbToBeHashed,
 DWORD *pcbToBeHashed, BYTE *pbComputedHash, DWORD *pcbComputedHash)
{
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %ld, %p, %p, %p, %p)\n", pHashPara, pbHashedBlob,
     cbHashedBlob, pbToBeHashed, pcbToBeHashed, pbComputedHash,
     pcbComputedHash);

    if (pHashPara->cbSize != sizeof(CRYPT_HASH_MESSAGE_PARA))
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (GET_CMSG_ENCODING_TYPE(pHashPara->dwMsgEncodingType) !=
     PKCS_7_ASN_ENCODING)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    msg = CryptMsgOpenToDecode(pHashPara->dwMsgEncodingType, 0, 0,
     pHashPara->hCryptProv, NULL, NULL);
    if (msg)
    {
        ret = CryptMsgUpdate(msg, pbHashedBlob, cbHashedBlob, TRUE);
        if (ret)
        {
#ifdef __REACTOS__
            if (pcbToBeHashed)
                ret = CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0,
                 pbToBeHashed, pcbToBeHashed);
            if (ret && (pbToBeHashed || pcbComputedHash))
                ret = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_HASH, NULL);
#else
            ret = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_HASH, NULL);
            if (ret && pcbToBeHashed)
                ret = CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0,
                 pbToBeHashed, pcbToBeHashed);
#endif
            if (ret && pcbComputedHash)
                ret = CryptMsgGetParam(msg, CMSG_COMPUTED_HASH_PARAM, 0,
                 pbComputedHash, pcbComputedHash);
        }
        CryptMsgClose(msg);
    }
#ifdef __REACTOS__
    if (!ret && GetLastError() != ERROR_MORE_DATA)
    {
        if (pcbToBeHashed)
            *pcbToBeHashed = 0;
        if (pcbComputedHash)
            *pcbComputedHash = 0;
    }
#endif
    return ret;
}

BOOL WINAPI CryptSignMessage(PCRYPT_SIGN_MESSAGE_PARA pSignPara,
 BOOL fDetachedSignature, DWORD cToBeSigned, const BYTE *rgpbToBeSigned[],
 DWORD rgcbToBeSigned[], BYTE *pbSignedBlob, DWORD *pcbSignedBlob)
{
    HCRYPTPROV hCryptProv;
    BOOL ret, freeProv = FALSE;
    DWORD i, keySpec;
    PCERT_BLOB certBlob = NULL;
    PCRL_BLOB crlBlob = NULL;
    CMSG_SIGNED_ENCODE_INFO signInfo;
    CMSG_SIGNER_ENCODE_INFO signer;
    HCRYPTMSG msg = 0;

    TRACE("(%p, %d, %ld, %p, %p, %p, %p)\n", pSignPara, fDetachedSignature,
     cToBeSigned, rgpbToBeSigned, rgcbToBeSigned, pbSignedBlob, pcbSignedBlob);

    if (pSignPara->cbSize != sizeof(CRYPT_SIGN_MESSAGE_PARA) ||
     GET_CMSG_ENCODING_TYPE(pSignPara->dwMsgEncodingType) !=
     PKCS_7_ASN_ENCODING)
    {
        *pcbSignedBlob = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
#ifdef __REACTOS__
    ret = TRUE;
    hCryptProv = 0;
    keySpec = 0;
    if (pSignPara->pSigningCert)
        ret = CryptAcquireCertificatePrivateKey(pSignPara->pSigningCert,
         CRYPT_ACQUIRE_CACHE_FLAG, NULL, &hCryptProv, &keySpec, &freeProv);
    if (!ret)
        return FALSE;

    memset(&signer, 0, sizeof(signer));
    signer.cbSize = sizeof(signer);
    signer.pCertInfo = pSignPara->pSigningCert ? pSignPara->pSigningCert->pCertInfo : NULL;
#else
    if (!pSignPara->pSigningCert)
        return TRUE;

    ret = CryptAcquireCertificatePrivateKey(pSignPara->pSigningCert,
     CRYPT_ACQUIRE_CACHE_FLAG, NULL, &hCryptProv, &keySpec, &freeProv);
    if (!ret)
        return FALSE;

    memset(&signer, 0, sizeof(signer));
    signer.cbSize = sizeof(signer);
    signer.pCertInfo = pSignPara->pSigningCert->pCertInfo;
#endif
    signer.hCryptProv = hCryptProv;
    signer.dwKeySpec = keySpec;
    signer.HashAlgorithm = pSignPara->HashAlgorithm;
    signer.pvHashAuxInfo = pSignPara->pvHashAuxInfo;
    signer.cAuthAttr = pSignPara->cAuthAttr;
    signer.rgAuthAttr = pSignPara->rgAuthAttr;
    signer.cUnauthAttr = pSignPara->cUnauthAttr;
    signer.rgUnauthAttr = pSignPara->rgUnauthAttr;

    memset(&signInfo, 0, sizeof(signInfo));
    signInfo.cbSize = sizeof(signInfo);
#ifdef __REACTOS__
    signInfo.cSigners = pSignPara->pSigningCert ? 1 : 0;
#else
    signInfo.cSigners = 1;
#endif
    signInfo.rgSigners = &signer;

    if (pSignPara->cMsgCert)
    {
        certBlob = CryptMemAlloc(sizeof(CERT_BLOB) * pSignPara->cMsgCert);
        if (certBlob)
        {
            for (i = 0; i < pSignPara->cMsgCert; ++i)
            {
                certBlob[i].cbData = pSignPara->rgpMsgCert[i]->cbCertEncoded;
                certBlob[i].pbData = pSignPara->rgpMsgCert[i]->pbCertEncoded;
            }
            signInfo.cCertEncoded = pSignPara->cMsgCert;
            signInfo.rgCertEncoded = certBlob;
        }
        else
            ret = FALSE;
    }
    if (pSignPara->cMsgCrl)
    {
        crlBlob = CryptMemAlloc(sizeof(CRL_BLOB) * pSignPara->cMsgCrl);
        if (crlBlob)
        {
            for (i = 0; i < pSignPara->cMsgCrl; ++i)
            {
                crlBlob[i].cbData = pSignPara->rgpMsgCrl[i]->cbCrlEncoded;
                crlBlob[i].pbData = pSignPara->rgpMsgCrl[i]->pbCrlEncoded;
            }
            signInfo.cCrlEncoded = pSignPara->cMsgCrl;
            signInfo.rgCrlEncoded = crlBlob;
        }
        else
            ret = FALSE;
    }
    if (pSignPara->dwFlags || pSignPara->dwInnerContentType)
        FIXME("unimplemented feature\n");

    if (ret)
        msg = CryptMsgOpenToEncode(pSignPara->dwMsgEncodingType,
         fDetachedSignature ? CMSG_DETACHED_FLAG : 0, CMSG_SIGNED, &signInfo,
         NULL, NULL);
    if (msg)
    {
        if (cToBeSigned)
        {
            for (i = 0; ret && i < cToBeSigned; ++i)
            {
                ret = CryptMsgUpdate(msg, rgpbToBeSigned[i], rgcbToBeSigned[i],
                 i == cToBeSigned - 1);
            }
        }
        else
            ret = CryptMsgUpdate(msg, NULL, 0, TRUE);
        if (ret)
            ret = CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, pbSignedBlob,
             pcbSignedBlob);
        CryptMsgClose(msg);
    }
    else
        ret = FALSE;

    CryptMemFree(crlBlob);
    CryptMemFree(certBlob);
    if (freeProv)
        CryptReleaseContext(hCryptProv, 0);
    return ret;
}

BOOL WINAPI CryptEncryptMessage(PCRYPT_ENCRYPT_MESSAGE_PARA pEncryptPara,
 DWORD cRecipientCert, PCCERT_CONTEXT rgpRecipientCert[],
 const BYTE *pbToBeEncrypted, DWORD cbToBeEncrypted, BYTE *pbEncryptedBlob,
 DWORD *pcbEncryptedBlob)
{
    BOOL ret = TRUE;
    DWORD i;
    PCERT_INFO *certInfo = NULL;
    CMSG_ENVELOPED_ENCODE_INFO envelopedInfo;
    HCRYPTMSG msg = 0;

    TRACE("(%p, %ld, %p, %p, %ld, %p, %p)\n", pEncryptPara, cRecipientCert,
     rgpRecipientCert, pbToBeEncrypted, cbToBeEncrypted, pbEncryptedBlob,
     pcbEncryptedBlob);

    if (pEncryptPara->cbSize != sizeof(CRYPT_ENCRYPT_MESSAGE_PARA) ||
     GET_CMSG_ENCODING_TYPE(pEncryptPara->dwMsgEncodingType) !=
     PKCS_7_ASN_ENCODING)
    {
        *pcbEncryptedBlob = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    memset(&envelopedInfo, 0, sizeof(envelopedInfo));
    envelopedInfo.cbSize = sizeof(envelopedInfo);
    envelopedInfo.hCryptProv = pEncryptPara->hCryptProv;
    envelopedInfo.ContentEncryptionAlgorithm =
     pEncryptPara->ContentEncryptionAlgorithm;
    envelopedInfo.pvEncryptionAuxInfo = pEncryptPara->pvEncryptionAuxInfo;

    if (cRecipientCert)
    {
        certInfo = CryptMemAlloc(sizeof(PCERT_INFO) * cRecipientCert);
        if (certInfo)
        {
            for (i = 0; i < cRecipientCert; ++i)
                certInfo[i] = rgpRecipientCert[i]->pCertInfo;
            envelopedInfo.cRecipients = cRecipientCert;
            envelopedInfo.rgpRecipientCert = certInfo;
        }
        else
            ret = FALSE;
    }

    if (ret)
        msg = CryptMsgOpenToEncode(pEncryptPara->dwMsgEncodingType, 0,
         CMSG_ENVELOPED, &envelopedInfo, NULL, NULL);
    if (msg)
    {
        ret = CryptMsgUpdate(msg, pbToBeEncrypted, cbToBeEncrypted, TRUE);
        if (ret)
            ret = CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, pbEncryptedBlob,
             pcbEncryptedBlob);
        CryptMsgClose(msg);
    }
    else
        ret = FALSE;

    CryptMemFree(certInfo);
    if (!ret) *pcbEncryptedBlob = 0;
    return ret;
}

#ifdef __REACTOS__
static BOOL CRYPT_DecryptMsg(HCRYPTMSG msg, PCRYPT_DECRYPT_MESSAGE_PARA para, PCCERT_CONTEXT *xchg)
{
    DWORD count = 0, size = sizeof(count), i, j;
    BOOL found = FALSE;

    if (!CryptMsgGetParam(msg, CMSG_RECIPIENT_COUNT_PARAM, 0, &count, &size))
        return FALSE;
    for (i = 0; i < count && !found; i++)
    {
        CERT_INFO *info;

        if (!CryptMsgGetParam(msg, CMSG_RECIPIENT_INFO_PARAM, i, NULL, &size)) continue;
        if (!(info = CryptMemAlloc(size))) return FALSE;
        if (CryptMsgGetParam(msg, CMSG_RECIPIENT_INFO_PARAM, i, info, &size))
        {
            for (j = 0; j < para->cCertStore && !found; j++)
            {
                PCCERT_CONTEXT cert = CertGetSubjectCertificateFromStore(para->rghCertStore[j],
                 para->dwMsgAndCertEncodingType, info);
                HCRYPTPROV_OR_NCRYPT_KEY_HANDLE prov;
                DWORD spec;
                BOOL free_prov;

                if (!cert) continue;
                if (CryptAcquireCertificatePrivateKey(cert, 0, NULL, &prov, &spec, &free_prov))
                {
                    CMSG_CTRL_DECRYPT_PARA decrypt;

                    memset(&decrypt, 0, sizeof(decrypt));
                    decrypt.cbSize = sizeof(decrypt);
                    decrypt.hCryptProv = prov;
                    decrypt.dwKeySpec = spec;
                    decrypt.dwRecipientIndex = i;
                    if (CryptMsgControl(msg, 0, CMSG_CTRL_DECRYPT, &decrypt))
                    {
                        found = TRUE;
                        if (xchg) *xchg = CertDuplicateCertificateContext(cert);
                    }
                    if (free_prov) CryptReleaseContext(prov, 0);
                }
                CertFreeCertificateContext(cert);
            }
        }
        CryptMemFree(info);
    }
    if (!found) SetLastError(CRYPT_E_NO_DECRYPT_CERT);
    return found;
}

static BOOL CRYPT_VerifySignedMsg(HCRYPTMSG msg, PCRYPT_VERIFY_MESSAGE_PARA para, DWORD index,
 PCCERT_CONTEXT *signer)
{
    CERT_INFO *info = CRYPT_GetSignerCertInfoFromMsg(msg, index);
    HCERTSTORE store;
    BOOL ret = FALSE;

    if (!info) return FALSE;
    store = CertOpenStore(CERT_STORE_PROV_MSG, para->dwMsgAndCertEncodingType, para->hCryptProv, 0, msg);
    if (store)
    {
        PCCERT_CONTEXT cert = CRYPT_GetSignerCertificate(msg, para, info, store);

        if (cert)
        {
            ret = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_SIGNATURE, cert->pCertInfo);
            if (ret && signer) *signer = cert;
            else CertFreeCertificateContext(cert);
        }
        else
            SetLastError(CRYPT_E_NOT_FOUND);
        CertCloseStore(store, 0);
    }
    CryptMemFree(info);
    return ret;
}

static BOOL CRYPT_ValidDecryptPara(PCRYPT_DECRYPT_MESSAGE_PARA para)
{
    return para && para->cbSize >= sizeof(CRYPT_DECRYPT_MESSAGE_PARA) &&
           GET_CMSG_ENCODING_TYPE(para->dwMsgAndCertEncodingType) == PKCS_7_ASN_ENCODING;
}

static BOOL CRYPT_ValidVerifyPara(PCRYPT_VERIFY_MESSAGE_PARA para)
{
    return para && para->cbSize == sizeof(CRYPT_VERIFY_MESSAGE_PARA) &&
           GET_CMSG_ENCODING_TYPE(para->dwMsgAndCertEncodingType) == PKCS_7_ASN_ENCODING;
}

static DWORD CRYPT_MsgTypeFromOID(const char *oid)
{
    if (!strcmp(oid, szOID_RSA_signedData)) return CMSG_SIGNED;
    if (!strcmp(oid, szOID_RSA_envelopedData)) return CMSG_ENVELOPED;
    if (!strcmp(oid, szOID_RSA_signEnvData)) return CMSG_SIGNED_AND_ENVELOPED;
    if (!strcmp(oid, szOID_RSA_digestedData)) return CMSG_HASHED;
    if (!strcmp(oid, szOID_RSA_encryptedData)) return CMSG_ENCRYPTED;
    return CMSG_DATA;
}

static DWORD CRYPT_GetInnerType(HCRYPTMSG msg)
{
    char oid[128];
    DWORD size = sizeof(oid);

    if (!CryptMsgGetParam(msg, CMSG_INNER_CONTENT_TYPE_PARAM, 0, oid, &size)) return CMSG_DATA;
    oid[sizeof(oid) - 1] = 0;
    return CRYPT_MsgTypeFromOID(oid);
}

static BOOL CRYPT_GetContent(HCRYPTMSG msg, BYTE *out, DWORD *size)
{
    if (!size) return TRUE;
    return CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, out, size);
}

BOOL WINAPI CryptDecryptMessage(PCRYPT_DECRYPT_MESSAGE_PARA pDecryptPara, const BYTE *pbEncryptedBlob,
 DWORD cbEncryptedBlob, BYTE *pbDecrypted, DWORD *pcbDecrypted, PCCERT_CONTEXT *ppXchgCert)
{
    DWORD type = 0, size = sizeof(type);
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %ld, %p, %p, %p)\n", pDecryptPara, pbEncryptedBlob, cbEncryptedBlob, pbDecrypted,
     pcbDecrypted, ppXchgCert);

    if (ppXchgCert) *ppXchgCert = NULL;
    if (!CRYPT_ValidDecryptPara(pDecryptPara))
    {
        if (pcbDecrypted) *pcbDecrypted = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    msg = CryptMsgOpenToDecode(pDecryptPara->dwMsgAndCertEncodingType, 0, 0, 0, NULL, NULL);
    if (msg)
    {
        if (CryptMsgUpdate(msg, pbEncryptedBlob, cbEncryptedBlob, TRUE) &&
            CryptMsgGetParam(msg, CMSG_TYPE_PARAM, 0, &type, &size))
        {
            if (type != CMSG_ENVELOPED)
                SetLastError(CRYPT_E_UNEXPECTED_MSG_TYPE);
            else if (CRYPT_DecryptMsg(msg, pDecryptPara, ppXchgCert))
                ret = CRYPT_GetContent(msg, pbDecrypted, pcbDecrypted);
        }
        CryptMsgClose(msg);
    }
    if (!ret)
    {
        if (pcbDecrypted) *pcbDecrypted = 0;
        if (ppXchgCert && *ppXchgCert)
        {
            CertFreeCertificateContext(*ppXchgCert);
            *ppXchgCert = NULL;
        }
    }
    return ret;
}

static BOOL CRYPT_EncryptMessage(PCRYPT_ENCRYPT_MESSAGE_PARA para, DWORD cRecipientCert,
 PCCERT_CONTEXT rgpRecipientCert[], const BYTE *data, DWORD size, LPCSTR inner, BYTE *out, DWORD *outSize)
{
    CMSG_ENVELOPED_ENCODE_INFO info;
    PCERT_INFO *certInfo = NULL;
    HCRYPTMSG msg;
    BOOL ret = FALSE;
    DWORD i;

    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    info.hCryptProv = para->hCryptProv;
    info.ContentEncryptionAlgorithm = para->ContentEncryptionAlgorithm;
    info.pvEncryptionAuxInfo = para->pvEncryptionAuxInfo;
    if (cRecipientCert)
    {
        if (!(certInfo = CryptMemAlloc(sizeof(PCERT_INFO) * cRecipientCert))) return FALSE;
        for (i = 0; i < cRecipientCert; i++) certInfo[i] = rgpRecipientCert[i]->pCertInfo;
        info.cRecipients = cRecipientCert;
        info.rgpRecipientCert = certInfo;
    }
    msg = CryptMsgOpenToEncode(para->dwMsgEncodingType, 0, CMSG_ENVELOPED, &info, (LPSTR)inner, NULL);
    if (msg)
    {
        ret = CryptMsgUpdate(msg, data, size, TRUE) &&
              CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, out, outSize);
        CryptMsgClose(msg);
    }
    CryptMemFree(certInfo);
    return ret;
}

BOOL WINAPI CryptSignAndEncryptMessage(PCRYPT_SIGN_MESSAGE_PARA pSignPara, PCRYPT_ENCRYPT_MESSAGE_PARA pEncryptPara,
 DWORD cRecipientCert, PCCERT_CONTEXT rgpRecipientCert[], const BYTE *pbToBeSignedAndEncrypted,
 DWORD cbToBeSignedAndEncrypted, BYTE *pbSignedAndEncryptedBlob, DWORD *pcbSignedAndEncryptedBlob)
{
    const BYTE *data[1] = { pbToBeSignedAndEncrypted };
    DWORD sizes[1] = { cbToBeSignedAndEncrypted };
    BYTE *signedBlob = NULL;
    DWORD signedSize = 0;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %ld, %p, %p, %ld, %p, %p)\n", pSignPara, pEncryptPara, cRecipientCert, rgpRecipientCert,
     pbToBeSignedAndEncrypted, cbToBeSignedAndEncrypted, pbSignedAndEncryptedBlob, pcbSignedAndEncryptedBlob);

    if (!pcbSignedAndEncryptedBlob)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (!pSignPara || !pEncryptPara || pEncryptPara->cbSize < FIELD_OFFSET(CRYPT_ENCRYPT_MESSAGE_PARA, dwFlags) ||
        GET_CMSG_ENCODING_TYPE(pEncryptPara->dwMsgEncodingType) != PKCS_7_ASN_ENCODING)
    {
        *pcbSignedAndEncryptedBlob = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    if (CryptSignMessage(pSignPara, FALSE, 1, data, sizes, NULL, &signedSize) &&
        (signedBlob = CryptMemAlloc(signedSize)) &&
        CryptSignMessage(pSignPara, FALSE, 1, data, sizes, signedBlob, &signedSize))
    {
        ret = CRYPT_EncryptMessage(pEncryptPara, cRecipientCert, rgpRecipientCert, signedBlob, signedSize,
                                   szOID_RSA_data, pbSignedAndEncryptedBlob, pcbSignedAndEncryptedBlob);
    }
    CryptMemFree(signedBlob);
    if (!ret) *pcbSignedAndEncryptedBlob = 0;
    return ret;
}

static BOOL CRYPT_VerifyInnerSigned(PCRYPT_VERIFY_MESSAGE_PARA para, DWORD index, const BYTE *inner, DWORD innerSize,
 BYTE *out, DWORD *outSize, PCCERT_CONTEXT *signer)
{
    HCRYPTMSG msg = CryptMsgOpenToDecode(para->dwMsgAndCertEncodingType, 0, 0, para->hCryptProv, NULL, NULL);
    BOOL ret = FALSE;

    if (!msg) return FALSE;
    if (CryptMsgUpdate(msg, inner, innerSize, TRUE) && CRYPT_VerifySignedMsg(msg, para, index, signer))
    {
        ret = CRYPT_GetContent(msg, out, outSize);
        if (!ret && signer && *signer)
        {
            CertFreeCertificateContext(*signer);
            *signer = NULL;
        }
    }
    CryptMsgClose(msg);
    return ret;
}

BOOL WINAPI CryptDecryptAndVerifyMessageSignature(PCRYPT_DECRYPT_MESSAGE_PARA pDecryptPara,
 PCRYPT_VERIFY_MESSAGE_PARA pVerifyPara, DWORD dwSignerIndex, const BYTE *pbEncryptedBlob, DWORD cbEncryptedBlob,
 BYTE *pbDecrypted, DWORD *pcbDecrypted, PCCERT_CONTEXT *ppXchgCert, PCCERT_CONTEXT *ppSignerCert)
{
    DWORD type = 0, size = sizeof(type), innerSize = 0;
    BYTE *inner = NULL;
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %ld, %p, %ld, %p, %p, %p, %p)\n", pDecryptPara, pVerifyPara, dwSignerIndex, pbEncryptedBlob,
     cbEncryptedBlob, pbDecrypted, pcbDecrypted, ppXchgCert, ppSignerCert);

    if (ppXchgCert) *ppXchgCert = NULL;
    if (ppSignerCert) *ppSignerCert = NULL;
    if (!CRYPT_ValidDecryptPara(pDecryptPara) || !CRYPT_ValidVerifyPara(pVerifyPara))
    {
        if (pcbDecrypted) *pcbDecrypted = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    msg = CryptMsgOpenToDecode(pDecryptPara->dwMsgAndCertEncodingType, 0, 0, 0, NULL, NULL);
    if (msg)
    {
        if (CryptMsgUpdate(msg, pbEncryptedBlob, cbEncryptedBlob, TRUE) &&
            CryptMsgGetParam(msg, CMSG_TYPE_PARAM, 0, &type, &size))
        {
            if (type != CMSG_ENVELOPED)
                SetLastError(CRYPT_E_UNEXPECTED_MSG_TYPE);
            else if (CRYPT_DecryptMsg(msg, pDecryptPara, ppXchgCert))
            {
                if (CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, NULL, &innerSize) &&
                         (inner = CryptMemAlloc(innerSize)) &&
                         CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, inner, &innerSize))
                    ret = CRYPT_VerifyInnerSigned(pVerifyPara, dwSignerIndex, inner, innerSize, pbDecrypted,
                                                  pcbDecrypted, ppSignerCert);
            }
        }
        CryptMsgClose(msg);
    }
    CryptMemFree(inner);
    if (!ret)
    {
        if (pcbDecrypted) *pcbDecrypted = 0;
        if (ppXchgCert && *ppXchgCert)
        {
            CertFreeCertificateContext(*ppXchgCert);
            *ppXchgCert = NULL;
        }
    }
    return ret;
}

BOOL WINAPI CryptDecodeMessage(DWORD dwMsgTypeFlags, PCRYPT_DECRYPT_MESSAGE_PARA pDecryptPara,
 PCRYPT_VERIFY_MESSAGE_PARA pVerifyPara, DWORD dwSignerIndex, const BYTE *pbEncodedBlob, DWORD cbEncodedBlob,
 DWORD dwPrevInnerContentType, DWORD *pdwMsgType, DWORD *pdwInnerContentType, BYTE *pbDecoded,
 DWORD *pcbDecoded, PCCERT_CONTEXT *ppXchgCert, PCCERT_CONTEXT *ppSignerCert)
{
    DWORD encoding, type = 0, size = sizeof(type);
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%#lx, %p, %p, %ld, %p, %ld, %ld, %p, %p, %p, %p, %p, %p)\n", dwMsgTypeFlags, pDecryptPara, pVerifyPara,
     dwSignerIndex, pbEncodedBlob, cbEncodedBlob, dwPrevInnerContentType, pdwMsgType, pdwInnerContentType,
     pbDecoded, pcbDecoded, ppXchgCert, ppSignerCert);

    if (pdwMsgType) *pdwMsgType = 0;
    if (pdwInnerContentType) *pdwInnerContentType = 0;
    if (ppXchgCert) *ppXchgCert = NULL;
    if (ppSignerCert) *ppSignerCert = NULL;

    if (pDecryptPara && !CRYPT_ValidDecryptPara(pDecryptPara)) goto invalid;
    if (pVerifyPara && !CRYPT_ValidVerifyPara(pVerifyPara)) goto invalid;
    if (pDecryptPara) encoding = pDecryptPara->dwMsgAndCertEncodingType;
    else if (pVerifyPara) encoding = pVerifyPara->dwMsgAndCertEncodingType;
    else goto invalid;

    msg = CryptMsgOpenToDecode(encoding, 0, dwPrevInnerContentType == CMSG_DATA ? 0 : dwPrevInnerContentType,
                               pVerifyPara ? pVerifyPara->hCryptProv : 0, NULL, NULL);
    if (!msg) goto done;
    if (CryptMsgUpdate(msg, pbEncodedBlob, cbEncodedBlob, TRUE) &&
        CryptMsgGetParam(msg, CMSG_TYPE_PARAM, 0, &type, &size))
    {
        if (pdwMsgType) *pdwMsgType = type;
        if (!(dwMsgTypeFlags & (1 << type)))
            SetLastError(CRYPT_E_UNEXPECTED_MSG_TYPE);
        else
        {
            BOOL opened = FALSE;

            switch (type)
            {
            case CMSG_DATA:
                opened = TRUE;
                break;
            case CMSG_SIGNED:
                if (!pVerifyPara)
                    SetLastError(E_INVALIDARG);
                else
                    opened = CRYPT_VerifySignedMsg(msg, pVerifyPara, dwSignerIndex, ppSignerCert);
                break;
            case CMSG_ENVELOPED:
                if (!pDecryptPara)
                    SetLastError(E_INVALIDARG);
                else
                    opened = CRYPT_DecryptMsg(msg, pDecryptPara, ppXchgCert);
                break;
            case CMSG_HASHED:
                opened = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_HASH, NULL);
                break;
            default:
                FIXME("message type %ld is not supported\n", type);
                SetLastError(CRYPT_E_INVALID_MSG_TYPE);
                break;
            }
            if (opened)
            {
                if (pdwInnerContentType) *pdwInnerContentType = CRYPT_GetInnerType(msg);
                ret = CRYPT_GetContent(msg, pbDecoded, pcbDecoded);
            }
        }
    }
    CryptMsgClose(msg);
    goto done;

invalid:
    SetLastError(E_INVALIDARG);
done:
    if (!ret)
    {
        if (pcbDecoded && GetLastError() != ERROR_MORE_DATA) *pcbDecoded = 0;
        if (ppXchgCert && *ppXchgCert)
        {
            CertFreeCertificateContext(*ppXchgCert);
            *ppXchgCert = NULL;
        }
        if (ppSignerCert && *ppSignerCert)
        {
            CertFreeCertificateContext(*ppSignerCert);
            *ppSignerCert = NULL;
        }
    }
    return ret;
}
#endif

#ifdef __REACTOS__
typedef struct
{
    DWORD                      cbSize;
    PCERT_INFO                 pCertInfo;
    HCRYPTPROV                 hCryptProv;
    DWORD                      dwKeySpec;
    CRYPT_ALGORITHM_IDENTIFIER HashAlgorithm;
    void                      *pvHashAuxInfo;
    DWORD                      cAuthAttr;
    PCRYPT_ATTRIBUTE           rgAuthAttr;
    DWORD                      cUnauthAttr;
    PCRYPT_ATTRIBUTE           rgUnauthAttr;
    CERT_ID                    SignerId;
    CRYPT_ALGORITHM_IDENTIFIER HashEncryptionAlgorithm;
    void                      *pvHashEncryptionAuxInfo;
} KEY_SIGNER_ENCODE_INFO;

BOOL WINAPI CryptSignMessageWithKey(PCRYPT_KEY_SIGN_MESSAGE_PARA pSignPara, const BYTE *pbToBeSigned,
 DWORD cbToBeSigned, BYTE *pbSignedBlob, DWORD *pcbSignedBlob)
{
    static const BYTE serial[4] = { 0x78, 0x56, 0x34, 0x12 };
    static char issuerName[] = "NO CERT SIGNATURE";
    CERT_RDN_ATTR attr = { (LPSTR)szOID_COMMON_NAME, CERT_RDN_PRINTABLE_STRING,
                           { sizeof(issuerName) - 1, (BYTE *)issuerName } };
    CERT_RDN rdn = { 1, &attr };
    CERT_NAME_INFO name = { 1, &rdn };
    CMSG_SIGNED_ENCODE_INFO signedInfo;
    KEY_SIGNER_ENCODE_INFO signer;
    CERT_INFO certInfo;
    BYTE *issuer = NULL;
    DWORD issuerSize = 0;
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %ld, %p, %p)\n", pSignPara, pbToBeSigned, cbToBeSigned, pbSignedBlob, pcbSignedBlob);

    if (!pcbSignedBlob)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (!pSignPara || pSignPara->cbSize < FIELD_OFFSET(CRYPT_KEY_SIGN_MESSAGE_PARA, PubKeyAlgorithm) ||
        GET_CMSG_ENCODING_TYPE(pSignPara->dwMsgAndCertEncodingType) != PKCS_7_ASN_ENCODING ||
        !pSignPara->HashAlgorithm.pszObjId)
    {
        *pcbSignedBlob = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }
    if (pSignPara->dwKeySpec == CERT_NCRYPT_KEY_SPEC)
    {
        FIXME("signing with an NCrypt key is not supported\n");
        *pcbSignedBlob = 0;
        SetLastError(NTE_NOT_SUPPORTED);
        return FALSE;
    }

    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, X509_NAME, &name, CRYPT_ENCODE_ALLOC_FLAG, NULL, &issuer, &issuerSize))
        goto done;

    memset(&certInfo, 0, sizeof(certInfo));
    certInfo.SerialNumber.cbData = sizeof(serial);
    certInfo.SerialNumber.pbData = (BYTE *)serial;
    certInfo.Issuer.cbData = issuerSize;
    certInfo.Issuer.pbData = issuer;
    if (pSignPara->cbSize >= sizeof(CRYPT_KEY_SIGN_MESSAGE_PARA) &&
        pSignPara->PubKeyAlgorithm.pszObjId && pSignPara->PubKeyAlgorithm.pszObjId[0])
        certInfo.SubjectPublicKeyInfo.Algorithm = pSignPara->PubKeyAlgorithm;
    else
        certInfo.SubjectPublicKeyInfo.Algorithm.pszObjId = (LPSTR)szOID_RSA_RSA;

    memset(&signer, 0, sizeof(signer));
    signer.cbSize = sizeof(signer);
    signer.pCertInfo = &certInfo;
    signer.hCryptProv = pSignPara->hCryptProv;
    signer.dwKeySpec = pSignPara->dwKeySpec;
    signer.HashAlgorithm = pSignPara->HashAlgorithm;
    signer.pvHashAuxInfo = pSignPara->pvHashAuxInfo;
    memset(&signedInfo, 0, sizeof(signedInfo));
    signedInfo.cbSize = sizeof(signedInfo);
    signedInfo.cSigners = 1;
    signedInfo.rgSigners = (PCMSG_SIGNER_ENCODE_INFO)&signer;
    msg = CryptMsgOpenToEncode(pSignPara->dwMsgAndCertEncodingType, 0, CMSG_SIGNED, &signedInfo, NULL, NULL);
    if (msg)
    {
        ret = CryptMsgUpdate(msg, pbToBeSigned, cbToBeSigned, TRUE) &&
              CryptMsgGetParam(msg, CMSG_CONTENT_PARAM, 0, pbSignedBlob, pcbSignedBlob);
        CryptMsgClose(msg);
    }

done:
    LocalFree(issuer);
    if (!ret) *pcbSignedBlob = 0;
    return ret;
}

BOOL WINAPI CryptVerifyMessageSignatureWithKey(PCRYPT_KEY_VERIFY_MESSAGE_PARA pVerifyPara,
 PCERT_PUBLIC_KEY_INFO pPublicKeyInfo, const BYTE *pbSignedBlob, DWORD cbSignedBlob, BYTE *pbDecoded,
 DWORD *pcbDecoded)
{
    DWORD type = 0, size = sizeof(type);
    HCRYPTMSG msg;
    BOOL ret = FALSE;

    TRACE("(%p, %p, %p, %ld, %p, %p)\n", pVerifyPara, pPublicKeyInfo, pbSignedBlob, cbSignedBlob, pbDecoded, pcbDecoded);

    if (!pVerifyPara || pVerifyPara->cbSize != sizeof(CRYPT_KEY_VERIFY_MESSAGE_PARA) ||
        GET_CMSG_ENCODING_TYPE(pVerifyPara->dwMsgEncodingType) != PKCS_7_ASN_ENCODING)
    {
        if (pcbDecoded) *pcbDecoded = 0;
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    msg = CryptMsgOpenToDecode(pVerifyPara->dwMsgEncodingType, 0, 0, pVerifyPara->hCryptProv, NULL, NULL);
    if (msg)
    {
        if (CryptMsgUpdate(msg, pbSignedBlob, cbSignedBlob, TRUE) &&
            CryptMsgGetParam(msg, CMSG_TYPE_PARAM, 0, &type, &size))
        {
            if (type != CMSG_SIGNED)
                SetLastError(CRYPT_E_UNEXPECTED_MSG_TYPE);
            else
            {
                ret = TRUE;
                if (pPublicKeyInfo)
                {
                    CMSG_CTRL_VERIFY_SIGNATURE_EX_PARA para;

                    memset(&para, 0, sizeof(para));
                    para.cbSize = sizeof(para);
                    para.hCryptProv = pVerifyPara->hCryptProv;
                    para.dwSignerIndex = 0;
                    para.dwSignerType = CMSG_VERIFY_SIGNER_PUBKEY;
                    para.pvSigner = pPublicKeyInfo;
                    ret = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_SIGNATURE_EX, &para);
                }
                if (ret) ret = CRYPT_GetContent(msg, pbDecoded, pcbDecoded);
            }
        }
        CryptMsgClose(msg);
    }
    if (!ret && pcbDecoded) *pcbDecoded = 0;
    return ret;
}
#endif
