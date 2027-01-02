
add_executable(ncrypt_apitest Claims.c CustomProperty.c KeyAlgorithms.c KeyStorage.c LegacyCiphers.c ProtectSecret.c SecretAgreement.c StorageProviders.c testlist.c)
set_module_type(ncrypt_apitest win32cui)
target_link_libraries(ncrypt_apitest ${PSEH_LIB})
add_importlibs(ncrypt_apitest ncrypt bcrypt advapi32 msvcrt kernel32)
add_rostests_file(TARGET ncrypt_apitest)
