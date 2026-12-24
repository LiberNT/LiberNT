/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the signature of a connection file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <wchar.h>
#include "signature.h"

#define SIGNATURE_MAGIC 0x00010001
#define SIGNATURE_VERSION 1

static const WCHAR *const SecureKeys[] = {
    L"full address", L"alternate full address", L"pcb", L"use redirection server name", L"server port",
    L"negotiate security layer", L"enablecredsspsupport", L"disableconnectionsharing", L"autoreconnection enabled",
    L"gatewayhostname", L"gatewayusagemethod", L"gatewayprofileusagemethod", L"gatewaycredentialssource",
    L"support url", L"promptcredentialonce", L"require pre-authentication", L"pre-authentication server address",
    L"alternate shell", L"shell working directory", L"remoteapplicationprogram", L"remoteapplicationexpandworkingdir",
    L"remoteapplicationmode", L"remoteapplicationguid", L"remoteapplicationname", L"remoteapplicationicon",
    L"remoteapplicationfile", L"remoteapplicationfileextensions", L"remoteapplicationcmdline",
    L"remoteapplicationexpandcmdline", L"prompt for credentials", L"authentication level", L"audiomode",
    L"redirectdrives", L"redirectprinters", L"redirectcomports", L"redirectsmartcards", L"redirectposdevices",
    L"redirectclipboard", L"devicestoredirect", L"drivestoredirect", L"loadbalanceinfo", L"redirectdirectx",
    L"rdgiskdcproxy", L"kdcproxyname", L"enablerdsaadauth", L"redirectwebauthn",
};

typedef struct SIGNATURE_HEADER
{
    DWORD Magic;
    DWORD Version;
    DWORD Size;
} SIGNATURE_HEADER;

static WCHAR *DecodeText(const BYTE *data, size_t size)
{
    WCHAR *text;
    int count;
    UINT codePage = CP_UTF8;
    if (size >= 2 && data[0] == 0xFF && data[1] == 0xFE)
    {
        size_t chars = (size - 2) / sizeof(WCHAR);
        text = malloc((chars + 1) * sizeof(WCHAR));
        if (!text)
            return NULL;
        memcpy(text, data + 2, chars * sizeof(WCHAR));
        text[chars] = L'\0';
        return text;
    }
    if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
    {
        data += 3;
        size -= 3;
    }
    if (size > INT_MAX)
        return NULL;
    count = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, (const char *)data, (int)size, NULL, 0);
    if (!count && size)
    {
        codePage = CP_ACP;
        count = MultiByteToWideChar(codePage, 0, (const char *)data, (int)size, NULL, 0);
        if (!count)
            return NULL;
    }
    text = malloc(((size_t)count + 1) * sizeof(WCHAR));
    if (!text)
        return NULL;
    if (count && !MultiByteToWideChar(codePage, codePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, (const char *)data,
                                      (int)size, text, count))
    {
        free(text);
        return NULL;
    }
    text[count] = L'\0';
    return text;
}

static const WCHAR *NextLine(const WCHAR *line, size_t *length)
{
    const WCHAR *end = line;
    while (*end && *end != L'\n')
        end++;
    *length = (size_t)(end - line);
    while (*length && line[*length - 1] == L'\r')
        (*length)--;
    return *end ? end + 1 : NULL;
}

static BOOL KeyIs(const WCHAR *line, size_t length, const WCHAR *key, size_t keyLength)
{
    return length > keyLength + 2 && line[keyLength] == L':' && line[keyLength + 2] == L':' &&
           !_wcsnicmp(line, key, keyLength);
}

static const WCHAR *FindLine(const WCHAR *text, const WCHAR *key, size_t keyLength, size_t *length)
{
    const WCHAR *found = NULL;
    const WCHAR *line = text;
    while (line)
    {
        size_t lineLength;
        const WCHAR *next = NextLine(line, &lineLength);
        if (KeyIs(line, lineLength, key, keyLength))
        {
            found = line;
            *length = lineLength;
        }
        line = next;
    }
    return found;
}

static BOOL Append(WCHAR **buffer, size_t *used, size_t *capacity, const WCHAR *text, size_t length)
{
    if (*used + length + 1 > *capacity)
    {
        size_t grown = (*used + length + 1) * 2;
        WCHAR *bigger = realloc(*buffer, grown * sizeof(WCHAR));
        if (!bigger)
            return FALSE;
        *buffer = bigger;
        *capacity = grown;
    }
    memcpy(*buffer + *used, text, length * sizeof(WCHAR));
    *used += length;
    (*buffer)[*used] = L'\0';
    assert(*used < *capacity);
    return TRUE;
}

static size_t LineKey(const WCHAR *line, size_t length)
{
    size_t key = 0;
    while (key < length && line[key] != L':')
        key++;
    return key + 2 < length && line[key + 2] == L':' ? key : 0;
}

static BOOL InScope(const WCHAR *scope, size_t scopeLength, const WCHAR *key, size_t keyLength)
{
    size_t start = 0;
    while (start <= scopeLength)
    {
        size_t end = start;
        while (end < scopeLength && scope[end] != L',')
            end++;
        if (end - start == keyLength && !_wcsnicmp(scope + start, key, keyLength))
            return TRUE;
        start = end + 1;
    }
    return FALSE;
}

static BOOL SecureKey(const WCHAR *key, size_t keyLength)
{
    size_t i;
    for (i = 0; i < sizeof(SecureKeys) / sizeof(SecureKeys[0]); i++)
    {
        if (wcslen(SecureKeys[i]) == keyLength && !_wcsnicmp(SecureKeys[i], key, keyLength))
            return TRUE;
    }
    return FALSE;
}

static BOOL ScopeMatches(const WCHAR *text, const WCHAR *scope, size_t scopeLength)
{
    const WCHAR *line = text;
    size_t start = 0;
    while (start <= scopeLength)
    {
        size_t end = start, length;
        while (end < scopeLength && scope[end] != L',')
            end++;
        if (end == start || !FindLine(text, scope + start, end - start, &length))
            return FALSE;
        start = end + 1;
    }
    while (line)
    {
        size_t lineLength, keyLength;
        const WCHAR *next = NextLine(line, &lineLength);
        keyLength = LineKey(line, lineLength);
        if (keyLength && SecureKey(line, keyLength) && !InScope(scope, scopeLength, line, keyLength))
            return FALSE;
        line = next;
    }
    return TRUE;
}

static BOOL SignerTrusted(PCCERT_CONTEXT signer, HCERTSTORE roots, FILETIME *time)
{
    CERT_CHAIN_ENGINE_CONFIG config = { sizeof(config) };
    CERT_CHAIN_PARA chainPara = { sizeof(chainPara) };
    CERT_CHAIN_POLICY_PARA policyPara = { sizeof(policyPara) };
    CERT_CHAIN_POLICY_STATUS status = { sizeof(status) };
    HCERTCHAINENGINE engine = NULL;
    PCCERT_CHAIN_CONTEXT chain = NULL;
    BOOL trusted = FALSE;

    assert(signer);
    if (roots)
    {
        config.hExclusiveRoot = roots;
        if (!CertCreateCertificateChainEngine(&config, &engine))
            return FALSE;
    }
    if (CertGetCertificateChain(engine, signer, time, signer->hCertStore, &chainPara, 0, NULL, &chain))
    {
        assert(chain);
        trusted = CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_BASE, chain, &policyPara, &status) &&
                  status.dwError == ERROR_SUCCESS;
        CertFreeCertificateChain(chain);
    }
    if (engine)
        CertFreeCertificateChainEngine(engine);
    return trusted;
}

static WCHAR *SignedContent(const WCHAR *text, const WCHAR *scope, size_t scopeLength, size_t *size)
{
    WCHAR *content = NULL;
    size_t used = 0, capacity = 0;
    size_t start = 0;
    while (start <= scopeLength)
    {
        size_t end = start, length, i;
        const WCHAR *line;
        while (end < scopeLength && scope[end] != L',')
            end++;
        line = end > start ? FindLine(text, scope + start, end - start, &length) : NULL;
        if (!line || !Append(&content, &used, &capacity, line, length) ||
            !Append(&content, &used, &capacity, L"\r\n", 2))
        {
            free(content);
            return NULL;
        }
        for (i = used - length - 2; i < used - length - 2 + (end - start); i++)
            content[i] = towlower(content[i]);
        start = end + 1;
    }
    if (!Append(&content, &used, &capacity, L"signscope:s:", 12) ||
        !Append(&content, &used, &capacity, scope, scopeLength) || !Append(&content, &used, &capacity, L"\r\n", 2))
    {
        free(content);
        return NULL;
    }
    *size = (used + 1) * sizeof(WCHAR);
    return content;
}

static BYTE *DecodeSignature(const WCHAR *value, size_t length, DWORD *size)
{
    WCHAR *packed = malloc((length + 1) * sizeof(WCHAR));
    BYTE *blob = NULL;
    DWORD blobSize = 0;
    size_t used = 0, i;
    if (!packed)
        return NULL;
    for (i = 0; i < length; i++)
    {
        if (value[i] != L' ' && value[i] != L'\t')
            packed[used++] = value[i];
    }
    packed[used] = L'\0';
    if (used && used <= MAXDWORD && CryptStringToBinaryW(packed, (DWORD)used, CRYPT_STRING_BASE64, NULL, &blobSize, NULL, NULL))
    {
        blob = malloc(blobSize ? blobSize : 1);
        if (blob && !CryptStringToBinaryW(packed, (DWORD)used, CRYPT_STRING_BASE64, blob, &blobSize, NULL, NULL))
        {
            free(blob);
            blob = NULL;
        }
    }
    free(packed);
    *size = blobSize;
    return blob;
}

RDPCLIENT_SIGNATURE RdpClientFileSignature(const BYTE *data, size_t size, HCERTSTORE roots, FILETIME *time,
                                           PCCERT_CONTEXT *signer)
{
    CRYPT_VERIFY_MESSAGE_PARA para = { sizeof(para), X509_ASN_ENCODING | PKCS_7_ASN_ENCODING };
    RDPCLIENT_SIGNATURE result = RdpClientUnsigned;
    const SIGNATURE_HEADER *header;
    const WCHAR *scope, *signature;
    size_t scopeLength = 0, signatureLength = 0, contentSize = 0;
    WCHAR *text, *content = NULL;
    BYTE *blob = NULL;
    DWORD blobSize = 0;
    const BYTE *toBeSigned[1];
    DWORD toBeSignedSize[1];
    PCCERT_CONTEXT found = NULL;

    assert(data || size == 0);
    assert(signer);
    *signer = NULL;
    text = DecodeText(data, size);
    if (!text)
        return RdpClientUnsigned;
    scope = FindLine(text, L"signscope", 9, &scopeLength);
    signature = FindLine(text, L"signature", 9, &signatureLength);
    if (!scope || !signature || scope[10] != L's' || signature[10] != L's')
    {
        free(text);
        return RdpClientUnsigned;
    }
    if (!ScopeMatches(text, scope + 12, scopeLength - 12))
    {
        free(text);
        return RdpClientCorruptFile;
    }
    content = SignedContent(text, scope + 12, scopeLength - 12, &contentSize);
    blob = DecodeSignature(signature + 12, signatureLength - 12, &blobSize);
    header = (const SIGNATURE_HEADER *)blob;
    if (content && blob && blobSize > sizeof(*header) && contentSize <= MAXDWORD &&
        header->Magic == SIGNATURE_MAGIC && header->Version == SIGNATURE_VERSION &&
        header->Size == blobSize - sizeof(*header))
    {
        toBeSigned[0] = (const BYTE *)content;
        toBeSignedSize[0] = (DWORD)contentSize;
        if (CryptVerifyDetachedMessageSignature(&para, 0, blob + sizeof(*header), header->Size, 1, toBeSigned,
                                                toBeSignedSize, &found))
        {
            assert(found);
            if (SignerTrusted(found, roots, time))
            {
                *signer = found;
                found = NULL;
                result = RdpClientSigned;
            }
        }
    }
    if (found)
        CertFreeCertificateContext(found);
    free(blob);
    free(content);
    free(text);
    assert((result == RdpClientSigned) == (*signer != NULL));
    return result;
}
