
if(_WINKD_)
    set(serial_target kdcom)
    spec2def(kdcom.dll kdcom.spec ADD_IMPORTLIB)
else()
    set(serial_target kdserial)
    spec2def(kdserial.dll kdcom.spec)
endif()

list(APPEND SOURCE
    kdcom.c
    kddll.c
    kdserial.c
    kddll.h)

add_library(${serial_target} MODULE
    ${SOURCE}
    kdlink.c
    kdcom.rc
    ${CMAKE_CURRENT_BINARY_DIR}/${serial_target}.def)
add_pch(${serial_target} kddll.h SOURCE)

set_module_type(${serial_target} kerneldll ENTRYPOINT 0)
set_subsystem(${serial_target} native)
add_importlibs(${serial_target} ntoskrnl hal)
target_link_libraries(${serial_target} cportlib strtol)
add_dependencies(${serial_target} psdk bugcodes)
if(GDB) ## See PR #5187
    set(KDCOM_NAME_ON_CD kdser.dll)
else()
    set(KDCOM_NAME_ON_CD "$<TARGET_FILE_NAME:${serial_target}>")
endif()
add_cd_file(TARGET ${serial_target} DESTINATION reactos/system32 NO_CAB NAME_ON_CD ${KDCOM_NAME_ON_CD} FOR all)
if(_WINKD_)
    add_cd_file(TARGET kdcom DESTINATION reactos/system32 NO_CAB NAME_ON_CD kdscreen.dll FOR all)
    add_cd_file(TARGET kdcom DESTINATION reactos/system32 NO_CAB NAME_ON_CD kdserial.dll FOR all)
endif()
