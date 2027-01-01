# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Window surface host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

enable_language(CXX)

host_c_test(NAME composition.shared_buffer SOURCE t_shared_buffer.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.display_change_picture SOURCE t_display_change_picture.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.display_change_loss SOURCE t_display_change_loss.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.display_change_redraw SOURCE t_display_change_redraw.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.display_change_read SOURCE t_display_change_read.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.paint_publication SOURCE t_paint_publication.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.gdi_blt_via_gdi SOURCE t_gdi_blt_via_gdi.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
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
host_c_test(NAME composition.flip_observer SOURCE t_flip_observer.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME composition.screen_copy_owner SOURCE t_screen_copy_owner.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk
                     ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/drivers/displays/cdd
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/drivers/displays/cdd/present.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/drivers/displays/cdd/escape.c)
