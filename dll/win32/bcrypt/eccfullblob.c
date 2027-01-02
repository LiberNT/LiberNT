/*
 * PROJECT:     LiberNT Cryptography
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     ECC key blobs that carry the parameters of their curve
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "bcrypt.h"
#include "eccfullblob.h"

static ULONG
CurveSize(const SYMCRYPT_ECURVE_PARAMS *Curve)
{
    return Curve->cbFieldLength * 5 + Curve->cbSubgroupOrder + Curve->cbCofactor;
}

ULONG
EccFullBlobSize(const SYMCRYPT_ECURVE_PARAMS *Curve, BOOL Private)
{
    return sizeof(BCRYPT_ECCFULLKEY_BLOB) + CurveSize(Curve) + Curve->cbFieldLength * (Private ? 3 : 2);
}

VOID
EccWriteFullBlob(const SYMCRYPT_ECURVE_PARAMS *Curve, const BCRYPT_ECCKEY_BLOB *Key, ULONG KeySize, UCHAR *Output)
{
    BCRYPT_ECCFULLKEY_BLOB *Blob = (BCRYPT_ECCFULLKEY_BLOB *)Output;
    UCHAR *Position = (UCHAR *)(Blob + 1);

    assert(Key->cbKey == Curve->cbFieldLength);
    assert(KeySize >= sizeof(*Key));

    Blob->dwMagic = Key->dwMagic;
    Blob->dwVersion = 1;
    Blob->dwCurveType = (ECC_CURVE_TYPE_ENUM)Curve->type;
    Blob->dwCurveGenerationAlgId = BCRYPT_NO_CURVE_GENERATION_ALG_ID;
    Blob->cbFieldLength = Curve->cbFieldLength;
    Blob->cbSubgroupOrder = Curve->cbSubgroupOrder;
    Blob->cbCofactor = Curve->cbCofactor;
    Blob->cbSeed = 0;
    memcpy(Position, Curve + 1, CurveSize(Curve));
    memcpy(Position + CurveSize(Curve), Key + 1, KeySize - sizeof(*Key));
}

NTSTATUS
EccCheckFullBlob(const SYMCRYPT_ECURVE_PARAMS *Curve, const UCHAR *Input, ULONG InputSize, BOOL Private)
{
    const BCRYPT_ECCFULLKEY_BLOB *Blob = (const BCRYPT_ECCFULLKEY_BLOB *)Input;
    ULONG Size = EccFullBlobSize(Curve, Private);

    if (InputSize < sizeof(*Blob))
        return STATUS_BUFFER_TOO_SMALL;
    if (Blob->dwVersion != 1 || Blob->dwCurveType != (ECC_CURVE_TYPE_ENUM)Curve->type ||
        Blob->cbFieldLength != Curve->cbFieldLength || Blob->cbSubgroupOrder != Curve->cbSubgroupOrder ||
        Blob->cbCofactor != Curve->cbCofactor)
        return STATUS_INVALID_PARAMETER;
    if (InputSize < Size || InputSize - Size < Blob->cbSeed)
        return STATUS_BUFFER_TOO_SMALL;
    if (InputSize - Size != Blob->cbSeed || memcmp(Blob + 1, Curve + 1, CurveSize(Curve)))
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

VOID
EccReadFullBlob(const SYMCRYPT_ECURVE_PARAMS *Curve, const UCHAR *Input, ULONG InputSize, BCRYPT_ECCKEY_BLOB *Key)
{
    const BCRYPT_ECCFULLKEY_BLOB *Blob = (const BCRYPT_ECCFULLKEY_BLOB *)Input;
    ULONG Offset = sizeof(*Blob) + CurveSize(Curve) + Blob->cbSeed;

    assert(Offset < InputSize);
    Key->dwMagic = Blob->dwMagic;
    Key->cbKey = Blob->cbFieldLength;
    memcpy(Key + 1, Input + Offset, InputSize - Offset);
}
