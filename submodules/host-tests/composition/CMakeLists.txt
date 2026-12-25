# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Window surface host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

enable_language(CXX)

host_c_test(NAME composition.shared_buffer SOURCE t_shared_buffer.c COMPONENT win32k
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${REACTOS_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.gdi_blt_via_gdi SOURCE t_gdi_blt_via_gdi.c COMPONENT win32k
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${REACTOS_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.foreign_surface SOURCE t_foreign_surface.cpp COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/base/system/dwm/dxsurface.c ${REACTOS_HOST_SOURCE_ROOT}/base/system/dwm/gpucomp.c)

add_executable(composition_remote_refresh composition_remote_refresh.c)
target_include_directories(composition_remote_refresh PRIVATE "${REACTOS_HOST_SOURCE_ROOT}/base/system/dwm")
target_compile_options(composition_remote_refresh PRIVATE -Wall -Wextra -Werror)
add_test(NAME composition.remote_refresh COMMAND composition_remote_refresh)
