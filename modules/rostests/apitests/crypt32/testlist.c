
#define STANDALONE
#include <apitest.h>

extern void func_AlgorithmIdentifier(void);
extern void func_CertControlStore(void);
extern void func_CertEnumSystemStoreLocation(void);
extern void func_CertFind(void);
extern void func_CertKeySpec(void);
extern void func_CmsEnvelope(void);
extern void func_CertSystemStores(void);
extern void func_CertImplicitProperties(void);
extern void func_CertUpdateStore(void);
extern void func_ChainEngineRoots(void);
extern void func_ChainNameConstraints(void);
extern void func_ChainNotBefore(void);
extern void func_ChainPolicy(void);
extern void func_ChainRevocation(void);
extern void func_ChainServerName(void);
extern void func_Countersign(void);
extern void func_CryptBinaryToStringHex(void);
extern void func_CryptProtectMemory(void);
extern void func_CryptStringToBinary(void);
extern void func_CryptStringToBinaryHex(void);
extern void func_CryptStringToBinaryHexDump(void);
extern void func_DpapiHeader(void);
extern void func_DpapiHeaderCxx(void);
extern void func_CutItems(void);
extern void func_EncryptionOids(void);
extern void func_FileStoreOpen(void);
extern void func_FindOIDInfo(void);
extern void func_GeneralizedTime(void);
extern void func_KeyIdentifier(void);
extern void func_NameStrings(void);
extern void func_OidTable(void);
extern void func_NameToStr(void);
extern void func_ObjectIdentifier(void);
extern void func_OtherName(void);
extern void func_PfxKeySpec(void);
extern void func_PssSignature(void);
extern void func_RevocationDate(void);
extern void func_RevocationTimeout(void);
extern void func_RootProgram(void);
extern void func_StoredKeySign(void);
extern void func_StrToName(void);
extern void func_UserNotice(void);
extern void func_SystemStoreCa(void);
extern void func_SerializedStore(void);
extern void func_SmimeCapabilities(void);
extern void func_SystemStoreService(void);
extern void func_SystemStoreLowIntegrity(void);
extern void func_SystemStoreLowIntegrityChild(void);
extern void func_SystemStoreMissing(void);
extern void func_SystemStoreReadOnly(void);

extern void func_MessageKeys(void);
const struct test winetest_testlist[] =
{
    { "AlgorithmIdentifier", func_AlgorithmIdentifier },
    { "CertControlStore", func_CertControlStore },
    { "CertEnumSystemStoreLocation", func_CertEnumSystemStoreLocation },
    { "CertFind", func_CertFind },
    { "CertKeySpec", func_CertKeySpec },
    { "CmsEnvelope", func_CmsEnvelope },
    { "CertSystemStores", func_CertSystemStores },
    { "CertImplicitProperties", func_CertImplicitProperties },
    { "CertUpdateStore", func_CertUpdateStore },
    { "ChainEngineRoots", func_ChainEngineRoots },
    { "ChainNameConstraints", func_ChainNameConstraints },
    { "ChainNotBefore", func_ChainNotBefore },
    { "ChainPolicy", func_ChainPolicy },
    { "ChainRevocation", func_ChainRevocation },
    { "ChainServerName", func_ChainServerName },
    { "Countersign", func_Countersign },
    { "CryptBinaryToStringHex", func_CryptBinaryToStringHex },
    { "CryptProtectMemory", func_CryptProtectMemory },
    { "CryptStringToBinary", func_CryptStringToBinary },
    { "CryptStringToBinaryHex", func_CryptStringToBinaryHex },
    { "CryptStringToBinaryHexDump", func_CryptStringToBinaryHexDump },
    { "DpapiHeader", func_DpapiHeader },
    { "DpapiHeaderCxx", func_DpapiHeaderCxx },
    { "CutItems", func_CutItems },
    { "EncryptionOids", func_EncryptionOids },
    { "FileStoreOpen", func_FileStoreOpen },
    { "FindOIDInfo", func_FindOIDInfo },
    { "GeneralizedTime", func_GeneralizedTime },
    { "KeyIdentifier", func_KeyIdentifier },
    { "NameStrings", func_NameStrings },
    { "OidTable", func_OidTable },
    { "NameToStr", func_NameToStr },
    { "ObjectIdentifier", func_ObjectIdentifier },
    { "OtherName", func_OtherName },
    { "PfxKeySpec", func_PfxKeySpec },
    { "PssSignature", func_PssSignature },
    { "RevocationDate", func_RevocationDate },
    { "RevocationTimeout", func_RevocationTimeout },
    { "RootProgram", func_RootProgram },
    { "StoredKeySign", func_StoredKeySign },
    { "StrToName", func_StrToName },
    { "UserNotice", func_UserNotice },
    { "SystemStoreCa", func_SystemStoreCa },
    { "SerializedStore", func_SerializedStore },
    { "SmimeCapabilities", func_SmimeCapabilities },
    { "SystemStoreService", func_SystemStoreService },
    { "SystemStoreLowIntegrity", func_SystemStoreLowIntegrity },
    { "SystemStoreLowIntegrityChild", func_SystemStoreLowIntegrityChild },
    { "SystemStoreMissing", func_SystemStoreMissing },
    { "SystemStoreReadOnly", func_SystemStoreReadOnly },

    { "MessageKeys", func_MessageKeys },
    { 0, 0 }
};
