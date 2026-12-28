add_library(bcmgenet MODULE driver.c)
set_property(TARGET bcmgenet PROPERTY C_STANDARD 11)
set_module_type(bcmgenet kmdfdriver KMDF_VERSION 1.33)
target_include_directories(bcmgenet PRIVATE
    ${REACTOS_SOURCE_DIR}/sdk/include/ddk/netcx/kmdf/adapter/2.3
    ${REACTOS_SOURCE_DIR}/sdk/include/psdk/netcx/shared/1.0)
target_compile_definitions(bcmgenet PRIVATE
    NET_VERSION_MAJOR=2 NET_VERSION_MINOR=3 static_assert=_Static_assert)
if(NOT MSVC)
    target_compile_options(bcmgenet PRIVATE -fgnu89-inline -Wno-unused-but-set-variable)
endif()
target_link_libraries(bcmgenet netadaptercxstub_2_3 fdtdrv libcntpr ${PSEH_LIB})
add_importlibs(bcmgenet ntoskrnl hal)
add_cd_file(TARGET bcmgenet DESTINATION reactos/system32/drivers FOR all)
add_cd_file(FILE ${REACTOS_SOURCE_DIR}/drivers/platform/rpi3winsync/LICENSE
    DESTINATION reactos/system32/drivers NAME_ON_CD bcmgenet.LICENSE FOR all)
add_driver_inf(bcmgenet
    ${REACTOS_SOURCE_DIR}/drivers/platform/rpi3winsync/reactos-compat/bcmgenet/bcmgenet.inf)
