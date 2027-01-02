/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     CryptoAPI numbers of the algorithms that the object identifier table marks as CNG only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <string.h>

static const struct
{
    ALG_ID AlgorithmId;
    PCSTR Hash;
    PCSTR RsaSignature;
} CapiHashIds[] =
{
    { CALG_SHA_256, szOID_NIST_sha256, szOID_RSA_SHA256RSA },
    { CALG_SHA_384, szOID_NIST_sha384, szOID_RSA_SHA384RSA },
    { CALG_SHA_512, szOID_NIST_sha512, szOID_RSA_SHA512RSA },
};

static inline ALG_ID
CapiAlgIdFromOid(PCSTR ObjectId)
{
    unsigned int i;

    if (!ObjectId)
        return 0;
    for (i = 0; i < sizeof(CapiHashIds) / sizeof(CapiHashIds[0]); i++)
    {
        if (!strcmp(ObjectId, CapiHashIds[i].Hash) || !strcmp(ObjectId, CapiHashIds[i].RsaSignature))
            return CapiHashIds[i].AlgorithmId;
    }
    return CertOIDToAlgId(ObjectId);
}

static inline PCSTR
CapiOidFromAlgId(ALG_ID AlgorithmId)
{
    unsigned int i;

    for (i = 0; i < sizeof(CapiHashIds) / sizeof(CapiHashIds[0]); i++)
    {
        if (AlgorithmId == CapiHashIds[i].AlgorithmId)
            return CapiHashIds[i].Hash;
    }
    return CertAlgIdToOID(AlgorithmId);
}
