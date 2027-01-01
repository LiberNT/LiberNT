# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Window redirection host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME redirection.frame_reissue SOURCE t_frame_reissue.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME redirection.update_area SOURCE t_update_area.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME redirection.read_wait SOURCE t_read_wait.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME redirection.print_wait SOURCE t_print_wait.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
host_c_test(NAME redirection.present_damage SOURCE t_present_damage.c COMPONENT win32k
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk)
