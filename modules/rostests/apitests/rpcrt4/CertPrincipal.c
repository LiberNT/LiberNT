/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test RpcCertGeneratePrincipalNameA/W
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <rpc.h>

typedef RPC_STATUS (RPC_ENTRY *PFN_PRINCIPAL_W)(PCCERT_CONTEXT, DWORD, RPC_WSTR *);
typedef RPC_STATUS (RPC_ENTRY *PFN_PRINCIPAL_A)(PCCERT_CONTEXT, DWORD, RPC_CSTR *);
typedef PCCERT_CONTEXT (WINAPI *PFN_SELF_SIGN)(HCRYPTPROV_OR_NCRYPT_KEY_HANDLE, PCERT_NAME_BLOB, DWORD, PCRYPT_KEY_PROV_INFO,
                                               PCRYPT_ALGORITHM_IDENTIFIER, PSYSTEMTIME, PSYSTEMTIME, PCERT_EXTENSIONS);
typedef BOOL (WINAPI *PFN_STR_TO_NAME)(DWORD, LPCWSTR, DWORD, void *, BYTE *, DWORD *, LPCWSTR *);
typedef BOOL (WINAPI *PFN_FREE_CERT)(PCCERT_CONTEXT);

static const struct
{
    PCWSTR Subject;
    PCWSTR Standard;
    PCWSTR Full;
    PCSTR StandardA;
} Cases[] =
{
    { L"CN=LiberNT Probe, O=LiberNT Org, C=FR", L"msstd:LiberNT Probe", L"fullsic:\\<CN=LiberNT Probe, O=LiberNT Org, C=FR>", "msstd:LiberNT Probe" },
    { L"CN=Only", L"msstd:Only", L"fullsic:\\<CN=Only>", "msstd:Only" },
    { L"E=a@b.c, CN=Mail, OU=Unit", L"msstd:a@b.c", L"fullsic:\\<E=a@b.c, CN=Mail, OU=Unit>", "msstd:a@b.c" },
};

START_TEST(CertPrincipal)
{
    HMODULE Rpcrt4 = GetModuleHandleW(L"rpcrt4.dll");
    HMODULE Crypt32 = LoadLibraryW(L"crypt32.dll");
    PFN_PRINCIPAL_W PrincipalW = (PFN_PRINCIPAL_W)GetProcAddress(Rpcrt4, "RpcCertGeneratePrincipalNameW");
    PFN_PRINCIPAL_A PrincipalA = (PFN_PRINCIPAL_A)GetProcAddress(Rpcrt4, "RpcCertGeneratePrincipalNameA");
    PFN_SELF_SIGN SelfSign = Crypt32 ? (PFN_SELF_SIGN)GetProcAddress(Crypt32, "CertCreateSelfSignCertificate") : NULL;
    PFN_STR_TO_NAME StrToName = Crypt32 ? (PFN_STR_TO_NAME)GetProcAddress(Crypt32, "CertStrToNameW") : NULL;
    PFN_FREE_CERT FreeCert = Crypt32 ? (PFN_FREE_CERT)GetProcAddress(Crypt32, "CertFreeCertificateContext") : NULL;
    static const DWORD Flags[] = { 0, RPC_C_FULL_CERT_CHAIN, 2, RPC_C_FULL_CERT_CHAIN | 2, 0x10 };
    CERT_NAME_BLOB Name;
    PCCERT_CONTEXT Certificate;
    BYTE Encoded[512];
    DWORD Size, Index, FlagIndex;
    RPC_WSTR Wide;
    RPC_CSTR Narrow;
    RPC_STATUS Status;

    ok(PrincipalW != NULL && PrincipalA != NULL, "rpcrt4 does not export RpcCertGeneratePrincipalNameA/W\n");
    if (!PrincipalW || !PrincipalA || !SelfSign || !StrToName || !FreeCert)
        return;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Size = sizeof(Encoded);
        if (!StrToName(X509_ASN_ENCODING, Cases[Index].Subject, CERT_X500_NAME_STR, NULL, Encoded, &Size, NULL))
        {
            skip("CertStrToNameW(%ls) failed: %lu\n", Cases[Index].Subject, GetLastError());
            continue;
        }
        Name.cbData = Size;
        Name.pbData = Encoded;
        Certificate = SelfSign(0, &Name, 0, NULL, NULL, NULL, NULL, NULL);
        if (!Certificate)
        {
            skip("CertCreateSelfSignCertificate failed: %lu\n", GetLastError());
            continue;
        }

        for (FlagIndex = 0; FlagIndex < ARRAYSIZE(Flags); FlagIndex++)
        {
            PCWSTR Expected = (Flags[FlagIndex] & RPC_C_FULL_CERT_CHAIN) ? Cases[Index].Full : Cases[Index].Standard;

            Wide = (RPC_WSTR)0xdeadbeef;
            Status = PrincipalW(Certificate, Flags[FlagIndex], &Wide);
            ok(Status == RPC_S_OK, "%ls, flags %lx: %ld\n", Cases[Index].Subject, Flags[FlagIndex], Status);
            if (Status == RPC_S_OK)
            {
                ok(!lstrcmpW((PCWSTR)Wide, Expected), "%ls, flags %lx: %ls, expected %ls\n",
                   Cases[Index].Subject, Flags[FlagIndex], (PCWSTR)Wide, Expected);
                ok(RpcStringFreeW(&Wide) == RPC_S_OK && Wide == NULL, "RpcStringFreeW failed\n");
            }
        }

        Narrow = (RPC_CSTR)0xdeadbeef;
        Status = PrincipalA(Certificate, 0, &Narrow);
        ok(Status == RPC_S_OK, "%ls, ANSI: %ld\n", Cases[Index].Subject, Status);
        if (Status == RPC_S_OK)
        {
            ok(!lstrcmpA((PCSTR)Narrow, Cases[Index].StandardA), "%ls, ANSI: %s\n", Cases[Index].Subject, (PCSTR)Narrow);
            RpcStringFreeA(&Narrow);
        }
        FreeCert(Certificate);
    }
}
