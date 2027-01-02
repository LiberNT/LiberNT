#define STANDALONE
#include <apitest.h>

extern void func_AppxSip(void);
extern void func_Asn1Codecs(void);
extern void func_BerForms(void);
extern void func_CatalogFromHash(void);
extern void func_CatalogV2(void);
extern void func_CutItems(void);
extern void func_FindCerts(void);
extern void func_Internals(void);
extern void func_IssuerConfidence(void);
extern void func_MsiSip(void);
extern void func_OidNumbers(void);
extern void func_PowerShellSip(void);
extern void func_Registration(void);
extern void func_SignedCatalog(void);
extern void func_SipCaps(void);
extern void func_SystemCatalog(void);
extern void func_TrustHelpers(void);
extern void func_TrustSteps(void);
extern void func_TrustedRoot(void);

const struct test winetest_testlist[] =
{
    { "AppxSip", func_AppxSip },
    { "Asn1Codecs", func_Asn1Codecs },
    { "BerForms", func_BerForms },
    { "CatalogFromHash", func_CatalogFromHash },
    { "CatalogV2", func_CatalogV2 },
    { "CutItems", func_CutItems },
    { "FindCerts", func_FindCerts },
    { "Internals", func_Internals },
    { "IssuerConfidence", func_IssuerConfidence },
    { "MsiSip", func_MsiSip },
    { "OidNumbers", func_OidNumbers },
    { "PowerShellSip", func_PowerShellSip },
    { "Registration", func_Registration },
    { "SignedCatalog", func_SignedCatalog },
    { "SipCaps", func_SipCaps },
    { "SystemCatalog", func_SystemCatalog },
    { "TrustHelpers", func_TrustHelpers },
    { "TrustSteps", func_TrustSteps },
    { "TrustedRoot", func_TrustedRoot },
    { 0, 0 }
};
