
list(APPEND SOURCE
    AppxSip.c
    Asn1Codecs.c
    BerForms.c
    CatalogFromHash.c
    CatalogV2.c
    CutItems.c
    FindCerts.c
    Internals.c
    IssuerConfidence.c
    MsiSip.c
    OidNumbers.c
    PowerShellSip.c
    Registration.c
    SignedCatalog.c
    SipCaps.c
    SystemCatalog.c
    TrustHelpers.c
    TrustSteps.c
    TrustedRoot.c
    testlist.c)

add_executable(wintrust_apitest ${SOURCE})
target_link_libraries(wintrust_apitest wine)
set_module_type(wintrust_apitest win32cui)
add_importlibs(wintrust_apitest wintrust crypt32 ole32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET wintrust_apitest)
