/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the Remote Desktop client verifies signed connection files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdlib.h>
#include "signature.h"

/* Written by rdpsign.exe /sha256 on Windows 11 26100.1742 with the self-signed certificate below */
static const WCHAR Signed[] =
    L"full address:s:192.168.0.50:13390\r\r\n"
    L"username:s:rdpnla\r\r\n"
    L"redirectprinters:i:1\r\r\n"
    L"redirectclipboard:i:1\r\r\n"
    L"prompt for credentials:i:1\r\r\n"
    L"alternate full address:s:192.168.0.50:13390\r\r\n"
    L"signscope:s:Full Address,Alternate Full Address,Prompt For Credentials,RedirectPrinters,RedirectClipboard\r\r\n"
    L"signature:s:"
    L"AQABAAEAAACzBAAAMIIErwYJKoZIhvcNAQcCoIIEoDCCBJwCAQExDzANBglghkgB  "
    L"ZQMEAgEFADALBgkqhkiG9w0BBwGgggMUMIIDEDCCAfigAwIBAgIQGZCmNqDPSItG  "
    L"P9ob/pe/ATANBgkqhkiG9w0BAQsFADAgMR4wHAYDVQQDDBVMaWJlck5UIFJEUCBT  "
    L"aWduIFRlc3QwHhcNMjYxMjIxMDcyMTU0WhcNMjcxMjIxMDc0MTU0WjAgMR4wHAYD  "
    L"VQQDDBVMaWJlck5UIFJEUCBTaWduIFRlc3QwggEiMA0GCSqGSIb3DQEBAQUAA4IB  "
    L"DwAwggEKAoIBAQDeCWBnqk34besgw5MxvH2cZZh8fFS71FPL8AcUTnv2RE4zBK2K  "
    L"HWQG8dQARs/HE+8aa9cbI99pzteCOQtPVQg0ZEJr4V81jew2MbjH/vzL5DF9KSwy  "
    L"Hsqf6rwdckV2tFQxJt3BJzZaTQuXyj5lLOdrx5yApYTRAjUtIJsZoqHN26p+OLDF  "
    L"8WDCphCXPnFf9P3bq9J/Fm/44KzGS2A056eH5vC1DtwU+buGSgzV5rJTkpqhE+6a  "
    L"RdYQRUJY0RkLMYNF8sQXpWAaEFcb3oPK6GHu/dmZi/E9/qN/Mx8fzsaNtUH2bO7T  "
    L"BxF0R4Nwz6kijjdUYRhuadCav79eS/pwi7c5AgMBAAGjRjBEMA4GA1UdDwEB/wQE  "
    L"AwIHgDATBgNVHSUEDDAKBggrBgEFBQcDAzAdBgNVHQ4EFgQUtX5+I08SpP8T6IVu  "
    L"+uzeGia51PgwDQYJKoZIhvcNAQELBQADggEBADPokNDAwyMFVgxTODm3cWMjKZqA  "
    L"+FMUWbX0nU2Y73MCDVTj0w90I4ArPIP8DMAJy2Bmz1a24WyI2p7+thkQGV9etIIK  "
    L"wnLperYZ5uOlP7TzxlrFyaNXT7+CtEnoWxvqtgEYo1golc0QwsRaoosfcSSHWn0B  "
    L"33oBoe6nH6ScUnLsn0hUaH0UHSnfjmV6N0V+/ZY5ohjMwRV3JviOZxZyZbridzd2  "
    L"JXup3Ox2k4GQghvtGGNFdkF0oLfOTzbGs30jAR6HlKyNWuFioSLuYZPYbcTjONuk  "
    L"KKTKVaP+jZJ1T0HOrVg0629e9tMT15Ugzi7W1SDtoeAz/E+eGdsR+ba/IQYxggFf  "
    L"MIIBWwIBATA0MCAxHjAcBgNVBAMMFUxpYmVyTlQgUkRQIFNpZ24gVGVzdAIQGZCm  "
    L"NqDPSItGP9ob/pe/ATANBglghkgBZQMEAgEFADANBgkqhkiG9w0BAQEFAASCAQCB  "
    L"7f/bMoLd0+NwH7GhWs2Wm/lsEHkAHerl5VMa6JSlGTnYtEotYMVKvWRu6QquYZP5  "
    L"BiVG/o5UvnTMIbujpXvr0FKGTFF+cTGxYJP9SG1njQY83eLrpYX8MF1ApWsLI3Dk  "
    L"F/g2lcMTc1EHsnYiGxHqWEK+xPXHkpCAyYVcgECMWm2Aur+tUJYEL2SynnN0RXxu  "
    L"DDgUeYKc3OkSMlRrvw9wyvc8nRHZ+cbO58Uexh+/B8DmNhaZB2wvzakFYG+ahzAA  "
    L"DElyrJcDh05MY5RL2TuonEg5jyJkUf1/RSSWpCqQw4S78/lUbG2Wl3oehlc0u0SE  "
    L"vB0XfZaJyuDBz+8Dxm8L  "
    L"\r\r\n";

const char RdpClientTestSigner[] =
    "MIIDEDCCAfigAwIBAgIQGZCmNqDPSItGP9ob/pe/ATANBgkqhkiG9w0BAQsFADAgMR4wHAYDVQQDDBVMaWJlck5UIFJEUCBTaWdu"
    "IFRlc3QwHhcNMjYxMjIxMDcyMTU0WhcNMjcxMjIxMDc0MTU0WjAgMR4wHAYDVQQDDBVMaWJlck5UIFJEUCBTaWduIFRlc3QwggEi"
    "MA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDeCWBnqk34besgw5MxvH2cZZh8fFS71FPL8AcUTnv2RE4zBK2KHWQG8dQARs/H"
    "E+8aa9cbI99pzteCOQtPVQg0ZEJr4V81jew2MbjH/vzL5DF9KSwyHsqf6rwdckV2tFQxJt3BJzZaTQuXyj5lLOdrx5yApYTRAjUt"
    "IJsZoqHN26p+OLDF8WDCphCXPnFf9P3bq9J/Fm/44KzGS2A056eH5vC1DtwU+buGSgzV5rJTkpqhE+6aRdYQRUJY0RkLMYNF8sQX"
    "pWAaEFcb3oPK6GHu/dmZi/E9/qN/Mx8fzsaNtUH2bO7TBxF0R4Nwz6kijjdUYRhuadCav79eS/pwi7c5AgMBAAGjRjBEMA4GA1Ud"
    "DwEB/wQEAwIHgDATBgNVHSUEDDAKBggrBgEFBQcDAzAdBgNVHQ4EFgQUtX5+I08SpP8T6IVu+uzeGia51PgwDQYJKoZIhvcNAQEL"
    "BQADggEBADPokNDAwyMFVgxTODm3cWMjKZqA+FMUWbX0nU2Y73MCDVTj0w90I4ArPIP8DMAJy2Bmz1a24WyI2p7+thkQGV9etIIK"
    "wnLperYZ5uOlP7TzxlrFyaNXT7+CtEnoWxvqtgEYo1golc0QwsRaoosfcSSHWn0B33oBoe6nH6ScUnLsn0hUaH0UHSnfjmV6N0V+"
    "/ZY5ohjMwRV3JviOZxZyZbridzd2JXup3Ox2k4GQghvtGGNFdkF0oLfOTzbGs30jAR6HlKyNWuFioSLuYZPYbcTjONukKKTKVaP+"
    "jZJ1T0HOrVg0629e9tMT15Ugzi7W1SDtoeAz/E+eGdsR+ba/IQY=";

static HCERTSTORE Trusted;
static HCERTSTORE Untrusted;
static FILETIME Now;

static RDPCLIENT_SIGNATURE Verify(const WCHAR *text, BOOL utf16, HCERTSTORE roots, WCHAR *subject, DWORD count)
{
    PCCERT_CONTEXT signer = (PCCERT_CONTEXT)1;
    RDPCLIENT_SIGNATURE result;
    size_t length = wcslen(text);
    BYTE *data = malloc((length + 1) * 3 + 2);

    subject[0] = L'\0';
    if (!data)
        return RdpClientUnsigned;
    if (utf16)
    {
        data[0] = 0xFF;
        data[1] = 0xFE;
        memcpy(data + 2, text, length * sizeof(WCHAR));
        result = RdpClientFileSignature(data, 2 + length * sizeof(WCHAR), roots, &Now, &signer);
    }
    else
    {
        int size = WideCharToMultiByte(CP_UTF8, 0, text, (int)length, (char *)data, (int)((length + 1) * 3), NULL, NULL);
        result = RdpClientFileSignature(data, (size_t)size, roots, &Now, &signer);
    }
    ok((result == RdpClientSigned) == (signer != NULL), "Result %d with signer %p\n", result, signer);
    if (signer)
    {
        CertGetNameStringW(signer, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, subject, count);
        CertFreeCertificateContext(signer);
    }
    free(data);
    return result;
}

static WCHAR *Replace(const WCHAR *text, const WCHAR *from, const WCHAR *to)
{
    const WCHAR *at = wcsstr(text, from);
    size_t length = wcslen(text) - wcslen(from) + wcslen(to);
    WCHAR *result = malloc((length + 1) * sizeof(WCHAR));

    ok(at != NULL, "%ls is not in the file\n", from);
    if (!at || !result)
    {
        free(result);
        return NULL;
    }
    memcpy(result, text, (at - text) * sizeof(WCHAR));
    wcscpy(result + (at - text), to);
    wcscat(result, at + wcslen(from));
    return result;
}

static WCHAR *RemoveLine(const WCHAR *text, const WCHAR *prefix)
{
    const WCHAR *at = wcsstr(text, prefix);
    const WCHAR *end = at ? wcsstr(at, L"\r\r\n") : NULL;
    WCHAR *line, *result;

    ok(end != NULL, "%ls is not in the file\n", prefix);
    if (!end)
        return NULL;
    line = malloc((end - at + 4) * sizeof(WCHAR));
    if (!line)
        return NULL;
    memcpy(line, at, (end - at + 3) * sizeof(WCHAR));
    line[end - at + 3] = L'\0';
    result = Replace(text, line, L"");
    free(line);
    return result;
}

static void Expect(WCHAR *text, HCERTSTORE roots, RDPCLIENT_SIGNATURE expected, const char *what)
{
    WCHAR subject[128];
    RDPCLIENT_SIGNATURE result;

    if (!text)
        return;
    result = Verify(text, TRUE, roots, subject, ARRAYSIZE(subject));
    ok(result == expected, "%s: result %d, expected %d\n", what, result, expected);
    if (expected == RdpClientSigned)
        ok(!wcscmp(subject, L"LiberNT RDP Sign Test"), "%s: the signer is %ls\n", what, subject);
    free(text);
}

static WCHAR *AddLine(const WCHAR *text, const WCHAR *line)
{
    WCHAR buffer[128];
    swprintf(buffer, ARRAYSIZE(buffer), L"redirectclipboard:i:1\r\r\n%ls\r\r\n", line);
    return Replace(text, L"redirectclipboard:i:1\r\r\n", buffer);
}

static BOOL OpenStores(void)
{
    BYTE certificate[1024];
    DWORD size = sizeof(certificate);
    SYSTEMTIME time = { 2027, 1, 0, 1 };

    Trusted = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    Untrusted = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    ok(Trusted && Untrusted, "CertOpenStore failed: %lu\n", GetLastError());
    ok(CryptStringToBinaryA(RdpClientTestSigner, 0, CRYPT_STRING_BASE64, certificate, &size, NULL, NULL),
       "CryptStringToBinaryA failed: %lu\n", GetLastError());
    ok(Trusted && CertAddEncodedCertificateToStore(Trusted, X509_ASN_ENCODING, certificate, size, CERT_STORE_ADD_NEW, NULL),
       "CertAddEncodedCertificateToStore failed: %lu\n", GetLastError());
    ok(SystemTimeToFileTime(&time, &Now), "SystemTimeToFileTime failed: %lu\n", GetLastError());
    return Trusted && Untrusted;
}

START_TEST(ClientSignature)
{
    WCHAR *text;

    if (!OpenStores())
        return;

    Expect(_wcsdup(Signed), Trusted, RdpClientSigned, "rdpsign file, trusted signer");
    Expect(_wcsdup(Signed), Untrusted, RdpClientUnsigned, "rdpsign file, untrusted signer");
    text = _wcsdup(Signed);
    if (text)
    {
        WCHAR subject[128];
        ok(Verify(text, FALSE, Trusted, subject, ARRAYSIZE(subject)) == RdpClientSigned, "The UTF-8 copy is not signed\n");
        free(text);
    }
    Expect(_wcsdup(L"full address:s:host\r\nredirectprinters:i:1\r\nredirectdrives:i:1\r\n"), Trusted, RdpClientUnsigned,
           "file without signature");

    Expect(Replace(Signed, L"username:s:rdpnla", L"username:s:other"), Trusted, RdpClientSigned, "unsigned key changed");
    Expect(AddLine(Signed, L"camerastoredirect:s:*"), Trusted, RdpClientSigned, "unsigned key added");
    Expect(Replace(Signed, L"redirectprinters:i:1", L"redirectprinters:i:0"), Trusted, RdpClientUnsigned, "signed key changed");
    Expect(Replace(Signed, L"full address:s:192.168.0.50:13390", L"full address:s:192.168.0.51:13390"), Trusted,
           RdpClientUnsigned, "address changed");
    Expect(Replace(Signed, L"signature:s:AQABAAEAAACz", L"signature:s:AQABAAIAAACz"), Trusted, RdpClientUnsigned,
           "signature version changed");
    Expect(Replace(Signed, L"AQABAAEAAACzBAAAMIIErwYJ", L"AQABAAEAAACzBAAAMIIErwYK"), Trusted, RdpClientUnsigned,
           "signature damaged");
    Expect(AddLine(Signed, L"redirectprinters:i:0"), Trusted, RdpClientUnsigned, "signed key repeated with another value");

    Expect(AddLine(Signed, L"redirectdrives:i:1"), Trusted, RdpClientCorruptFile, "secure key outside the scope");
    Expect(Replace(Signed, L"Prompt For Credentials,", L""), Trusted, RdpClientCorruptFile, "secure key taken out of the scope");
    Expect(RemoveLine(Signed, L"prompt for credentials:i:1"), Trusted, RdpClientCorruptFile, "scope key missing");
    Expect(Replace(Signed, L",RedirectClipboard\r", L",RedirectClipboard,RedirectDrives\r"), Trusted, RdpClientCorruptFile,
           "scope names a key the file lacks");
    text = Replace(Signed, L"redirectprinters:i:1", L"redirectprinters:i:0");
    if (text)
    {
        Expect(AddLine(text, L"redirectdrives:i:1"), Trusted, RdpClientCorruptFile, "changed and secure key outside the scope");
        free(text);
    }

    text = RemoveLine(Signed, L"signature:s:");
    if (text)
    {
        Expect(AddLine(text, L"redirectdrives:i:1"), Trusted, RdpClientUnsigned, "scope without signature");
        free(text);
    }
    text = RemoveLine(Signed, L"signscope:s:");
    if (text)
    {
        Expect(_wcsdup(text), Trusted, RdpClientUnsigned, "signature without scope");
        Expect(AddLine(text, L"redirectdrives:i:1"), Trusted, RdpClientUnsigned, "signature without scope, secure key added");
        free(text);
    }

    CertCloseStore(Trusted, 0);
    CertCloseStore(Untrusted, 0);
}
