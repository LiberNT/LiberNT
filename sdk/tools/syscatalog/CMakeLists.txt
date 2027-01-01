
set(MBEDTLS_DIR ${LIBERNT_SOURCE_DIR}/dll/3rdparty/mbedtls)
add_host_tool(syscatalog
    syscatalog.c
    ${MBEDTLS_DIR}/aes.c
    ${MBEDTLS_DIR}/asn1parse.c
    ${MBEDTLS_DIR}/asn1write.c
    ${MBEDTLS_DIR}/bignum.c
    ${MBEDTLS_DIR}/bignum_core.c
    ${MBEDTLS_DIR}/constant_time.c
    ${MBEDTLS_DIR}/ctr_drbg.c
    ${MBEDTLS_DIR}/entropy.c
    ${MBEDTLS_DIR}/entropy_poll.c
    ${MBEDTLS_DIR}/md.c
    ${MBEDTLS_DIR}/oid.c
    ${MBEDTLS_DIR}/platform_util.c
    ${MBEDTLS_DIR}/rsa.c
    ${MBEDTLS_DIR}/rsa_alt_helpers.c
    ${MBEDTLS_DIR}/sha1.c
    ${MBEDTLS_DIR}/sha256.c)
target_include_directories(syscatalog PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${MBEDTLS_DIR} ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs)
target_compile_definitions(syscatalog PRIVATE MBEDTLS_CONFIG_FILE="syscatalog_config.h")
if(NOT MSVC)
    target_compile_options(syscatalog PRIVATE -O2)
endif()
if(WIN32)
    target_link_libraries(syscatalog PRIVATE bcrypt)
endif()
