
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../lib
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib
#    ${REACTOS_SOURCE_DIR}/base/setup/lib
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/drivers
    ${REACTOS_SOURCE_DIR}/sdk/lib/tzlib)

list(APPEND SOURCE
    spapisup/fileqsup.c
    spapisup/infsupp.c
    account.c
    alongside.c
    diskinfo.c
    diskpage.c
    filesec.c
    frame.c
    hostops.c
    hostpage.c
    langpage.c
    libernt.c
    selftest.c
    updbcd.c
    upgrade.c
    wizard.c
    libernt.h)

file(GLOB libernt_rc_deps res/*.*)
list(APPEND libernt_rc_deps
    ${REACTOS_SOURCE_DIR}/base/system/userinit/res/rosbitmap.bmp
    ${REACTOS_SOURCE_DIR}/base/system/userinit/res/rosbitmap_mask.bmp
    ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt
    ${REACTOS_SOURCE_DIR}/image/data/componentfiles.txt)
add_rc_deps(libernt.rc ${libernt_rc_deps})
if(F2FSNT_F2FS_SYS)
    add_definitions(-DLIBERNT_F2FS_DRIVER)
endif()
if(F2FSNT_F2FS_SYS AND F2FSNT_USIT_DLL)
    add_definitions(-DLIBERNT_DEFAULT_SYSTEM_FS=\"F2FS\")
endif()
# Measurement channel for the disk page: the E3_/E4_ lines are DPRINT1 and are compiled out by NDEBUG, so
# they cost nothing in a release build.  Turn them on for a measurement run and the wizard prints them to the
# serial log; a release build must NOT define this (the build check greps the binary for the trace strings).
option(REACTOS_SETUP_TRACE "Compile the setup wizard's E3_/E4_ trace lines in (measurement builds only)" OFF)
if(REACTOS_SETUP_TRACE)
    add_definitions(-DREACTOS_SETUP_TRACE)
endif()
add_executable(libernt ${SOURCE} libernt.rc)

add_pch(libernt libernt.h SOURCE)
set_module_type(libernt win32gui UNICODE ANYHOST)
target_sources(libernt PRIVATE $<TARGET_OBJECTS:loadconfig_system32>)
target_link_libraries(libernt uuid tzlib volresize libwimcore)
add_delay_importlibs(libernt setuplib shell32 uxtheme)
add_importlibs(libernt advapi32 gdi32 user32 comctl32 dwmapi shlwapi setupapi ole32 oleaut32 version bcrypt msvcrt kernel32 ntdll)
add_cd_file(TARGET libernt DESTINATION reactos NO_CAB FOR bootcd livecd)
add_cd_file(TARGET libernt DESTINATION ${ARCH} FOR preinstall)
add_cd_file(TARGET libernt DESTINATION root NO_CAB NAME_ON_CD setup.exe FOR bootcd)

list(APPEND OOBE_SOURCE
    account.c
    applang.c
    apps.c
    frame.c
    langpage.c
    license.c
    oobe.c
    libernt.h)

add_rc_deps(oobe.rc ${libernt_rc_deps})
add_executable(oobe ${OOBE_SOURCE} oobe.rc)
add_pch(oobe libernt.h OOBE_SOURCE)
set_module_type(oobe win32gui UNICODE)
target_link_libraries(oobe uuid tzlib pkgqueue)
add_delay_importlibs(oobe shell32 uxtheme)
add_importlibs(oobe advapi32 gdi32 user32 comctl32 dwmapi setupapi ole32 oleaut32 msi wintrust crypt32 bcrypt netapi32 samlib userenv syssetup version msvcrt kernel32 ntdll)
add_cd_file(TARGET oobe DESTINATION reactos/system32/oobe FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/oobeapps.inf" DESTINATION reactos/system32/oobe FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/terms/1033/vcredist.rtf" DESTINATION reactos/system32/oobe/terms/1033 FOR all)

list(APPEND UPDATE_SOURCE
    frame.c
    updagent.c
    updbcd.c
    updstage.c
    updzip.c
    libernt.h)

add_rc_deps(lntupdate.rc ${libernt_rc_deps})
add_executable(lntupdate ${UPDATE_SOURCE} lntupdate.rc)
add_pch(lntupdate libernt.h UPDATE_SOURCE)
set_module_type(lntupdate win32gui UNICODE)
target_link_libraries(lntupdate uuid zlib libwimcore)
add_importlibs(lntupdate advapi32 gdi32 user32 comctl32 dwmapi shell32 uxtheme shlwapi setupapi ole32 oleaut32 bcrypt msvcrt kernel32 ntdll)
add_cd_file(TARGET lntupdate DESTINATION reactos/system32 FOR all)
add_registry_inf(lntupdate.inf)
