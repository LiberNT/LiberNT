/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a key imported from a PFX file is stored with a usable key type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>

#define PASSWORD L"password"

static const char ExchangePfx[] =
    "MIIGIQIBAzCCBecGCSqGSIb3DQEHAaCCBdgEggXUMIIF0DCCAr8GCSqGSIb3DQEHBqCCArAwggKsAgEAMIICpQYJKoZIhvcNAQcB"
    "MBwGCiqGSIb3DQEMAQMwDgQI+xr2hZdKR9YCAggAgIICeDtKpXRt/E3wSrhxq6l38BVTFfILKERacpdeswhU29rrVt+2PYoKU8t3"
    "Qe8ILvwKGsZaSSD2K6h/18M1mNI4lQn34MheWIrOS9kaFYUfZRqDcNM/6ufDAap9ggWb0VeerrnVBXGC8Bs1MhWYxUHonfullUkY"
    "Gpt2fkiPsjJJFGFSz4FUsuDiF8j9CNXl30Ba85lhipbxsk2LWMoQWYMoxBhhWouT3NUbJh4WuNs7A+tmJJodBKJSLtH9AFngOoVm"
    "/CdhI+oAzlx7fJQfM7pf+SzUjdhtgyUNUzd2PL4daoRYpm4WO4mk6zuF3M8+2mEy7uGzQts6tQOOiUxSjT5bgz96RM+ShsCRfbbt"
    "Lz448fxrVCTca/yvLGfuys86hFB3tw7yg9EOpbB5/f+ylh13M2DATb6T2IxaP6DqyKScDi5savO1P2pUtyAzme+kFTppJC4f7yor"
    "2+G1q2nddmnGVRgtvuUnjl4MbUnBfW2dAvxCcoPp/jLZCcChX0lFBpLk7lY8TIWwWuHKKhC24VqG+UajWX8pS15WlEN9X4Y1u0jp"
    "4o3zcRIqNzq2gTyvB9W7simU2BiNgYLnq+AWeRGf2KctI2zzqbkfD1ETEqulcZZQ0jDkG9tuz+4ZljGQ/wn4LxIw4UIMOv0wschH"
    "bF47nEW0EB3swG/b7eHhMjZiYC8sL6JRw6w8V7z/lsSdczZb8H6C0Q7KYduEG0C7dLLKBHszGHI8BmxA40wj/FI20OvZlZQpy8EZ"
    "+EQDNRGFEhVNRsKy5V5/nKyEGPKTBo9L7Mp+aPo4IpLHO4UYk5lof7Wwb82Z+JrtndrXPpACH1fodSmjMp/Ijf65MIIDCQYJKoZI"
    "hvcNAQcBoIIC+gSCAvYwggLyMIIC7gYLKoZIhvcNAQwKAQKgggK2MIICsjAcBgoqhkiG9w0BDAEDMA4ECJWf8JFhegTHAgIIAASC"
    "ApBNQ8ccYnLo1BqeHsp08wWoqGhrz2Uluq3UBIARXKp5bpDzk70tPBOXRzhhZMKFzYqfobOWJOrA1ElYkuq08QXgj3jAR0/hvGTY"
    "xdXhBFxvYbFn3jaboGmiFsxeI6ivJ+uH1tEkgWBE/BXsFPWmO4r6gOcsc7RsqxMGHzZdh6uVvE20nxddyaXvKUckQc2j0CITQg9e"
    "EV0bkVzTsO8tJR3bjKpsqMtMJ46duz8CRcU2RoBtlxuZDcgZ2gJHg4fNmBLrNeirhACatIqFa/bw8vjDu5Z2kllZmRe/2BXvlGSV"
    "7OnP5fjkb4Bn8JRsMVl+BKyHN5CIHgzdufmqxUgUvb4l9kpLIbZ+6uLlJWMfVwf7corfSL3HaxS6BfyPfBYq3ra9DioX5f0Ep0mK"
    "hqXRKjvuMme/Q5/T8mUAy12ZywGk8Ok00IQ3W2EVY779CP0MKVaPzOcZENyKw6CzXcYEfdkFRMCueDkhmmCmt0cF/9vrRUw0SLNO"
    "sh+MwRcyb2kVH1WQQ5l93U+JgZSjKSY/OXRgxh5MYFAFzLJXLV8woHPUPd6+J3pGDo2Dku+WHN4n5mThLfH0FGZ9BoVVCDruskyP"
    "b4utzSYR/Nd76XRmFGR84RFIk0O/rR4J8v1kuC1qEtAxhpzUtNzulTRXdaHBRaPxIVNZk8z6DiSzB4UQcWCkx/hRXMMYA+7YhVTa"
    "MMkQSGIfxHPajyZUbqNDYqLRf4dgpuUG4H+mnZ7nWCuZCzU5ggT6ecW4PVQ0hPrn3qnIO8eeSs+eM0IX5xaSJsheqUaYJ3a6jFzO"
    "QrLdu6UlE60YrJ/kjhKxvbks38PLEQkBILQM0HhNohxOxY2vE7X3sRHaNwWNK1R32CgjZYSbd3KURDElMCMGCSqGSIb3DQEJFTEW"
    "BBRjOg/NyoDMG0Y7R/WdBgzgnsfcNjAxMCEwCQYFKw4DAhoFAAQUdDC8fVhhjMKzgUuk8sS1q0OyL4sECJaCMJRcVqrnAgIIAA==";

static const char SignaturePfx[] =
    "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";

static const char PlainPfx[] =
    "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";

static
VOID
CheckSign(HCRYPTPROV Provider, DWORD KeySpec)
{
    static const BYTE Data[] = "signed data";
    BYTE Signature[128];
    DWORD Size = sizeof(Signature);
    HCRYPTHASH Hash;
    BOOL Result;

    Result = CryptCreateHash(Provider, CALG_SHA1, 0, 0, &Hash);
    ok(Result, "CryptCreateHash failed with 0x%lx\n", GetLastError());
    if (!Result)
        return;
    ok(CryptHashData(Hash, Data, sizeof(Data), 0), "CryptHashData failed with 0x%lx\n", GetLastError());
    Result = CryptSignHashW(Hash, KeySpec, NULL, 0, Signature, &Size);
    ok(Result, "CryptSignHashW failed with 0x%lx\n", GetLastError());
    ok(Size == sizeof(Signature), "the signature has %lu bytes\n", Size);
    CryptDestroyHash(Hash);
}

static
VOID
CheckImport(CRYPT_DATA_BLOB *Pfx, DWORD Flags, DWORD Expected)
{
    BYTE Buffer[1024];
    PCRYPT_KEY_PROV_INFO Info = (PVOID)Buffer;
    HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key;
    PCCERT_CONTEXT Certificate;
    DWORD Size = sizeof(Buffer), KeySpec;
    HCERTSTORE Store;
    HCRYPTPROV Provider;
    BOOL Result, Free;

    winetest_push_context("key type %lu, flags 0x%lx", Expected, Flags);
    Store = PFXImportCertStore(Pfx, PASSWORD, Flags);
    ok(Store != NULL, "PFXImportCertStore failed with 0x%lx\n", GetLastError());
    Certificate = Store ? CertFindCertificateInStore(Store, X509_ASN_ENCODING, 0, CERT_FIND_ANY, NULL, NULL) : NULL;
    ok(Certificate != NULL, "no certificate\n");
    Result = Certificate && CertGetCertificateContextProperty(Certificate, CERT_KEY_PROV_INFO_PROP_ID, Info, &Size);
    ok(Result, "no key provider, error 0x%lx\n", GetLastError());
    if (Result)
    {
        ok(Info->dwKeySpec == Expected, "the key type is %lu\n", Info->dwKeySpec);
        KeySpec = 0xdeadbeef;
        Size = sizeof(KeySpec);
        Result = CertGetCertificateContextProperty(Certificate, CERT_KEY_SPEC_PROP_ID, &KeySpec, &Size);
        ok(Result && KeySpec == Expected, "the key type property is %lu, error 0x%lx\n", KeySpec, GetLastError());
        KeySpec = 0xdeadbeef;
        Key = 0;
        Free = FALSE;
        Result = CryptAcquireCertificatePrivateKey(Certificate, CRYPT_ACQUIRE_SILENT_FLAG, NULL, &Key, &KeySpec, &Free);
        ok(Result, "CryptAcquireCertificatePrivateKey failed with 0x%lx\n", GetLastError());
        ok(KeySpec == Expected, "the acquired key type is %lu\n", KeySpec);
        if (Result)
        {
            CheckSign(Key, KeySpec);
            if (Free)
                CryptReleaseContext(Key, 0);
        }
        CryptAcquireContextW(&Provider, Info->pwszContainerName, Info->pwszProvName, Info->dwProvType,
                             CRYPT_DELETEKEYSET | (Info->dwFlags & CRYPT_MACHINE_KEYSET));
    }
    if (Certificate)
        CertFreeCertificateContext(Certificate);
    if (Store)
        CertCloseStore(Store, 0);
    winetest_pop_context();
}

START_TEST(PfxKeySpec)
{
    static const struct
    {
        const char *Pfx;
        DWORD KeySpec;
    } Tests[] =
    {
        { ExchangePfx, AT_KEYEXCHANGE },
        { SignaturePfx, AT_SIGNATURE },
        { PlainPfx, AT_KEYEXCHANGE }
    };
    static const DWORD Flags[] = { 0, CRYPT_EXPORTABLE, CRYPT_USER_KEYSET };
    BYTE Buffer[2048];
    CRYPT_DATA_BLOB Pfx;
    ULONG i, j;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("file %lu", i);
        Pfx.pbData = Buffer;
        Pfx.cbData = sizeof(Buffer);
        Result = CryptStringToBinaryA(Tests[i].Pfx, 0, CRYPT_STRING_BASE64, Buffer, &Pfx.cbData, NULL, NULL);
        ok(Result, "CryptStringToBinaryA failed with 0x%lx\n", GetLastError());
        for (j = 0; Result && j < ARRAYSIZE(Flags); j++)
            CheckImport(&Pfx, Flags[j], Tests[i].KeySpec);
        winetest_pop_context();
    }
}
