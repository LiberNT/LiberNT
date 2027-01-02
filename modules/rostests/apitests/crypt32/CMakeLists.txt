
list(APPEND SOURCE
    AlgorithmIdentifier.c
    CertControlStore.c
    CertEnumSystemStoreLocation.c
    CertFind.c
    CertKeySpec.c
    CertSystemStores.c
    CertImplicitProperties.c
    CertUpdateStore.c
    ChainEngineRoots.c
    ChainNameConstraints.c
    ChainNotBefore.c
    ChainPolicy.c
    ChainRevocation.c
    ChainServerName.c
    CmsEnvelope.c
    Countersign.c
    CryptBinaryToStringHex.c
    CryptProtectMemory.c
    CryptStringToBinary.c
    CryptStringToBinaryHex.c
    CryptStringToBinaryHexDump.c
    DpapiHeader.c
    DpapiHeaderCxx.cpp
    CutItems.c
    EncryptionOids.c
    FileStoreOpen.c
    FindOIDInfo.c
    GeneralizedTime.c
    MessageKeys.c
    KeyIdentifier.c
    NameStrings.c
    OidTable.c
    NameToStr.c
    ObjectIdentifier.c
    OtherName.c
    PfxKeySpec.c
    PssSignature.c
    RevocationDate.c
    RevocationTimeout.c
    RootProgram.c
    SerializedStore.c
    SmimeCapabilities.c
    StoredKeySign.c
    StrToName.c
    UserNotice.c
    SystemStoreCa.c
    SystemStoreLowIntegrity.c
    SystemStoreMissing.c
    SystemStoreReadOnly.c
    SystemStoreService.c
    testlist.c)

add_executable(crypt32_apitest ${SOURCE})
target_link_libraries(crypt32_apitest wine ${PSEH_LIB})
set_module_type(crypt32_apitest win32cui)
add_importlibs(crypt32_apitest crypt32 bcrypt ncrypt cryptnet ws2_32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET crypt32_apitest)
