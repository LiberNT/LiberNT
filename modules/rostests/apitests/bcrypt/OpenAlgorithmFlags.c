/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the status BCryptOpenAlgorithmProvider returns for each flag of each algorithm
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <bcrypt.h>
#include <ntstatus.h>

static const ULONG Flags[] =
{
    0x00000001, 0x00000002, 0x00000004, 0x00000008, 0x00000010, 0x00000020, 0x00000040, 0x00000080,
    0x00000100, 0x00000200, 0x00000400, 0x00000800, 0x00001000, 0x00002000, 0x00004000, 0x00008000,
    0x00010000, 0x00020000, 0x00040000, 0x00080000, 0x00100000, 0x00200000, 0x00400000, 0x00800000,
    0x01000000, 0x02000000, 0x04000000, 0x08000000, 0x10000000, 0x20000000, 0x40000000, 0x80000000,
    0x00000000, 0x00000028, 0x00000048, 0x00000060, 0x00000068, 0x0000000c, 0x00000009, 0xffffffff,
};

/* One result per entry of Flags: S success, I invalid parameter, U not supported, F not found, - not checked */
static const struct
{
    PCWSTR Algorithm;
    PCSTR Results;
} Cases[] =
{
    { L"3DES", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"CHACHA20_POLY1305", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"AES", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"AES-GMAC", "IIUUIS-IIIIIIIIIIIIIIIIIIIIIIIIISUU-UUII" },
    { L"RC4", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"DES", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"DESX", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"3DES_112", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"RC2", "IIISII-IIIIIIIIIIIIIIIIIIIIIIIIISI-IIIII" },
    { L"SHA256", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS----II" },
    { L"SHA384", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS----II" },
    { L"SHA512", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS---UII" },
    { L"SHA1", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS----II" },
    { L"MD5", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS---UII" },
    { L"MD4", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS---UII" },
    { L"MD2", "IIUSIS-IIIIIIIIIIIIIIIIIIIIIIIIISS---UII" },
    { L"RSA", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"DH", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDH", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDH_P256", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDH_P384", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDH_P521", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"RSA_SIGN", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDSA", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDSA_P256", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDSA_P384", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"ECDSA_P521", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"DSA", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"RNG", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"PBKDF2", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIISIIIIIII" },
    { L"NOSUCH", "IFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFII" },
    { L"", "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII" },
};

static
NTSTATUS
StatusFromCode(
    _In_ CHAR Code)
{
    switch (Code)
    {
        case 'S': return STATUS_SUCCESS;
        case 'I': return STATUS_INVALID_PARAMETER;
        case 'U': return STATUS_NOT_SUPPORTED;
        default: return STATUS_NOT_FOUND;
    }
}

static
VOID
CheckOpen_(
    _In_ INT Line,
    _In_opt_ PCWSTR Algorithm,
    _In_opt_ PCWSTR Implementation,
    _In_ ULONG OpenFlags,
    _In_ NTSTATUS Expected)
{
    BCRYPT_ALG_HANDLE Handle = (BCRYPT_ALG_HANDLE)(ULONG_PTR)0xdeadbeef;
    NTSTATUS Status;

    Status = BCryptOpenAlgorithmProvider(&Handle, Algorithm, Implementation, OpenFlags);
    ok_(__FILE__, Line)(Status == Expected, "%s, %s, flags 0x%lx: status 0x%08lx, expected 0x%08lx\n", wine_dbgstr_w(Algorithm),
                        wine_dbgstr_w(Implementation), OpenFlags, Status, Expected);
    if (Status == STATUS_SUCCESS)
    {
        ok_(__FILE__, Line)(Handle != NULL && Handle != (BCRYPT_ALG_HANDLE)(ULONG_PTR)0xdeadbeef, "%s, flags 0x%lx: no handle\n",
                            wine_dbgstr_w(Algorithm), OpenFlags);
        Status = BCryptCloseAlgorithmProvider(Handle, 0);
        ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "BCryptCloseAlgorithmProvider returned 0x%08lx\n", Status);
    }
    else
        ok_(__FILE__, Line)(Handle == (BCRYPT_ALG_HANDLE)(ULONG_PTR)0xdeadbeef, "%s, flags 0x%lx: handle written\n",
                            wine_dbgstr_w(Algorithm), OpenFlags);
}
#define CheckOpen(Algorithm, Implementation, OpenFlags, Expected) CheckOpen_(__LINE__, Algorithm, Implementation, OpenFlags, Expected)

START_TEST(OpenAlgorithmFlags)
{
    NTSTATUS Status;
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        ok(strlen(Cases[i].Results) == ARRAYSIZE(Flags), "%s has %lu results\n", wine_dbgstr_w(Cases[i].Algorithm),
           (ULONG)strlen(Cases[i].Results));
        for (j = 0; j < ARRAYSIZE(Flags) && Cases[i].Results[j]; j++)
        {
            if (Cases[i].Results[j] != '-')
                CheckOpen(Cases[i].Algorithm, NULL, Flags[j], StatusFromCode(Cases[i].Results[j]));
        }
    }

    CheckOpen(BCRYPT_SHA256_ALGORITHM, MS_PRIMITIVE_PROVIDER, 0, STATUS_SUCCESS);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, MS_PRIMITIVE_PROVIDER, BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_SUCCESS);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, MS_PRIMITIVE_PROVIDER, BCRYPT_CAPI_AES_FLAG, STATUS_INVALID_PARAMETER);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, L"", 0, STATUS_SUCCESS);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, L"", BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_SUCCESS);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, L"", BCRYPT_CAPI_AES_FLAG, STATUS_INVALID_PARAMETER);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, L"bogus", 0, STATUS_NOT_FOUND);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, L"bogus", BCRYPT_PROV_DISPATCH, STATUS_INVALID_PARAMETER);
    CheckOpen(BCRYPT_SHA256_ALGORITHM, L"bogus", BCRYPT_CAPI_AES_FLAG, STATUS_NOT_FOUND);
    CheckOpen(BCRYPT_RNG_ALGORITHM, L"bogus", BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_NOT_FOUND);
    CheckOpen(L"NOSUCH", MS_PRIMITIVE_PROVIDER, BCRYPT_ALG_HANDLE_HMAC_FLAG, STATUS_NOT_FOUND);
    CheckOpen(L"", L"bogus", 0, STATUS_INVALID_PARAMETER);
    CheckOpen(NULL, NULL, 0, STATUS_INVALID_PARAMETER);
    CheckOpen(NULL, NULL, BCRYPT_PROV_DISPATCH, STATUS_INVALID_PARAMETER);

    Status = BCryptOpenAlgorithmProvider(NULL, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "status 0x%08lx\n", Status);
    Status = BCryptOpenAlgorithmProvider(NULL, L"NOSUCH", NULL, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "status 0x%08lx\n", Status);
}
