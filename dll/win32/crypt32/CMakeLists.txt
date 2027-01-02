
remove_definitions(-D_CRT_NON_CONFORMING_SWPRINTFS)

add_definitions(
    -D_WINE
    -D_CRYPT32_
)

spec2def(crypt32.dll crypt32.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    autoresync.c
    base64.c
    cert.c
    certfind.c
    certkeyspec.c
    certname.c
    chain.c
    cmsenvelope.c
    collectionstore.c
    context.c
    crl.c
    ctl.c
    decode.c
    encode.c
    filestore.c
    keysign.c
    main.c
    message.c
    msg.c
    object.c
    oid.c
    oidtext.c
    pfx.c
    predefstore.c
    proplist.c
    protectdata.c
    provstore.c
    regstore.c
    rootstore.c
    serialize.c
    sip.c
    store.c
    namestr.c
    str.c
    reactos/lntcrypt.c
    reactos/store.c
    reactos/unixlib.c
)

list(APPEND PCH_SKIP_SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/crypt32_stubs.c)

add_library(crypt32 MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    crypt32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/crypt32.def)

if(MSVC)
    target_compile_options(crypt32 PRIVATE
        /wd4090 # warning C4090: 'function': different 'const' qualifiers
        /wd4267 # warning C4267: 'function': conversion from 'size_t' to 'ULONG', possible loss of data
        /wd4312 # warning C4312: 'type cast': conversion from 'unsigned int' to 'void *' of greater size
    )
endif()

set_module_type(crypt32 win32dll)
target_include_directories(crypt32 PRIVATE ${SYSCATALOG_DIR})
add_dependencies(crypt32 host-tools)
target_link_libraries(crypt32 wine ${PSEH_LIB} oldnames)
add_delay_importlibs(crypt32 cryptnet rpcrt4 bcrypt ncrypt userenv)
add_importlibs(crypt32 user32 advapi32 msvcrt kernel32 ntdll)
add_pch(crypt32 precomp.h "${PCH_SKIP_SOURCE}")
add_cd_file(TARGET crypt32 DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(crypt32) # CORE-5743: No ARRAY_SIZE macro
