/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the display text of a certificate policy user notice
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

static void CheckUtf8DisplayText(const BYTE *Encoded, DWORD EncodedSize, PCWSTR Expected)
{
    ULONG_PTR Buffer[32];
    const BYTE *End = (const BYTE *)Buffer + sizeof(Buffer);
    const CERT_POLICY_QUALIFIER_USER_NOTICE *Notice = (const CERT_POLICY_QUALIFIER_USER_NOTICE *)Buffer;
    const BYTE *Byte;
    DWORD Size = sizeof(Buffer);
    BOOL Ret;

    memset(Buffer, 0xcc, sizeof(Buffer));
    Ret = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PKIX_POLICY_QUALIFIER_USERNOTICE, Encoded, EncodedSize, 0,
                              NULL, Buffer, &Size);
    ok(Ret, "%ls: CryptDecodeObjectEx failed with 0x%lx\n", Expected, GetLastError());
    if (!Ret)
        return;
    ok(Notice->pszDisplayText && !memcmp(Notice->pszDisplayText, Expected, (wcslen(Expected) + 1) * sizeof(WCHAR)),
       "%ls: got %s\n", Expected, wine_dbgstr_wn(Notice->pszDisplayText, wcslen(Expected)));
    ok(Size <= sizeof(Buffer), "%ls: size %lu\n", Expected, Size);
    for (Byte = (const BYTE *)Buffer + Size; Byte < End && *Byte == 0xcc; Byte++)
        ;
    ok(Byte >= End, "%ls: byte %lu written, size %lu\n", Expected, (ULONG)(Byte - (const BYTE *)Buffer), Size);
}

static void CheckUniversalDisplayText(void)
{
    /* The user notice of a certificate policy with U+1F600 as its explicit text */
    static const BYTE Encoded[] = { 0x30, 0x06, 0x1c, 0x04, 0, 1, 0xf6, 0 };
    CERT_POLICY_QUALIFIER_USER_NOTICE *Notice = NULL;
    DWORD Size;
    BOOL Ret;

    Ret = CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PKIX_POLICY_QUALIFIER_USERNOTICE, Encoded, sizeof(Encoded),
                              CRYPT_DECODE_ALLOC_FLAG, NULL, &Notice, &Size);
    /* Windows 11 does not take this string type as a display text */
    ok(Ret || broken(!is_reactos() && GetLastError() == CRYPT_E_ASN1_CORRUPT),
       "CryptDecodeObjectEx failed with 0x%lx\n", GetLastError());
    if (!Ret)
        return;
    ok(Notice->pszDisplayText && !wcscmp(Notice->pszDisplayText, L"\xd83d\xde00"), "got %s\n",
       wine_dbgstr_w(Notice->pszDisplayText));
    LocalFree(Notice);
}

START_TEST(UserNotice)
{
    /* UTF8String "K\x00e4se" */
    static const BYTE Short[] = { 0x30, 0x07, 0x0c, 0x05, 'K', 0xc3, 0xa4, 's', 'e' };
    /* UTF8String "Pr\x00fcfzertifikat f\x00fcr \x00dcbungen" */
    static const BYTE Long[] = { 0x30, 0x1f, 0x0c, 0x1d, 'P', 'r', 0xc3, 0xbc, 'f', 'z', 'e', 'r', 't', 'i', 'f', 'i',
                                 'k', 'a', 't', ' ', 'f', 0xc3, 0xbc, 'r', ' ', 0xc3, 0x9c, 'b', 'u', 'n', 'g', 'e', 'n' };

    CheckUtf8DisplayText(Short, sizeof(Short), L"K\x00e4" L"se");
    CheckUtf8DisplayText(Long, sizeof(Long), L"Pr\x00fc" L"fzertifikat f\x00fc" L"r \x00dc" L"bungen");
    CheckUniversalDisplayText();
}
