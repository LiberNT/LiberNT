# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise Windows ARM AES dispatch with production AES code
# COPYRIGHT:   Copyright 2026 LiberNT contributors

set(MBEDTLS ${LIBERNT_HOST_SOURCE_ROOT}/dll/3rdparty/mbedtls)
host_c_test(NAME mbedtls.aes_dispatch SOURCE aes-dispatch.c SOURCES ${MBEDTLS}/aes.c ${MBEDTLS}/platform_util.c
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${MBEDTLS} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs
    DEFINES MBEDTLS_CONFIG_FILE="aes-test-config.h" OPTIONS -U__linux__ TIMEOUT 10)
