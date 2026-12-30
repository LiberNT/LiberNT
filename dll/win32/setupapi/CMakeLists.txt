
include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/wine
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl
    ${CMAKE_CURRENT_BINARY_DIR})

add_definitions(
    -D_SETUPAPI_
    -D_CFGMGR32_
    -DWIN32_NO_STATUS
)

set_property(SOURCE dirid.c APPEND PROPERTY COMPILE_DEFINITIONS SETUPAPI_PRINTER_ENV=L"${PRINTER_DRIVER_DIR}")

set_property(SOURCE query.c APPEND PROPERTY COMPILE_DEFINITIONS SETUPAPI_INF_ARCH=L"${WINARCH}")

spec2def(setupapi.dll setupapi.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    addprop.c
    classprop.c
    devclass.c
    devinst.c
    devstate.c
    devrecord.c
    dialog.c
    dirid.c
    diskspace.c
    driver.c
    drvstore.c
    infusers.c
    install.c
    interface.c
    misc.c
    parser.c
    query.c
    queue.c
    setupcab.c
    stringtable.c
    srclist.c
    stubs.c
    textlog.c)

list(APPEND PCH_SKIP_SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/setupapi_stubs.c)

file(GLOB setupapi_rc_deps res/*.ico)
add_rc_deps(setupapi.rc ${setupapi_rc_deps})

add_library(setupapi MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    setupapi.rc
    ${CMAKE_CURRENT_BINARY_DIR}/setupapi.def)

set_module_type(setupapi win32dll UNICODE)
target_link_libraries(setupapi uuid wine ${PSEH_LIB} oldnames)
add_delay_importlibs(setupapi comdlg32 shell32 winspool.drv wintrust crypt32 cabinet cfgmgr32 comctl32 version)
add_importlibs(setupapi gdi32 advapi32 user32 rpcrt4 msvcrt kernel32 ntdll)
add_pch(setupapi setupapi_private.h "${PCH_SKIP_SOURCE}")
add_cd_file(TARGET setupapi DESTINATION reactos/system32 FOR all)
add_neutral_resource_file(setupapi setupapi.rc setupapi_mun.rc)
