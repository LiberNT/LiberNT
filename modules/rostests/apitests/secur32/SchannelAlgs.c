/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the algorithms an Schannel credential reports as supported
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>

static const ALG_ID Tls12Algs[] =
{
    CALG_AES_128, CALG_AES_256, CALG_RC4, CALG_3DES, CALG_DES, CALG_MD5, CALG_SHA1,
    CALG_SHA_256, CALG_SHA_384, CALG_SHA_512,
    CALG_RSA_SIGN, CALG_DH_EPHEM, CALG_ECDH_EPHEM, CALG_DSS_SIGN, CALG_ECDSA,
};

static const ALG_ID Tls10Algs[] =
{
    CALG_AES_128, CALG_AES_256, CALG_RC4, CALG_3DES, CALG_DES, CALG_MD5, CALG_SHA1,
    CALG_RSA_SIGN, CALG_DH_EPHEM, CALG_ECDH_EPHEM, CALG_DSS_SIGN, CALG_ECDSA,
};

static void
TestAlgs(
    _In_ DWORD Protocols,
    _In_reads_(Count) const ALG_ID *Expected,
    _In_ DWORD Count)
{
    SecPkgCred_SupportedAlgs Algs;
    SCHANNEL_CRED Cred;
    CredHandle Handle;
    SECURITY_STATUS Status;
    DWORD i;

    ZeroMemory(&Cred, sizeof(Cred));
    Cred.dwVersion = SCHANNEL_CRED_VERSION;
    Cred.grbitEnabledProtocols = Protocols;
    Status = AcquireCredentialsHandleA(NULL, (SEC_CHAR *)UNISP_NAME_A, SECPKG_CRED_OUTBOUND, NULL,
                                       Protocols ? &Cred : NULL, NULL, NULL, &Handle, NULL);
    if (Protocols && Status == SEC_E_ALGORITHM_MISMATCH)
    {
        skip("protocols %#lx are not enabled\n", Protocols);
        return;
    }
    ok(Status == SEC_E_OK, "protocols %#lx: AcquireCredentialsHandle %#lx\n", Protocols, Status);
    if (Status != SEC_E_OK)
        return;

    Status = QueryCredentialsAttributesA(&Handle, SECPKG_ATTR_SUPPORTED_ALGS, &Algs);
    ok(Status == SEC_E_OK, "protocols %#lx: supported algorithms %#lx\n", Protocols, Status);
    if (Status == SEC_E_OK)
    {
        ok(Algs.cSupportedAlgs == Count, "protocols %#lx: %lu algorithms\n", Protocols, Algs.cSupportedAlgs);
        for (i = 0; i < Algs.cSupportedAlgs && i < Count; i++)
            ok(Algs.palgSupportedAlgs[i] == Expected[i], "protocols %#lx: algorithm %lu is %#x, expected %#x\n",
               Protocols, i, Algs.palgSupportedAlgs[i], Expected[i]);
        FreeContextBuffer(Algs.palgSupportedAlgs);
    }
    Status = QueryCredentialsAttributesA(&Handle, SECPKG_ATTR_SUPPORTED_ALGS, NULL);
    ok(Status == SEC_E_INTERNAL_ERROR, "protocols %#lx: NULL buffer %#lx\n", Protocols, Status);
    FreeCredentialsHandle(&Handle);
}

START_TEST(SchannelAlgs)
{
    TestAlgs(0, Tls12Algs, ARRAYSIZE(Tls12Algs));
    TestAlgs(SP_PROT_TLS1_2_CLIENT, Tls12Algs, ARRAYSIZE(Tls12Algs));
    TestAlgs(SP_PROT_TLS1_0_CLIENT, Tls10Algs, ARRAYSIZE(Tls10Algs));
    TestAlgs(SP_PROT_TLS1_1_CLIENT, Tls10Algs, ARRAYSIZE(Tls10Algs));
}
