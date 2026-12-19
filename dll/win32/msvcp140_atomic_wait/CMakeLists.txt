
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)
get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/ucrt)
include_directories(${REACTOS_SOURCE_DIR}/dll/win32/msvcp90)
add_definitions(-D__WINESRC__ -D_MSVCP_VER=140 -D_CRT_DECLARE_NONSTDC_NAMES=1)

spec2def(msvcp140_atomic_wait.dll msvcp140_atomic_wait.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp140_atomic_wait_stubs.c)

add_library(msvcp140_atomic_wait MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp140_atomic_wait.def
    version.rc)

set_module_type(msvcp140_atomic_wait win32dll ENTRYPOINT 0)
target_link_libraries(msvcp140_atomic_wait wine)
add_importlibs(msvcp140_atomic_wait msvcp140 kernelbase advapi32 ucrtbase kernel32 ntdll)
add_dependencies(msvcp140_atomic_wait psdk)
add_cd_file(TARGET msvcp140_atomic_wait DESTINATION reactos/system32 FOR all)
