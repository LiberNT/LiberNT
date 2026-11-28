
set(XAUDIO2_SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR})

function(add_xaudio2_module module)
    cmake_parse_arguments(_xa "REGISTER" "" "SOURCES;DEFINITIONS;IMPORTS" ${ARGN})

    foreach(_def ${_xa_DEFINITIONS})
        add_definitions(-D${_def})
    endforeach()

    spec2def(${module}.dll ${module}.spec)

    set(_source)
    foreach(_file ${_xa_SOURCES})
        list(APPEND _source ${XAUDIO2_SOURCE_DIR}/${_file})
    endforeach()

    if(MSVC AND (ARCH STREQUAL "i386") AND ("xaudio_dll.c" IN_LIST _xa_SOURCES))
        add_asm_files(${module}_asm ${XAUDIO2_SOURCE_DIR}/i386/xaudio.s)
        list(APPEND _source ${${module}_asm})
    endif()

    set(_version_rc)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/version.rc)
        set(_version_rc version.rc)
    endif()

    add_library(${module} MODULE
        ${_source}
        ${_version_rc}
        ${CMAKE_CURRENT_BINARY_DIR}/${module}_stubs.c
        ${CMAKE_CURRENT_BINARY_DIR}/${module}.def)

    if("xaudio_dll.c" IN_LIST _xa_SOURCES OR "xapo.c" IN_LIST _xa_SOURCES)
        add_idl_headers(${module}_idlheader ../xaudio2_9/xaudio_classes.idl)
        add_dependencies(${module} ${module}_idlheader)
    endif()

    if(_xa_REGISTER)
        add_idl_reg_scripts(${module} registry ../xaudio2_9/xaudio_register.idl)
        target_link_libraries(${module} wine_dll_register wine_dll_canunload)
    endif()

    set_module_type(${module} win32dll)
    target_include_directories(${module} PRIVATE
        ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/faudio/include
        ${XAUDIO2_SOURCE_DIR}
        ${CMAKE_CURRENT_BINARY_DIR})
    target_compile_definitions(${module} PRIVATE __WINESRC__)
    target_link_libraries(${module} faudio mfuuid uuid wine)
    add_importlibs(${module} mfplat mfreadwrite propsys ${_xa_IMPORTS} msvcrt kernel32 ntdll)
    add_cd_file(TARGET ${module} DESTINATION reactos/system32 FOR all)
    set_wine_module(${module})

    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${module} PRIVATE -Wno-pragma-pack)
    endif()

    if(MSVC)
        remove_target_compile_option(${module} "/we4098")
    endif()
endfunction()
