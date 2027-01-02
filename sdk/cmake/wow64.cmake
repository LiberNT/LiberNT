# Build the 32-bit user-mode half of WoW64 from the same source revision.
# CMake selects one compiler architecture per configured tree, so the i386
# binaries come from a nested build tree configured for ARCH=i386. The set
# of targets to double-build is declared in wow64_targets.cmake — the
# single source of truth — and verified for completeness below. A single
# wow64_i386 target drives one nested build of all of them.

include("${LIBERNT_SOURCE_DIR}/sdk/cmake/wow64_targets.cmake")

set(WOW64_I386_BINARY_DIR "${LIBERNT_BINARY_DIR}/_wow64_i386")
set(WOW64_I386_TARGETS ${WOW64_I386_MODULES} ${WOW64_I386_AUXILIARY_MODULES} ${WOW64_I386_EXECUTABLES})

# The 32-bit OpenGL loader resolves its ICD from SysWOW64.  Build the matching
# i386 Mesa target whenever the native image includes Mesa; the native and
# ARM64EC ICDs cannot be loaded into an i386 process.
set(WOW64_I386_MESA_FILE)
set(WOW64_I386_MESA_D3D_FILE)
set(WOW64_I386_MESA_D3D10ZINK_FILE)
if(TARGET mesa_gallium)
    set(WOW64_I386_MESA_FILE "${WOW64_I386_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-icd/mesa_gallium.dll")
    set(WOW64_I386_MESA_D3D10ZINK_FILE "${WOW64_I386_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-d3d/d3d10zink.dll")
    if(ARCH STREQUAL "arm64")
        set(WOW64_I386_MESA_D3D_FILE "${WOW64_I386_BINARY_DIR}/dll/opengl/mesa_gallium/mesa-d3d/rpi5vc4d3d.dll")
    endif()
    list(APPEND WOW64_I386_TARGETS mesa_gallium)
endif()
set(_wow_swcore_source OFF)
if(_mesa_swcore_source AND NOT MESA_LLVMPIPE_WOW64_PAYLOAD)
    set(_wow_swcore_source ON)
    set(_wow_payload "${WOW64_I386_BINARY_DIR}/submodules/mesa-llvmpipe-payload")
    mesa_stage_swcore("${_wow_payload}/source" SysWOW64 "${_wow_payload}/source/mesa-llvmpipe-wow64-licenses.zip"
                      _wow_swcore_outputs TARGET wow64_i386)
    list(APPEND WOW64_I386_TARGETS mesa-llvmpipe)
endif()

# dxilconv.dll is loaded by the Direct3D 12 runtime of 32-bit processes too.
set(WOW64_I386_DXILCONV_FILE)
if(TARGET dxilconv)
    set(WOW64_I386_DXILCONV_FILE "${WOW64_I386_BINARY_DIR}/submodules/dxilconv/dxilconv.dll")
    list(APPEND WOW64_I386_TARGETS dxilconv)
endif()

# Walk a target's link closure to find the DLL modules it imports. ReactOS
# links DLL imports through "lib<module>" import libraries, so those names
# are mapped back to the module targets that provide them.
set_property(GLOBAL PROPERTY WOW64_I386_VISITED_TARGETS)
set_property(GLOBAL PROPERTY WOW64_I386_LINKED_MODULES)

function(_wow64_collect_linked_modules _target)
    get_property(_visited GLOBAL PROPERTY WOW64_I386_VISITED_TARGETS)
    if(_target IN_LIST _visited)
        return()
    endif()
    set_property(GLOBAL APPEND PROPERTY WOW64_I386_VISITED_TARGETS "${_target}")

    get_target_property(_type "${_target}" TYPE)
    if(_type STREQUAL "MODULE_LIBRARY" OR _type STREQUAL "SHARED_LIBRARY")
        set_property(GLOBAL APPEND PROPERTY WOW64_I386_LINKED_MODULES "${_target}")
    endif()

    foreach(_property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(_links "${_target}" "${_property}")
        if(NOT _links OR _links MATCHES "-NOTFOUND$")
            continue()
        endif()

        foreach(_link IN LISTS _links)
            string(REGEX REPLACE "^\\$<LINK_ONLY:([^>]+)>$" "\\1" _dependency "${_link}")
            if(TARGET "${_dependency}")
                _wow64_collect_linked_modules("${_dependency}")
            endif()

            if(_dependency MATCHES "^lib(.+)$")
                set(_module "${CMAKE_MATCH_1}")
                if(NOT TARGET "${_module}")
                    string(REPLACE "." "_" _module "${_module}")
                endif()
                if(TARGET "${_module}")
                    get_target_property(_dependency_type "${_module}" TYPE)
                    if(_dependency_type STREQUAL "MODULE_LIBRARY" OR _dependency_type STREQUAL "SHARED_LIBRARY")
                        _wow64_collect_linked_modules("${_module}")
                    endif()
                endif()
            endif()
        endforeach()
    endforeach()
endfunction()

foreach(_target IN LISTS WOW64_I386_TARGETS)
    if(NOT TARGET "${_target}")
        message(FATAL_ERROR "wow64_targets.cmake lists '${_target}', which is not a target in this tree")
    endif()
    _wow64_collect_linked_modules("${_target}")
endforeach()

compat_runtime_check_dynamic_modules("i386 WoW64" ${WOW64_I386_TARGETS})

# The manifest must cover the static link closure of everything it lists;
# fail with the exact names to add so the list cannot silently rot.
get_property(_wow64_linked_modules GLOBAL PROPERTY WOW64_I386_LINKED_MODULES)
set(_wow64_missing_modules)
foreach(_module IN LISTS _wow64_linked_modules)
    if(NOT _module IN_LIST WOW64_I386_TARGETS)
        list(APPEND _wow64_missing_modules "${_module}")
    endif()
endforeach()

if(_wow64_missing_modules)
    list(SORT _wow64_missing_modules)
    list(JOIN _wow64_missing_modules "\n    " _wow64_missing_text)
    message(FATAL_ERROR "WoW64 targets import DLLs that are not listed in "
        "sdk/cmake/compat_runtime_targets.cmake. Add these modules to COMPAT_RUNTIME_MODULES:\n"
        "    ${_wow64_missing_text}")
endif()

# The nested tree mirrors this one, so each i386 file lives at the same
# relative path its native counterpart occupies here.
function(_wow64_get_target_file _target _output)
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

    file(RELATIVE_PATH _relative_dir "${LIBERNT_BINARY_DIR}" "${_binary_dir}")
    set(${_output} "${WOW64_I386_BINARY_DIR}/${_relative_dir}/${_prefix}${_output_name}${_suffix}" PARENT_SCOPE)
endfunction()

set(WOW64_I386_FILES)
foreach(_target IN LISTS WOW64_I386_MODULES WOW64_I386_EXECUTABLES)
    _wow64_get_target_file("${_target}" _file)
    list(APPEND WOW64_I386_FILES "${_file}")
endforeach()
set(WOW64_I386_OPTIONAL_FILES)
if(WOW64_I386_DXILCONV_FILE)
    list(APPEND WOW64_I386_OPTIONAL_FILES "${WOW64_I386_DXILCONV_FILE}")
endif()
if(WOW64_I386_MESA_FILE)
    list(APPEND WOW64_I386_OPTIONAL_FILES "${WOW64_I386_MESA_FILE}")
    if(NOT MESA_SWCORE_WOW64)
        add_optional_registry_inf(INF "${LIBERNT_SOURCE_DIR}/dll/opengl/mesa_gallium/mesa-gallium-wow64.inf"
                                  REQUIRES "${WOW64_I386_MESA_FILE}")
    endif()
    if(WOW64_I386_MESA_D3D10ZINK_FILE)
        list(APPEND WOW64_I386_OPTIONAL_FILES "${WOW64_I386_MESA_D3D10ZINK_FILE}")
    endif()
    if(WOW64_I386_MESA_D3D_FILE)
        list(APPEND WOW64_I386_OPTIONAL_FILES "${WOW64_I386_MESA_D3D_FILE}")
    endif()
endif()
if(MESA_SWCORE_WOW64)
    set(_wow_icd_inf "${LIBERNT_SOURCE_DIR}/submodules/mesa-llvmpipe-payload.inf")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_wow_icd_inf}")
    file(READ "${_wow_icd_inf}" _wow_icd)
    string(REPLACE "SOFTWARE\\Microsoft" "SOFTWARE\\Wow6432Node\\Microsoft" _wow_icd "${_wow_icd}")
    set(_wow_icd_inf "${LIBERNT_BINARY_DIR}/submodules/mesa-llvmpipe-wow64.inf")
    file(CONFIGURE OUTPUT "${_wow_icd_inf}" CONTENT "${_wow_icd}" @ONLY NEWLINE_STYLE CRLF)
    add_registry_inf("${_wow_icd_inf}")
endif()

set(WOW64_I386_VALIDATION_FILES ${WOW64_I386_FILES} ${WOW64_I386_OPTIONAL_FILES})
foreach(_target IN LISTS WOW64_I386_AUXILIARY_MODULES)
    _wow64_get_target_file("${_target}" _file)
    list(APPEND WOW64_I386_VALIDATION_FILES "${_file}")
endforeach()

# Catalog the i386 counterparts of the OS DLLs selected by add_cd_file.
# The nested build declares these exact outputs as byproducts of wow64_i386.
get_property(_wow64_catalog_targets GLOBAL PROPERTY CI_SYSTEM_TARGETS)
foreach(_target IN LISTS _wow64_catalog_targets)
    if(_target IN_LIST WOW64_I386_MODULES OR _target IN_LIST WOW64_I386_AUXILIARY_MODULES)
        _wow64_get_target_file("${_target}" _file)
        set_property(GLOBAL APPEND PROPERTY CI_SYSTEM_FILES "${_file}")
    endif()
endforeach()

set(WOW64_I386_ALIAS_FILES)
set(WOW64_I386_ALIAS_SOURCES)
set(WOW64_I386_ARCH_COMMAND_FILES)
foreach(_alias IN LISTS WOW64_I386_ALIASES)
    if(NOT _alias MATCHES "^([^=]+)=(.+)$")
        message(FATAL_ERROR "Invalid WoW64 alias '${_alias}'; expected target=filename")
    endif()
    set(_alias_target "${CMAKE_MATCH_1}")
    set(_alias_name "${CMAKE_MATCH_2}")
    if(NOT _alias_target IN_LIST WOW64_I386_TARGETS)
        message(FATAL_ERROR "WoW64 alias target '${_alias_target}' is not in the i386 target list")
    endif()
    _wow64_get_target_file("${_alias_target}" _alias_source)
    list(APPEND WOW64_I386_ALIAS_SOURCES "${_alias_source}")
    list(APPEND WOW64_I386_ALIAS_FILES "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-aliases/${_alias_name}")
    if(_alias_target IN_LIST WOW64_I386_ARCH_COMMAND_TARGETS)
        list(APPEND WOW64_I386_ARCH_COMMAND_FILES
            "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-aliases/${_alias_name}")
    endif()
endforeach()

get_filename_component(_wow64_toolchain "${CMAKE_TOOLCHAIN_FILE}" ABSOLUTE BASE_DIR "${LIBERNT_SOURCE_DIR}")
set(_wow64_i386_cmake_args
    -DARCH:STRING=i386
    -DOARCH:STRING=i686
    -DENABLE_WOW64:BOOL=OFF
    -DWOW64_I386_RUNTIME:BOOL=ON
    -DNVS:BOOL=ON
    -DCMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE}
    -DCMAKE_TOOLCHAIN_FILE:FILEPATH=${_wow64_toolchain}
    -DDBG:BOOL=${DBG}
    -DENABLE_CCACHE:BOOL=${ENABLE_CCACHE}
    -DBISON_EXECUTABLE:FILEPATH=${BISON_EXECUTABLE}
    -DFLEX_EXECUTABLE:FILEPATH=${FLEX_EXECUTABLE}
    -DHOST_TOOLS_DIR:PATH=${LIBERNT_BINARY_DIR}/host-tools/bin
    -DKD_DEBUGGER:STRING=NONE
    -DOPTIMIZE:STRING=${OPTIMIZE}
    -DPCH:BOOL=${PCH}
    -DLIBERNT_CLANG_LLVM_MINGW_ROOT:PATH=${LIBERNT_CLANG_LLVM_MINGW_ROOT}
    -DLIBERNT_TARGET_NT:STRING=${LIBERNT_TARGET_NT}
    -DLNTCONFIG_PROFILE:STRING=generic
    -DLNTCONFIG_SKIP_OVERRIDES:BOOL=ON
    -DSEPARATE_DBG:BOOL=${SEPARATE_DBG}
    -DUSE_DUMMY_PSEH:BOOL=${USE_DUMMY_PSEH}
    -DWITH_DEBUG_SYMBOLS:BOOL=${WITH_DEBUG_SYMBOLS}
    -DENABLE_ROSTESTS:BOOL=${ENABLE_ROSTESTS}
    -DENABLE_LNTWEB:BOOL=${ENABLE_LNTWEB}
    -DENABLE_APPSMOKE_TESTS:BOOL=${ENABLE_APPSMOKE_TESTS})

if(MSVC)
    list(APPEND _wow64_i386_cmake_args -DLTCG:BOOL=${LTCG})
endif()

if(WOW64_I386_DXILCONV_FILE)
    list(APPEND _wow64_i386_cmake_args -DENABLE_DXILCONV:BOOL=ON)
else()
    list(APPEND _wow64_i386_cmake_args -DENABLE_DXILCONV:BOOL=OFF)
endif()
list(APPEND _wow64_i386_cmake_args
    -DENABLE_MESA_LLVMPIPE:BOOL=${_wow_swcore_source}
    -DMESA_LLVMPIPE_FROM_SOURCE:BOOL=${_wow_swcore_source}
    -DMESA_GALLIUM_FROM_SOURCE:BOOL=${MESA_GALLIUM_FROM_SOURCE})
if(_wow_swcore_source)
    set(MESA_I386_LLVM_ROOT "" CACHE PATH "Prebuilt Windows i386 LLVM installation for WoW64")
    set(MESA_I386_LLVM_LICENSE_FILE "" CACHE FILEPATH "License for the i386 LLVM installation")
    list(APPEND _wow64_i386_cmake_args
        -DMESA_LLVM_ROOT:PATH=${MESA_I386_LLVM_ROOT}
        -DMESA_LLVM_LICENSE_FILE:FILEPATH=${MESA_I386_LLVM_LICENSE_FILE}
        -DMESA_DIRECTX_HEADERS_ROOT:PATH=${MESA_DIRECTX_HEADERS_ROOT})
endif()
if(WOW64_I386_MESA_FILE OR _wow_swcore_source)
    list(APPEND _wow64_i386_cmake_args
        -DMESA_BISON:FILEPATH=${MESA_BISON}
        -DMESA_FLEX:FILEPATH=${MESA_FLEX}
        -DMESA_PYTHON:FILEPATH=${MESA_PYTHON})
    if(MESA_GLSLANG_VALIDATOR)
        list(APPEND _wow64_i386_cmake_args
            -DMESA_GLSLANG_VALIDATOR:FILEPATH=${MESA_GLSLANG_VALIDATOR})
    endif()
endif()

# Reconfigure the i386 rules only when their configuration inputs change. Once
# generated, the nested Ninja graph tracks normal CMake/source dependencies.
string(JOIN "\n" _wow64_i386_configure_signature ${_wow64_i386_cmake_args})
set(_wow64_i386_signature_file "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-configure.txt")
set(_wow64_i386_configure_stamp "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-configure.stamp")
file(GENERATE OUTPUT "${_wow64_i386_signature_file}" CONTENT "${_wow64_i386_configure_signature}\n")

set(_wow64_i386_env)
if(MSVC)
    set(_wow64_i386_env_script "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-env.cmd")
    file(WRITE "${_wow64_i386_env_script}"
        "@set VSCMD_ARG_no_logo=1\n"
        "@call \"$ENV{VCINSTALLDIR}\\Auxiliary\\Build\\vcvarsall.bat\" /clean_env\n"
        "@call \"$ENV{VCINSTALLDIR}\\Auxiliary\\Build\\vcvarsall.bat\" $ENV{VSCMD_ARG_HOST_ARCH}_x86\n"
        "%*\n")
    set(_wow64_i386_env call "${_wow64_i386_env_script}")
endif()

set(_wow64_i386_runtime)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    find_program(NESTED_BUILD_PYTHON_EXECUTABLE NAMES python3 python REQUIRED)
    set(_wow64_i386_runtime COMMAND "${NESTED_BUILD_PYTHON_EXECUTABLE}"
        "${LIBERNT_SOURCE_DIR}/sdk/tools/cxx-runtime/build-cxx-runtime.py" --reactos-build "${WOW64_I386_BINARY_DIR}")
endif()

add_custom_command(
    OUTPUT "${_wow64_i386_configure_stamp}"
    COMMAND ${_wow64_i386_env} ${CMAKE_COMMAND} -S "${LIBERNT_SOURCE_DIR}" -B "${WOW64_I386_BINARY_DIR}" -G "${CMAKE_GENERATOR}" ${_wow64_i386_cmake_args}
    ${_wow64_i386_runtime}
    COMMAND ${CMAKE_COMMAND} -E touch "${_wow64_i386_configure_stamp}"
    BYPRODUCTS "${WOW64_I386_BINARY_DIR}/build.ninja"
    DEPENDS "${_wow64_i386_signature_file}"
    COMMENT "Configuring i386 rules for WoW64 targets"
    USES_TERMINAL
    VERBATIM)

add_custom_target(wow64_i386_configure DEPENDS "${_wow64_i386_configure_stamp}")
add_dependencies(wow64_i386_configure host-tools)

# One nested build produces every i386 file; the nested Ninja graph handles
# incrementality. Single modules can be rebuilt directly with
#   ninja -C <build>/_wow64_i386 <target>
list(LENGTH WOW64_I386_TARGETS _wow64_i386_target_count)
if(CMAKE_GENERATOR STREQUAL "Ninja")
    set(_wow64_i386_heal COMMAND ${CMAKE_MAKE_PROGRAM} -C "${WOW64_I386_BINARY_DIR}" -t recompact)
else()
    set(_wow64_i386_heal)
endif()

set(_wow64_i386_validate)
if(VALIDATE_COMPAT_BINARIES)
    set(_wow64_i386_validate_list "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-validate.txt")
    string(REPLACE ";" "\n" _wow64_i386_validate_text "${WOW64_I386_VALIDATION_FILES}")
    file(WRITE "${_wow64_i386_validate_list}" "${_wow64_i386_validate_text}\n")
    set(_wow64_i386_validate COMMAND ${CMAKE_COMMAND}
        "-DWOW64_VALIDATE_LIST=${_wow64_i386_validate_list}"
        -P "${LIBERNT_SOURCE_DIR}/sdk/cmake/wow64-validate.cmake")
endif()

include("${LIBERNT_SOURCE_DIR}/sdk/cmake/nested-build.cmake")

add_custom_target(wow64_i386 ALL
    ${_wow64_i386_heal}
    COMMAND ${_wow64_i386_env} ${LIBERNT_NESTED_BUILD} "${WOW64_I386_BINARY_DIR}" --target ${WOW64_I386_TARGETS}
    ${_wow64_i386_validate}
    BYPRODUCTS ${WOW64_I386_VALIDATION_FILES} ${_wow_swcore_outputs}
    COMMENT "Building ${_wow64_i386_target_count} i386 WoW64 targets"
    USES_TERMINAL
    VERBATIM)
add_dependencies(wow64_i386 wow64_i386_configure)

_wow64_get_target_file(w32time _wow64_w32time_file)
add_cd_file(TARGET wow64_i386 FILE ${WOW64_I386_FILES} ${_wow64_w32time_file} DESTINATION libernt/SysWOW64 FOR all)

_wow64_get_target_file(wbemprox _wow64_wbemprox_file)
_wow64_get_target_file(wbemdisp _wow64_wbemdisp_file)
_wow64_get_target_file(wmiutils _wow64_wmiutils_file)
_wow64_get_target_file(mofd _wow64_mofd_file)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_wbemprox_file} ${_wow64_wbemdisp_file} ${_wow64_wmiutils_file} ${_wow64_mofd_file} DESTINATION libernt/SysWOW64/wbem FOR all)

add_cd_file(FILE
    ${LIBERNT_SOURCE_DIR}/dll/win32/perfos/perfc009.dat
    ${LIBERNT_SOURCE_DIR}/dll/win32/perfos/perfh009.dat
    DESTINATION libernt/SysWOW64 FOR all)

_wow64_get_target_file(powershell _wow64_powershell_file)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_powershell_file} DESTINATION libernt/SysWOW64/WindowsPowerShell/v1.0 FOR all)

_wow64_get_target_file(iexplore _wow64_iexplore_file)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_iexplore_file} DESTINATION "Program Files (x86)/Internet Explorer" FOR all)

if(WOW64_I386_OPTIONAL_FILES)
    add_cd_file(TARGET wow64_i386 FILE ${WOW64_I386_OPTIONAL_FILES}
        DESTINATION libernt/SysWOW64 OPTIONAL FOR all)
endif()

_wow64_get_target_file(comctl32 _wow64_comctl32_file)
_wow64_get_target_file(comctl32_v6 _wow64_comctl32_v6_file)
_wow64_get_target_file(gdiplus _wow64_gdiplus_file)
_wow64_get_target_file(msvcm80 _wow64_msvcm80_file)
_wow64_get_target_file(msvcp80 _wow64_msvcp80_file)
_wow64_get_target_file(msvcr80 _wow64_msvcr80_file)
_wow64_get_target_file(msvcm90 _wow64_msvcm90_file)
_wow64_get_target_file(msvcp90 _wow64_msvcp90_file)
_wow64_get_target_file(msvcr90 _wow64_msvcr90_file)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_comctl32_file} DESTINATION libernt/winsxs/x86_microsoft.windows.common-controls_6595b64144ccf1df_5.82.2600.2982_none_deadbeef FOR all)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_comctl32_v6_file} DESTINATION libernt/winsxs/x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef FOR all)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_gdiplus_file} DESTINATION libernt/winsxs/x86_microsoft.windows.gdiplus_6595b64144ccf1df_1.1.7601.23038_none_deadbeef FOR all)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_gdiplus_file} DESTINATION libernt/winsxs/x86_microsoft.windows.gdiplus_6595b64144ccf1df_1.0.14393.0_none_deadbeef FOR all)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_msvcr80_file} ${_wow64_msvcp80_file} ${_wow64_msvcm80_file} DESTINATION libernt/winsxs/x86_microsoft.vc80.crt_1fc8b3b9a1e18e3b_8.0.50727.9680_none_deadbeef FOR all)
add_cd_file(TARGET wow64_i386 FILE ${_wow64_msvcr90_file} ${_wow64_msvcp90_file} ${_wow64_msvcm90_file} DESTINATION libernt/winsxs/x86_microsoft.vc90.crt_1fc8b3b9a1e18e3b_9.0.30729.6161_none_deadbeef FOR all)
add_cd_file(FILE
    ${LIBERNT_SOURCE_DIR}/dll/win32/comctl32/x86_microsoft.windows.common-controls_6595b64144ccf1df_5.82.2600.2982_none_deadbeef.manifest
    ${LIBERNT_SOURCE_DIR}/dll/win32/comctl32/x86_microsoft.windows.common-controls_6595b64144ccf1df_6.0.2600.2982_none_deadbeef.manifest
    ${LIBERNT_SOURCE_DIR}/dll/win32/gdiplus/x86_microsoft.windows.gdiplus_6595b64144ccf1df_1.1.7601.23038_none_deadbeef.manifest
    ${LIBERNT_SOURCE_DIR}/dll/win32/gdiplus/x86_microsoft.windows.gdiplus_6595b64144ccf1df_1.0.14393.0_none_deadbeef.manifest
    ${LIBERNT_SOURCE_DIR}/dll/win32/msvcr80/x86_microsoft.vc80.crt_1fc8b3b9a1e18e3b_8.0.50727.9680_none_deadbeef.manifest
    ${LIBERNT_SOURCE_DIR}/dll/win32/msvcr90/x86_microsoft.vc90.crt_1fc8b3b9a1e18e3b_9.0.30729.6161_none_deadbeef.manifest
    DESTINATION libernt/winsxs/manifests FOR all)

if(WOW64_I386_ALIAS_FILES)
    list(LENGTH WOW64_I386_ALIAS_FILES _wow64_alias_count)
    math(EXPR _wow64_alias_last "${_wow64_alias_count} - 1")
    foreach(_alias_index RANGE 0 ${_wow64_alias_last})
        list(GET WOW64_I386_ALIAS_SOURCES ${_alias_index} _alias_source)
        list(GET WOW64_I386_ALIAS_FILES ${_alias_index} _alias_file)
        add_custom_command(
            OUTPUT "${_alias_file}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${LIBERNT_BINARY_DIR}/CMakeFiles/wow64-i386-aliases"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_alias_source}" "${_alias_file}"
            DEPENDS wow64_i386 "${_alias_source}"
            COMMENT "Creating WoW64 alias ${_alias_file}"
            VERBATIM)
    endforeach()
    add_custom_target(wow64_i386_aliases DEPENDS ${WOW64_I386_ALIAS_FILES})
    add_cd_file(TARGET wow64_i386_aliases FILE ${WOW64_I386_ALIAS_FILES} DESTINATION libernt/SysWOW64 FOR all)
    # Native cmd.exe searches System32, not SysWOW64.  The qualified names
    # make it safe to expose these genuine i386 images on the native PATH.
    add_cd_file(TARGET wow64_i386_aliases FILE ${WOW64_I386_ARCH_COMMAND_FILES} DESTINATION libernt/system32 FOR all)
endif()

message(STATUS "WoW64: double-building ${_wow64_i386_target_count} i386 targets into SysWOW64")
