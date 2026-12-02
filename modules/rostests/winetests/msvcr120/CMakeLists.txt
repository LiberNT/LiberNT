
get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/ucrt)

add_definitions(-DUSE_WINE_TODOS)
add_executable(msvcr120_winetest msvcr120.c stdio.c testlist.c)
target_compile_options(msvcr120_winetest PRIVATE -fno-builtin)
target_compile_definitions(msvcr120_winetest PRIVATE _CRT_DECLARE_NONSTDC_NAMES=1 _NO_CRT_STDIO_INLINE __acrt_iob_func=winetest_msvcr120_stream)
set_module_type(msvcr120_winetest win32cui)
add_importlibs(msvcr120_winetest msvcr120 ucrtbase kernel32)
add_rostests_file(TARGET msvcr120_winetest)
