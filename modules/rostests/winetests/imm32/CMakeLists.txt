
add_definitions(-DUSE_WINE_TODOS)

spec2def(ime_wrapper.dll ime_wrapper.spec)

add_library(imm32_ime_wrapper MODULE
    ime_wrapper.c
    ime_wrapper.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ime_wrapper.def)
set_target_properties(imm32_ime_wrapper PROPERTIES OUTPUT_NAME "ime_wrapper")
set_module_type(imm32_ime_wrapper win32dll)
add_importlibs(imm32_ime_wrapper msvcrt kernel32)

add_executable(imm32_winetest imm32.c testlist.c imm32_winetest.rc)
target_compile_definitions(imm32_winetest PRIVATE __WINESRC__ WINETEST_USE_DBG_SPRINTF)
if(NOT MSVC)
    target_compile_options(imm32_winetest PRIVATE -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-incompatible-pointer-types-discards-qualifiers -Wno-array-bounds)
endif()
set_module_type(imm32_winetest win32cui)
add_importlibs(imm32_winetest imm32 ole32 user32 advapi32 msvcrt kernel32)
add_dependencies(imm32_winetest imm32_ime_wrapper)
set_source_files_properties(imm32_winetest.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/ime_wrapper.dll)
add_rostests_file(TARGET imm32_winetest)
