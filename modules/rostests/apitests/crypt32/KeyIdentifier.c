/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the key identifier of certificates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include "KeyIdentifierData.h"

START_TEST(KeyIdentifier)
{
    ULONG i, Pass;

    for (i = 0; i < RTL_NUMBER_OF(KeyIdentifiers); i++)
    {
        PCCERT_CONTEXT Context;

        winetest_push_context("%s", KeyIdentifiers[i].Name);
        Context = CertCreateCertificateContext(X509_ASN_ENCODING, (const BYTE *)KeyIdentifiers[i].Certificate, KeyIdentifiers[i].Size);
        ok(Context != NULL, "CertCreateCertificateContext failed: %lx\n", GetLastError());
        for (Pass = 0; Context && Pass < 2; Pass++)
        {
            DWORD Size = 0, Expected = KeyIdentifiers[i].IdentifierSize;
            BYTE Data[64];
            BOOL Ret;

            SetLastError(0xdeadbeef);
            Ret = CertGetCertificateContextProperty(Context, CERT_KEY_IDENTIFIER_PROP_ID, NULL, &Size);
            ok_int(Ret, Expected != 0);
            ok_int(Size, Expected);
            if (!Expected)
                ok_err(ERROR_INVALID_DATA);

            Size = sizeof(Data);
            FillMemory(Data, sizeof(Data), 0xCC);
            SetLastError(0xdeadbeef);
            Ret = CertGetCertificateContextProperty(Context, CERT_KEY_IDENTIFIER_PROP_ID, Data, &Size);
            ok_int(Ret, Expected != 0);
            if (Expected)
            {
                ok_int(Size, Expected);
                ok(!memcmp(Data, KeyIdentifiers[i].Identifier, Expected), "Wrong identifier\n");
            }
            else
            {
                ok_err(ERROR_INVALID_DATA);
                ok(Data[0] == 0xCC, "The buffer was changed\n");
            }
        }
        CertFreeCertificateContext(Context);
        winetest_pop_context();
    }
}
