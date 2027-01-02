
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/mbedtls)

add_executable(winhttp_apitest AuthChallenge.c AuthenticatedConnection.c AutologonPolicy.c CertificateErrors.c ConnectionHeaders.c ConnectionPolicy.c FailedResponse.c GzipChunkedReuse.c HeaderGrowth.c Headers.c LongHeader.c ProxyScriptHost.c RawHeaders.c ReadData.c RedirectPath.c Renegotiation.c SecureFailure.c TimeFromSystemTime.c WinHttpOpen.c testlist.c)
target_link_libraries(winhttp_apitest wine mbedtls)
set_module_type(winhttp_apitest win32cui)
add_delay_importlibs(winhttp_apitest winhttp ws2_32 secur32 crypt32)
add_importlibs(winhttp_apitest bcrypt msvcrt kernel32 ntdll)
add_rostests_file(TARGET winhttp_apitest)
