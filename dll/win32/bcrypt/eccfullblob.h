/*
 * PROJECT:     LiberNT Cryptography
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     ECC key blobs that carry the parameters of their curve
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef BCRYPT_ECCFULLBLOB_H
#define BCRYPT_ECCFULLBLOB_H

#include "symcrypt.h"

ULONG
EccFullBlobSize(const SYMCRYPT_ECURVE_PARAMS *Curve, BOOL Private);

VOID
EccWriteFullBlob(const SYMCRYPT_ECURVE_PARAMS *Curve, const BCRYPT_ECCKEY_BLOB *Key, ULONG KeySize, UCHAR *Output);

NTSTATUS
EccCheckFullBlob(const SYMCRYPT_ECURVE_PARAMS *Curve, const UCHAR *Input, ULONG InputSize, BOOL Private);

VOID
EccReadFullBlob(const SYMCRYPT_ECURVE_PARAMS *Curve, const UCHAR *Input, ULONG InputSize, BCRYPT_ECCKEY_BLOB *Key);

#endif
