# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Security support provider host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME secur32.schannel_threads SOURCE t_schannel_threads.c COMPONENT secur32 LIBS pthread
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/psa ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/mbedtls)
