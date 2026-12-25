if(REACTOS_BOOTSTRAP_KERNEL)
    add_library(oldnames INTERFACE)
    add_library(ucrtoldnames INTERFACE)
    return()
endif()


if(ARCH STREQUAL "loongarch64")
    function(la64_oldnames target runtime)
        set(definition "${CMAKE_CURRENT_SOURCE_DIR}/moldname-${runtime}.def")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${definition}")
        file(STRINGS "${definition}" aliases REGEX "==")
        set(script "")
        foreach(alias IN LISTS aliases)
            if(NOT alias MATCHES "^([a-zA-Z0-9_]+)==([a-zA-Z0-9_]+)$")
                message(FATAL_ERROR "Invalid CRT alias: ${alias}")
            endif()
            string(APPEND script "PROVIDE(${CMAKE_MATCH_1} = ${CMAKE_MATCH_2});\n"
                                 "PROVIDE(__imp_${CMAKE_MATCH_1} = __imp_${CMAKE_MATCH_2});\n")
        endforeach()
        set(path "${CMAKE_CURRENT_BINARY_DIR}/${target}.ld")
        file(CONFIGURE OUTPUT "${path}" CONTENT "${script}" @ONLY)
        _add_library(${target} STATIC IMPORTED GLOBAL)
        set_target_properties(${target} PROPERTIES IMPORTED_LOCATION "${path}" LINKER_LANGUAGE C)
    endfunction()
    la64_oldnames(oldnames msvcrt)
    la64_oldnames(ucrtoldnames ucrtbase)
elseif(NOT MSVC)
    # Use the same trick as with the other import libs. See gcc.cmake --> generate_import_lib function
    set(LIBRARY_PRIVATE_DIR ${CMAKE_CURRENT_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/oldnames.dir)
    if(LLVM_DLLTOOL_MACHINE)
        set(_oldnames_dlltool_args -d ${CMAKE_CURRENT_SOURCE_DIR}/moldname-msvcrt.def -k -l oldnames.a -m ${LLVM_DLLTOOL_MACHINE} -t oldnames)
    else()
        set(_oldnames_dlltool_args --def ${CMAKE_CURRENT_SOURCE_DIR}/moldname-msvcrt.def --kill-at --output-lib=oldnames.a -t oldnames)
    endif()
    add_custom_command(
        OUTPUT ${LIBRARY_PRIVATE_DIR}/oldnames.a
        # ar just puts stuff into the archive, without looking twice. Just delete the lib, we're going to rebuild it anyway
        COMMAND ${CMAKE_COMMAND} -E rm -f ${LIBRARY_PRIVATE_DIR}/oldnames.a
        COMMAND ${CMAKE_DLLTOOL} ${_oldnames_dlltool_args}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/moldname-msvcrt.def
        WORKING_DIRECTORY ${LIBRARY_PRIVATE_DIR})

        # Create a custom target for the import library generation
        add_custom_target(oldnames_target DEPENDS ${LIBRARY_PRIVATE_DIR}/oldnames.a)

        # Create an IMPORTED library that references the dlltool output
        _add_library(oldnames STATIC IMPORTED GLOBAL)
        set_target_properties(oldnames PROPERTIES IMPORTED_LOCATION ${LIBRARY_PRIVATE_DIR}/oldnames.a)
        add_dependencies(oldnames oldnames_target)
        set_target_properties(oldnames PROPERTIES LINKER_LANGUAGE "C")

    set(UCRTOLDNAMES_PRIVATE_DIR ${CMAKE_CURRENT_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/ucrtoldnames.dir)
    if(LLVM_DLLTOOL_MACHINE)
        set(_ucrtoldnames_dlltool_args -d ${CMAKE_CURRENT_SOURCE_DIR}/moldname-ucrtbase.def -k -l ucrtoldnames.a -m ${LLVM_DLLTOOL_MACHINE} -t ucrtoldnames)
    else()
        set(_ucrtoldnames_dlltool_args --def ${CMAKE_CURRENT_SOURCE_DIR}/moldname-ucrtbase.def --kill-at --output-lib=ucrtoldnames.a -t ucrtoldnames)
    endif()
    add_custom_command(
        OUTPUT ${UCRTOLDNAMES_PRIVATE_DIR}/ucrtoldnames.a
        COMMAND ${CMAKE_COMMAND} -E rm -f ${UCRTOLDNAMES_PRIVATE_DIR}/ucrtoldnames.a
        COMMAND ${CMAKE_DLLTOOL} ${_ucrtoldnames_dlltool_args}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/moldname-ucrtbase.def
        WORKING_DIRECTORY ${UCRTOLDNAMES_PRIVATE_DIR})
    add_custom_target(ucrtoldnames_target DEPENDS ${UCRTOLDNAMES_PRIVATE_DIR}/ucrtoldnames.a)
    _add_library(ucrtoldnames STATIC IMPORTED GLOBAL)
    set_target_properties(ucrtoldnames PROPERTIES IMPORTED_LOCATION ${UCRTOLDNAMES_PRIVATE_DIR}/ucrtoldnames.a)
    add_dependencies(ucrtoldnames ucrtoldnames_target)
    set_target_properties(ucrtoldnames PROPERTIES LINKER_LANGUAGE "C")
else()
    add_asm_files(oldnames_asm oldnames-common.S oldnames-msvcrt.S)
    add_library(oldnames ${oldnames_asm})
    set_target_properties(oldnames PROPERTIES LINKER_LANGUAGE "C")

    add_library(ucrtoldnames INTERFACE)
    target_link_libraries(ucrtoldnames INTERFACE oldnames)
endif()

target_compile_definitions(oldnames INTERFACE
    _CRT_DECLARE_NONSTDC_NAMES=1 # This must be set to 1
    _CRT_NONSTDC_NO_DEPRECATE
)

target_compile_definitions(ucrtoldnames INTERFACE
    _CRT_DECLARE_NONSTDC_NAMES=1
    _CRT_NONSTDC_NO_DEPRECATE
)
