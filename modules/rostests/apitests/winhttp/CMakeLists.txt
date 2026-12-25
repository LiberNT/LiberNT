
add_executable(winhttp_apitest AutologonPolicy.c ConnectionHeaders.c GzipChunkedReuse.c LongHeader.c SecureFailure.c WinHttpOpen.c testlist.c)
target_link_libraries(winhttp_apitest wine)
set_module_type(winhttp_apitest win32cui)
add_delay_importlibs(winhttp_apitest winhttp ws2_32)
add_importlibs(winhttp_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET winhttp_apitest)
