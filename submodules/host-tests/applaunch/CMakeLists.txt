# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Application disk launcher host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract(${CMAKE_CURRENT_BINARY_DIR}/applaunch_startopt_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/system/applaunch/applaunch.c
    FUNCTIONS HasStartOption IsAppDriveType)
add_executable(applaunch_startopt t_startopt.c ${CMAKE_CURRENT_BINARY_DIR}/applaunch_startopt_code.h)
target_compile_options(applaunch_startopt PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(applaunch_startopt PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME applaunch.startopt COMMAND applaunch_startopt)
