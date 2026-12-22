# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the registry lazy flush fixtures
# COPYRIGHT:   Copyright 2026 LiberNT

set(flusher "${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmflusher.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${flusher}")
file(READ "${flusher}" source)
string(FIND "${source}" "/* GLOBALS" start)
if(start LESS 0)
    message(FATAL_ERROR "Cannot find the flusher globals in ${flusher}")
endif()
string(SUBSTRING "${source}" ${start} -1 implementation)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cmflusher.inc" "${implementation}")

file(GLOB fixtures CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/t_*.c")
foreach(fixture IN LISTS fixtures)
    get_filename_component(name "${fixture}" NAME_WE)
    string(REGEX REPLACE "^t_" "" name "${name}")
    add_executable(cmflusher_${name} "${fixture}")
    target_compile_features(cmflusher_${name} PRIVATE c_std_11)
    target_include_directories(cmflusher_${name} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME cmflusher.${name} COMMAND cmflusher_${name})
endforeach()
