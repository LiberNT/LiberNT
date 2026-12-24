# PROJECT:     LiberNT Build System
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Remote Desktop client and its connection dialog on the FreeRDP Windows client
# COPYRIGHT:   Copyright 2026 LiberNT

if(RDPSERVER_FROM_SOURCE)
    set(_rdpclient_resources "${REACTOS_SOURCE_DIR}/submodules/freerdp/client/Windows/resource")
    set(_rdpclient_freerdp_license "${REACTOS_SOURCE_DIR}/submodules/freerdp/LICENSE")
    set(_rdpclient_openssl_license "${REACTOS_SOURCE_DIR}/submodules/openssl/LICENSE.txt")
else()
    include(${REACTOS_SOURCE_DIR}/submodules/rdpserver-payload.cmake)
    if(NOT RDPSERVER_PAYLOAD_ROOT)
        return()
    endif()
    set(_rdpclient_resources "${RDPSERVER_PAYLOAD_ROOT}/resources")
    set(_rdpclient_freerdp_license "${RDPSERVER_PAYLOAD_ROOT}/licenses/FreeRDP-LICENSE")
    set(_rdpclient_openssl_license "${RDPSERVER_PAYLOAD_ROOT}/licenses/OpenSSL-LICENSE")
endif()

file(GLOB _rdpclient_rc_deps lang/*.rc ${_rdpclient_resources}/*.*)
add_rc_deps(rdpclient.rc ${_rdpclient_rc_deps} ${CMAKE_CURRENT_SOURCE_DIR}/res/rdpclient.ico
    ${REACTOS_SOURCE_DIR}/base/applications/systemsettings/res/OpenH264License.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/rdpclient.exe.manifest)
add_executable(rdpclient
    certificate.c
    client.c
    dialog.c
    disconnect.c
    glyph.cpp
    main.c
    publisher.c
    signature.c
    store.c
    warning.c
    ${REACTOS_SOURCE_DIR}/base/services/rdpserver/openh264.c
    rdpclient.rc)
target_include_directories(rdpclient PRIVATE ${_rdpclient_resources} ${REACTOS_SOURCE_DIR}/base/services/rdpserver
    ${REACTOS_SOURCE_DIR}/base/applications/systemsettings/res)
target_compile_definitions(rdpclient PRIVATE __STDC_NO_THREADS__=1 UNICODE _UNICODE)
set_property(TARGET rdpclient PROPERTY CXX_STANDARD 17)
set_property(TARGET rdpclient PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT MSVC)
    set_source_files_properties(certificate.c client.c dialog.c disconnect.c main.c publisher.c signature.c store.c
        warning.c ${REACTOS_SOURCE_DIR}/base/services/rdpserver/openh264.c PROPERTIES COMPILE_OPTIONS -std=gnu11)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(rdpclient PRIVATE -fno-autolink)
endif()
target_link_libraries(rdpclient wfreerdp freerdp-client freerdp winpr libssl libcrypto bzip2 shellframe cppstl cpprt uuid oldnames)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(rdpclient libgcc_eh)
endif()
set_module_type(rdpclient win32cui)
add_importlibs(rdpclient advapi32 bcrypt comctl32 comdlg32 credui crypt32 cryptui dbghelp dwmapi gdi32 gdiplus imm32 msimg32 ncrypt ole32 rpcrt4 shell32 shlwapi user32 uxtheme winhttp winmm ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET rdpclient DESTINATION reactos/system32 FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/rdcl.cmd DESTINATION reactos/system32 FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/mstsc.cmd DESTINATION reactos/system32 FOR all)
add_cd_file(FILE ${_rdpclient_freerdp_license} DESTINATION reactos/3rdParty NAME_ON_CD FreeRDP-LICENSE.txt FOR all)
add_cd_file(FILE ${_rdpclient_openssl_license} DESTINATION reactos/3rdParty NAME_ON_CD OpenSSL-LICENSE.txt FOR all)
add_registry_inf(rdpclient_reg.inf)
