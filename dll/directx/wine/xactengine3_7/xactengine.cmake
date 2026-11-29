
set(XACTENGINE_SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR})

function(add_xactengine_module module version)
    add_definitions(-DXACT3_VER=${version})

    spec2def(${module}.dll ${module}.spec)

    add_idl_headers(${module}_idlheader ../xactengine3_7/xact_classes.idl)

    add_library(${module} MODULE
        ${XACTENGINE_SOURCE_DIR}/xact_dll.c
        ${CMAKE_CURRENT_BINARY_DIR}/${module}_stubs.c
        ${CMAKE_CURRENT_BINARY_DIR}/${module}.def)

    add_idl_reg_scripts(${module} registry ../xactengine3_7/xact_classes.idl)
    set_module_type(${module} win32dll)
    target_include_directories(${module} PRIVATE
        ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/faudio/include
        ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_definitions(${module} PRIVATE __WINESRC__)
    target_link_libraries(${module} faudio mfuuid uuid wine wine_dll_register wine_dll_canunload)
    add_importlibs(${module} mfplat mfreadwrite propsys ole32 msvcrt kernel32 ntdll)
    add_dependencies(${module} ${module}_idlheader)
    add_cd_file(TARGET ${module} DESTINATION reactos/system32 FOR all)
    set_wine_module(${module})

    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${module} PRIVATE -Wno-pragma-pack)
    endif()

    if(MSVC)
        remove_target_compile_option(${module} "/we4098")
    endif()
endfunction()
