
add_executable(bcrypt_apitest Configuration.c Curve25519.c DeriveKey.c ImportBounds.c KeyExport.c LegacyBlob.c
               ResolveProviders.c RsaPadding.c testlist.c)
set_module_type(bcrypt_apitest win32cui)
add_importlibs(bcrypt_apitest bcrypt msvcrt kernel32)
add_rostests_file(TARGET bcrypt_apitest)
