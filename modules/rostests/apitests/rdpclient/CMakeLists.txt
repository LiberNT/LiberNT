if(NOT RDPSERVER_FROM_SOURCE)
    include(${REACTOS_SOURCE_DIR}/submodules/rdpserver-payload.cmake)
    if(NOT RDPSERVER_PAYLOAD_ROOT)
        return()
    endif()
endif()

file(GLOB _rdpclient_apitest_rc_deps ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/lang/*.rc)
add_rc_deps(rdpclient_apitest.rc ${_rdpclient_apitest_rc_deps} ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/rdpclient.exe.manifest)
add_executable(rdpclient_apitest banner.c ClientCertificate.c ClientChannels.c ClientCommandLine.c ClientDefaults.c ClientDevices.c
    ClientDisconnect.c ClientDriveFile.c ClientFile.c ClientH264.c ClientPublisher.c ClientSession.c ClientSignature.c
    ClientWarning.c testlist.c
    rdpclient_apitest.rc
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/certificate.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/client.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/dialog.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/disconnect.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/glyph.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/publisher.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/signature.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/store.c
    ${REACTOS_SOURCE_DIR}/base/applications/rdpclient/warning.c
    ${REACTOS_SOURCE_DIR}/base/services/rdpserver/openh264.c)
target_include_directories(rdpclient_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/rdpclient ${REACTOS_SOURCE_DIR}/base/services/rdpserver
    ${REACTOS_SOURCE_DIR}/submodules/freerdp/channels/drive/client)
target_compile_definitions(rdpclient_apitest PRIVATE __STDC_NO_THREADS__=1)
if(NOT MSVC)
    target_compile_options(rdpclient_apitest PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11>)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(rdpclient_apitest PRIVATE -fno-autolink)
endif()
set_property(TARGET rdpclient_apitest PROPERTY CXX_STANDARD 17)
set_property(TARGET rdpclient_apitest PROPERTY CXX_STANDARD_REQUIRED ON)
target_link_libraries(rdpclient_apitest wine wfreerdp freerdp-client freerdp winpr libssl libcrypto bzip2 shellframe cppstl cpprt uuid
    oldnames)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(rdpclient_apitest libgcc_eh)
endif()
set_module_type(rdpclient_apitest win32cui)
add_importlibs(rdpclient_apitest advapi32 bcrypt comctl32 comdlg32 credui crypt32 cryptui dbghelp dwmapi gdi32 gdiplus imm32 msimg32 ncrypt ole32 oleaut32 rpcrt4 shell32 shlwapi user32 uxtheme winhttp winmm ws2_32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET rdpclient_apitest)
