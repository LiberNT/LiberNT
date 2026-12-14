# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Window surface host regression tests
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME composition.shared_buffer SOURCE t_shared_buffer.c COMPONENT win32k
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${REACTOS_BINARY_DIR}/sdk/include/dxsdk)
