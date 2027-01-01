# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Reset the nested build when the selected compiler changes
# COPYRIGHT:   Copyright 2026 LiberNT

set(Reset OFF)
if(EXISTS "${BUILD_DIR}/CMakeCache.txt")
    file(STRINGS "${BUILD_DIR}/CMakeCache.txt" CacheLines REGEX "^CMAKE_(C|CXX)_COMPILER:")
    foreach(Line IN LISTS CacheLines)
        if(Line MATCHES "^CMAKE_C_COMPILER:[^=]*=(.*)$")
            if(NOT "${CMAKE_MATCH_1}" STREQUAL "${C_COMPILER}")
                set(Reset ON)
            endif()
        elseif(Line MATCHES "^CMAKE_CXX_COMPILER:[^=]*=(.*)$")
            if(NOT "${CMAKE_MATCH_1}" STREQUAL "${CXX_COMPILER}")
                set(Reset ON)
            endif()
        endif()
    endforeach()
endif()

if(Reset)
    file(REMOVE "${BUILD_DIR}/CMakeCache.txt")
    file(REMOVE_RECURSE "${BUILD_DIR}/CMakeFiles")
endif()
