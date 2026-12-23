set(LNTCONFIG_PROFILE_PACKAGES)

set(_lntconfig_profile_arch "")
if(DEFINED ARCH AND NOT ARCH STREQUAL "")
    string(TOLOWER "${ARCH}" _lntconfig_profile_arch)
endif()

if((NOT DEFINED LNTCONFIG_PROFILE OR LNTCONFIG_PROFILE STREQUAL "") AND NOT _lntconfig_profile_arch STREQUAL "")
    set(LNTCONFIG_PROFILE "generic")
endif()

if(_lntconfig_profile_arch STREQUAL "arm64" AND LNTCONFIG_PROFILE MATCHES "^rpi[35]$")
    set(LNTCONFIG_PROFILE "profile_raspberry" CACHE STRING "Target profile" FORCE)
endif()
if(_lntconfig_profile_arch STREQUAL "amd64" AND LNTCONFIG_PROFILE STREQUAL "lattepandamu")
    set(LNTCONFIG_PROFILE "generic" CACHE STRING "Target profile" FORCE)
endif()

if(_lntconfig_profile_arch STREQUAL "riscv64" AND LNTCONFIG_PROFILE STREQUAL "profile_orangepi_rv2")
    set(LNTCONFIG_PROFILE "profile_spacemit_k1" CACHE STRING "Target profile" FORCE)
endif()

if(DEFINED LNTCONFIG_PROFILE AND NOT LNTCONFIG_PROFILE STREQUAL "")
    if(_lntconfig_profile_arch STREQUAL "")
        message(FATAL_ERROR "LNTCONFIG_PROFILE requires ARCH to be selected")
    endif()

    if(NOT LNTCONFIG_PROFILE MATCHES "^[A-Za-z0-9][A-Za-z0-9_-]*$")
        message(FATAL_ERROR "Invalid lntconfig profile name: ${LNTCONFIG_PROFILE}")
    endif()

    set(_lntconfig_profile_file
        "${CMAKE_CURRENT_LIST_DIR}/${_lntconfig_profile_arch}/${LNTCONFIG_PROFILE}.cmake")
    if(NOT EXISTS "${_lntconfig_profile_file}")
        message(FATAL_ERROR
            "Unknown lntconfig profile '${LNTCONFIG_PROFILE}' for ${_lntconfig_profile_arch}")
    endif()

    set(LNTCONFIG_PROFILE_CONFIGS)
    include("${_lntconfig_profile_file}")

    foreach(_lntconfig_profile_config IN LISTS LNTCONFIG_PROFILE_CONFIGS)
        if(NOT _lntconfig_profile_config MATCHES
           "^([A-Za-z_][A-Za-z0-9_]*):(BOOL|STRING|PATH|FILEPATH)=(.*)$")
            message(FATAL_ERROR
                "Invalid config '${_lntconfig_profile_config}' in ${_lntconfig_profile_file}")
        endif()
        set(_lntconfig_config_name "${CMAKE_MATCH_1}")
        set(_lntconfig_config_type "${CMAKE_MATCH_2}")
        set(_lntconfig_config_value "${CMAKE_MATCH_3}")
        set(${_lntconfig_config_name} "${_lntconfig_config_value}"
            CACHE ${_lntconfig_config_type}
            "Selected by the ${LNTCONFIG_PROFILE} lntconfig profile" FORCE)
    endforeach()
endif()

function(lntconfig_validate_profile_packages)
    foreach(_lntconfig_profile_package IN LISTS LNTCONFIG_PROFILE_PACKAGES)
        if(NOT _lntconfig_profile_package MATCHES "^[A-Za-z0-9_.+-]+$")
            message(FATAL_ERROR
                "Invalid package name '${_lntconfig_profile_package}' in lntconfig profile")
        endif()
        if(NOT TARGET "${_lntconfig_profile_package}")
            message(FATAL_ERROR
                "Lntconfig profile package '${_lntconfig_profile_package}' was not built")
        endif()
    endforeach()
endfunction()
