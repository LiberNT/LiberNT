# PROJECT:     ReactOS Build System
# PURPOSE:     Build the ARM64EC user-mode runtime used by FEX
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

# Build the ARM64EC user-mode half used by FEX from the same source revision.
# This follows the WoW64 nested-build model: the primary build remains ARM64,
# an explicit manifest selects the secondary ABI targets, and the generated PE
# files can be validated before they are added to the ISO.

include("${REACTOS_SOURCE_DIR}/sdk/cmake/arm64ec_targets.cmake")

set(ARM64EC_BINARY_DIR "${REACTOS_BINARY_DIR}/_fex_arm64ec")
set(MESA_ARM64EC_LLVM_ROOT "" CACHE PATH "Prebuilt Windows ARM64EC LLVM installation for Mesa")
set(MESA_ARM64EC_LLVM_LICENSE_FILE "" CACHE FILEPATH "License file for prebuilt Windows ARM64EC LLVM")
set(ARM64EC_RUNTIME_BUILD_MODULES
    ${ARM64EC_RUNTIME_MODULES}
    ${ARM64EC_RUNTIME_AUXILIARY_MODULES})

foreach(_target IN LISTS ARM64EC_RUNTIME_BUILD_MODULES)
    if(NOT TARGET "${_target}")
        message(FATAL_ERROR "arm64ec_targets.cmake lists '${_target}', which is not a target in this tree")
    endif()
endforeach()

compat_runtime_check_dynamic_modules("ARM64EC" ${ARM64EC_RUNTIME_BUILD_MODULES})

# A nested build mirrors the primary tree, so target output paths can be
# derived from the already configured primary target without hard-coded paths.
function(_arm64ec_get_target_file _target _output)
    get_target_property(_binary_dir "${_target}" BINARY_DIR)
    get_target_property(_type "${_target}" TYPE)
    get_target_property(_output_name "${_target}" OUTPUT_NAME)
    get_target_property(_prefix "${_target}" PREFIX)
    get_target_property(_suffix "${_target}" SUFFIX)

    if(NOT _output_name OR _output_name MATCHES "-NOTFOUND$")
        set(_output_name "${_target}")
    endif()
    if(NOT _prefix OR _prefix MATCHES "-NOTFOUND$")
        if(_type STREQUAL "EXECUTABLE")
            set(_prefix "${CMAKE_EXECUTABLE_PREFIX}")
        else()
            set(_prefix "${CMAKE_SHARED_MODULE_PREFIX}")
        endif()
    endif()
    if(_suffix MATCHES "-NOTFOUND$")
        if(_type STREQUAL "EXECUTABLE")
            set(_suffix "${CMAKE_EXECUTABLE_SUFFIX}")
        else()
            set(_suffix "${CMAKE_SHARED_MODULE_SUFFIX}")
        endif()
    endif()

    file(RELATIVE_PATH _relative_dir "${REACTOS_BINARY_DIR}" "${_binary_dir}")
    set(${_output} "${ARM64EC_BINARY_DIR}/${_relative_dir}/${_prefix}${_output_name}${_suffix}" PARENT_SCOPE)
endfunction()

set(ARM64EC_RUNTIME_FILES)
foreach(_target IN LISTS ARM64EC_RUNTIME_MODULES)
    _arm64ec_get_target_file("${_target}" _file)
    list(APPEND ARM64EC_RUNTIME_FILES "${_file}")
endforeach()

set(ARM64EC_RUNTIME_VALIDATION_FILES ${ARM64EC_RUNTIME_FILES})
foreach(_target IN LISTS ARM64EC_RUNTIME_AUXILIARY_MODULES)
    _arm64ec_get_target_file("${_target}" _file)
    list(APPEND ARM64EC_RUNTIME_VALIDATION_FILES "${_file}")
endforeach()

# The source-built ICD is an external-project output, not a MODULE target.
if(TARGET mesa_gallium)
    set(_arm64ec_mesa_file "${ARM64EC_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-icd/mesa_gallium.dll")
    set(_arm64ec_softgpud3d_file "${ARM64EC_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-d3d/softgpud3d.dll")
    set(_arm64ec_softgpud3d12_file "${ARM64EC_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-d3d/softgpud3d12.dll")
    list(APPEND ARM64EC_RUNTIME_BUILD_MODULES mesa_gallium)
    list(APPEND ARM64EC_RUNTIME_VALIDATION_FILES "${_arm64ec_mesa_file}" "${_arm64ec_softgpud3d_file}" "${_arm64ec_softgpud3d12_file}")
endif()

get_filename_component(_fex_toolchain "${CMAKE_TOOLCHAIN_FILE}" ABSOLUTE BASE_DIR "${REACTOS_SOURCE_DIR}")
if(HOST_TOOLS_DIR)
    set(_arm64ec_host_tools_dir "${HOST_TOOLS_DIR}")
else()
    set(_arm64ec_host_tools_dir "${REACTOS_BINARY_DIR}/host-tools/bin")
endif()

set(_fex_common_cmake_args
    -DCMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE}
    -DCMAKE_TOOLCHAIN_FILE:FILEPATH=${_fex_toolchain}
    -DDBG:BOOL=${DBG}
    -DBISON_EXECUTABLE:FILEPATH=${BISON_EXECUTABLE}
    -DFLEX_EXECUTABLE:FILEPATH=${FLEX_EXECUTABLE}
    -DENABLE_CCACHE:BOOL=${ENABLE_CCACHE}
    -DENABLE_FEX_ARM64EC:BOOL=OFF
    -DENABLE_ROSTESTS:BOOL=OFF
    -DENABLE_WOW64:BOOL=OFF
    -DHOST_TOOLS_DIR:PATH=${_arm64ec_host_tools_dir}
    -DKD_DEBUGGER:STRING=NONE
    -DOPTIMIZE:STRING=${OPTIMIZE}
    -DPCH:BOOL=${PCH}
    -DREACTOS_CLANG_LLVM_MINGW_ROOT:PATH=${REACTOS_CLANG_LLVM_MINGW_ROOT}
    -DREACTOS_LIBCXX_ROOT:PATH=${REACTOS_LIBCXX_ROOT}
    -DREACTOS_GRAPHICS_DRIVER_MODEL:STRING=${REACTOS_GRAPHICS_DRIVER_MODEL}
    -DREACTOS_TARGET_NT:STRING=${REACTOS_TARGET_NT}
    -DREACTOS_WDDM_LEVEL:STRING=${REACTOS_WDDM_LEVEL}
    -DLNTCONFIG_PROFILE:STRING=generic
    -DLNTCONFIG_SKIP_OVERRIDES:BOOL=ON
    -DSEPARATE_DBG:BOOL=${SEPARATE_DBG}
    -DUSE_DUMMY_PSEH:BOOL=${USE_DUMMY_PSEH}
    -DWITH_DEBUG_SYMBOLS:BOOL=${WITH_DEBUG_SYMBOLS})

set(_arm64ec_cmake_args
    -DARCH:STRING=arm64
    -DARM64EC_RUNTIME:BOOL=ON
    -DNVS:BOOL=ON
    -DARM64EC_NATIVE_BINARY_DIR:PATH=${REACTOS_BINARY_DIR}
    ${_fex_common_cmake_args})

if(TARGET mesa_gallium)
    list(APPEND _arm64ec_cmake_args
        -DENABLE_MESA_LLVMPIPE:BOOL=${MESA_LLVMPIPE_FROM_SOURCE}
        -DMESA_LLVMPIPE_FROM_SOURCE:BOOL=${MESA_LLVMPIPE_FROM_SOURCE}
        -DMESA_GALLIUM_FROM_SOURCE:BOOL=ON
        -DMESA_LLVM_ROOT:PATH=${MESA_ARM64EC_LLVM_ROOT}
        -DMESA_LLVM_LICENSE_FILE:FILEPATH=${MESA_ARM64EC_LLVM_LICENSE_FILE}
        -DMESA_BISON:FILEPATH=${MESA_BISON}
        -DMESA_FLEX:FILEPATH=${MESA_FLEX}
        -DMESA_PYTHON:FILEPATH=${MESA_PYTHON})
else()
    list(APPEND _arm64ec_cmake_args -DMESA_GALLIUM_FROM_SOURCE:BOOL=OFF)
endif()

function(_fex_add_nested_configure _name _binary_dir _arguments)
    string(JOIN "\n" _configure_signature ${${_arguments}})
    set(_signature_file "${REACTOS_BINARY_DIR}/CMakeFiles/${_name}-configure.txt")
    set(_configure_stamp "${REACTOS_BINARY_DIR}/CMakeFiles/${_name}-configure.stamp")
    file(GENERATE OUTPUT "${_signature_file}" CONTENT "${_configure_signature}\n")

    add_custom_command(
        OUTPUT "${_configure_stamp}"
        COMMAND ${CMAKE_COMMAND} -S "${REACTOS_SOURCE_DIR}" -B "${_binary_dir}" -G "${CMAKE_GENERATOR}" ${${_arguments}}
        COMMAND ${CMAKE_COMMAND} -E touch "${_configure_stamp}"
        BYPRODUCTS "${_binary_dir}/build.ninja"
        DEPENDS "${_signature_file}"
        COMMENT "Configuring ${_name} nested build"
        USES_TERMINAL
        VERBATIM)
    add_custom_target(${_name}_configure DEPENDS "${_configure_stamp}")
    add_dependencies(${_name}_configure host-tools)
endfunction()

_fex_add_nested_configure(fex_arm64ec "${ARM64EC_BINARY_DIR}" _arm64ec_cmake_args)

# The nested configure consumes the native kernel-offset header, so order it
# after the primary build has generated that header.
add_dependencies(fex_arm64ec_configure asm)

set(_arm64ec_validate)
if(VALIDATE_COMPAT_BINARIES)
    find_program(FEX_LLVM_READOBJ llvm-readobj HINTS "${REACTOS_CLANG_LLVM_MINGW_ROOT}/bin" REQUIRED)
    set(_arm64ec_validate COMMAND ${CMAKE_COMMAND}
        -DLLVM_READOBJ:FILEPATH=${FEX_LLVM_READOBJ}
        -P "${REACTOS_SOURCE_DIR}/sdk/cmake/arm64ec-validate.cmake" -- ${ARM64EC_RUNTIME_VALIDATION_FILES})
endif()

list(LENGTH ARM64EC_RUNTIME_BUILD_MODULES _arm64ec_target_count)
if(CMAKE_GENERATOR STREQUAL "Ninja")
    set(_arm64ec_heal COMMAND ${CMAKE_MAKE_PROGRAM} -C "${ARM64EC_BINARY_DIR}" -t recompact)
else()
    set(_arm64ec_heal)
endif()

include("${REACTOS_SOURCE_DIR}/sdk/cmake/nested-build.cmake")

set(_arm64ec_sdk_libraries ${FEX_SDK_LIBRARIES} libntdll_chpe)
set(_arm64ec_sdk_library_targets)
foreach(_library IN LISTS _arm64ec_sdk_libraries)
    if(TARGET ${_library}_implib_target)
        list(APPEND _arm64ec_sdk_library_targets ${_library}_implib_target)
    elseif(TARGET ${_library}_target)
        list(APPEND _arm64ec_sdk_library_targets ${_library}_target)
    else()
        list(APPEND _arm64ec_sdk_library_targets ${_library})
    endif()
endforeach()

add_custom_target(fex_arm64ec_runtime ALL
    ${_arm64ec_heal}
    COMMAND ${REACTOS_NESTED_BUILD} "${ARM64EC_BINARY_DIR}" --target ${ARM64EC_RUNTIME_BUILD_MODULES} ${_arm64ec_sdk_library_targets} chpe
    ${_arm64ec_validate}
    BYPRODUCTS ${ARM64EC_RUNTIME_VALIDATION_FILES}
    COMMENT "Building ${_arm64ec_target_count} ARM64EC FEX runtime DLLs"
    USES_TERMINAL
    VERBATIM)
add_dependencies(fex_arm64ec_runtime fex_arm64ec_configure)

export_sdk_libraries(fex_arm64ec_sdk_libs "${FEX_ARM64EC_SDK_LIBDIR}"
    FROM "${ARM64EC_BINARY_DIR}"
    LIBRARIES ${_arm64ec_sdk_libraries}
    FILES "${ARM64EC_BINARY_DIR}/sdk/lib/vcruntime/libchpe.a"
    DEPENDS fex_arm64ec_runtime)

find_program(ARM64X_PYTHON_EXECUTABLE NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)
get_property(_arm64x_system_targets GLOBAL PROPERTY CD_TARGET_FILES)
set(_arm64x_files)
set(_arm64ec_system_files)
foreach(_target IN LISTS ARM64EC_RUNTIME_MODULES ARM64EC_RUNTIME_AUXILIARY_MODULES)
    _arm64ec_get_target_file("${_target}" _ec_file)
    if(_target IN_LIST _arm64x_system_targets)
        file(RELATIVE_PATH _relative_file "${ARM64EC_BINARY_DIR}" "${_ec_file}")
        get_filename_component(_name "${_ec_file}" NAME)
        get_target_property(_binary_dir "${_target}" BINARY_DIR)
        set(_arm64x_file "${_binary_dir}/arm64x/${_name}")
        add_custom_command(
            OUTPUT "${_arm64x_file}"
            COMMAND "${ARM64X_PYTHON_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
                --ninja "${CMAKE_MAKE_PROGRAM}"
                --native-dir "${REACTOS_BINARY_DIR}" --native-target "${_relative_file}"
                --ec-dir "${ARM64EC_BINARY_DIR}" --ec-target "${_relative_file}"
                --output "${_arm64x_file}"
            DEPENDS ${_target} "${_ec_file}" "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
            COMMENT "Linking ARM64X ${_name}"
            VERBATIM)
        set_target_properties(${_target} PROPERTIES ARM64X_FILE "${_arm64x_file}")
        list(APPEND _arm64x_files "${_arm64x_file}")
    elseif(_target IN_LIST ARM64EC_RUNTIME_MODULES)
        list(APPEND _arm64ec_system_files "${_ec_file}")
    endif()
endforeach()

add_custom_target(arm64x_runtime ALL DEPENDS ${_arm64x_files})
add_dependencies(arm64x_runtime fex_arm64ec_runtime)
add_dependencies(liberntiso arm64x_runtime)
add_dependencies(preinstall_files arm64x_runtime)

if(_arm64ec_system_files)
    add_cd_file(TARGET fex_arm64ec_runtime FILE ${_arm64ec_system_files}
        DESTINATION reactos/system32 FOR all)
    set_property(GLOBAL APPEND PROPERTY CI_SYSTEM_FILES ${_arm64ec_system_files})
endif()

if(TARGET mesa_gallium)
    set(_mesa_native_dir "${REACTOS_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-source/cmake-build")
    set(_mesa_ec_dir "${ARM64EC_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-source/cmake-build")
    set(_mesa_target "src/gallium/targets/wgl/mesa_gallium.dll")
    set(_mesa_arm64x_file "${_mesa_native_dir}/arm64x/mesa_gallium.dll")
    add_custom_command(
        OUTPUT "${_mesa_arm64x_file}"
        COMMAND "${ARM64X_PYTHON_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
            --ninja "${CMAKE_MAKE_PROGRAM}"
            --native-dir "${_mesa_native_dir}" --native-target "${_mesa_target}"
            --ec-dir "${_mesa_ec_dir}" --ec-target "${_mesa_target}"
            --output "${_mesa_arm64x_file}"
        DEPENDS mesa_gallium_build "${_mesa_native_dir}/${_mesa_target}" "${_arm64ec_mesa_file}"
            "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
        COMMENT "Linking ARM64X mesa_gallium.dll"
        VERBATIM)
    add_custom_target(arm64x_mesa_gallium DEPENDS "${_mesa_arm64x_file}")
    add_dependencies(arm64x_mesa_gallium fex_arm64ec_runtime)
    add_dependencies(mesa_gallium arm64x_mesa_gallium)
    set_target_properties(mesa_gallium PROPERTIES ARM64X_FILE "${_mesa_arm64x_file}")

    if(TARGET mesa_softgpud3d_umd)
        set(_softgpud3d_target "src/gallium/targets/d3d10umd/softgpud3d.dll")
        set(_softgpud3d_arm64x_file "${_mesa_native_dir}/arm64x/softgpud3d.dll")
        add_custom_command(
            OUTPUT "${_softgpud3d_arm64x_file}"
            COMMAND "${ARM64X_PYTHON_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
                --ninja "${CMAKE_MAKE_PROGRAM}"
                --native-dir "${_mesa_native_dir}" --native-target "${_softgpud3d_target}"
                --ec-dir "${_mesa_ec_dir}" --ec-target "${_softgpud3d_target}"
                --output "${_softgpud3d_arm64x_file}"
            DEPENDS mesa_gallium_build "${_mesa_native_dir}/${_softgpud3d_target}" "${_arm64ec_softgpud3d_file}"
                "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
            COMMENT "Linking ARM64X softgpud3d.dll"
            VERBATIM)
        add_custom_target(arm64x_softgpud3d DEPENDS "${_softgpud3d_arm64x_file}")
        add_dependencies(arm64x_softgpud3d fex_arm64ec_runtime)
        add_dependencies(mesa_softgpud3d_umd arm64x_softgpud3d)
        set_target_properties(mesa_softgpud3d_umd PROPERTIES ARM64X_FILE "${_softgpud3d_arm64x_file}")
    endif()
    if(TARGET mesa_softgpud3d12_umd)
        set(_softgpud3d12_target "src/gallium/targets/d3d12umd/softgpud3d12.dll")
        set(_softgpud3d12_arm64x_file "${_mesa_native_dir}/arm64x/softgpud3d12.dll")
        add_custom_command(
            OUTPUT "${_softgpud3d12_arm64x_file}"
            COMMAND "${ARM64X_PYTHON_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
                --ninja "${CMAKE_MAKE_PROGRAM}"
                --native-dir "${_mesa_native_dir}" --native-target "${_softgpud3d12_target}"
                --ec-dir "${_mesa_ec_dir}" --ec-target "${_softgpud3d12_target}"
                --output "${_softgpud3d12_arm64x_file}"
            DEPENDS mesa_gallium_build "${_mesa_native_dir}/${_softgpud3d12_target}" "${_arm64ec_softgpud3d12_file}"
                "${REACTOS_SOURCE_DIR}/sdk/tools/arm64x_link.py"
            COMMENT "Linking ARM64X softgpud3d12.dll"
            VERBATIM)
        add_custom_target(arm64x_softgpud3d12 DEPENDS "${_softgpud3d12_arm64x_file}")
        add_dependencies(arm64x_softgpud3d12 fex_arm64ec_runtime)
        add_dependencies(mesa_softgpud3d12_umd arm64x_softgpud3d12)
        set_target_properties(mesa_softgpud3d12_umd PROPERTIES ARM64X_FILE "${_softgpud3d12_arm64x_file}")
    endif()
endif()

list(LENGTH _arm64x_files _arm64x_count)
message(STATUS "FEX: linking ${_arm64x_count} ARM64X system DLLs from the ARM64 and ARM64EC builds")
