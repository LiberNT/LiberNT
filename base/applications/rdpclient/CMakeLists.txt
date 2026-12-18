# PROJECT:     LiberNT Build System
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Remote Desktop client on the FreeRDP Windows client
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

add_executable(rdpclient
    main.c
    client.c
    ${REACTOS_SOURCE_DIR}/base/services/rdpserver/openh264.c
    ${_rdpclient_resources}/wfreerdp.rc)
target_include_directories(rdpclient PRIVATE ${_rdpclient_resources} ${REACTOS_SOURCE_DIR}/base/services/rdpserver)
target_compile_definitions(rdpclient PRIVATE __STDC_NO_THREADS__=1)
if(NOT MSVC)
    target_compile_options(rdpclient PRIVATE -std=gnu11)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(rdpclient PRIVATE -fno-autolink)
endif()
target_link_libraries(rdpclient wfreerdp freerdp-client freerdp winpr libssl libcrypto bzip2 uuid oldnames)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(rdpclient libgcc_eh)
endif()
set_module_type(rdpclient win32cui)
add_importlibs(rdpclient advapi32 bcrypt credui crypt32 dbghelp gdi32 msimg32 ncrypt ole32 rpcrt4 shell32 shlwapi user32 winhttp winmm ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET rdpclient DESTINATION reactos/system32 FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/rdcl.cmd DESTINATION reactos/system32 FOR all)
add_cd_file(FILE ${_rdpclient_freerdp_license} DESTINATION reactos/3rdParty NAME_ON_CD FreeRDP-LICENSE.txt FOR all)
add_cd_file(FILE ${_rdpclient_openssl_license} DESTINATION reactos/3rdParty NAME_ON_CD OpenSSL-LICENSE.txt FOR all)
add_registry_inf(rdpclient_reg.inf)
