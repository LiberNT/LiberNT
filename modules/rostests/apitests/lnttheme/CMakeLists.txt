add_executable(lnttheme_apitest broadcast.c busy.c children.c holdlasts.c lnttheme.c metrics.c options.c reads.c reload.c scheme.c testlist.c)
target_include_directories(lnttheme_apitest PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib)
target_link_libraries(lnttheme_apitest zlib)
set_module_type(lnttheme_apitest win32cui)
if(ARCH STREQUAL "i386")
    # %Iu is right for SIZE_T, which is an unsigned long of the same size there
    target_compile_options(lnttheme_apitest PRIVATE -Wno-format)
endif()
add_importlibs(lnttheme_apitest uxtheme advapi32 ole32 shell32 dwmapi user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET lnttheme_apitest)

spec2def(lnttheme_hold.dll hold.spec)
add_library(lnttheme_hold MODULE
    hold.c
    ${CMAKE_CURRENT_BINARY_DIR}/lnttheme_hold.def)
set_module_type(lnttheme_hold win32dll)
add_importlibs(lnttheme_hold user32 msvcrt kernel32)
add_dependencies(lnttheme_apitest lnttheme_hold)
add_rostests_file(TARGET lnttheme_hold)
