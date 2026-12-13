# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise Windows ARM AES dispatch with production AES code
# COPYRIGHT:   Copyright 2026 LiberNT contributors

add_executable(mbedtls_aes_dispatch
    aes-dispatch.c
    ${REACTOS_HOST_SOURCE_ROOT}/dll/3rdparty/mbedtls/aes.c
    ${REACTOS_HOST_SOURCE_ROOT}/dll/3rdparty/mbedtls/platform_util.c)
target_include_directories(mbedtls_aes_dispatch PRIVATE
    include
    ${REACTOS_HOST_SOURCE_ROOT}/dll/3rdparty/mbedtls
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/libs)
target_compile_definitions(mbedtls_aes_dispatch PRIVATE
    _WIN32 MBEDTLS_CONFIG_FILE="aes-test-config.h")
target_compile_options(mbedtls_aes_dispatch PRIVATE
    -U__linux__ -Wall -Wextra -Werror)
target_compile_features(mbedtls_aes_dispatch PRIVATE c_std_11)
add_test(NAME mbedtls.aes_dispatch COMMAND mbedtls_aes_dispatch)
set_tests_properties(mbedtls.aes_dispatch PROPERTIES TIMEOUT 10)
