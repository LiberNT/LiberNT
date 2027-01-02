/*
 * PROJECT:     LiberNT CryptoAPI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enveloped messages of the Cryptographic Message Syntax
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define CMSG_ENVELOPED_ENCODE_INFO_HAS_CMS_FIELDS
#define CRYPT_OID_INFO_HAS_EXTRA_FIELDS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winternl.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <ncrypt.h>
#include <assert.h>
#include "crypt32_private.h"
#include <libernt/capialgid.h>

#define DER_INTEGER 0x02
#define DER_OCTET_STRING 0x04
#define DER_NULL 0x05
#define DER_OBJECT_IDENTIFIER 0x06
#define DER_SEQUENCE 0x30
#define DER_SET 0x31
#define DER_CONSTRUCTED 0x20
#define DER_CONTEXT(n) (0x80 | (n))
#define DER_CONTEXT_CONSTRUCTED(n) (0xa0 | (n))
#define DER_MAX_DEPTH 16

#define CMS_MAX_BLOCK_SIZE 16
#define CMS_MAX_KEY_SIZE 32
#define RC2_DEFAULT_BITS 40
#define RC4_DEFAULT_BITS 128
#define RC4_SALTED_KEY_SIZE 16

typedef enum _CMS_CIPHER_KIND
{
    CmsCipherBlock,
    CmsCipherRc2,
    CmsCipherRc4
} CMS_CIPHER_KIND;

typedef struct _CMS_CIPHER
{
    LPCSTR Identifier;
    ALG_ID Algorithm;
    CMS_CIPHER_KIND Kind;
    DWORD KeySize;
    DWORD BlockSize;
} CMS_CIPHER;

typedef struct _CMS_CONTENT_KEY
{
    BYTE Bytes[CMS_MAX_KEY_SIZE];
    DWORD Size;
} CMS_CONTENT_KEY;

typedef struct _CMS_KEY_BLOB
{
    BLOBHEADER Header;
    DWORD Size;
    BYTE Bytes[CMS_MAX_KEY_SIZE];
} CMS_KEY_BLOB;

typedef struct _DER_READER
{
    const BYTE *Position;
    const BYTE *End;
} DER_READER;

typedef struct _DER_WRITER
{
    BYTE *Data;
    DWORD Size;
    DWORD Capacity;
    DWORD Error;
} DER_WRITER;

typedef struct _CMS_RECIPIENT
{
    DWORD Choice;
    CMSG_KEY_TRANS_RECIPIENT_INFO Info;
} CMS_RECIPIENT;

typedef struct _CMS_BLOB_LIST
{
    DWORD Count;
    CRYPT_DATA_BLOB *Blobs;
} CMS_BLOB_LIST;

struct _CMS_ENVELOPE
{
    DWORD Version;
    LPSTR ContentType;
    CRYPT_ALGORITHM_IDENTIFIER ContentAlgorithm;
    CRYPT_DATA_BLOB Content;
    DWORD RecipientCount;
    DWORD KeyTransCount;
    CMS_RECIPIENT *Recipients;
    CMS_BLOB_LIST Certificates;
    CMS_BLOB_LIST Crls;
    CRYPT_DATA_BLOB UnprotectedAttributes;
    HCRYPTPROV Provider;
    HCRYPTKEY Key;
    DWORD BlockSize;
    DWORD UsedRecipient;
    BOOL Decrypted;
};

typedef struct _OAEP_PADDING
{
    BCRYPT_OAEP_PADDING_INFO Info;
    BOOL IsDefault;
} OAEP_PADDING;

static const CMS_CIPHER CmsCiphers[] =
{
    { szOID_NIST_AES256_CBC, CALG_AES_256, CmsCipherBlock, 32, 16 },
    { szOID_NIST_AES192_CBC, CALG_AES_192, CmsCipherBlock, 24, 16 },
    { szOID_NIST_AES128_CBC, CALG_AES_128, CmsCipherBlock, 16, 16 },
    { szOID_RSA_DES_EDE3_CBC, CALG_3DES, CmsCipherBlock, 24, 8 },
    { szOID_OIWSEC_desCBC, CALG_DES, CmsCipherBlock, 8, 8 },
    { szOID_RSA_RC2CBC, CALG_RC2, CmsCipherRc2, 0, 8 },
    { szOID_RSA_RC4, CALG_RC4, CmsCipherRc4, 0, 0 }
};

static const struct
{
    DWORD Version;
    DWORD Bits;
} Rc2Versions[] = { { 160, 40 }, { 120, 64 }, { 58, 128 } };

static const BYTE DerNull[] = { DER_NULL, 0 };
static const BYTE DerEmptySequence[] = { DER_SEQUENCE, 0 };

static DWORD
CmspLastError(DWORD Fallback)
{
    DWORD Error = GetLastError();

    return Error ? Error : Fallback;
}

static const CMS_CIPHER *
CmspFindCipher(LPCSTR Identifier)
{
    DWORD i;

    if (!Identifier)
        return NULL;
    for (i = 0; i < ARRAYSIZE(CmsCiphers); i++)
    {
        if (!strcmp(CmsCiphers[i].Identifier, Identifier))
            return &CmsCiphers[i];
    }
    return NULL;
}

static BOOL
CmspIsAes(const CMS_CIPHER *Cipher)
{
    return Cipher && Cipher->BlockSize == 16;
}

static void
DerWriteBytes(DER_WRITER *Writer, const void *Data, DWORD Size)
{
    DWORD Capacity;
    BYTE *Buffer;

    if (Writer->Error || !Size)
        return;
    if (Size > MAXLONG - Writer->Size)
    {
        Writer->Error = CRYPT_E_ASN1_LARGE;
        return;
    }
    if (Size > Writer->Capacity - Writer->Size)
    {
        Capacity = max(Writer->Size + Size, min(Writer->Capacity, MAXLONG / 2) * 2);
        Buffer = CryptMemRealloc(Writer->Data, Capacity);
        if (!Buffer)
        {
            Writer->Error = ERROR_OUTOFMEMORY;
            return;
        }
        Writer->Data = Buffer;
        Writer->Capacity = Capacity;
    }
    assert(Writer->Size + Size <= Writer->Capacity);
    memcpy(Writer->Data + Writer->Size, Data, Size);
    Writer->Size += Size;
}

static void
DerWriteElement(DER_WRITER *Writer, BYTE Tag, const void *Data, DWORD Size)
{
    BYTE Header[2 + sizeof(DWORD)] = { Tag };
    DWORD Rest = Size, Count = 0, i;

    if (Size < 0x80)
    {
        Header[1] = (BYTE)Size;
    }
    else
    {
        for (; Rest; Rest >>= 8)
            Count++;
        Header[1] = (BYTE)(0x80 | Count);
        for (i = 0; i < Count; i++)
            Header[2 + i] = (BYTE)(Size >> (8 * (Count - 1 - i)));
    }
    DerWriteBytes(Writer, Header, 2 + Count);
    DerWriteBytes(Writer, Data, Size);
}

static void
DerWriteNested(DER_WRITER *Writer, BYTE Tag, DER_WRITER *Inner)
{
    if (!Writer->Error)
        Writer->Error = Inner->Error;
    DerWriteElement(Writer, Tag, Inner->Data, Inner->Size);
    CryptMemFree(Inner->Data);
    ZeroMemory(Inner, sizeof(*Inner));
}

static void
DerWriteInteger(DER_WRITER *Writer, DWORD Value)
{
    BYTE Bytes[sizeof(DWORD) + 1] = { 0 };
    DWORD First = 0, i;

    for (i = 0; i < sizeof(DWORD); i++)
        Bytes[1 + i] = (BYTE)(Value >> (8 * (sizeof(DWORD) - 1 - i)));
    while (First < sizeof(DWORD) && !Bytes[First] && !(Bytes[First + 1] & 0x80))
        First++;
    DerWriteElement(Writer, DER_INTEGER, Bytes + First, sizeof(Bytes) - First);
}

static void
DerWriteReversed(DER_WRITER *Writer, BYTE Tag, const CRYPT_DATA_BLOB *Blob)
{
    BYTE *Bytes;
    DWORD i;

    Bytes = CryptMemAlloc(max(Blob->cbData, 1));
    if (!Bytes)
    {
        if (!Writer->Error)
            Writer->Error = ERROR_OUTOFMEMORY;
        return;
    }
    Bytes[0] = 0;
    for (i = 0; i < Blob->cbData; i++)
        Bytes[i] = Blob->pbData[Blob->cbData - 1 - i];
    DerWriteElement(Writer, Tag, Bytes, max(Blob->cbData, 1));
    CryptMemFree(Bytes);
}

static void
DerWriteIdentifier(DER_WRITER *Writer, LPCSTR Identifier)
{
    DWORD Size = 0;
    BYTE *Encoded;

    if (!CRYPT_AsnEncodeOid(X509_ASN_ENCODING, NULL, Identifier, 0, NULL, NULL, &Size))
    {
        if (!Writer->Error)
            Writer->Error = CmspLastError(CRYPT_E_ASN1_ERROR);
        return;
    }
    Encoded = CryptMemAlloc(Size);
    if (!Encoded)
    {
        if (!Writer->Error)
            Writer->Error = ERROR_OUTOFMEMORY;
        return;
    }
    if (CRYPT_AsnEncodeOid(X509_ASN_ENCODING, NULL, Identifier, 0, NULL, Encoded, &Size))
        DerWriteBytes(Writer, Encoded, Size);
    else if (!Writer->Error)
        Writer->Error = CmspLastError(CRYPT_E_ASN1_ERROR);
    CryptMemFree(Encoded);
}

static void
DerWriteAlgorithm(DER_WRITER *Writer, const CRYPT_ALGORITHM_IDENTIFIER *Algorithm)
{
    DER_WRITER Inner = { 0 };

    DerWriteIdentifier(&Inner, Algorithm->pszObjId);
    if (Algorithm->Parameters.cbData)
        DerWriteBytes(&Inner, Algorithm->Parameters.pbData, Algorithm->Parameters.cbData);
    else if (!strcmp(Algorithm->pszObjId, szOID_RSAES_OAEP))
        DerWriteBytes(&Inner, DerEmptySequence, sizeof(DerEmptySequence));
    else
        DerWriteBytes(&Inner, DerNull, sizeof(DerNull));
    DerWriteNested(Writer, DER_SEQUENCE, &Inner);
}

static BOOL
DerAtEnd(const DER_READER *Reader)
{
    assert(Reader->Position <= Reader->End);
    return Reader->Position == Reader->End;
}

static DWORD
DerReadElement(DER_READER *Reader, DWORD Depth, BYTE *Tag, DER_READER *Body)
{
    const BYTE *Position = Reader->Position;
    DER_READER Inner, Skipped;
    DWORD Size, Count, Error;
    BYTE InnerTag;

    if (Depth >= DER_MAX_DEPTH)
        return CRYPT_E_ASN1_CORRUPT;
    if (Reader->End - Position < 2)
        return CRYPT_E_ASN1_EOD;
    *Tag = Position[0];
    if ((*Tag & 0x1f) == 0x1f)
        return CRYPT_E_ASN1_BADTAG;
    Size = Position[1];
    Position += 2;
    if (Size == 0x80)
    {
        if (!(*Tag & DER_CONSTRUCTED))
            return CRYPT_E_ASN1_CORRUPT;
        Inner.Position = Position;
        Inner.End = Reader->End;
        for (;;)
        {
            if (Inner.End - Inner.Position < 2)
                return CRYPT_E_ASN1_EOD;
            if (!Inner.Position[0] && !Inner.Position[1])
                break;
            Error = DerReadElement(&Inner, Depth + 1, &InnerTag, &Skipped);
            if (Error)
                return Error;
        }
        Body->Position = Position;
        Body->End = Inner.Position;
        Reader->Position = Inner.Position + 2;
        return ERROR_SUCCESS;
    }
    if (Size > 0x80)
    {
        Count = Size & 0x7f;
        if (Count > sizeof(DWORD))
            return CRYPT_E_ASN1_LARGE;
        if ((SIZE_T)(Reader->End - Position) < Count)
            return CRYPT_E_ASN1_EOD;
        for (Size = 0; Count; Count--)
            Size = Size << 8 | *Position++;
    }
    if ((SIZE_T)(Reader->End - Position) < Size)
        return CRYPT_E_ASN1_EOD;
    Body->Position = Position;
    Body->End = Position + Size;
    Reader->Position = Body->End;
    return ERROR_SUCCESS;
}

static DWORD
DerExpectElement(DER_READER *Reader, BYTE Expected, DER_READER *Body)
{
    DER_READER Copy = *Reader;
    DWORD Error;
    BYTE Tag;

    Error = DerReadElement(&Copy, 0, &Tag, Body);
    if (Error)
        return Error;
    if (Tag != Expected)
        return CRYPT_E_ASN1_BADTAG;
    *Reader = Copy;
    return ERROR_SUCCESS;
}

static BOOL
DerNextIs(const DER_READER *Reader, BYTE Tag)
{
    return !DerAtEnd(Reader) && Reader->Position[0] == Tag;
}

static DWORD
DerReadNumber(DER_READER *Reader, DWORD *Value)
{
    DER_READER Body;
    DWORD Error;

    Error = DerExpectElement(Reader, DER_INTEGER, &Body);
    if (Error)
        return Error;
    if (DerAtEnd(&Body))
        return CRYPT_E_ASN1_CORRUPT;
    if (Body.Position[0] & 0x80)
        return CRYPT_E_ASN1_LARGE;
    for (*Value = 0; !DerAtEnd(&Body); Body.Position++)
    {
        if (*Value > MAXDWORD >> 8)
            return CRYPT_E_ASN1_LARGE;
        *Value = *Value << 8 | *Body.Position;
    }
    return ERROR_SUCCESS;
}

static DWORD
CmspCopyBytes(CRYPT_DATA_BLOB *Blob, const BYTE *Data, DWORD Size)
{
    assert(!Blob->pbData);
    if (!Size)
        return ERROR_SUCCESS;
    Blob->pbData = CryptMemAlloc(Size);
    if (!Blob->pbData)
        return ERROR_OUTOFMEMORY;
    memcpy(Blob->pbData, Data, Size);
    Blob->cbData = Size;
    return ERROR_SUCCESS;
}

static DWORD
CmspCopyReader(CRYPT_DATA_BLOB *Blob, const DER_READER *Reader)
{
    return CmspCopyBytes(Blob, Reader->Position, (DWORD)(Reader->End - Reader->Position));
}

static DWORD
CmspCopyString(LPSTR *Copy, LPCSTR String)
{
    SIZE_T Size = strlen(String) + 1;

    assert(!*Copy);
    *Copy = CryptMemAlloc(Size);
    if (!*Copy)
        return ERROR_OUTOFMEMORY;
    memcpy(*Copy, String, Size);
    return ERROR_SUCCESS;
}

static DWORD
CmspCopyAlgorithm(CRYPT_ALGORITHM_IDENTIFIER *Copy, const CRYPT_ALGORITHM_IDENTIFIER *Algorithm)
{
    DWORD Error = CmspCopyString(&Copy->pszObjId, Algorithm->pszObjId);

    return Error ? Error : CmspCopyBytes(&Copy->Parameters, Algorithm->Parameters.pbData,
                                         Algorithm->Parameters.cbData);
}

static void
CmspFreeAlgorithm(CRYPT_ALGORITHM_IDENTIFIER *Algorithm)
{
    CryptMemFree(Algorithm->pszObjId);
    CryptMemFree(Algorithm->Parameters.pbData);
    ZeroMemory(Algorithm, sizeof(*Algorithm));
}

static void
CmspFreeBlobList(CMS_BLOB_LIST *List)
{
    DWORD i;

    for (i = 0; i < List->Count; i++)
        CryptMemFree(List->Blobs[i].pbData);
    CryptMemFree(List->Blobs);
    ZeroMemory(List, sizeof(*List));
}

static DWORD
CmspAddBlob(CMS_BLOB_LIST *List, const BYTE *Data, DWORD Size)
{
    CRYPT_DATA_BLOB *Blobs;
    DWORD Error;

    Blobs = CryptMemRealloc(List->Blobs, (List->Count + 1) * sizeof(*Blobs));
    if (!Blobs)
        return ERROR_OUTOFMEMORY;
    List->Blobs = Blobs;
    ZeroMemory(&Blobs[List->Count], sizeof(*Blobs));
    Error = CmspCopyBytes(&Blobs[List->Count], Data, Size);
    if (!Error)
        List->Count++;
    return Error;
}

static DWORD
CmspAddBlobs(CMS_BLOB_LIST *List, DWORD Count, const CRYPT_DATA_BLOB *Blobs)
{
    DWORD Error = ERROR_SUCCESS, i;

    if (Count && !Blobs)
        return E_INVALIDARG;
    for (i = 0; i < Count && !Error; i++)
        Error = CmspAddBlob(List, Blobs[i].pbData, Blobs[i].cbData);
    return Error;
}

static void
CmspFreeRecipient(CMSG_KEY_TRANS_RECIPIENT_INFO *Info)
{
    if (Info->RecipientId.dwIdChoice == CERT_ID_KEY_IDENTIFIER)
    {
        CryptMemFree(Info->RecipientId.KeyId.pbData);
    }
    else
    {
        CryptMemFree(Info->RecipientId.IssuerSerialNumber.Issuer.pbData);
        CryptMemFree(Info->RecipientId.IssuerSerialNumber.SerialNumber.pbData);
    }
    CmspFreeAlgorithm(&Info->KeyEncryptionAlgorithm);
    CryptMemFree(Info->EncryptedKey.pbData);
}

void
CmsEnvelopeFree(CMS_ENVELOPE *Envelope)
{
    DWORD i;

    if (!Envelope)
        return;
    CryptMemFree(Envelope->ContentType);
    CmspFreeAlgorithm(&Envelope->ContentAlgorithm);
    CryptMemFree(Envelope->Content.pbData);
    for (i = 0; i < Envelope->RecipientCount; i++)
        CmspFreeRecipient(&Envelope->Recipients[i].Info);
    CryptMemFree(Envelope->Recipients);
    CmspFreeBlobList(&Envelope->Certificates);
    CmspFreeBlobList(&Envelope->Crls);
    CryptMemFree(Envelope->UnprotectedAttributes.pbData);
    if (Envelope->Key)
        CryptDestroyKey(Envelope->Key);
    if (Envelope->Provider)
        CryptReleaseContext(Envelope->Provider, 0);
    CryptMemFree(Envelope);
}

static DWORD
CmspReadOaepHash(DER_READER *Reader, LPCWSTR *Name)
{
    CRYPT_ALGORITHM_IDENTIFIER *Algorithm;
    PCCRYPT_OID_INFO Info;
    const BYTE *Start = Reader->Position;
    ALG_ID Hash;
    DER_READER Body;
    DWORD Error, Size;

    Error = DerExpectElement(Reader, DER_SEQUENCE, &Body);
    if (Error)
        return Error;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALGORITHM_IDENTIFIER, Start, (DWORD)(Reader->Position - Start),
                             CRYPT_DECODE_ALLOC_FLAG, NULL, &Algorithm, &Size))
        return CmspLastError(CRYPT_E_ASN1_CORRUPT);
    *Name = NULL;
    Info = CryptFindOIDInfo(CRYPT_OID_INFO_OID_KEY, Algorithm->pszObjId, CRYPT_HASH_ALG_OID_GROUP_ID);
    Hash = CapiAlgIdFromOid(Algorithm->pszObjId);
    if (Info && (Hash == CALG_SHA1 || Hash == CALG_SHA_256 || Hash == CALG_SHA_384 || Hash == CALG_SHA_512))
        *Name = Info->pwszCNGAlgid;
    LocalFree(Algorithm);
    return *Name ? ERROR_SUCCESS : CRYPT_E_UNKNOWN_ALGO;
}

static DWORD
CmspReadIdentifier(DER_READER *Reader, LPSTR *Identifier)
{
    const BYTE *Start = Reader->Position;
    DWORD Error, Size;
    DER_READER Body;
    LPSTR *Decoded;

    Error = DerExpectElement(Reader, DER_OBJECT_IDENTIFIER, &Body);
    if (Error)
        return Error;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_OBJECT_IDENTIFIER, Start, (DWORD)(Reader->Position - Start),
                             CRYPT_DECODE_ALLOC_FLAG, NULL, &Decoded, &Size))
        return CmspLastError(CRYPT_E_ASN1_CORRUPT);
    Error = CmspCopyString(Identifier, *Decoded);
    LocalFree(Decoded);
    return Error;
}

static DWORD
CmspReadAlgorithm(DER_READER *Reader, CRYPT_ALGORITHM_IDENTIFIER *Algorithm)
{
    DER_READER Body;
    DWORD Error;

    Error = DerExpectElement(Reader, DER_SEQUENCE, &Body);
    if (!Error)
        Error = CmspReadIdentifier(&Body, &Algorithm->pszObjId);
    if (Error)
        return Error;
    if (Body.End - Body.Position == sizeof(DerNull) && !memcmp(Body.Position, DerNull, sizeof(DerNull)))
        return ERROR_SUCCESS;
    return CmspCopyReader(&Algorithm->Parameters, &Body);
}

static DWORD
CmspReadOaepLabel(DER_READER *Reader, OAEP_PADDING *Padding)
{
    LPSTR Identifier = NULL;
    DER_READER Body, Label;
    DWORD Error;

    Error = DerExpectElement(Reader, DER_SEQUENCE, &Body);
    if (!Error)
        Error = CmspReadIdentifier(&Body, &Identifier);
    if (Error)
        return Error;
    Error = strcmp(Identifier, szOID_RSA_PSPECIFIED) ? CRYPT_E_UNKNOWN_ALGO : ERROR_SUCCESS;
    CryptMemFree(Identifier);
    if (!Error)
        Error = DerExpectElement(&Body, DER_OCTET_STRING, &Label);
    if (Error)
        return Error;
    Padding->Info.pbLabel = (BYTE *)Label.Position;
    Padding->Info.cbLabel = (ULONG)(Label.End - Label.Position);
    return ERROR_SUCCESS;
}

static DWORD
CmspReadOaepPadding(const CRYPT_DATA_BLOB *Parameters, OAEP_PADDING *Padding)
{
    DER_READER Reader = { Parameters->pbData, Parameters->pbData + Parameters->cbData }, Body, Field, Mask;
    LPCWSTR MaskHash = BCRYPT_SHA1_ALGORITHM;
    LPSTR Identifier = NULL;
    DWORD Error;

    ZeroMemory(Padding, sizeof(*Padding));
    Padding->Info.pszAlgId = BCRYPT_SHA1_ALGORITHM;
    Padding->IsDefault = TRUE;
    if (!Parameters->cbData)
        return ERROR_SUCCESS;
    Error = DerExpectElement(&Reader, DER_SEQUENCE, &Body);
    if (!Error && DerNextIs(&Body, DER_CONTEXT_CONSTRUCTED(0)))
    {
        Error = DerExpectElement(&Body, DER_CONTEXT_CONSTRUCTED(0), &Field);
        if (!Error)
            Error = CmspReadOaepHash(&Field, &Padding->Info.pszAlgId);
    }
    if (!Error && DerNextIs(&Body, DER_CONTEXT_CONSTRUCTED(1)))
    {
        Error = DerExpectElement(&Body, DER_CONTEXT_CONSTRUCTED(1), &Field);
        if (!Error)
            Error = DerExpectElement(&Field, DER_SEQUENCE, &Mask);
        if (!Error)
            Error = CmspReadIdentifier(&Mask, &Identifier);
        if (!Error && strcmp(Identifier, szOID_RSA_MGF1))
            Error = CRYPT_E_UNKNOWN_ALGO;
        CryptMemFree(Identifier);
        if (!Error)
            Error = CmspReadOaepHash(&Mask, &MaskHash);
    }
    if (!Error && DerNextIs(&Body, DER_CONTEXT_CONSTRUCTED(2)))
    {
        Error = DerExpectElement(&Body, DER_CONTEXT_CONSTRUCTED(2), &Field);
        if (!Error)
            Error = CmspReadOaepLabel(&Field, Padding);
    }
    if (Error)
        return Error;
    if (!DerAtEnd(&Body))
        return CRYPT_E_ASN1_CORRUPT;
    if (wcscmp(MaskHash, Padding->Info.pszAlgId))
        return CRYPT_E_UNKNOWN_ALGO;
    Padding->IsDefault = !wcscmp(Padding->Info.pszAlgId, BCRYPT_SHA1_ALGORITHM) && !Padding->Info.cbLabel;
    return ERROR_SUCCESS;
}

static DWORD
CmspRc2Bits(DWORD Version, DWORD *Bits)
{
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Rc2Versions); i++)
    {
        if (Rc2Versions[i].Version == Version)
        {
            *Bits = Rc2Versions[i].Bits;
            return ERROR_SUCCESS;
        }
    }
    if (Version < 256 || Version > 1024)
        return NTE_BAD_ALGID;
    *Bits = Version;
    return ERROR_SUCCESS;
}

static DWORD
CmspReadCipherParameters(const CMS_CIPHER *Cipher, const CRYPT_DATA_BLOB *Parameters, DWORD *Bits, DER_READER *Vector)
{
    DER_READER Reader = { Parameters->pbData, Parameters->pbData + Parameters->cbData }, Body;
    DWORD Error, Version;

    ZeroMemory(Vector, sizeof(*Vector));
    *Bits = 0;
    if (Cipher->Kind == CmsCipherRc4 && (!Parameters->cbData || DerNextIs(&Reader, DER_NULL)))
        return ERROR_SUCCESS;
    if (Cipher->Kind == CmsCipherRc2)
    {
        Error = DerExpectElement(&Reader, DER_SEQUENCE, &Body);
        if (Error)
            return Error;
        Reader = Body;
        *Bits = 32;
        if (DerNextIs(&Reader, DER_INTEGER))
        {
            Error = DerReadNumber(&Reader, &Version);
            if (!Error)
                Error = CmspRc2Bits(Version, Bits);
            if (Error)
                return Error;
        }
    }
    Error = DerExpectElement(&Reader, DER_OCTET_STRING, Vector);
    if (Error)
        return Error;
    if (Cipher->BlockSize && Vector->End - Vector->Position != Cipher->BlockSize)
        return CRYPT_E_ASN1_CORRUPT;
    return ERROR_SUCCESS;
}

static DWORD
CmspImportContentKey(CMS_ENVELOPE *Envelope, const CMS_CIPHER *Cipher, const CMS_CONTENT_KEY *Key)
{
    CMS_KEY_BLOB Blob;
    DER_READER Vector;
    DWORD Error, Bits, Salt = 0;

    assert(!Envelope->Key);
    assert(Envelope->Provider);
    assert(Key->Size <= sizeof(Key->Bytes));
    Error = CmspReadCipherParameters(Cipher, &Envelope->ContentAlgorithm.Parameters, &Bits, &Vector);
    if (Error)
        return Error;
    if (!Key->Size || (Cipher->KeySize && Key->Size != Cipher->KeySize))
        return NTE_BAD_LEN;
    if (Cipher->Kind == CmsCipherRc4)
        Salt = (DWORD)(Vector.End - Vector.Position);
    if (Salt > sizeof(Blob.Bytes) - Key->Size)
        return NTE_BAD_LEN;
    ZeroMemory(&Blob, sizeof(Blob));
    Blob.Header.bType = PLAINTEXTKEYBLOB;
    Blob.Header.bVersion = CUR_BLOB_VERSION;
    Blob.Header.aiKeyAlg = Cipher->Algorithm;
    Blob.Size = Key->Size + Salt;
    memcpy(Blob.Bytes, Key->Bytes, Key->Size);
    if (Salt)
        memcpy(Blob.Bytes + Key->Size, Vector.Position, Salt);
    if (!CryptImportKey(Envelope->Provider, (BYTE *)&Blob, FIELD_OFFSET(CMS_KEY_BLOB, Bytes) + Blob.Size, 0,
                        CRYPT_EXPORTABLE | CRYPT_NO_SALT, &Envelope->Key))
        Error = CmspLastError(NTE_FAIL);
    SecureZeroMemory(&Blob, sizeof(Blob));
    if (Error)
        return Error;
    if (Bits && !CryptSetKeyParam(Envelope->Key, KP_EFFECTIVE_KEYLEN, (BYTE *)&Bits, 0))
        return CmspLastError(NTE_FAIL);
    if (Cipher->BlockSize && !CryptSetKeyParam(Envelope->Key, KP_IV, Vector.Position, 0))
        return CmspLastError(NTE_FAIL);
    return ERROR_SUCCESS;
}

static void
CmspSetOddParity(CMS_CONTENT_KEY *Key)
{
    DWORD i, Bit, Ones;

    for (i = 0; i < Key->Size; i++)
    {
        for (Ones = 0, Bit = 1; Bit < 8; Bit++)
            Ones += Key->Bytes[i] >> Bit & 1;
        Key->Bytes[i] = (BYTE)((Key->Bytes[i] & 0xfe) | !(Ones & 1));
    }
}

static DWORD
CmspBuildCipherParameters(CMS_ENVELOPE *Envelope, const CMS_CIPHER *Cipher, DWORD Bits, DWORD SaltSize)
{
    DER_WRITER Writer = { 0 }, Inner = { 0 };
    BYTE Random[CMS_MAX_BLOCK_SIZE];
    DWORD Size = Cipher->Kind == CmsCipherRc4 ? SaltSize : Cipher->BlockSize;
    DWORD i;

    assert(!Envelope->ContentAlgorithm.Parameters.cbData);
    assert(Size <= sizeof(Random));
    if (!Size)
        return ERROR_SUCCESS;
    if (!CryptGenRandom(Envelope->Provider, Size, Random))
        return CmspLastError(NTE_FAIL);
    if (Cipher->Kind == CmsCipherRc2)
    {
        for (i = 0; i < ARRAYSIZE(Rc2Versions) && Rc2Versions[i].Bits != Bits; i++);
        if (i == ARRAYSIZE(Rc2Versions))
            return NTE_BAD_ALGID;
        DerWriteInteger(&Inner, Rc2Versions[i].Version);
        DerWriteElement(&Inner, DER_OCTET_STRING, Random, Size);
        DerWriteNested(&Writer, DER_SEQUENCE, &Inner);
    }
    else
    {
        DerWriteElement(&Writer, DER_OCTET_STRING, Random, Size);
    }
    if (Writer.Error)
    {
        CryptMemFree(Writer.Data);
        return Writer.Error;
    }
    Envelope->ContentAlgorithm.Parameters.pbData = Writer.Data;
    Envelope->ContentAlgorithm.Parameters.cbData = Writer.Size;
    return ERROR_SUCCESS;
}

static DWORD
CmspGenerateContentKey(CMS_ENVELOPE *Envelope, const CMS_CIPHER *Cipher, const void *Auxiliary, CMS_CONTENT_KEY *Key)
{
    const CMSG_RC2_AUX_INFO *Rc2 = Auxiliary;
    const CMSG_RC4_AUX_INFO *Rc4 = Auxiliary;
    DWORD Error, Bits = 0, SaltSize = 0;

    Key->Size = Cipher->KeySize;
    if (Cipher->Kind == CmsCipherRc2)
    {
        if (Rc2 && Rc2->cbSize < sizeof(*Rc2))
            return E_INVALIDARG;
        Bits = Rc2 ? Rc2->dwBitLen : RC2_DEFAULT_BITS;
        if (Bits != 40 && Bits != 64 && Bits != 128)
            return E_INVALIDARG;
        Key->Size = Bits / 8;
    }
    else if (Cipher->Kind == CmsCipherRc4)
    {
        if (Rc4 && Rc4->cbSize < sizeof(*Rc4))
            return E_INVALIDARG;
        Bits = Rc4 ? Rc4->dwBitLen & ~CMSG_RC4_NO_SALT_FLAG : RC4_DEFAULT_BITS;
        if (Bits < 40 || Bits > 128 || Bits % 8)
            return E_INVALIDARG;
        Key->Size = Bits / 8;
        /* FIXME: the salt size is only known for 40-bit keys */
        if (Rc4 && !(Rc4->dwBitLen & CMSG_RC4_NO_SALT_FLAG))
            SaltSize = RC4_SALTED_KEY_SIZE - Key->Size;
    }
    if (!CryptGenRandom(Envelope->Provider, Key->Size, Key->Bytes))
        return CmspLastError(NTE_FAIL);
    if (Cipher->Algorithm == CALG_DES || Cipher->Algorithm == CALG_3DES)
        CmspSetOddParity(Key);
    if (!Envelope->ContentAlgorithm.Parameters.cbData)
    {
        Error = CmspBuildCipherParameters(Envelope, Cipher, Bits, SaltSize);
        if (Error)
            return Error;
    }
    Envelope->BlockSize = Cipher->BlockSize;
    return CmspImportContentKey(Envelope, Cipher, Key);
}

static LPVOID WINAPI
CmspAllocate(size_t Size)
{
    return CryptMemAlloc(Size);
}

static VOID WINAPI
CmspFree(LPVOID Data)
{
    CryptMemFree(Data);
}

static DWORD
CmspCallGenerateKey(CMS_ENVELOPE *Envelope, CMSG_CONTENT_ENCRYPT_INFO *Info, BOOL *Called)
{
    static HCRYPTOIDFUNCSET Set;
    PFN_CMSG_GEN_CONTENT_ENCRYPT_KEY Function = NULL;
    HCRYPTOIDFUNCADDR Address = NULL;
    DWORD Error = ERROR_SUCCESS;

    if (!Set)
        Set = CryptInitOIDFunctionSet(CMSG_OID_GEN_CONTENT_ENCRYPT_KEY_FUNC, 0);
    *Called = CryptGetOIDFunctionAddress(Set, X509_ASN_ENCODING, Info->ContentEncryptionAlgorithm.pszObjId, 0,
                                         (void **)&Function, &Address) && Function;
    if (!*Called)
        return ERROR_SUCCESS;
    if (Function(Info, 0, NULL))
        Envelope->Key = Info->hContentEncryptKey;
    else
        Error = CmspLastError(NTE_FAIL);
    CryptFreeOIDFunctionAddress(Address, 0);
    return Error;
}

static DWORD
CmspCallExportKey(CMSG_CONTENT_ENCRYPT_INFO *Info, DWORD Index, CRYPT_DATA_BLOB *EncryptedKey, BOOL *Called)
{
    static HCRYPTOIDFUNCSET Set;
    CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO *Recipient = Info->rgCmsRecipients[Index].pKeyTrans;
    CMSG_KEY_TRANS_ENCRYPT_INFO Encrypt = { sizeof(Encrypt), Index };
    PFN_CMSG_EXPORT_KEY_TRANS Function = NULL;
    HCRYPTOIDFUNCADDR Address = NULL;
    DWORD Error;

    if (!Set)
        Set = CryptInitOIDFunctionSet(CMSG_OID_EXPORT_KEY_TRANS_FUNC, 0);
    *Called = CryptGetOIDFunctionAddress(Set, X509_ASN_ENCODING, Recipient->KeyEncryptionAlgorithm.pszObjId, 0,
                                         (void **)&Function, &Address) && Function;
    if (!*Called)
        return ERROR_SUCCESS;
    Error = CmspCopyAlgorithm(&Encrypt.KeyEncryptionAlgorithm, &Recipient->KeyEncryptionAlgorithm);
    if (!Error && !Function(Info, Recipient, &Encrypt, 0, NULL))
        Error = CmspLastError(NTE_FAIL);
    if (!Error)
        *EncryptedKey = Encrypt.EncryptedKey;
    CmspFreeAlgorithm(&Encrypt.KeyEncryptionAlgorithm);
    CryptFreeOIDFunctionAddress(Address, 0);
    return Error;
}

static DWORD
CmspEncryptKey(const CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO *Recipient, const CMS_CONTENT_KEY *Key,
               CRYPT_DATA_BLOB *EncryptedKey)
{
    static char RsaIdentifier[] = szOID_RSA_RSA;
    CERT_PUBLIC_KEY_INFO PublicKey = { { RsaIdentifier }, Recipient->RecipientPublicKey };
    BCRYPT_KEY_HANDLE Handle;
    OAEP_PADDING Padding;
    void *PaddingInfo = NULL;
    DWORD Error, Flags = BCRYPT_PAD_PKCS1, Size = 0;
    NTSTATUS Status;

    if (!strcmp(Recipient->KeyEncryptionAlgorithm.pszObjId, szOID_RSAES_OAEP))
    {
        Error = CmspReadOaepPadding(&Recipient->KeyEncryptionAlgorithm.Parameters, &Padding);
        if (Error)
            return Error;
        PaddingInfo = &Padding.Info;
        Flags = BCRYPT_PAD_OAEP;
    }
    else if (strcmp(Recipient->KeyEncryptionAlgorithm.pszObjId, szOID_RSA_RSA))
    {
        return CRYPT_E_UNKNOWN_ALGO;
    }
    if (!Key->Size)
        return NTE_BAD_KEY_STATE;
    if (!CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, &PublicKey, 0, NULL, &Handle))
        return CmspLastError(NTE_BAD_PUBLIC_KEY);
    Status = BCryptEncrypt(Handle, (UCHAR *)Key->Bytes, Key->Size, PaddingInfo, NULL, 0, NULL, 0, &Size, Flags);
    if (BCRYPT_SUCCESS(Status))
    {
        EncryptedKey->pbData = CryptMemAlloc(Size);
        if (!EncryptedKey->pbData)
            Status = STATUS_NO_MEMORY;
    }
    if (BCRYPT_SUCCESS(Status))
        Status = BCryptEncrypt(Handle, (UCHAR *)Key->Bytes, Key->Size, PaddingInfo, NULL, 0, EncryptedKey->pbData, Size,
                               &EncryptedKey->cbData, Flags);
    BCryptDestroyKey(Handle);
    return BCRYPT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

static DWORD
CmspCheckRecipient(const CMSG_RECIPIENT_ENCODE_INFO *Recipient)
{
    const CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO *KeyTrans = Recipient->pKeyTrans;

    /* TODO: key agreement and mail list recipients */
    if (Recipient->dwRecipientChoice != CMSG_KEY_TRANS_RECIPIENT)
        return NTE_NOT_SUPPORTED;
    if (!KeyTrans || KeyTrans->cbSize < sizeof(*KeyTrans) || !KeyTrans->KeyEncryptionAlgorithm.pszObjId)
        return E_INVALIDARG;
    if (KeyTrans->RecipientId.dwIdChoice != CERT_ID_ISSUER_SERIAL_NUMBER
        && KeyTrans->RecipientId.dwIdChoice != CERT_ID_KEY_IDENTIFIER)
        return E_INVALIDARG;
    return ERROR_SUCCESS;
}

static DWORD
CmspCopyRecipientId(CMSG_KEY_TRANS_RECIPIENT_INFO *Info, const CERT_ID *Id)
{
    DWORD Error;

    Info->RecipientId.dwIdChoice = Id->dwIdChoice;
    if (Id->dwIdChoice == CERT_ID_KEY_IDENTIFIER)
    {
        Info->dwVersion = CMSG_KEY_TRANS_CMS_VERSION;
        return CmspCopyBytes(&Info->RecipientId.KeyId, Id->KeyId.pbData, Id->KeyId.cbData);
    }
    assert(Id->dwIdChoice == CERT_ID_ISSUER_SERIAL_NUMBER);
    Info->dwVersion = CMSG_KEY_TRANS_PKCS_1_5_VERSION;
    Error = CmspCopyBytes(&Info->RecipientId.IssuerSerialNumber.Issuer, Id->IssuerSerialNumber.Issuer.pbData,
                          Id->IssuerSerialNumber.Issuer.cbData);
    if (Error)
        return Error;
    return CmspCopyBytes(&Info->RecipientId.IssuerSerialNumber.SerialNumber,
                         Id->IssuerSerialNumber.SerialNumber.pbData, Id->IssuerSerialNumber.SerialNumber.cbData);
}

static DWORD
CmspAddRecipients(CMS_ENVELOPE *Envelope, CMSG_CONTENT_ENCRYPT_INFO *Info, const CMS_CONTENT_KEY *Key)
{
    CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO *Source;
    CMSG_KEY_TRANS_RECIPIENT_INFO *Target;
    DWORD Error, i;
    BOOL Called;

    if (!Info->cRecipients)
        return ERROR_SUCCESS;
    Envelope->Recipients = CryptMemAlloc(Info->cRecipients * sizeof(*Envelope->Recipients));
    if (!Envelope->Recipients)
        return ERROR_OUTOFMEMORY;
    ZeroMemory(Envelope->Recipients, Info->cRecipients * sizeof(*Envelope->Recipients));
    for (i = 0; i < Info->cRecipients; i++)
    {
        Source = Info->rgCmsRecipients[i].pKeyTrans;
        Target = &Envelope->Recipients[i].Info;
        Envelope->Recipients[i].Choice = CMSG_KEY_TRANS_RECIPIENT;
        Envelope->RecipientCount++;
        Envelope->KeyTransCount++;
        Error = CmspCopyRecipientId(Target, &Source->RecipientId);
        if (!Error)
            Error = CmspCopyAlgorithm(&Target->KeyEncryptionAlgorithm, &Source->KeyEncryptionAlgorithm);
        if (!Error)
            Error = CmspCallExportKey(Info, i, &Target->EncryptedKey, &Called);
        if (!Error && !Called)
            Error = CmspEncryptKey(Source, Key, &Target->EncryptedKey);
        if (Error)
            return Error;
        if (Target->dwVersion != CMSG_KEY_TRANS_PKCS_1_5_VERSION)
            Envelope->Version = CMSG_ENVELOPED_DATA_CMS_VERSION;
    }
    return ERROR_SUCCESS;
}

static DWORD
CmspConvertCertificates(const CMSG_ENVELOPED_ENCODE_INFO *Info, BOOL Oaep, CMSG_RECIPIENT_ENCODE_INFO **Recipients)
{
    static char OaepIdentifier[] = szOID_RSAES_OAEP;
    CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO *KeyTrans;
    CMSG_RECIPIENT_ENCODE_INFO *List;
    const CERT_INFO *Certificate;
    DWORD i;

    if (Info->cRecipients > MAXLONG / (sizeof(*List) + sizeof(*KeyTrans)))
        return E_INVALIDARG;
    List = CryptMemAlloc(Info->cRecipients * (sizeof(*List) + sizeof(*KeyTrans)));
    if (!List)
        return ERROR_OUTOFMEMORY;
    ZeroMemory(List, Info->cRecipients * (sizeof(*List) + sizeof(*KeyTrans)));
    KeyTrans = (CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO *)(List + Info->cRecipients);
    for (i = 0; i < Info->cRecipients; i++)
    {
        Certificate = Info->rgpRecipientCert[i];
        List[i].dwRecipientChoice = CMSG_KEY_TRANS_RECIPIENT;
        List[i].pKeyTrans = &KeyTrans[i];
        KeyTrans[i].cbSize = sizeof(*KeyTrans);
        KeyTrans[i].KeyEncryptionAlgorithm = Certificate->SubjectPublicKeyInfo.Algorithm;
        if (Oaep && !strcmp(Certificate->SubjectPublicKeyInfo.Algorithm.pszObjId, szOID_RSA_RSA))
        {
            KeyTrans[i].KeyEncryptionAlgorithm.pszObjId = OaepIdentifier;
            KeyTrans[i].KeyEncryptionAlgorithm.Parameters.cbData = 0;
        }
        KeyTrans[i].hCryptProv = Info->hCryptProv;
        KeyTrans[i].RecipientPublicKey = Certificate->SubjectPublicKeyInfo.PublicKey;
        KeyTrans[i].RecipientId.dwIdChoice = CERT_ID_ISSUER_SERIAL_NUMBER;
        KeyTrans[i].RecipientId.IssuerSerialNumber.Issuer = Certificate->Issuer;
        KeyTrans[i].RecipientId.IssuerSerialNumber.SerialNumber = Certificate->SerialNumber;
    }
    *Recipients = List;
    return ERROR_SUCCESS;
}

static DWORD
CmspAddOriginator(CMS_ENVELOPE *Envelope, const CMSG_ENVELOPED_ENCODE_INFO *Info)
{
    CRYPT_ATTRIBUTES Attributes = { Info->cUnprotectedAttr, Info->rgUnprotectedAttr };
    DWORD Error, Size;
    BYTE *Encoded;

    /* TODO: attribute certificates of the originator */
    if (Info->cAttrCertEncoded)
        return NTE_NOT_SUPPORTED;
    Error = CmspAddBlobs(&Envelope->Certificates, Info->cCertEncoded, Info->rgCertEncoded);
    if (!Error)
        Error = CmspAddBlobs(&Envelope->Crls, Info->cCrlEncoded, Info->rgCrlEncoded);
    if (Error)
        return Error;
    if (Info->cUnprotectedAttr)
    {
        if (!Info->rgUnprotectedAttr)
            return E_INVALIDARG;
        if (!CryptEncodeObjectEx(PKCS_7_ASN_ENCODING, PKCS_ATTRIBUTES, &Attributes, CRYPT_ENCODE_ALLOC_FLAG, NULL,
                                 &Encoded, &Size))
            return CmspLastError(CRYPT_E_ASN1_ERROR);
        Error = CmspCopyBytes(&Envelope->UnprotectedAttributes, Encoded, Size);
        LocalFree(Encoded);
        if (Error)
            return Error;
    }
    if (Envelope->Certificates.Count || Envelope->Crls.Count || Envelope->UnprotectedAttributes.cbData)
        Envelope->Version = CMSG_ENVELOPED_DATA_CMS_VERSION;
    return ERROR_SUCCESS;
}

static DWORD
CmspCreateKeys(CMS_ENVELOPE *Envelope, const CMSG_ENVELOPED_ENCODE_INFO *Info, const CMS_CIPHER *Cipher,
               CMSG_RECIPIENT_ENCODE_INFO *Recipients)
{
    CMSG_CONTENT_ENCRYPT_INFO Encrypt = { sizeof(Encrypt) };
    CMS_CONTENT_KEY Key = { { 0 } };
    DWORD Error;
    BOOL Called;

    Encrypt.hCryptProv = Envelope->Provider;
    Encrypt.pvEncryptionAuxInfo = Info->pvEncryptionAuxInfo;
    Encrypt.cRecipients = Info->cRecipients;
    Encrypt.rgCmsRecipients = Recipients;
    Encrypt.pfnAlloc = CmspAllocate;
    Encrypt.pfnFree = CmspFree;
    Encrypt.ContentEncryptionAlgorithm = Envelope->ContentAlgorithm;
    Error = CmspCallGenerateKey(Envelope, &Encrypt, &Called);
    Envelope->ContentAlgorithm = Encrypt.ContentEncryptionAlgorithm;
    if (!Error && Called)
        Envelope->BlockSize = Cipher ? Cipher->BlockSize : CMS_MAX_BLOCK_SIZE;
    else if (!Error && !Cipher)
        Error = CRYPT_E_UNKNOWN_ALGO;
    else if (!Error)
        Error = CmspGenerateContentKey(Envelope, Cipher, Info->pvEncryptionAuxInfo, &Key);
    if (!Error)
    {
        Encrypt.hContentEncryptKey = Envelope->Key;
        Encrypt.ContentEncryptionAlgorithm = Envelope->ContentAlgorithm;
        Error = CmspAddRecipients(Envelope, &Encrypt, &Key);
    }
    SecureZeroMemory(&Key, sizeof(Key));
    return Error;
}

static DWORD
CmspOpenProvider(CMS_ENVELOPE *Envelope, HCRYPTPROV Provider, const CMS_CIPHER *Cipher)
{
    assert(!Envelope->Provider);
    if (!Provider)
    {
        Envelope->Provider = I_CryptGetDefaultCryptProv(Cipher ? Cipher->Algorithm : 0);
        return Envelope->Provider ? ERROR_SUCCESS : CmspLastError(NTE_PROV_TYPE_NOT_DEF);
    }
    if (!CryptContextAddRef(Provider, NULL, 0))
        return CmspLastError(NTE_BAD_UID);
    Envelope->Provider = Provider;
    return ERROR_SUCCESS;
}

DWORD
CmsEnvelopeCreate(const void *EncodeInfo, LPCSTR InnerType, CMS_ENVELOPE **Result)
{
    CMSG_ENVELOPED_ENCODE_INFO Info = { 0 };
    CMSG_RECIPIENT_ENCODE_INFO *Converted = NULL;
    const CMS_CIPHER *Cipher;
    CMS_ENVELOPE *Envelope;
    DWORD Size = *(const DWORD *)EncodeInfo, Error = ERROR_SUCCESS, i;

    if (Size != FIELD_OFFSET(CMSG_ENVELOPED_ENCODE_INFO, rgCmsRecipients) && Size != sizeof(Info))
        return E_INVALIDARG;
    memcpy(&Info, EncodeInfo, Size);
    Cipher = CmspFindCipher(Info.ContentEncryptionAlgorithm.pszObjId);
    if (!Info.ContentEncryptionAlgorithm.pszObjId
        || (!Cipher && !CertOIDToAlgId(Info.ContentEncryptionAlgorithm.pszObjId)))
        return CRYPT_E_UNKNOWN_ALGO;
    if (Info.cRecipients && !Info.rgpRecipientCert && !Info.rgCmsRecipients)
        return E_INVALIDARG;
    if (Info.cRecipients && !Info.rgCmsRecipients)
    {
        Error = CmspConvertCertificates(&Info, CmspIsAes(Cipher), &Converted);
        if (Error)
            return Error;
        Info.rgCmsRecipients = Converted;
    }
    for (i = 0; i < Info.cRecipients && !Error; i++)
        Error = CmspCheckRecipient(&Info.rgCmsRecipients[i]);
    Envelope = Error ? NULL : CryptMemAlloc(sizeof(*Envelope));
    if (!Envelope)
    {
        CryptMemFree(Converted);
        return Error ? Error : ERROR_OUTOFMEMORY;
    }
    ZeroMemory(Envelope, sizeof(*Envelope));
    Envelope->Version = CMSG_ENVELOPED_DATA_PKCS_1_5_VERSION;
    Error = CmspCopyString(&Envelope->ContentType, InnerType ? InnerType : szOID_RSA_data);
    if (!Error)
        Error = CmspCopyAlgorithm(&Envelope->ContentAlgorithm, &Info.ContentEncryptionAlgorithm);
    if (!Error)
        Error = CmspOpenProvider(Envelope, Info.hCryptProv, Cipher);
    if (!Error)
        Error = CmspAddOriginator(Envelope, &Info);
    if (!Error)
        Error = CmspCreateKeys(Envelope, &Info, Cipher, Info.rgCmsRecipients);
    CryptMemFree(Converted);
    if (Error)
        CmsEnvelopeFree(Envelope);
    else
        *Result = Envelope;
    return Error;
}

DWORD
CmsEnvelopeEncrypt(CMS_ENVELOPE *Envelope, const BYTE *Data, DWORD Size)
{
    DWORD Capacity, Error = ERROR_SUCCESS;
    BYTE *Buffer;

    assert(Envelope->Key);
    assert(!Envelope->Content.pbData);
    if (!Size)
        return ERROR_SUCCESS;
    if (Size > MAXLONG - CMS_MAX_BLOCK_SIZE)
        return CRYPT_E_ASN1_LARGE;
    Capacity = Size + Envelope->BlockSize;
    Buffer = CryptMemAlloc(Capacity);
    if (!Buffer)
        return ERROR_OUTOFMEMORY;
    memcpy(Buffer, Data, Size);
    if (!CryptEncrypt(Envelope->Key, 0, TRUE, 0, Buffer, &Size, Capacity))
        Error = CmspLastError(NTE_FAIL);
    if (Error)
    {
        SecureZeroMemory(Buffer, Capacity);
        CryptMemFree(Buffer);
        return Error;
    }
    assert(Size <= Capacity);
    Envelope->Content.pbData = Buffer;
    Envelope->Content.cbData = Size;
    return ERROR_SUCCESS;
}

static void
CmspWriteRecipient(DER_WRITER *Writer, const CMSG_KEY_TRANS_RECIPIENT_INFO *Info)
{
    DER_WRITER Body = { 0 }, Identity = { 0 };

    DerWriteInteger(&Body, Info->dwVersion);
    if (Info->RecipientId.dwIdChoice == CERT_ID_KEY_IDENTIFIER)
    {
        DerWriteElement(&Body, DER_CONTEXT(0), Info->RecipientId.KeyId.pbData, Info->RecipientId.KeyId.cbData);
    }
    else
    {
        DerWriteBytes(&Identity, Info->RecipientId.IssuerSerialNumber.Issuer.pbData,
                      Info->RecipientId.IssuerSerialNumber.Issuer.cbData);
        DerWriteReversed(&Identity, DER_INTEGER, &Info->RecipientId.IssuerSerialNumber.SerialNumber);
        DerWriteNested(&Body, DER_SEQUENCE, &Identity);
    }
    DerWriteAlgorithm(&Body, &Info->KeyEncryptionAlgorithm);
    DerWriteElement(&Body, DER_OCTET_STRING, Info->EncryptedKey.pbData, Info->EncryptedKey.cbData);
    DerWriteNested(Writer, DER_SEQUENCE, &Body);
}

static void
CmspWriteBlobs(DER_WRITER *Writer, BYTE Tag, const CMS_BLOB_LIST *List)
{
    DER_WRITER Body = { 0 };
    DWORD i;

    if (!List->Count)
        return;
    for (i = 0; i < List->Count; i++)
        DerWriteBytes(&Body, List->Blobs[i].pbData, List->Blobs[i].cbData);
    DerWriteNested(Writer, Tag, &Body);
}

static void
CmspWriteEnvelope(DER_WRITER *Writer, const CMS_ENVELOPE *Envelope)
{
    DER_WRITER Body = { 0 }, Inner = { 0 };
    DWORD i;

    DerWriteInteger(&Body, Envelope->Version);
    if (Envelope->Certificates.Count || Envelope->Crls.Count)
    {
        CmspWriteBlobs(&Inner, DER_CONTEXT_CONSTRUCTED(0), &Envelope->Certificates);
        CmspWriteBlobs(&Inner, DER_CONTEXT_CONSTRUCTED(1), &Envelope->Crls);
        DerWriteNested(&Body, DER_CONTEXT_CONSTRUCTED(0), &Inner);
    }
    for (i = 0; i < Envelope->RecipientCount; i++)
        CmspWriteRecipient(&Inner, &Envelope->Recipients[i].Info);
    DerWriteNested(&Body, DER_SET, &Inner);
    DerWriteIdentifier(&Inner, Envelope->ContentType);
    DerWriteAlgorithm(&Inner, &Envelope->ContentAlgorithm);
    DerWriteElement(&Inner, DER_CONTEXT(0), Envelope->Content.pbData, Envelope->Content.cbData);
    DerWriteNested(&Body, DER_SEQUENCE, &Inner);
    if (Envelope->UnprotectedAttributes.cbData)
    {
        i = Body.Size;
        DerWriteBytes(&Body, Envelope->UnprotectedAttributes.pbData, Envelope->UnprotectedAttributes.cbData);
        if (!Body.Error)
            Body.Data[i] = DER_CONTEXT_CONSTRUCTED(1);
    }
    DerWriteNested(Writer, DER_SEQUENCE, &Body);
}

static DWORD
CmspReturnBytes(const void *Source, DWORD Size, void *Data, DWORD *DataSize)
{
    DWORD Available = *DataSize;

    *DataSize = Size;
    if (!Data)
        return ERROR_SUCCESS;
    if (Available < Size)
        return ERROR_MORE_DATA;
    if (Size)
        memcpy(Data, Source, Size);
    return ERROR_SUCCESS;
}

DWORD
CmsEnvelopeEncode(const CMS_ENVELOPE *Envelope, BOOL Bare, void *Data, DWORD *DataSize)
{
    DER_WRITER Writer = { 0 }, Outer = { 0 }, Body = { 0 };
    DWORD Error;

    CmspWriteEnvelope(&Writer, Envelope);
    if (!Bare)
    {
        DerWriteIdentifier(&Body, szOID_RSA_envelopedData);
        DerWriteNested(&Body, DER_CONTEXT_CONSTRUCTED(0), &Writer);
        DerWriteNested(&Outer, DER_SEQUENCE, &Body);
        Writer = Outer;
    }
    Error = Writer.Error ? Writer.Error : CmspReturnBytes(Writer.Data, Writer.Size, Data, DataSize);
    CryptMemFree(Writer.Data);
    return Error;
}

static DWORD
CmspReadRecipientId(DER_READER *Reader, CERT_ID *Id)
{
    CRYPT_DATA_BLOB *Serial = &Id->IssuerSerialNumber.SerialNumber;
    DER_READER Body, Element;
    const BYTE *Start;
    DWORD Error, i;
    BYTE Byte;

    if (DerNextIs(Reader, DER_CONTEXT(0)))
    {
        Id->dwIdChoice = CERT_ID_KEY_IDENTIFIER;
        Error = DerExpectElement(Reader, DER_CONTEXT(0), &Body);
        return Error ? Error : CmspCopyReader(&Id->KeyId, &Body);
    }
    Id->dwIdChoice = CERT_ID_ISSUER_SERIAL_NUMBER;
    Error = DerExpectElement(Reader, DER_SEQUENCE, &Body);
    Start = Body.Position;
    if (!Error)
        Error = DerExpectElement(&Body, DER_SEQUENCE, &Element);
    if (!Error)
        Error = CmspCopyBytes(&Id->IssuerSerialNumber.Issuer, Start, (DWORD)(Body.Position - Start));
    if (!Error)
        Error = DerExpectElement(&Body, DER_INTEGER, &Element);
    if (!Error)
        Error = CmspCopyReader(Serial, &Element);
    if (Error)
        return Error;
    for (i = 0; i < Serial->cbData / 2; i++)
    {
        Byte = Serial->pbData[i];
        Serial->pbData[i] = Serial->pbData[Serial->cbData - 1 - i];
        Serial->pbData[Serial->cbData - 1 - i] = Byte;
    }
    return ERROR_SUCCESS;
}

static DWORD
CmspReadRecipient(DER_READER *Reader, CMS_RECIPIENT *Recipient)
{
    CMSG_KEY_TRANS_RECIPIENT_INFO *Info = &Recipient->Info;
    DER_READER Body, Key;
    DWORD Error;
    BYTE Tag;

    Error = DerReadElement(Reader, 0, &Tag, &Body);
    if (Error)
        return Error;
    if (Tag != DER_SEQUENCE)
    {
        /* TODO: key agreement, key encryption key, password and other recipients */
        if (Tag < DER_CONTEXT_CONSTRUCTED(1) || Tag > DER_CONTEXT_CONSTRUCTED(4))
            return CRYPT_E_ASN1_BADTAG;
        Recipient->Choice = Tag - DER_CONTEXT_CONSTRUCTED(0) + CMSG_KEY_TRANS_RECIPIENT;
        return ERROR_SUCCESS;
    }
    Recipient->Choice = CMSG_KEY_TRANS_RECIPIENT;
    Error = DerReadNumber(&Body, &Info->dwVersion);
    if (!Error)
        Error = CmspReadRecipientId(&Body, &Info->RecipientId);
    if (!Error)
        Error = CmspReadAlgorithm(&Body, &Info->KeyEncryptionAlgorithm);
    if (!Error)
        Error = DerExpectElement(&Body, DER_OCTET_STRING, &Key);
    return Error ? Error : CmspCopyReader(&Info->EncryptedKey, &Key);
}

static DWORD
CmspReadRecipients(DER_READER *Reader, CMS_ENVELOPE *Envelope)
{
    CMS_RECIPIENT *Recipients;
    DWORD Error;

    while (!DerAtEnd(Reader))
    {
        Recipients = CryptMemRealloc(Envelope->Recipients, (Envelope->RecipientCount + 1) * sizeof(*Recipients));
        if (!Recipients)
            return ERROR_OUTOFMEMORY;
        Envelope->Recipients = Recipients;
        Recipients += Envelope->RecipientCount++;
        ZeroMemory(Recipients, sizeof(*Recipients));
        Error = CmspReadRecipient(Reader, Recipients);
        if (Error)
            return Error;
        if (Recipients->Choice == CMSG_KEY_TRANS_RECIPIENT)
            Envelope->KeyTransCount++;
    }
    return ERROR_SUCCESS;
}

static DWORD
CmspReadBlobs(DER_READER *Reader, CMS_BLOB_LIST *List)
{
    const BYTE *Start;
    DER_READER Body;
    DWORD Error;
    BYTE Tag;

    while (!DerAtEnd(Reader))
    {
        Start = Reader->Position;
        Error = DerReadElement(Reader, 0, &Tag, &Body);
        if (!Error && Tag == DER_SEQUENCE)
            Error = CmspAddBlob(List, Start, (DWORD)(Reader->Position - Start));
        if (Error)
            return Error;
    }
    return ERROR_SUCCESS;
}

static DWORD
CmspReadOriginator(DER_READER *Reader, CMS_ENVELOPE *Envelope)
{
    DER_READER Body;
    DWORD Error = ERROR_SUCCESS;

    if (DerNextIs(Reader, DER_CONTEXT_CONSTRUCTED(0)))
    {
        Error = DerExpectElement(Reader, DER_CONTEXT_CONSTRUCTED(0), &Body);
        if (!Error)
            Error = CmspReadBlobs(&Body, &Envelope->Certificates);
    }
    if (!Error && DerNextIs(Reader, DER_CONTEXT_CONSTRUCTED(1)))
    {
        Error = DerExpectElement(Reader, DER_CONTEXT_CONSTRUCTED(1), &Body);
        if (!Error)
            Error = CmspReadBlobs(&Body, &Envelope->Crls);
    }
    return Error;
}

static DWORD
CmspReadOctetPieces(DER_READER *Reader, DWORD Depth, DER_WRITER *Content)
{
    DER_READER Body;
    DWORD Error;
    BYTE Tag;

    if (Depth >= DER_MAX_DEPTH)
        return CRYPT_E_ASN1_CORRUPT;
    while (!DerAtEnd(Reader))
    {
        Error = DerReadElement(Reader, Depth, &Tag, &Body);
        if (Error)
            return Error;
        if (Tag == DER_OCTET_STRING)
            DerWriteBytes(Content, Body.Position, (DWORD)(Body.End - Body.Position));
        else if (Tag == (DER_OCTET_STRING | DER_CONSTRUCTED))
            Error = CmspReadOctetPieces(&Body, Depth + 1, Content);
        else
            Error = CRYPT_E_ASN1_BADTAG;
        if (Error)
            return Error;
    }
    return Content->Error;
}

static DWORD
CmspReadContent(DER_READER *Reader, CMS_ENVELOPE *Envelope)
{
    DER_WRITER Content = { 0 };
    DER_READER Body;
    DWORD Error;
    BYTE Tag;

    Error = CmspReadIdentifier(Reader, &Envelope->ContentType);
    if (!Error)
        Error = CmspReadAlgorithm(Reader, &Envelope->ContentAlgorithm);
    if (Error || DerAtEnd(Reader))
        return Error;
    Error = DerReadElement(Reader, 0, &Tag, &Body);
    if (Error)
        return Error;
    if (Tag == DER_CONTEXT(0))
        return CmspCopyReader(&Envelope->Content, &Body);
    if (Tag != DER_CONTEXT_CONSTRUCTED(0))
        return CRYPT_E_ASN1_BADTAG;
    Error = CmspReadOctetPieces(&Body, 0, &Content);
    if (Error)
    {
        CryptMemFree(Content.Data);
        return Error;
    }
    Envelope->Content.pbData = Content.Data;
    Envelope->Content.cbData = Content.Size;
    return ERROR_SUCCESS;
}

static DWORD
CmspReadEnvelope(DER_READER *Reader, CMS_ENVELOPE *Envelope)
{
    DER_READER Body, Element;
    const BYTE *Start;
    DWORD Error;

    Error = DerExpectElement(Reader, DER_SEQUENCE, &Body);
    if (!Error)
        Error = DerReadNumber(&Body, &Envelope->Version);
    if (!Error && DerNextIs(&Body, DER_CONTEXT_CONSTRUCTED(0)))
    {
        Error = DerExpectElement(&Body, DER_CONTEXT_CONSTRUCTED(0), &Element);
        if (!Error)
            Error = CmspReadOriginator(&Element, Envelope);
    }
    if (!Error)
        Error = DerExpectElement(&Body, DER_SET, &Element);
    if (!Error)
        Error = CmspReadRecipients(&Element, Envelope);
    if (!Error)
        Error = DerExpectElement(&Body, DER_SEQUENCE, &Element);
    if (!Error)
        Error = CmspReadContent(&Element, Envelope);
    if (Error || !DerNextIs(&Body, DER_CONTEXT_CONSTRUCTED(1)))
        return Error;
    Start = Body.Position;
    Error = DerExpectElement(&Body, DER_CONTEXT_CONSTRUCTED(1), &Element);
    if (!Error)
        Error = CmspCopyBytes(&Envelope->UnprotectedAttributes, Start, (DWORD)(Body.Position - Start));
    if (!Error)
        Envelope->UnprotectedAttributes.pbData[0] = DER_SET;
    return Error;
}

DWORD
CmsEnvelopeDecode(const BYTE *Data, DWORD Size, CMS_ENVELOPE **Result)
{
    DER_READER Reader = { Data, Data + Size };
    CMS_ENVELOPE *Envelope;
    DWORD Error;

    Envelope = CryptMemAlloc(sizeof(*Envelope));
    if (!Envelope)
        return ERROR_OUTOFMEMORY;
    ZeroMemory(Envelope, sizeof(*Envelope));
    Error = CmspReadEnvelope(&Reader, Envelope);
    if (Error)
        CmsEnvelopeFree(Envelope);
    else
        *Result = Envelope;
    return Error;
}

DWORD
CmsEnvelopeSetContent(CMS_ENVELOPE *Envelope, const BYTE *Data, DWORD Size)
{
    CRYPT_DATA_BLOB Content = { 0 };
    DWORD Error;

    assert(!Envelope->Decrypted);
    Error = CmspCopyBytes(&Content, Data, Size);
    if (Error)
        return Error;
    CryptMemFree(Envelope->Content.pbData);
    Envelope->Content = Content;
    return ERROR_SUCCESS;
}

static DWORD
CmspDecryptKeyWithProvider(const CMSG_CTRL_DECRYPT_PARA *Parameters, const CMSG_KEY_TRANS_RECIPIENT_INFO *Recipient,
                           BOOL Oaep, BYTE *Buffer, DWORD *Size)
{
    DWORD Error = ERROR_SUCCESS, i;
    HCRYPTKEY Key;

    if (!CryptGetUserKey(Parameters->hCryptProv, Parameters->dwKeySpec ? Parameters->dwKeySpec : AT_KEYEXCHANGE, &Key))
        return CmspLastError(NTE_NO_KEY);
    *Size = Recipient->EncryptedKey.cbData;
    for (i = 0; i < *Size; i++)
        Buffer[i] = Recipient->EncryptedKey.pbData[*Size - 1 - i];
    if (!CryptDecrypt(Key, 0, TRUE, Oaep ? CRYPT_OAEP : 0, Buffer, Size))
        Error = CmspLastError(NTE_FAIL);
    CryptDestroyKey(Key);
    return Error;
}

static DWORD
CmspDecryptKey(const CMSG_CTRL_DECRYPT_PARA *Parameters, const CMSG_KEY_TRANS_RECIPIENT_INFO *Recipient,
               CMS_CONTENT_KEY *Key)
{
    DWORD Error = ERROR_SUCCESS, Size = 0;
    OAEP_PADDING Padding;
    BYTE *Buffer;
    BOOL Oaep;

    Oaep = !strcmp(Recipient->KeyEncryptionAlgorithm.pszObjId, szOID_RSAES_OAEP);
    if (!Oaep && strcmp(Recipient->KeyEncryptionAlgorithm.pszObjId, szOID_RSA_RSA))
        return CRYPT_E_UNKNOWN_ALGO;
    if (Oaep)
        Error = CmspReadOaepPadding(&Recipient->KeyEncryptionAlgorithm.Parameters, &Padding);
    if (Error)
        return Error;
    if (!Recipient->EncryptedKey.cbData)
        return NTE_BAD_DATA;
    Buffer = CryptMemAlloc(Recipient->EncryptedKey.cbData);
    if (!Buffer)
        return ERROR_OUTOFMEMORY;
    if (Parameters->dwKeySpec == CERT_NCRYPT_KEY_SPEC)
        Error = NCryptDecrypt(Parameters->hCryptProv, Recipient->EncryptedKey.pbData, Recipient->EncryptedKey.cbData,
                              Oaep ? &Padding.Info : NULL, Buffer, Recipient->EncryptedKey.cbData, &Size,
                              Oaep ? NCRYPT_PAD_OAEP_FLAG : NCRYPT_PAD_PKCS1_FLAG);
    else if (Oaep && !Padding.IsDefault)
        Error = NTE_BAD_TYPE;
    else
        Error = CmspDecryptKeyWithProvider(Parameters, Recipient, Oaep, Buffer, &Size);
    if (!Error && Size > sizeof(Key->Bytes))
        Error = NTE_BAD_LEN;
    if (!Error)
    {
        memcpy(Key->Bytes, Buffer, Size);
        Key->Size = Size;
    }
    SecureZeroMemory(Buffer, Recipient->EncryptedKey.cbData);
    CryptMemFree(Buffer);
    return Error;
}

static DWORD
CmspCallImportKey(CMS_ENVELOPE *Envelope, const CMSG_CTRL_DECRYPT_PARA *Parameters,
                  CMSG_KEY_TRANS_RECIPIENT_INFO *Recipient, BOOL *Called)
{
    static HCRYPTOIDFUNCSET Set;
    CMSG_CTRL_KEY_TRANS_DECRYPT_PARA Decrypt = { sizeof(Decrypt), Parameters->hCryptProv, Parameters->dwKeySpec,
                                                 Recipient, Parameters->dwRecipientIndex };
    PFN_CMSG_IMPORT_KEY_TRANS Function = NULL;
    HCRYPTOIDFUNCADDR Address = NULL;
    DWORD Error = ERROR_SUCCESS;

    if (!Set)
        Set = CryptInitOIDFunctionSet(CMSG_OID_IMPORT_KEY_TRANS_FUNC, 0);
    *Called = CryptGetOIDFunctionAddress(Set, X509_ASN_ENCODING, Envelope->ContentAlgorithm.pszObjId, 0,
                                         (void **)&Function, &Address) && Function;
    if (!*Called)
        return ERROR_SUCCESS;
    if (!Function(&Envelope->ContentAlgorithm, &Decrypt, 0, NULL, &Envelope->Key))
        Error = CmspLastError(NTE_FAIL);
    CryptFreeOIDFunctionAddress(Address, 0);
    return Error;
}

static DWORD
CmspDecryptContent(CMS_ENVELOPE *Envelope)
{
    CRYPT_DATA_BLOB Content = { 0 };
    DWORD Error;

    assert(Envelope->Key);
    if (!Envelope->Content.cbData)
        return ERROR_SUCCESS;
    Error = CmspCopyBytes(&Content, Envelope->Content.pbData, Envelope->Content.cbData);
    if (Error)
        return Error;
    if (!CryptDecrypt(Envelope->Key, 0, TRUE, 0, Content.pbData, &Content.cbData))
    {
        Error = CmspLastError(NTE_BAD_DATA);
        SecureZeroMemory(Content.pbData, Envelope->Content.cbData);
        CryptMemFree(Content.pbData);
        return Error;
    }
    assert(Content.cbData <= Envelope->Content.cbData);
    CryptMemFree(Envelope->Content.pbData);
    Envelope->Content = Content;
    return ERROR_SUCCESS;
}

DWORD
CmsEnvelopeDecrypt(CMS_ENVELOPE *Envelope, const CMSG_CTRL_DECRYPT_PARA *Parameters)
{
    const CMS_CIPHER *Cipher = CmspFindCipher(Envelope->ContentAlgorithm.pszObjId);
    CMSG_KEY_TRANS_RECIPIENT_INFO *Recipient;
    CMS_CONTENT_KEY Key = { { 0 } };
    DWORD Error, Index = 0, i;
    BOOL Called;

    if (Parameters->dwRecipientIndex >= Envelope->KeyTransCount)
        return CRYPT_E_INVALID_INDEX;
    if (Envelope->Decrypted)
        return CRYPT_E_ALREADY_DECRYPTED;
    if (!Parameters->hCryptProv)
        return CmspIsAes(Cipher) ? NTE_INVALID_PARAMETER : ERROR_INVALID_PARAMETER;
    for (i = 0; i < Envelope->RecipientCount; i++)
    {
        if (Envelope->Recipients[i].Choice == CMSG_KEY_TRANS_RECIPIENT && Index++ == Parameters->dwRecipientIndex)
            break;
    }
    assert(i < Envelope->RecipientCount);
    Recipient = &Envelope->Recipients[i].Info;
    Error = CmspCallImportKey(Envelope, Parameters, Recipient, &Called);
    if (!Error && !Called)
    {
        Error = Cipher ? CmspDecryptKey(Parameters, Recipient, &Key) : CRYPT_E_UNKNOWN_ALGO;
        if (!Error)
            Error = CmspOpenProvider(Envelope, 0, Cipher);
        if (!Error)
            Error = CmspImportContentKey(Envelope, Cipher, &Key);
        SecureZeroMemory(&Key, sizeof(Key));
    }
    if (!Error)
        Error = CmspDecryptContent(Envelope);
    if (Envelope->Key)
        CryptDestroyKey(Envelope->Key);
    if (Envelope->Provider)
        CryptReleaseContext(Envelope->Provider, 0);
    Envelope->Key = 0;
    Envelope->Provider = 0;
    if (Error)
        return Error;
    Envelope->Decrypted = TRUE;
    Envelope->UsedRecipient = Parameters->dwRecipientIndex;
    return ERROR_SUCCESS;
}

typedef struct _PACKED_OUTPUT
{
    BYTE *Data;
    DWORD Size;
} PACKED_OUTPUT;

static void *
PackBytes(PACKED_OUTPUT *Output, const void *Source, DWORD Size)
{
    BYTE *Target = Output->Data ? Output->Data + Output->Size : NULL;

    if (Target && Size)
        memcpy(Target, Source, Size);
    Output->Size += (Size + 7) & ~7;
    return Target;
}

static void
PackBlob(PACKED_OUTPUT *Output, CRYPT_DATA_BLOB *Target, const CRYPT_DATA_BLOB *Source)
{
    Target->cbData = Source->cbData;
    Target->pbData = Source->cbData ? PackBytes(Output, Source->pbData, Source->cbData) : NULL;
}

static void
PackAlgorithm(PACKED_OUTPUT *Output, CRYPT_ALGORITHM_IDENTIFIER *Target, const CRYPT_ALGORITHM_IDENTIFIER *Source)
{
    Target->pszObjId = PackBytes(Output, Source->pszObjId, (DWORD)strlen(Source->pszObjId) + 1);
    PackBlob(Output, &Target->Parameters, &Source->Parameters);
}

static void
PackKeyTrans(PACKED_OUTPUT *Output, const CMSG_KEY_TRANS_RECIPIENT_INFO *Info)
{
    CMSG_CMS_RECIPIENT_INFO Header = { CMSG_KEY_TRANS_RECIPIENT };
    CMSG_KEY_TRANS_RECIPIENT_INFO Copy = *Info;
    BYTE *HeaderTarget, *CopyTarget;

    HeaderTarget = PackBytes(Output, &Header, sizeof(Header));
    CopyTarget = PackBytes(Output, &Copy, sizeof(Copy));
    if (Info->RecipientId.dwIdChoice == CERT_ID_KEY_IDENTIFIER)
    {
        PackBlob(Output, &Copy.RecipientId.KeyId, &Info->RecipientId.KeyId);
    }
    else
    {
        PackBlob(Output, &Copy.RecipientId.IssuerSerialNumber.Issuer, &Info->RecipientId.IssuerSerialNumber.Issuer);
        PackBlob(Output, &Copy.RecipientId.IssuerSerialNumber.SerialNumber,
                 &Info->RecipientId.IssuerSerialNumber.SerialNumber);
    }
    PackAlgorithm(Output, &Copy.KeyEncryptionAlgorithm, &Info->KeyEncryptionAlgorithm);
    PackBlob(Output, &Copy.EncryptedKey, &Info->EncryptedKey);
    if (!Output->Data)
        return;
    Header.pKeyTrans = (CMSG_KEY_TRANS_RECIPIENT_INFO *)CopyTarget;
    memcpy(HeaderTarget, &Header, sizeof(Header));
    memcpy(CopyTarget, &Copy, sizeof(Copy));
}

static void
PackCertInfo(PACKED_OUTPUT *Output, const CMSG_KEY_TRANS_RECIPIENT_INFO *Info, const CRYPT_DATA_BLOB *KeyIdName)
{
    static BYTE ZeroSerial;
    CRYPT_DATA_BLOB Zero = { sizeof(ZeroSerial), &ZeroSerial };
    CERT_INFO Certificate = { 0 };
    BOOL ByKey = Info->RecipientId.dwIdChoice == CERT_ID_KEY_IDENTIFIER;
    BYTE *Target;

    Target = PackBytes(Output, &Certificate, sizeof(Certificate));
    PackBlob(Output, &Certificate.Issuer, ByKey ? KeyIdName : &Info->RecipientId.IssuerSerialNumber.Issuer);
    PackBlob(Output, &Certificate.SerialNumber,
             ByKey ? &Zero : &Info->RecipientId.IssuerSerialNumber.SerialNumber);
    if (Target)
        memcpy(Target, &Certificate, sizeof(Certificate));
}

static void
PackEnvelopeAlgorithm(PACKED_OUTPUT *Output, const CRYPT_ALGORITHM_IDENTIFIER *Algorithm)
{
    CRYPT_ALGORITHM_IDENTIFIER Copy = { 0 };
    BYTE *Target;

    Target = PackBytes(Output, &Copy, sizeof(Copy));
    PackAlgorithm(Output, &Copy, Algorithm);
    if (Target)
        memcpy(Target, &Copy, sizeof(Copy));
}

static DWORD
CmspReturnPacked(const CMS_ENVELOPE *Envelope, DWORD Parameter, const CMSG_KEY_TRANS_RECIPIENT_INFO *Recipient,
                 void *Data, DWORD *DataSize)
{
    DER_WRITER Name = { 0 }, Attribute = { 0 }, Set = { 0 };
    PACKED_OUTPUT Output = { NULL };
    CRYPT_DATA_BLOB KeyIdName;
    DWORD Available = *DataSize;
    BOOL Again;

    if (Parameter == CMSG_RECIPIENT_INFO_PARAM && Recipient->RecipientId.dwIdChoice == CERT_ID_KEY_IDENTIFIER)
    {
        DerWriteIdentifier(&Attribute, szOID_KEYID_RDN);
        DerWriteElement(&Attribute, DER_OCTET_STRING, Recipient->RecipientId.KeyId.pbData,
                        Recipient->RecipientId.KeyId.cbData);
        DerWriteNested(&Set, DER_SEQUENCE, &Attribute);
        DerWriteNested(&Attribute, DER_SET, &Set);
        DerWriteNested(&Name, DER_SEQUENCE, &Attribute);
    }
    if (Name.Error)
    {
        CryptMemFree(Name.Data);
        return Name.Error;
    }
    KeyIdName.cbData = Name.Size;
    KeyIdName.pbData = Name.Data;
    do
    {
        Again = !Output.Data && Data;
        if (Parameter == CMSG_ENVELOPE_ALGORITHM_PARAM)
            PackEnvelopeAlgorithm(&Output, &Envelope->ContentAlgorithm);
        else if (Parameter == CMSG_RECIPIENT_INFO_PARAM)
            PackCertInfo(&Output, Recipient, &KeyIdName);
        else
            PackKeyTrans(&Output, Recipient);
        *DataSize = Output.Size;
        if (Again && Available < Output.Size)
        {
            CryptMemFree(Name.Data);
            return ERROR_MORE_DATA;
        }
        if (Again)
        {
            Output.Data = Data;
            Output.Size = 0;
        }
    } while (Again);
    CryptMemFree(Name.Data);
    return ERROR_SUCCESS;
}

static DWORD
CmspReturnAttributes(const CRYPT_DATA_BLOB *Encoded, void *Data, DWORD *DataSize)
{
    if (!Encoded->cbData)
        return CRYPT_E_ATTRIBUTES_MISSING;
    if (!CryptDecodeObjectEx(PKCS_7_ASN_ENCODING, PKCS_ATTRIBUTES, Encoded->pbData, Encoded->cbData, 0, NULL, Data,
                             DataSize))
        return CmspLastError(CRYPT_E_ASN1_CORRUPT);
    return ERROR_SUCCESS;
}

static DWORD
CmspReturnBlob(const CMS_BLOB_LIST *List, DWORD Index, void *Data, DWORD *DataSize)
{
    if (Index >= List->Count)
        return CRYPT_E_INVALID_INDEX;
    return CmspReturnBytes(List->Blobs[Index].pbData, List->Blobs[Index].cbData, Data, DataSize);
}

static const CMSG_KEY_TRANS_RECIPIENT_INFO *
CmspFindKeyTrans(const CMS_ENVELOPE *Envelope, DWORD Index)
{
    DWORD i;

    for (i = 0; i < Envelope->RecipientCount; i++)
    {
        if (Envelope->Recipients[i].Choice == CMSG_KEY_TRANS_RECIPIENT && !Index--)
            return &Envelope->Recipients[i].Info;
    }
    return NULL;
}

DWORD
CmsEnvelopeGetParam(const CMS_ENVELOPE *Envelope, DWORD Parameter, DWORD Index, void *Data, DWORD *DataSize)
{
    static const DWORD Type = CMSG_ENVELOPED, Zero = 0;
    const CMSG_KEY_TRANS_RECIPIENT_INFO *Recipient;

    switch (Parameter)
    {
        case CMSG_TYPE_PARAM:
            return CmspReturnBytes(&Type, sizeof(Type), Data, DataSize);
        case CMSG_CONTENT_PARAM:
            return CmspReturnBytes(Envelope->Content.pbData, Envelope->Content.cbData, Data, DataSize);
        case CMSG_INNER_CONTENT_TYPE_PARAM:
            return CmspReturnBytes(Envelope->ContentType, (DWORD)strlen(Envelope->ContentType) + 1, Data, DataSize);
        case CMSG_CERT_COUNT_PARAM:
            return CmspReturnBytes(&Envelope->Certificates.Count, sizeof(DWORD), Data, DataSize);
        case CMSG_CERT_PARAM:
            return CmspReturnBlob(&Envelope->Certificates, Index, Data, DataSize);
        case CMSG_CRL_COUNT_PARAM:
            return CmspReturnBytes(&Envelope->Crls.Count, sizeof(DWORD), Data, DataSize);
        case CMSG_CRL_PARAM:
            return CmspReturnBlob(&Envelope->Crls, Index, Data, DataSize);
        case CMSG_ENVELOPE_ALGORITHM_PARAM:
            return CmspReturnPacked(Envelope, Parameter, NULL, Data, DataSize);
        case CMSG_RECIPIENT_COUNT_PARAM:
            return CmspReturnBytes(&Envelope->KeyTransCount, sizeof(DWORD), Data, DataSize);
        case CMSG_RECIPIENT_INDEX_PARAM:
        case CMSG_CMS_RECIPIENT_INDEX_PARAM:
            return CmspReturnBytes(&Envelope->UsedRecipient, sizeof(DWORD), Data, DataSize);
        case CMSG_RECIPIENT_INFO_PARAM:
            Recipient = CmspFindKeyTrans(Envelope, Index);
            return Recipient ? CmspReturnPacked(Envelope, Parameter, Recipient, Data, DataSize)
                             : CRYPT_E_INVALID_INDEX;
        case CMSG_VERSION_PARAM:
            return CmspReturnBytes(&Envelope->Version, sizeof(DWORD), Data, DataSize);
        case CMSG_ATTR_CERT_COUNT_PARAM:
            return CmspReturnBytes(&Zero, sizeof(Zero), Data, DataSize);
        case CMSG_ATTR_CERT_PARAM:
        case CMSG_CMS_RECIPIENT_ENCRYPTED_KEY_INDEX_PARAM:
            return CRYPT_E_INVALID_INDEX;
        case CMSG_CMS_RECIPIENT_COUNT_PARAM:
            return CmspReturnBytes(&Envelope->RecipientCount, sizeof(DWORD), Data, DataSize);
        case CMSG_CMS_RECIPIENT_INFO_PARAM:
            if (Index >= Envelope->RecipientCount)
                return CRYPT_E_INVALID_INDEX;
            if (Envelope->Recipients[Index].Choice != CMSG_KEY_TRANS_RECIPIENT)
                return NTE_NOT_SUPPORTED;
            return CmspReturnPacked(Envelope, Parameter, &Envelope->Recipients[Index].Info, Data, DataSize);
        case CMSG_UNPROTECTED_ATTR_PARAM:
            return CmspReturnAttributes(&Envelope->UnprotectedAttributes, Data, DataSize);
        default:
            return CRYPT_E_INVALID_MSG_TYPE;
    }
}
