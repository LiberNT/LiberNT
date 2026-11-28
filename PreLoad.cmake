
# small trick to get the real source directory at this stage
STRING(REPLACE "/PreLoad.cmake" "" REACTOS_HOME_DIR ${CMAKE_CURRENT_LIST_FILE})

#message("/PreLoad.cmake ... ${REACTOS_HOME_DIR}")

SET(CMAKE_MODULE_PATH "${REACTOS_HOME_DIR}/sdk/cmake" CACHE INTERNAL "")

#message("CMAKE_MODULE_PATH = ${CMAKE_MODULE_PATH}")

# lntconfig (menuconfig): apply the options owned by this output tree. Keeping
# the generated fragment below CMAKE_BINARY_DIR prevents one target's menu
# selections from leaking into another target or a managed nested build. The
# regular cache sets are not FORCEd, so explicit -D arguments still win.
if(NOT EXISTS "${CMAKE_BINARY_DIR}/.lntconfig" AND IS_DIRECTORY "${CMAKE_BINARY_DIR}/.rosconfig")
    file(RENAME "${CMAKE_BINARY_DIR}/.rosconfig" "${CMAKE_BINARY_DIR}/.lntconfig")
    if(EXISTS "${CMAKE_BINARY_DIR}/.lntconfig/overrides.cmake")
        file(READ "${CMAKE_BINARY_DIR}/.lntconfig/overrides.cmake" _lntconfig_text)
        string(REPLACE "ROSCONFIG_" "LNTCONFIG_" _lntconfig_text "${_lntconfig_text}")
        file(WRITE "${CMAKE_BINARY_DIR}/.lntconfig/overrides.cmake" "${_lntconfig_text}")
        unset(_lntconfig_text)
    endif()
    get_cmake_property(_lntconfig_vars CACHE_VARIABLES)
    foreach(_lntconfig_var IN LISTS _lntconfig_vars)
        if(_lntconfig_var MATCHES "^ROSCONFIG_")
            unset(${_lntconfig_var} CACHE)
        endif()
    endforeach()
    unset(_lntconfig_vars)
    message(STATUS "lntconfig: moved this output tree's .rosconfig to .lntconfig")
endif()

set(_lntconfig_overrides "${CMAKE_BINARY_DIR}/.lntconfig/overrides.cmake")
if(NOT LNTCONFIG_SKIP_OVERRIDES AND EXISTS "${_lntconfig_overrides}")
    include("${_lntconfig_overrides}")
endif()
unset(_lntconfig_overrides)

include("${REACTOS_HOME_DIR}/sdk/cmake/lntconfig/profiles/apply.cmake")
