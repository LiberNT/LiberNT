
spec2def(mfaacenc.dll mfaacenc.spec)

list(APPEND SOURCE
    aacenc.c
    aactab.c
    main.c
    transform.c)

add_library(mfaacenc MODULE ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/mfaacenc.def)
set_module_type(mfaacenc win32dll)
target_link_libraries(mfaacenc mfuuid wmcodecdspuuid uuid)
add_importlibs(mfaacenc mfplat ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET mfaacenc DESTINATION reactos/system32 FOR all)
