
include_directories(../include)

#
# XpdmVersion
#
list(APPEND XPDMVERSION_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    XpdmVersion_drv.c)

add_library(xpdmversion_drv MODULE ${XPDMVERSION_DRV_SOURCE})
set_module_type(xpdmversion_drv kernelmodedriver)
target_link_libraries(xpdmversion_drv kmtest_printf ${PSEH_LIB})
add_importlibs(xpdmversion_drv videoprt ntoskrnl hal)
target_compile_definitions(xpdmversion_drv PRIVATE KMT_STANDALONE_DRIVER)
if(MSVC)
    target_link_options(xpdmversion_drv PRIVATE /OSVERSION:5.1)
else()
    target_link_options(xpdmversion_drv PRIVATE -Wl,--major-os-version,5 -Wl,--minor-os-version,1)
endif()
add_rostests_file(TARGET xpdmversion_drv)

#
# PsTerminateWait
#
list(APPEND PSTERMINATEWAIT_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    PsTerminateWait_drv.c)

add_library(psterminatewait_drv MODULE ${PSTERMINATEWAIT_DRV_SOURCE})
set_module_type(psterminatewait_drv kernelmodedriver)
target_link_libraries(psterminatewait_drv kmtest_printf ${PSEH_LIB})
add_importlibs(psterminatewait_drv ntoskrnl hal)
target_compile_definitions(psterminatewait_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET psterminatewait_drv)

#
# PsProcessNotify
#
list(APPEND PSPROCESSNOTIFY_DRV_SOURCE
    ../kmtest_drv/kmtest_standalone.c
    PsProcessNotify_drv.c)

add_library(psprocessnotify_drv MODULE ${PSPROCESSNOTIFY_DRV_SOURCE})
set_module_type(psprocessnotify_drv kernelmodedriver)
# Extended process notifications require an integrity-checked callback image.
if(MSVC)
    target_link_options(psprocessnotify_drv PRIVATE /INTEGRITYCHECK)
elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_link_options(psprocessnotify_drv PRIVATE -Wl,-Xlink=/integritycheck)
else()
    target_link_options(psprocessnotify_drv PRIVATE -Wl,--forceinteg)
endif()
target_link_libraries(psprocessnotify_drv kmtest_printf ${PSEH_LIB})
add_importlibs(psprocessnotify_drv ntoskrnl hal)
target_compile_definitions(psprocessnotify_drv PRIVATE KMT_STANDALONE_DRIVER)
add_rostests_file(TARGET psprocessnotify_drv)
