#define STANDALONE
#include <apitest.h>

extern void func_Claims(void);
extern void func_CustomProperty(void);
extern void func_KeyAlgorithms(void);
extern void func_KeyStorage(void);
extern void func_LegacyCiphers(void);
extern void func_ProtectSecret(void);
extern void func_SecretAgreement(void);
extern void func_KeyStorageChild(void);
extern void func_StorageProviders(void);

const struct test winetest_testlist[] =
{
    { "Claims", func_Claims },
    { "CustomProperty", func_CustomProperty },
    { "KeyAlgorithms", func_KeyAlgorithms },
    { "KeyStorage", func_KeyStorage },
    { "KeyStorageChild", func_KeyStorageChild },
    { "LegacyCiphers", func_LegacyCiphers },
    { "ProtectSecret", func_ProtectSecret },
    { "SecretAgreement", func_SecretAgreement },
    { "StorageProviders", func_StorageProviders },

    { 0, 0 }
};
