# PROJECT:     LiberNT host-native tests
# FILE:        submodules/host-tests/tftpd/CMakeLists.txt
# PURPOSE:     TFTP daemon HOME configuration parser regression test
#
# SPDX-FileCopyrightText: 2026 xor2003
# SPDX-License-Identifier: GPL-2.0-or-later

enable_language(CXX)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(TFTPD_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/services/tftpd/tftpd.cpp)
set(TFTPD_TEMPLATE ${CMAKE_CURRENT_SOURCE_DIR}/t_home_config.cpp.in)
set(TFTPD_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/t_home_config.cpp)

add_custom_command(
    OUTPUT ${TFTPD_GENERATED}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/extract_home_test.py
            --source ${TFTPD_SOURCE}
            --template ${TFTPD_TEMPLATE}
            --output ${TFTPD_GENERATED}
    DEPENDS ${TFTPD_SOURCE} ${TFTPD_TEMPLATE} ${CMAKE_CURRENT_SOURCE_DIR}/extract_home_test.py
    VERBATIM)
add_custom_target(tftpd_home_config_source DEPENDS ${TFTPD_GENERATED})

add_executable(tftpd_home_config ${TFTPD_GENERATED})
add_dependencies(tftpd_home_config tftpd_home_config_source)
target_include_directories(tftpd_home_config PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(tftpd_home_config PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-std=c++17;-Wall;-Wextra>)
add_test(NAME tftpd.home_config COMMAND tftpd_home_config)
