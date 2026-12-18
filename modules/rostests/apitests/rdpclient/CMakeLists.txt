if(NOT RDPSERVER_FROM_SOURCE)
    include(${REACTOS_SOURCE_DIR}/submodules/rdpserver-payload.cmake)
    if(NOT RDPSERVER_PAYLOAD_ROOT)
        return()
    endif()
endif()

add_executable(rdpclient_apitest ClientChannels.c ClientCommandLine.c ClientDefaults.c ClientDevices.c ClientFile.c
    ClientH264.c ClientSession.c testlist.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/client.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/store.c
    ${REACTOS_SOURCE_DIR}/base/services/rdpserver/openh264.c)
target_include_directories(rdpclient_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/rdpclient ${REACTOS_SOURCE_DIR}/base/services/rdpserver)
target_compile_definitions(rdpclient_apitest PRIVATE __STDC_NO_THREADS__=1)
if(NOT MSVC)
    target_compile_options(rdpclient_apitest PRIVATE -std=gnu11)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(rdpclient_apitest PRIVATE -fno-autolink)
endif()
target_link_libraries(rdpclient_apitest wine wfreerdp freerdp-client freerdp winpr libssl libcrypto bzip2 uuid oldnames)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(rdpclient_apitest libgcc_eh)
endif()
set_module_type(rdpclient_apitest win32cui)
add_importlibs(rdpclient_apitest advapi32 bcrypt comctl32 comdlg32 credui crypt32 dbghelp dwmapi gdi32 gdiplus imm32 msimg32 ncrypt ole32 rpcrt4 shell32 shlwapi user32 uxtheme winhttp winmm ws2_32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET rdpclient_apitest)
