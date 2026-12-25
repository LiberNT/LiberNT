/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the known encryption algorithms
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define CRYPT_OID_INFO_HAS_EXTRA_FIELDS
#include <apitest.h>
#include <wincrypt.h>

static const struct
{
    const char *Oid;
    const WCHAR *Name;
    ALG_ID Algorithm;
    DWORD Bits;
    const WCHAR *CngName;
} Ciphers[] =
{
    { szOID_OIWSEC_desCBC, L"des", CALG_DES, 0, L"DES" },
    { szOID_RSA_DES_EDE3_CBC, L"3des", CALG_3DES, 0, L"3DES" },
    { szOID_RSA_RC2CBC, L"rc2", CALG_RC2, 0, L"RC2" },
    { szOID_RSA_RC4, L"rc4", CALG_RC4, 0, L"RC4" },
    { szOID_RSA_SMIMEalgCMS3DESwrap, L"CMS3DESwrap", CALG_3DES, 0, L"3DES" },
    { szOID_RSA_SMIMEalgCMSRC2wrap, L"CMSRC2wrap", CALG_RC2, 0, L"RC2" },
    { szOID_NIST_AES128_CBC, L"aes128", CALG_OID_INFO_CNG_ONLY, 128, L"AES" },
    { szOID_NIST_AES192_CBC, L"aes192", CALG_OID_INFO_CNG_ONLY, 192, L"AES" },
    { szOID_NIST_AES256_CBC, L"aes256", CALG_OID_INFO_CNG_ONLY, 256, L"AES" },
    { szOID_NIST_AES128_WRAP, L"aes128wrap", CALG_OID_INFO_CNG_ONLY, 128, L"AES" },
    { szOID_NIST_AES192_WRAP, L"aes192wrap", CALG_OID_INFO_CNG_ONLY, 192, L"AES" },
    { szOID_NIST_AES256_WRAP, L"aes256wrap", CALG_OID_INFO_CNG_ONLY, 256, L"AES" }
};

static
BOOL
WINAPI
CountInfo(PCCRYPT_OID_INFO Info, void *Context)
{
    ++*(ULONG *)Context;
    return TRUE;
}

START_TEST(EncryptionOids)
{
    PCCRYPT_OID_INFO Info, ByName;
    ULONG i, Count = 0;

    ok(CryptEnumOIDInfo(CRYPT_ENCRYPT_ALG_OID_GROUP_ID, 0, &Count, CountInfo), "enumeration failed\n");
    ok(Count == ARRAYSIZE(Ciphers), "%lu algorithms\n", Count);
    for (i = 0; i < ARRAYSIZE(Ciphers); i++)
    {
        winetest_push_context("%ls", Ciphers[i].Name);
        Info = CryptFindOIDInfo(CRYPT_OID_INFO_OID_KEY, (void *)Ciphers[i].Oid, CRYPT_ENCRYPT_ALG_OID_GROUP_ID);
        ByName = CryptFindOIDInfo(CRYPT_OID_INFO_NAME_KEY, (void *)Ciphers[i].Name, CRYPT_ENCRYPT_ALG_OID_GROUP_ID);
        ok(Info != NULL, "not found\n");
        ok(ByName != NULL, "not found by name\n");
        if (Info && ByName)
        {
            ok(!wcscmp(Info->pwszName, Ciphers[i].Name), "name %ls\n", Info->pwszName);
            ok(!strcmp(ByName->pszOID, Ciphers[i].Oid), "identifier %s\n", ByName->pszOID);
            ok(Info->Algid == Ciphers[i].Algorithm, "algorithm %x\n", Info->Algid);
            ok(Info->ExtraInfo.cbData == (Ciphers[i].Bits ? sizeof(DWORD) : 0), "%lu extra bytes\n",
               Info->ExtraInfo.cbData);
            if (Ciphers[i].Bits && Info->ExtraInfo.cbData == sizeof(DWORD))
                ok(*(DWORD *)Info->ExtraInfo.pbData == Ciphers[i].Bits, "%lu bits\n",
                   *(DWORD *)Info->ExtraInfo.pbData);
            ok(Info->pwszCNGAlgid && !wcscmp(Info->pwszCNGAlgid, Ciphers[i].CngName), "CNG name %ls\n",
               Info->pwszCNGAlgid ? Info->pwszCNGAlgid : L"(null)");
        }
        winetest_pop_context();
    }
}
