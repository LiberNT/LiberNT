
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/ucrt)
include_directories(${REACTOS_SOURCE_DIR}/dll/win32/msvcp90)
add_definitions(-D__WINESRC__ -D_MSVCP_VER=140 -D_CRT_DECLARE_NONSTDC_NAMES=1)

spec2def(msvcp140_2.dll msvcp140_2.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    math.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp140_2_stubs.c)

add_library(msvcp140_2 MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp140_2.def)

set_module_type(msvcp140_2 win32dll ENTRYPOINT 0)
target_link_libraries(msvcp140_2 wine)
add_importlibs(msvcp140_2 ucrtbase kernel32 ntdll)
add_dependencies(msvcp140_2 psdk)
add_cd_file(TARGET msvcp140_2 DESTINATION reactos/system32 FOR all)
