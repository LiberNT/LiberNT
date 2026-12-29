# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Console host input host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/win32_input.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/system/conhost/conhost.c
    FUNCTIONS parse_win32_input)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/win32_input_limit.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/system/conhost/conhost.h
    BLOCKS "#define WIN32_INPUT_MAX_LENGTH" "#define WIN32_INPUT_MAX_LENGTH")
host_c_test(NAME conhost.win32_input SOURCE t_win32_input.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/win32_input.h ${CMAKE_CURRENT_BINARY_DIR}/win32_input_limit.h)
