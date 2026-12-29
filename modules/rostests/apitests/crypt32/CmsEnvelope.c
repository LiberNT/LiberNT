/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the encoding, decoding and decryption of enveloped messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define CMSG_ENVELOPED_ENCODE_INFO_HAS_CMS_FIELDS
#include <apitest.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include "CmsEnvelope.h"

#define ENCODING (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING)
#define RSA szOID_RSA_RSA
#define OAEP szOID_RSAES_OAEP
#define NULL_BLOB { sizeof(DerNull), (BYTE *)DerNull }
#define SEQUENCE_BLOB { sizeof(DerEmptySequence), (BYTE *)DerEmptySequence }
#define NO_BLOB { 0, NULL }

static const char MessageText[] = "LiberNT enveloped message";
static const BYTE DerNull[] = { 0x05, 0x00 };
static const BYTE DerEmptySequence[] = { 0x30, 0x00 };

typedef struct _TEST_KEYS
{
    HCRYPTPROV Provider[2];
    NCRYPT_KEY_HANDLE Key[2];
} TEST_KEYS;

typedef struct _ENCODE_TEST
{
    const char *Cipher;
    BOOL Certificates;
    DWORD IdChoice;
    const char *KeyAlgorithm;
    CRYPT_DATA_BLOB KeyParameters;
    BOOL Originator;
    const char *InnerType;
    DWORD Length;
    DWORD Error;
    DWORD MessageSize;
    DWORD ContentSize;
    DWORD ParameterSize;
    const char *ResultAlgorithm;
} ENCODE_TEST;

static BOOL
OpenKeys(TEST_KEYS *Keys)
{
    static const struct
    {
        const BYTE *Data;
        DWORD Size;
    } Blobs[] = { { PrivateKey1, sizeof(PrivateKey1) }, { PrivateKey2, sizeof(PrivateKey2) } };
    NCRYPT_PROV_HANDLE Storage = 0;
    SECURITY_STATUS Status;
    HCRYPTKEY Imported;
    BOOL Result = TRUE, Success;
    ULONG i;

    ZeroMemory(Keys, sizeof(*Keys));
    Status = NCryptOpenStorageProvider(&Storage, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "NCryptOpenStorageProvider returned 0x%lx\n", Status);
    for (i = 0; i < ARRAYSIZE(Blobs); i++)
    {
        Success = CryptAcquireContextW(&Keys->Provider[i], NULL, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES,
                                       CRYPT_VERIFYCONTEXT);
        ok(Success, "%lu: CryptAcquireContextW failed, error 0x%lx\n", i, GetLastError());
        Result &= Success;
        Success = CryptImportKey(Keys->Provider[i], Blobs[i].Data, Blobs[i].Size, 0, 0, &Imported);
        ok(Success, "%lu: CryptImportKey failed, error 0x%lx\n", i, GetLastError());
        Result &= Success;
        if (Success)
            CryptDestroyKey(Imported);
        Status = NCryptImportKey(Storage, 0, LEGACY_RSAPRIVATE_BLOB, NULL, &Keys->Key[i], (BYTE *)Blobs[i].Data,
                                 Blobs[i].Size, 0);
        ok(Status == ERROR_SUCCESS, "%lu: NCryptImportKey returned 0x%lx\n", i, Status);
        Result &= Status == ERROR_SUCCESS;
    }
    NCryptFreeObject(Storage);
    return Result;
}

static void
CloseKeys(TEST_KEYS *Keys)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Keys->Key); i++)
    {
        CryptReleaseContext(Keys->Provider[i], 0);
        NCryptFreeObject(Keys->Key[i]);
    }
}

static HCRYPTMSG
OpenMessage(const char *Name, const BYTE *Data, DWORD Size)
{
    HCRYPTMSG Message = CryptMsgOpenToDecode(ENCODING, 0, 0, 0, NULL, NULL);

    ok(Message != NULL, "%s: CryptMsgOpenToDecode failed, error 0x%lx\n", Name, GetLastError());
    if (!Message)
        return NULL;
    if (CryptMsgUpdate(Message, Data, Size, TRUE))
        return Message;
    ok(FALSE, "%s: CryptMsgUpdate failed, error 0x%lx\n", Name, GetLastError());
    CryptMsgClose(Message);
    return NULL;
}

static void *
GetParameter(const char *Name, HCRYPTMSG Message, DWORD Parameter, DWORD Index, DWORD *Size)
{
    BYTE *Data;

    *Size = 0;
    if (!CryptMsgGetParam(Message, Parameter, Index, NULL, Size))
    {
        ok(FALSE, "%s: no size for parameter %lu index %lu, error 0x%lx\n", Name, Parameter, Index, GetLastError());
        return NULL;
    }
    Data = calloc(1, *Size + 1);
    ok(CryptMsgGetParam(Message, Parameter, Index, Data, Size), "%s: parameter %lu index %lu failed, error 0x%lx\n",
       Name, Parameter, Index, GetLastError());
    return Data;
}

static void
CheckNumber(const char *Name, HCRYPTMSG Message, DWORD Parameter, DWORD Expected)
{
    DWORD Value = 0xdeadbeef, Size = sizeof(Value);
    BOOL Success = CryptMsgGetParam(Message, Parameter, 0, &Value, &Size);

    ok(Success, "%s: parameter %lu failed, error 0x%lx\n", Name, Parameter, GetLastError());
    ok(Size == sizeof(Value), "%s: parameter %lu has size %lu\n", Name, Parameter, Size);
    ok(Value == Expected, "%s: parameter %lu is %lu, expected %lu\n", Name, Parameter, Value, Expected);
}

static void
CheckMissing(const char *Name, HCRYPTMSG Message, DWORD Parameter, DWORD Index, DWORD Expected)
{
    BYTE Data[512];
    DWORD Size = sizeof(Data);

    SetLastError(0xdeadbeef);
    ok(!CryptMsgGetParam(Message, Parameter, Index, Data, &Size), "%s: parameter %lu index %lu exists\n", Name,
       Parameter, Index);
    if (Expected)
        ok(GetLastError() == Expected, "%s: parameter %lu index %lu gave error 0x%lx, expected 0x%lx\n", Name,
           Parameter, Index, GetLastError(), Expected);
}

static BOOL
Decrypt(HCRYPTMSG Message, HCRYPTPROV_OR_NCRYPT_KEY_HANDLE Key, DWORD Spec, DWORD Index)
{
    CMSG_CTRL_DECRYPT_PARA Parameters = { sizeof(Parameters), Key, Spec, Index };

    SetLastError(0xdeadbeef);
    return CryptMsgControl(Message, 0, CMSG_CTRL_DECRYPT, &Parameters);
}

static void
CheckContent(const char *Name, HCRYPTMSG Message, const void *Expected, DWORD ExpectedSize)
{
    DWORD Size;
    BYTE *Data = GetParameter(Name, Message, CMSG_CONTENT_PARAM, 0, &Size);

    if (!Data)
        return;
    ok(Size == ExpectedSize, "%s: content size %lu, expected %lu\n", Name, Size, ExpectedSize);
    ok(Size == ExpectedSize && !memcmp(Data, Expected, Size), "%s: wrong content\n", Name);
    free(Data);
}

static void
CheckRecipientInfo(const char *Name, HCRYPTMSG Message, DWORD Index, const CERT_INFO *Expected, const BYTE *KeyId)
{
    CERT_INFO *Info;
    DWORD Size;

    Info = GetParameter(Name, Message, CMSG_RECIPIENT_INFO_PARAM, Index, &Size);
    if (!Info)
        return;
    ok(Info->dwVersion == 0, "%s: version %lu\n", Name, Info->dwVersion);
    if (KeyId)
    {
        ok(Info->SerialNumber.cbData == 1 && Info->SerialNumber.pbData[0] == 0, "%s: serial number of %lu bytes\n",
           Name, Info->SerialNumber.cbData);
        ok(Info->Issuer.cbData == 40 && !memcmp(Info->Issuer.pbData + 20, KeyId, 20), "%s: wrong issuer\n", Name);
    }
    else
    {
        ok(CertCompareCertificateName(ENCODING, &Info->Issuer, (CERT_NAME_BLOB *)&Expected->Issuer),
           "%s: wrong issuer\n", Name);
        ok(CertCompareIntegerBlob(&Info->SerialNumber, (CRYPT_INTEGER_BLOB *)&Expected->SerialNumber),
           "%s: wrong serial number\n", Name);
    }
    free(Info);
}

static void
CheckRecipient(const char *Name, HCRYPTMSG Message, DWORD Index, PCCERT_CONTEXT Certificate, const char *Algorithm,
               DWORD ParameterSize, BOOL ByKeyId)
{
    CMSG_KEY_TRANS_RECIPIENT_INFO *KeyTrans;
    CMSG_CMS_RECIPIENT_INFO *Recipient;
    CERT_INFO *Expected = Certificate->pCertInfo;
    BYTE KeyId[20];
    DWORD Size, KeyIdSize = sizeof(KeyId);

    ok(CertGetCertificateContextProperty(Certificate, CERT_KEY_IDENTIFIER_PROP_ID, KeyId, &KeyIdSize),
       "%s: no key identifier, error 0x%lx\n", Name, GetLastError());
    CheckRecipientInfo(Name, Message, Index, Expected, ByKeyId ? KeyId : NULL);
    Recipient = GetParameter(Name, Message, CMSG_CMS_RECIPIENT_INFO_PARAM, Index, &Size);
    if (!Recipient)
        return;
    ok(Recipient->dwRecipientChoice == CMSG_KEY_TRANS_RECIPIENT, "%s: choice %lu\n", Name,
       Recipient->dwRecipientChoice);
    KeyTrans = Recipient->pKeyTrans;
    ok(KeyTrans->dwVersion == (ByKeyId ? CMSG_KEY_TRANS_CMS_VERSION : CMSG_KEY_TRANS_PKCS_1_5_VERSION),
       "%s: recipient version %lu\n", Name, KeyTrans->dwVersion);
    ok(!strcmp(KeyTrans->KeyEncryptionAlgorithm.pszObjId, Algorithm), "%s: key algorithm %s\n", Name,
       KeyTrans->KeyEncryptionAlgorithm.pszObjId);
    ok(KeyTrans->KeyEncryptionAlgorithm.Parameters.cbData == ParameterSize, "%s: %lu bytes of key parameters\n", Name,
       KeyTrans->KeyEncryptionAlgorithm.Parameters.cbData);
    ok(KeyTrans->EncryptedKey.cbData == 256, "%s: %lu bytes of encrypted key\n", Name, KeyTrans->EncryptedKey.cbData);
    ok(KeyTrans->RecipientId.dwIdChoice == (ByKeyId ? CERT_ID_KEY_IDENTIFIER : CERT_ID_ISSUER_SERIAL_NUMBER),
       "%s: identity choice %lu\n", Name, KeyTrans->RecipientId.dwIdChoice);
    if (ByKeyId)
    {
        ok(KeyTrans->RecipientId.KeyId.cbData == KeyIdSize
           && !memcmp(KeyTrans->RecipientId.KeyId.pbData, KeyId, KeyIdSize), "%s: wrong key identifier\n", Name);
    }
    else
    {
        ok(CertCompareCertificateName(ENCODING, &KeyTrans->RecipientId.IssuerSerialNumber.Issuer, &Expected->Issuer),
           "%s: wrong recipient issuer\n", Name);
        ok(CertCompareIntegerBlob(&KeyTrans->RecipientId.IssuerSerialNumber.SerialNumber, &Expected->SerialNumber),
           "%s: wrong recipient serial number\n", Name);
    }
    free(Recipient);
}

static void
CheckPlainParameters(const char *Name, HCRYPTMSG Message)
{
    static const DWORD Missing[] =
    {
        CMSG_BARE_CONTENT_PARAM, CMSG_SIGNER_COUNT_PARAM, CMSG_SIGNER_INFO_PARAM, CMSG_SIGNER_CERT_INFO_PARAM,
        CMSG_SIGNER_HASH_ALGORITHM_PARAM, CMSG_SIGNER_AUTH_ATTR_PARAM, CMSG_SIGNER_UNAUTH_ATTR_PARAM,
        CMSG_HASH_DATA_PARAM, CMSG_COMPUTED_HASH_PARAM, CMSG_ENCRYPT_PARAM, CMSG_ENCRYPTED_DIGEST,
        CMSG_ENCODED_SIGNER, CMSG_CMS_SIGNER_INFO_PARAM, 40
    };
    ULONG i;

    CheckNumber(Name, Message, CMSG_TYPE_PARAM, CMSG_ENVELOPED);
    CheckNumber(Name, Message, CMSG_CRL_COUNT_PARAM, 0);
    CheckNumber(Name, Message, CMSG_ATTR_CERT_COUNT_PARAM, 0);
    CheckNumber(Name, Message, CMSG_RECIPIENT_INDEX_PARAM, 0);
    CheckNumber(Name, Message, CMSG_CMS_RECIPIENT_INDEX_PARAM, 0);
    CheckMissing(Name, Message, CMSG_CRL_PARAM, 0, 0);
    CheckMissing(Name, Message, CMSG_ATTR_CERT_PARAM, 0, 0);
    CheckMissing(Name, Message, CMSG_CMS_RECIPIENT_ENCRYPTED_KEY_INDEX_PARAM, 0, CRYPT_E_INVALID_INDEX);
    for (i = 0; i < ARRAYSIZE(Missing); i++)
        CheckMissing(Name, Message, Missing[i], 0, CRYPT_E_INVALID_MSG_TYPE);
}

static void
CheckTypes(const char *Name, HCRYPTMSG Message, const char *InnerType, const char *Cipher, DWORD ParameterSize)
{
    CRYPT_ALGORITHM_IDENTIFIER *Algorithm;
    DWORD Size;
    char *Type;

    Type = GetParameter(Name, Message, CMSG_INNER_CONTENT_TYPE_PARAM, 0, &Size);
    ok(Type && Size == strlen(InnerType) + 1 && !strcmp(Type, InnerType), "%s: inner type %s\n", Name, Type);
    free(Type);
    Algorithm = GetParameter(Name, Message, CMSG_ENVELOPE_ALGORITHM_PARAM, 0, &Size);
    if (!Algorithm)
        return;
    ok(!strcmp(Algorithm->pszObjId, Cipher), "%s: cipher %s\n", Name, Algorithm->pszObjId);
    ok(Algorithm->Parameters.cbData == ParameterSize, "%s: %lu bytes of parameters\n", Name,
       Algorithm->Parameters.cbData);
    free(Algorithm);
}

static void
TestDecode(const TEST_KEYS *Keys, PCCERT_CONTEXT Certificate)
{
    static const struct
    {
        const char *Name;
        const BYTE *Data;
        DWORD Size;
        const char *Cipher;
        DWORD CipherParameters;
        const char *KeyAlgorithm;
        DWORD KeyParameters;
        BOOL ByKeyId;
    } Tests[] =
    {
        { "aes256", Msg_aes256, sizeof(Msg_aes256), szOID_NIST_AES256_CBC, 18, RSA, 0, FALSE },
        { "aes192", Msg_aes192, sizeof(Msg_aes192), szOID_NIST_AES192_CBC, 18, RSA, 0, FALSE },
        { "aes128", Msg_aes128, sizeof(Msg_aes128), szOID_NIST_AES128_CBC, 18, RSA, 0, FALSE },
        { "3des", Msg_des3, sizeof(Msg_des3), szOID_RSA_DES_EDE3_CBC, 10, RSA, 0, FALSE },
        { "key id", Msg_keyid, sizeof(Msg_keyid), szOID_NIST_AES256_CBC, 18, RSA, 0, TRUE },
        { "oaep", Msg_oaep1, sizeof(Msg_oaep1), szOID_NIST_AES256_CBC, 18, OAEP, 2, FALSE },
        { "oaep sha256", Msg_oaep256, sizeof(Msg_oaep256), szOID_NIST_AES256_CBC, 18, OAEP, 45, FALSE }
    };
    HCRYPTMSG Message;
    const char *Name;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Name = Tests[i].Name;
        Message = OpenMessage(Name, Tests[i].Data, Tests[i].Size);
        if (!Message)
            continue;
        CheckPlainParameters(Name, Message);
        CheckNumber(Name, Message, CMSG_VERSION_PARAM, Tests[i].ByKeyId ? 2 : 0);
        CheckNumber(Name, Message, CMSG_CERT_COUNT_PARAM, 0);
        CheckNumber(Name, Message, CMSG_RECIPIENT_COUNT_PARAM, 1);
        CheckNumber(Name, Message, CMSG_CMS_RECIPIENT_COUNT_PARAM, 1);
        CheckMissing(Name, Message, CMSG_CERT_PARAM, 0, 0);
        CheckMissing(Name, Message, CMSG_UNPROTECTED_ATTR_PARAM, 0, CRYPT_E_ATTRIBUTES_MISSING);
        CheckTypes(Name, Message, szOID_RSA_data, Tests[i].Cipher, Tests[i].CipherParameters);
        CheckRecipient(Name, Message, 0, Certificate, Tests[i].KeyAlgorithm, Tests[i].KeyParameters,
                       Tests[i].ByKeyId);
        CheckContent(Name, Message, Tests[i].Data + Tests[i].Size - 32, 32);
        ok(Decrypt(Message, Keys->Key[0], CERT_NCRYPT_KEY_SPEC, 0), "%s: decryption failed, error 0x%lx\n", Name,
           GetLastError());
        CheckContent(Name, Message, MessageText, sizeof(MessageText) - 1);
        ok(!Decrypt(Message, Keys->Key[0], CERT_NCRYPT_KEY_SPEC, 0), "%s: decrypted twice\n", Name);
        ok(GetLastError() == CRYPT_E_ALREADY_DECRYPTED, "%s: second decryption gave error 0x%lx\n", Name,
           GetLastError());
        CheckContent(Name, Message, MessageText, sizeof(MessageText) - 1);
        CryptMsgClose(Message);
    }
}

static void
TestProviderKey(const TEST_KEYS *Keys)
{
    static const struct
    {
        const char *Name;
        const BYTE *Data;
        DWORD Size;
        const char *Text;
    } Tests[] =
    {
        { "3des", Msg_des3, sizeof(Msg_des3), MessageText },
        { "windows 3des", Win_des3, sizeof(Win_des3), "xxxxxxxxxxxxxxxxxxxxxxxxx" },
        { "windows des", Win_des, sizeof(Win_des), "xxxxxxxxxxxxxxxxxxxxxxxxx" },
        { "windows rc2", Win_rc2, sizeof(Win_rc2), "xxxxxxxxxxxxxxxxxxxxxxxxx" },
        { "windows rc4", Win_rc4, sizeof(Win_rc4), "xxxxxxxxxxxxxxxxxxxxxxxxx" },
        { "windows rc4 with salt", Win_rc4salt, sizeof(Win_rc4salt), "xxxxxxxxxxxxxxxxxxxxxxxxx" }
    };
    HCRYPTMSG Message;
    ULONG i, Spec;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (Spec = 0; Spec <= AT_KEYEXCHANGE; Spec++)
        {
            Message = OpenMessage(Tests[i].Name, Tests[i].Data, Tests[i].Size);
            if (!Message)
                continue;
            ok(Decrypt(Message, Keys->Provider[0], Spec, 0), "%s: decryption with key %lu failed, error 0x%lx\n",
               Tests[i].Name, Spec, GetLastError());
            CheckContent(Tests[i].Name, Message, Tests[i].Text, 25);
            CryptMsgClose(Message);
        }
    }
}

static void
TestRecipients(const TEST_KEYS *Keys, PCCERT_CONTEXT First, PCCERT_CONTEXT Second)
{
    static const struct
    {
        ULONG Key;
        DWORD Index;
        DWORD Error;
    } Tests[] =
    {
        { 1, 0, ERROR_SUCCESS }, { 0, 1, ERROR_SUCCESS }, { 0, 0, NTE_INVALID_PARAMETER },
        { 1, 1, NTE_INVALID_PARAMETER }, { 0, 2, CRYPT_E_INVALID_INDEX }
    };
    HCRYPTMSG Message;
    BOOL Success;
    ULONG i;

    Message = OpenMessage("two", Msg_two, sizeof(Msg_two));
    if (!Message)
        return;
    CheckNumber("two", Message, CMSG_VERSION_PARAM, 2);
    CheckNumber("two", Message, CMSG_RECIPIENT_COUNT_PARAM, 2);
    CheckNumber("two", Message, CMSG_CMS_RECIPIENT_COUNT_PARAM, 2);
    CheckMissing("two", Message, CMSG_RECIPIENT_INFO_PARAM, 2, CRYPT_E_INVALID_INDEX);
    CheckMissing("two", Message, CMSG_CMS_RECIPIENT_INFO_PARAM, 2, CRYPT_E_INVALID_INDEX);
    CheckRecipient("two", Message, 0, Second, RSA, 0, TRUE);
    CheckRecipient("two", Message, 1, First, RSA, 0, TRUE);
    CryptMsgClose(Message);

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Message = OpenMessage("two", Msg_two, sizeof(Msg_two));
        if (!Message)
            continue;
        Success = Decrypt(Message, Keys->Key[Tests[i].Key], CERT_NCRYPT_KEY_SPEC, Tests[i].Index);
        ok(Success == !Tests[i].Error, "key %lu index %lu: returned %d, error 0x%lx\n", Tests[i].Key, Tests[i].Index,
           Success, GetLastError());
        if (Tests[i].Error)
        {
            ok(GetLastError() == Tests[i].Error, "key %lu index %lu: error 0x%lx\n", Tests[i].Key, Tests[i].Index,
               GetLastError());
            CheckContent("two", Message, Msg_two + sizeof(Msg_two) - 32, 32);
            Success = Decrypt(Message, Keys->Key[0], CERT_NCRYPT_KEY_SPEC, 1);
            ok(Success, "decryption after a failure gave error 0x%lx\n", GetLastError());
        }
        CheckContent("two", Message, MessageText, sizeof(MessageText) - 1);
        CryptMsgClose(Message);
    }
    Message = OpenMessage("no key", Msg_aes256, sizeof(Msg_aes256));
    if (!Message)
        return;
    ok(!Decrypt(Message, 0, 0, 0), "decryption without a key worked\n");
    ok(GetLastError() == NTE_INVALID_PARAMETER, "decryption without a key gave error 0x%lx\n", GetLastError());
    CryptMsgClose(Message);
}

static HCRYPTMSG
OpenToEncode(const ENCODE_TEST *Test, PCCERT_CONTEXT Certificate, void *Auxiliary)
{
    static char AttributeType[] = "1.2.3.4";
    CMSG_KEY_TRANS_RECIPIENT_ENCODE_INFO KeyTrans = { sizeof(KeyTrans) };
    CMSG_RECIPIENT_ENCODE_INFO Recipient = { CMSG_KEY_TRANS_RECIPIENT };
    CMSG_ENVELOPED_ENCODE_INFO Info = { 0 };
    CERT_BLOB Extra = { sizeof(Certificate2), (BYTE *)Certificate2 };
    BYTE Value[] = { 0x04, 0x02, 0x41, 0x42 };
    CRYPT_ATTR_BLOB AttributeValue = { sizeof(Value), Value };
    CRYPT_ATTRIBUTE Attribute = { AttributeType, 1, &AttributeValue };
    BYTE KeyId[20];
    DWORD Size = sizeof(KeyId);

    CertGetCertificateContextProperty(Certificate, CERT_KEY_IDENTIFIER_PROP_ID, KeyId, &Size);
    Info.cbSize = Test->Certificates ? FIELD_OFFSET(CMSG_ENVELOPED_ENCODE_INFO, rgCmsRecipients) : sizeof(Info);
    Info.ContentEncryptionAlgorithm.pszObjId = (char *)Test->Cipher;
    Info.pvEncryptionAuxInfo = Auxiliary;
    Info.cRecipients = 1;
    if (Test->Certificates)
        Info.rgpRecipientCert = (CERT_INFO **)&Certificate->pCertInfo;
    else
        Info.rgCmsRecipients = &Recipient;
    if (Test->Originator)
    {
        Info.cCertEncoded = 1;
        Info.rgCertEncoded = &Extra;
        Info.cUnprotectedAttr = 1;
        Info.rgUnprotectedAttr = &Attribute;
    }
    KeyTrans.KeyEncryptionAlgorithm.pszObjId = (char *)Test->KeyAlgorithm;
    KeyTrans.KeyEncryptionAlgorithm.Parameters = Test->KeyParameters;
    KeyTrans.RecipientPublicKey = Certificate->pCertInfo->SubjectPublicKeyInfo.PublicKey;
    KeyTrans.RecipientId.dwIdChoice = Test->IdChoice;
    if (Test->IdChoice == CERT_ID_ISSUER_SERIAL_NUMBER)
    {
        KeyTrans.RecipientId.IssuerSerialNumber.Issuer = Certificate->pCertInfo->Issuer;
        KeyTrans.RecipientId.IssuerSerialNumber.SerialNumber = Certificate->pCertInfo->SerialNumber;
    }
    else
    {
        KeyTrans.RecipientId.KeyId.cbData = Size;
        KeyTrans.RecipientId.KeyId.pbData = KeyId;
    }
    Recipient.pKeyTrans = &KeyTrans;
    SetLastError(0xdeadbeef);
    return CryptMsgOpenToEncode(ENCODING, 0, CMSG_ENVELOPED, &Info, (char *)Test->InnerType, NULL);
}

static void
CheckOriginator(const char *Name, HCRYPTMSG Message)
{
    static const BYTE ExpectedValue[] = { 0x04, 0x02, 0x41, 0x42 };
    CRYPT_ATTRIBUTES *Attributes;
    CRYPT_ATTR_BLOB *Value;
    BYTE *Data;
    DWORD Size;

    Data = GetParameter(Name, Message, CMSG_CERT_PARAM, 0, &Size);
    ok(Data && Size == sizeof(Certificate2) && !memcmp(Data, Certificate2, Size), "%s: wrong certificate\n", Name);
    free(Data);
    CheckMissing(Name, Message, CMSG_CERT_PARAM, 1, 0);
    Attributes = GetParameter(Name, Message, CMSG_UNPROTECTED_ATTR_PARAM, 0, &Size);
    if (!Attributes)
        return;
    ok(Attributes->cAttr == 1, "%s: %lu attributes\n", Name, Attributes->cAttr);
    ok(!strcmp(Attributes->rgAttr[0].pszObjId, "1.2.3.4"), "%s: attribute %s\n", Name,
       Attributes->rgAttr[0].pszObjId);
    ok(Attributes->rgAttr[0].cValue == 1, "%s: %lu values\n", Name, Attributes->rgAttr[0].cValue);
    Value = Attributes->rgAttr[0].rgValue;
    ok(Value->cbData == sizeof(ExpectedValue) && !memcmp(Value->pbData, ExpectedValue, sizeof(ExpectedValue)),
       "%s: wrong attribute value\n", Name);
    free(Attributes);
}

static void
CheckEncoded(const char *Name, const ENCODE_TEST *Test, const TEST_KEYS *Keys, PCCERT_CONTEXT Certificate,
             const BYTE *Encoded, DWORD EncodedSize, const BYTE *Text)
{
    HCRYPTMSG Message;
    BOOL Changed;
    BYTE *Data;
    DWORD Size;

    Message = OpenMessage(Name, Encoded, EncodedSize);
    if (!Message)
        return;
    CheckPlainParameters(Name, Message);
    CheckNumber(Name, Message, CMSG_VERSION_PARAM, Test->Originator ? 2 : 0);
    CheckNumber(Name, Message, CMSG_CERT_COUNT_PARAM, Test->Originator);
    CheckRecipient(Name, Message, 0, Certificate, Test->ResultAlgorithm, strcmp(Test->ResultAlgorithm, OAEP) ? 0 : 2,
                   Test->IdChoice == CERT_ID_KEY_IDENTIFIER);
    if (Test->Originator)
        CheckOriginator(Name, Message);
    CheckTypes(Name, Message, Test->InnerType ? Test->InnerType : szOID_RSA_data, Test->Cipher, Test->ParameterSize);
    Data = GetParameter(Name, Message, CMSG_CONTENT_PARAM, 0, &Size);
    ok(Size == Test->ContentSize, "%s: %lu bytes of encrypted content\n", Name, Size);
    Changed = Data && memcmp(Data, Text, min(Size, Test->Length));
    ok(Changed == !!Test->Length, "%s: the content is not encrypted\n", Name);
    free(Data);
    ok(Decrypt(Message, Keys->Key[0], CERT_NCRYPT_KEY_SPEC, 0), "%s: decryption failed, error 0x%lx\n", Name,
       GetLastError());
    CheckContent(Name, Message, Text, Test->Length);
    CryptMsgClose(Message);
}

static void
TestEncode(const TEST_KEYS *Keys, PCCERT_CONTEXT Certificate)
{
    static const ENCODE_TEST Tests[] =
    {
        { szOID_NIST_AES256_CBC, FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, RSA },
        { szOID_NIST_AES192_CBC, FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, RSA },
        { szOID_NIST_AES128_CBC, FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, RSA },
        { szOID_RSA_DES_EDE3_CBC, FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 415, 32, 10, RSA },
        { szOID_OIWSEC_desCBC, FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 412, 32, 10, RSA },
        { szOID_RSA_RC2CBC, FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 421, 32, 16, RSA },
        { szOID_NIST_AES256_CBC, TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, OAEP },
        { szOID_NIST_AES192_CBC, TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, OAEP },
        { szOID_NIST_AES128_CBC, TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, OAEP },
        { szOID_RSA_DES_EDE3_CBC, TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 415, 32, 10, RSA },
        { szOID_OIWSEC_desCBC, TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 412, 32, 10, RSA },
        { szOID_RSA_RC2CBC, TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, 0, 421, 32, 16, RSA },
        { szOID_NIST_AES256_CBC, FALSE, 2, RSA, NULL_BLOB, TRUE, NULL, 32, 0, 1212, 48, 18, RSA },
        { szOID_NIST_AES256_CBC, FALSE, 1, RSA, NULL_BLOB, TRUE, "1.2.3.4.5", 25, 0, 1203, 32, 18, RSA },
        { szOID_NIST_AES256_CBC, FALSE, 1, RSA, NO_BLOB, FALSE, NULL, 0, 0, 392, 0, 18, RSA },
        { szOID_NIST_AES256_CBC, FALSE, 1, OAEP, SEQUENCE_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, OAEP },
        { szOID_NIST_AES256_CBC, FALSE, 1, OAEP, NO_BLOB, FALSE, NULL, 25, 0, 424, 32, 18, OAEP },
        { szOID_NIST_AES256_CBC, FALSE, 1, "1.2.3", NO_BLOB, FALSE, NULL, 25, CRYPT_E_UNKNOWN_ALGO },
        { szOID_NIST_AES256_CBC, FALSE, 3, RSA, NULL_BLOB, FALSE, NULL, 25, E_INVALIDARG },
        { "2.16.840.1.101.3.4.1.46", FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, CRYPT_E_UNKNOWN_ALGO },
        { "2.16.840.1.101.3.4.1.41", FALSE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, CRYPT_E_UNKNOWN_ALGO },
        { "1.2.3", TRUE, 1, RSA, NULL_BLOB, FALSE, NULL, 25, CRYPT_E_UNKNOWN_ALGO }
    };
    HCRYPTMSG Encoder;
    BYTE Text[64], *Data;
    char Name[32];
    DWORD Size, Error;
    ULONG i;

    memset(Text, 'x', sizeof(Text));
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        sprintf(Name, "encode %lu", i);
        Encoder = OpenToEncode(&Tests[i], Certificate, NULL);
        Error = Encoder ? ERROR_SUCCESS : GetLastError();
        ok(Error == Tests[i].Error, "%s: error 0x%lx, expected 0x%lx\n", Name, Error, Tests[i].Error);
        if (!Encoder)
            continue;
        ok(CryptMsgUpdate(Encoder, Text, Tests[i].Length, TRUE), "%s: CryptMsgUpdate failed, error 0x%lx\n", Name,
           GetLastError());
        CheckMissing(Name, Encoder, CMSG_TYPE_PARAM, 0, CRYPT_E_INVALID_MSG_TYPE);
        CheckNumber(Name, Encoder, CMSG_VERSION_PARAM, Tests[i].Originator ? 2 : 0);
        Data = GetParameter(Name, Encoder, CMSG_BARE_CONTENT_PARAM, 0, &Size);
        ok(Size == Tests[i].MessageSize - 19, "%s: bare size %lu\n", Name, Size);
        free(Data);
        Data = GetParameter(Name, Encoder, CMSG_CONTENT_PARAM, 0, &Size);
        ok(Size == Tests[i].MessageSize, "%s: size %lu, expected %lu\n", Name, Size, Tests[i].MessageSize);
        CryptMsgClose(Encoder);
        if (Data)
            CheckEncoded(Name, &Tests[i], Keys, Certificate, Data, Size, Text);
        free(Data);
    }
}

static void
TestStreamCipher(const TEST_KEYS *Keys, PCCERT_CONTEXT Certificate)
{
    static const ENCODE_TEST Test = { szOID_RSA_RC4, FALSE, 1, RSA, NULL_BLOB };
    static const DWORD Sizes[] = { 400, 411 }, Parameters[] = { 0, 13 };
    CMSG_RC4_AUX_INFO Salted = { sizeof(Salted), 40 };
    HCRYPTMSG Encoder, Message;
    BYTE Text[25], *Data;
    DWORD Size;
    ULONG i;

    memset(Text, 'x', sizeof(Text));
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        Encoder = OpenToEncode(&Test, Certificate, i ? &Salted : NULL);
        ok(Encoder != NULL, "rc4 %lu: CryptMsgOpenToEncode failed, error 0x%lx\n", i, GetLastError());
        if (!Encoder)
            continue;
        ok(CryptMsgUpdate(Encoder, Text, sizeof(Text), TRUE), "rc4 %lu: CryptMsgUpdate failed, error 0x%lx\n", i,
           GetLastError());
        Data = GetParameter("rc4", Encoder, CMSG_CONTENT_PARAM, 0, &Size);
        CryptMsgClose(Encoder);
        ok(Size == Sizes[i], "rc4 %lu: size %lu\n", i, Size);
        Message = Data ? OpenMessage("rc4", Data, Size) : NULL;
        free(Data);
        if (!Message)
            continue;
        CheckTypes("rc4", Message, szOID_RSA_data, szOID_RSA_RC4, Parameters[i]);
        ok(Decrypt(Message, Keys->Provider[0], AT_KEYEXCHANGE, 0), "rc4 %lu: decryption failed, error 0x%lx\n", i,
           GetLastError());
        CheckContent("rc4", Message, Text, sizeof(Text));
        CryptMsgClose(Message);
    }
}

static void
TestDamaged(void)
{
    HCRYPTMSG Message;
    ULONG Size;

    for (Size = 1; Size < sizeof(Msg_aes256); Size++)
    {
        Message = CryptMsgOpenToDecode(ENCODING, 0, 0, 0, NULL, NULL);
        ok(!CryptMsgUpdate(Message, Msg_aes256, Size, TRUE), "a message cut to %lu bytes was accepted\n", Size);
        CryptMsgClose(Message);
    }
}

START_TEST(CmsEnvelope)
{
    PCCERT_CONTEXT First, Second;
    TEST_KEYS Keys;

    First = CertCreateCertificateContext(ENCODING, Certificate1, sizeof(Certificate1));
    Second = CertCreateCertificateContext(ENCODING, Certificate2, sizeof(Certificate2));
    ok(First && Second, "CertCreateCertificateContext failed, error 0x%lx\n", GetLastError());
    if (OpenKeys(&Keys) && First && Second)
    {
        TestDecode(&Keys, First);
        TestProviderKey(&Keys);
        TestRecipients(&Keys, First, Second);
        TestEncode(&Keys, First);
        TestStreamCipher(&Keys, First);
        TestDamaged();
    }
    CloseKeys(&Keys);
    CertFreeCertificateContext(First);
    CertFreeCertificateContext(Second);
}
