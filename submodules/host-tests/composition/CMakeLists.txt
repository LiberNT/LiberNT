# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Window surface host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

enable_language(CXX)

host_c_test(NAME composition.foreign_surface SOURCE t_foreign_surface.cpp COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/dxsurface.c ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/gpucomp.c)
host_c_test(NAME composition.late_read_frame SOURCE t_late_read_frame.c COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ LIBS m)
host_c_test(NAME composition.start_size SOURCE t_start_size.c COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ LIBS m)
host_c_test(NAME composition.output_chain SOURCE t_output_chain.cpp COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/dxsurface.c ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/gpucomp.c)
host_c_test(NAME composition.unchanged_output SOURCE t_unchanged_output.cpp COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/dxsurface.c ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/gpucomp.c)
host_c_test(NAME composition.turned_output SOURCE t_turned_output.cpp COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ _Thread_local=__thread
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/dxsurface.c ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm/gpucomp.c)
host_c_test(NAME composition.scanout_frames SOURCE t_scanout_frames.c COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_)
host_c_test(NAME composition.view_prune SOURCE t_view_prune.c COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ LIBS m)
host_c_test(NAME composition.moved_area SOURCE t_moved_area.c COMPONENT dwmcore)
host_c_test(NAME composition.window_shape SOURCE t_window_shape.c COMPONENT dwmcore DEFINES _WINSOCKAPI_ _WINSOCK2API_ LIBS m)
if(TARGET composition_window_shape)
    target_compile_options(composition_window_shape PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(composition_window_shape PRIVATE LINKER:--gc-sections)
endif()
