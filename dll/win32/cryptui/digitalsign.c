/*
 * PROJECT:     LiberNT cryptui
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sign files without the digital signature wizard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <winerror.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <cryptuiapi.h>
#include <stdlib.h>
#include <assert.h>
#include <wine/mssign.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(cryptui);

HRESULT WINAPI SignerSignEx(DWORD Flags, SIGNER_SUBJECT_INFO *Subject, SIGNER_CERT *Certificate,
                            SIGNER_SIGNATURE_INFO *Signature, SIGNER_PROVIDER_INFO *Provider, const WCHAR *TimeStampUrl,
                            CRYPT_ATTRIBUTES *Request, void *SipData, SIGNER_CONTEXT **Context);
HRESULT WINAPI SignerTimeStampEx(DWORD Flags, SIGNER_SUBJECT_INFO *Subject, const WCHAR *TimeStampUrl,
                                 CRYPT_ATTRIBUTES *Request, void *SipData, SIGNER_CONTEXT **Context);
HRESULT WINAPI SignerFreeSignerContext(SIGNER_CONTEXT *Context);

static BOOL
SignReturnError(HRESULT Result)
{
    SetLastError(SUCCEEDED(Result) ? ERROR_SUCCESS : (DWORD)Result);
    return SUCCEEDED(Result);
}

static ALG_ID
SignGetHashAlgorithm(const CRYPTUI_WIZ_DIGITAL_SIGN_EXTENDED_INFO *Extended)
{
    const char *Identifier = Extended ? Extended->pszHashAlg : NULL;

    if (!Identifier)
        return CALG_SHA1;
    if (!strcmp(Identifier, szOID_RSA_MD5))
        return CALG_MD5;
    if (!strcmp(Identifier, szOID_NIST_sha256) || !strcmp(Identifier, szOID_NIST_sha384) ||
        !strcmp(Identifier, szOID_NIST_sha512))
    {
        return CALG_SHA_256;
    }
    return CALG_SHA1;
}

static DWORD
SignGetCertificatePolicy(DWORD Choice)
{
    switch (Choice)
    {
        case CRYPTUI_WIZ_DIGITAL_SIGN_ADD_CHAIN:
            return SIGNER_CERT_POLICY_STORE | SIGNER_CERT_POLICY_CHAIN;
        case CRYPTUI_WIZ_DIGITAL_SIGN_ADD_CHAIN_NO_ROOT:
            return SIGNER_CERT_POLICY_STORE | SIGNER_CERT_POLICY_CHAIN_NO_ROOT;
        default:
            return SIGNER_CERT_POLICY_STORE;
    }
}

static DWORD
SignGetFlags(DWORD Flags)
{
    if (Flags & CRYPTUI_WIZ_DIGITAL_SIGN_EXCLUDE_PAGE_HASHES)
        return SPC_EXC_PE_PAGE_HASHES_FLAG;
    if (Flags & CRYPTUI_WIZ_DIGITAL_SIGN_INCLUDE_PAGE_HASHES)
        return SPC_INC_PE_PAGE_HASHES_FLAG;
    return 0;
}

static WCHAR *
SignPadLink(const WCHAR *Link)
{
    const size_t Length = wcslen(Link);
    WCHAR *Padded = malloc((Length + 2) * sizeof(*Padded));

    if (!Padded)
        return NULL;
    memcpy(Padded, Link, Length * sizeof(*Padded));
    Padded[Length] = (Length & 1) ? L' ' : UNICODE_NULL;
    Padded[Length + 1] = UNICODE_NULL;
    assert(wcslen(Padded) % 2 == 0);
    return Padded;
}

static HRESULT
SignCheckParameters(DWORD Flags, const CRYPTUI_WIZ_DIGITAL_SIGN_INFO *Info)
{
    if (!Info || Info->dwSize != sizeof(*Info))
        return E_INVALIDARG;
    /* TODO: the digital signature wizard */
    if (!(Flags & CRYPTUI_WIZ_NO_UI))
        return HRESULT_FROM_WIN32(ERROR_CALL_NOT_IMPLEMENTED);
    switch (Info->dwSubjectChoice)
    {
        case CRYPTUI_WIZ_DIGITAL_SIGN_SUBJECT_FILE:
            if (!Info->pwszFileName)
                return E_INVALIDARG;
            break;
        case CRYPTUI_WIZ_DIGITAL_SIGN_SUBJECT_BLOB:
            /* TODO: sign a file that is in memory */
            return HRESULT_FROM_WIN32(ERROR_CALL_NOT_IMPLEMENTED);
        default:
            return E_INVALIDARG;
    }
    switch (Info->dwSigningCertChoice)
    {
        case CRYPTUI_WIZ_DIGITAL_SIGN_CERT:
            return Info->pSigningCertContext ? S_OK : E_INVALIDARG;
        case CRYPTUI_WIZ_DIGITAL_SIGN_STORE:
        case CRYPTUI_WIZ_DIGITAL_SIGN_PVK:
            /* TODO: signing certificates from stores and from private key files */
            return HRESULT_FROM_WIN32(ERROR_CALL_NOT_IMPLEMENTED);
        default:
            return E_INVALIDARG;
    }
}

static HRESULT
SignFile(DWORD Flags, const CRYPTUI_WIZ_DIGITAL_SIGN_INFO *Info, SIGNER_CONTEXT **Context)
{
    const CRYPTUI_WIZ_DIGITAL_SIGN_EXTENDED_INFO *Extended = Info->pSignExtInfo;
    SIGNER_FILE_INFO File = { sizeof(File), Info->pwszFileName, NULL };
    SIGNER_CERT_STORE_INFO Store = { sizeof(Store), Info->pSigningCertContext };
    SIGNER_CERT Certificate = { sizeof(Certificate), SIGNER_CERT_STORE };
    SIGNER_ATTR_AUTHCODE Attributes = { sizeof(Attributes) };
    SIGNER_SIGNATURE_INFO Signature = { sizeof(Signature) };
    SIGNER_SUBJECT_INFO Subject = { sizeof(Subject) };
    SIGNER_CONTEXT *Stamped = NULL;
    WCHAR *Link = NULL;
    DWORD Index = 0;
    HRESULT Result;

    Subject.pdwIndex = &Index;
    Subject.dwSubjectChoice = CRYPTUI_WIZ_DIGITAL_SIGN_SUBJECT_FILE;
    Subject.pSignerFileInfo = &File;
    Store.dwCertPolicy = SignGetCertificatePolicy(Info->dwAdditionalCertChoice);
    Certificate.pCertStoreInfo = &Store;
    Attributes.fIndividual = TRUE;
    if (Extended && Extended->pwszMoreInfoLocation)
    {
        Link = SignPadLink(Extended->pwszMoreInfoLocation);
        if (!Link)
            return E_OUTOFMEMORY;
    }
    if (Extended)
    {
        Store.hCertStore = Extended->hAdditionalCertStore;
        Attributes.fCommercial = (Extended->dwAttrFlags & CRYPTUI_WIZ_DIGITAL_SIGN_COMMERCIAL) != 0;
        Attributes.fIndividual = !Attributes.fCommercial;
        Attributes.pwszName = Extended->pwszDescription;
        Attributes.pwszInfo = Link;
        Signature.psAuthenticated = Extended->psAuthenticated;
        Signature.psUnauthenticated = Extended->psUnauthenticated;
    }
    Signature.algidHash = SignGetHashAlgorithm(Extended);
    Signature.dwAttrChoice = SIGNER_AUTHCODE_ATTR;
    Signature.pAttrAuthcode = &Attributes;
    Result = SignerSignEx(SignGetFlags(Flags), &Subject, &Certificate, &Signature, NULL, NULL, NULL, NULL, Context);
    free(Link);
    if (FAILED(Result) || !Info->pwszTimestampURL)
        return Result;
    Result = SignerTimeStampEx(0, &Subject, Info->pwszTimestampURL, NULL, NULL, &Stamped);
    SignerFreeSignerContext(*Context);
    *Context = SUCCEEDED(Result) ? Stamped : NULL;
    return Result;
}

BOOL WINAPI
CryptUIWizDigitalSign(DWORD Flags, HWND Parent, LPCWSTR Title, PCCRYPTUI_WIZ_DIGITAL_SIGN_INFO Info,
                      PCCRYPTUI_WIZ_DIGITAL_SIGN_CONTEXT *Result)
{
    CRYPTUI_WIZ_DIGITAL_SIGN_CONTEXT *Copy = NULL;
    SIGNER_CONTEXT *Context = NULL;
    HRESULT Error;

    TRACE("(0x%08lx, %p, %s, %p, %p)\n", Flags, Parent, debugstr_w(Title), Info, Result);
    Error = SignCheckParameters(Flags, Info);
    if (SUCCEEDED(Error))
        Error = SignFile(Flags, Info, &Context);
    if (SUCCEEDED(Error) && Result)
    {
        assert(Context);
        Copy = malloc(sizeof(*Copy) + Context->cbBlob);
        if (Copy)
        {
            Copy->dwSize = sizeof(*Copy);
            Copy->cbBlob = Context->cbBlob;
            Copy->pbBlob = (BYTE *)(Copy + 1);
            memcpy(Copy->pbBlob, Context->pbBlob, Context->cbBlob);
            *Result = Copy;
        }
        else
        {
            Error = E_OUTOFMEMORY;
        }
    }
    if (Context)
        SignerFreeSignerContext(Context);
    return SignReturnError(Error);
}

BOOL WINAPI
CryptUIWizFreeDigitalSignContext(PCCRYPTUI_WIZ_DIGITAL_SIGN_CONTEXT Context)
{
    TRACE("(%p)\n", Context);
    free((void *)Context);
    return TRUE;
}
