# SPDX-License-Identifier: GPL-3.0-or-later

find_package(ZLIB REQUIRED)
set(pclm_dir "${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/printing/monitors/pclm")
add_executable(pclm_edge t_edge.c "${pclm_dir}/pclm.c")
target_compile_features(pclm_edge PRIVATE c_std_99)
target_include_directories(pclm_edge PRIVATE "${pclm_dir}")
target_link_libraries(pclm_edge PRIVATE ZLIB::ZLIB)
add_test(NAME printing.pclm_edge COMMAND pclm_edge)
