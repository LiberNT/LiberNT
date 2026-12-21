
list(APPEND SOURCE
    CertControlStore.c
    CertEnumSystemStoreLocation.c
    CertSystemStores.c
    CertImplicitProperties.c
    CertUpdateStore.c
    ChainEngineRoots.c
    ChainNotBefore.c
    ChainRevocation.c
    ChainServerName.c
    Countersign.c
    CryptBinaryToStringHex.c
    CryptProtectMemory.c
    CryptStringToBinary.c
    CryptStringToBinaryHex.c
    CryptStringToBinaryHexDump.c
    FileStoreOpen.c
    FindOIDInfo.c
    GeneralizedTime.c
    MessageKeys.c
    NameToStr.c
    OtherName.c
    RevocationTimeout.c
    RootProgram.c
    SerializedStore.c
    StrToName.c
    SystemStoreCa.c
    SystemStoreLowIntegrity.c
    SystemStoreReadOnly.c
    SystemStoreService.c
    testlist.c)

add_executable(crypt32_apitest ${SOURCE})
target_link_libraries(crypt32_apitest wine ${PSEH_LIB})
set_module_type(crypt32_apitest win32cui)
add_importlibs(crypt32_apitest crypt32 bcrypt cryptnet ws2_32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET crypt32_apitest)
