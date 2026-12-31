# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the image signature tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(CI_MBEDTLS_SOURCE
    asn1parse.c asn1write.c bignum.c bignum_core.c constant_time.c md.c oid.c pk.c pk_wrap.c pkparse.c
    platform_util.c rsa.c rsa_alt_helpers.c sha1.c sha256.c sha512.c x509.c x509_crt.c)
list(TRANSFORM CI_MBEDTLS_SOURCE PREPEND "${LIBERNT_HOST_SOURCE_ROOT}/dll/3rdparty/mbedtls/")

add_library(ci_mbedtls OBJECT ${CI_MBEDTLS_SOURCE})
target_include_directories(ci_mbedtls PUBLIC
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/ci
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs)
target_compile_definitions(ci_mbedtls PUBLIC MBEDTLS_CONFIG_FILE="ci_config.h" PRIVATE MBEDTLS_TEST_SW_INET_PTON)

add_executable(ci_timestamp_chain t_timestamp_chain.c)
target_link_libraries(ci_timestamp_chain PRIVATE ci_mbedtls)
target_compile_definitions(ci_timestamp_chain PRIVATE CI_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(ci_timestamp_chain PRIVATE -Wall -Wno-unused-function)
add_test(NAME ci.timestamp_chain COMMAND ci_timestamp_chain)
set_tests_properties(ci.timestamp_chain PROPERTIES TIMEOUT 10)
