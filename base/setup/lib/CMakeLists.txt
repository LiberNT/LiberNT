
separate_arguments(_setup_language_flags NATIVE_COMMAND "${I18N_DEFS}")
add_compile_options("$<$<COMPILE_LANGUAGE:C>:${_setup_language_flags}>")
if(_WINKD_)
    add_definitions(-D_WINKD_)
endif()
add_definitions(-D_SETUPLIB_)

include_directories(spapisup utils)

spec2def(setuplib.dll setuplib.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    spapisup/fileqsup.c
    spapisup/infsupp.c
    utils/arcname.c
    utils/devutils.c
    utils/filesup.c
    utils/fsrec.c
    utils/genlist.c
    utils/inicache.c
    utils/partinfo.c
    utils/partlist.c
    utils/regutil.c
    utils/volutil.c
    bcddev.c
    efiboot.c
    bootcode.c
    bootsup.c
    fsutil.c
    install.c
    mui.c
    registry.c
    settings.c
    setuplib.c
    precomp.h)

# Static library used for the dll and for setuplib_unittest.
add_library(setuplib_static ${SOURCE})
add_pch(setuplib_static precomp.h SOURCE)
add_dependencies(setuplib_static xdk) # psdk
target_link_libraries(setuplib_static gptsup)

add_library(setuplib SHARED
    main.c
    setuplib.rc
    ${CMAKE_CURRENT_BINARY_DIR}/setuplib.def)
target_link_libraries(setuplib setuplib_static)

add_dependencies(setuplib xdk) # psdk
set_module_type(setuplib nativedll)
target_link_libraries(setuplib vfatlib ntfslib ${PSEH_LIB})
# fsutil.c formats F2FS through its provider DLL (usit.dll), so the library
# needs the loader and environment APIs: LoadLibraryW/GetProcAddress/GetLastError
# and SetEnvironmentVariableW.  Every consumer of setuplib is a win32 module
# (setup.exe and the libernt wizard both import kernel32), so this is not a
# native-only dependency.
add_importlibs(setuplib ntdll kernel32)
add_cd_file(TARGET setuplib DESTINATION reactos/system32 NO_CAB FOR bootcd livecd)
add_cd_file(TARGET setuplib DESTINATION ${ARCH}/system32 FOR preinstall)
