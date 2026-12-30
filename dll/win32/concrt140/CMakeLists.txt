
set(MSVCRT_DIR ${REACTOS_SOURCE_DIR}/dll/win32/msvcrt)

get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${MSVCRT_DIR}/include ${MSVCRT_DIR})
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)

add_definitions(
    -D_CRTIMP=
    -D_CONCRT=
    -D_MSVCR_VER=140
    -DARRAY_SIZE=_countof)

spec2def(concrt140.dll concrt140.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    concrt140.c
    details.c
    ${MSVCRT_DIR}/concurrency.c
    ${MSVCRT_DIR}/exception_ptr.c
    ${CMAKE_CURRENT_BINARY_DIR}/concrt140_stubs.c)

if(ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # FIXME: clang's ARM backend reads an undefined r6 in the inlined __except filter of execute_chore
    set_source_files_properties(${MSVCRT_DIR}/concurrency.c PROPERTIES COMPILE_OPTIONS "-fno-inline-functions")
endif()

add_library(concrt140 MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/concrt140.def
    version.rc)

set_module_type(concrt140 win32dll ENTRYPOINT DllMain 12)
target_link_libraries(concrt140 wine ${PSEH_LIB})
add_importlibs(concrt140 vcruntime140 ucrtbase kernel32 ntdll)
add_dependencies(concrt140 psdk)
add_cd_file(TARGET concrt140 DESTINATION reactos/system32 FOR all)
