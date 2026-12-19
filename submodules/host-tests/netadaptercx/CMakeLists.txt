# PROJECT:     LiberNT host-native tests
# FILE:        submodules/host-tests/netadaptercx/CMakeLists.txt
# PURPOSE:     NetAdapterCx host-native regression tests
#
# SPDX-FileCopyrightText: 2026 LiberNT
# SPDX-License-Identifier: GPL-3.0-only

enable_language(CXX)
add_executable(netadaptercx_snap_layout
    t_snap_layout.cpp
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/netadaptercx/netcx/translator/framelayout/layer2layout.cpp)
target_include_directories(netadaptercx_snap_layout PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/shim
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk/netcx/shared/1.0
    ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(netadaptercx_snap_layout PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-std=c++17;-Wall;-Wextra;-Wno-unknown-pragmas>)
add_test(NAME netadaptercx.snap_layout COMMAND netadaptercx_snap_layout)
