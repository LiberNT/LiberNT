# PROJECT:     LiberNT RDP console server
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build the RDP console server against FreeRDP and OpenSSL
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

if(RDPSERVER_FROM_SOURCE)
    set(_rdpserver_freerdp_license "${REACTOS_SOURCE_DIR}/submodules/freerdp/LICENSE")
    set(_rdpserver_openssl_license "${REACTOS_SOURCE_DIR}/submodules/openssl/LICENSE.txt")
else()
    include(${REACTOS_SOURCE_DIR}/submodules/rdpserver-payload.cmake)
    if(NOT RDPSERVER_PAYLOAD_ROOT)
        return()
    endif()
    set(_rdpserver_freerdp_license "${RDPSERVER_PAYLOAD_ROOT}/licenses/FreeRDP-LICENSE")
    set(_rdpserver_openssl_license "${RDPSERVER_PAYLOAD_ROOT}/licenses/OpenSSL-LICENSE")
endif()

add_executable(rdpserver rdpserver.c agent.c broker.c desktop.c transfer.c transferfs.c gfx.c clearenc.c framemove.c experience.c videodetect.c openh264.c secret.c tilekey.c gfxcaps.c sessionstate.c)
target_include_directories(rdpserver PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/libernt/subsys)
target_compile_definitions(rdpserver PRIVATE __STDC_NO_THREADS__=1)
if(NOT MSVC)
    target_compile_options(rdpserver PRIVATE -std=gnu11)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(rdpserver PRIVATE -fno-autolink)
    if(NOT MSVC AND ARCH STREQUAL "amd64" AND CMAKE_BUILD_TYPE STREQUAL "Debug" AND OPTIMIZE STREQUAL "0")
        set_property(SOURCE tilekey.c APPEND PROPERTY COMPILE_OPTIONS -O2)
    endif()
endif()
target_link_libraries(rdpserver freerdp-server freerdp winpr libssl libcrypto uuid oldnames smlib bzip2)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(rdpserver libgcc_eh)
endif()
set_module_type(rdpserver win32cui)
add_importlibs(rdpserver advapi32 bcrypt cfgmgr32 iphlpapi crypt32 dbghelp gdi32 ncrypt ole32 rpcrt4 secur32 shell32 shlwapi user32 winhttp winmm ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET rdpserver DESTINATION reactos/system32/rdpserver FOR all)
add_cd_file(FILE ${_rdpserver_freerdp_license} DESTINATION reactos/system32/rdpserver/licenses NAME_ON_CD FreeRDP-LICENSE FOR all)
add_cd_file(FILE ${_rdpserver_openssl_license} DESTINATION reactos/system32/rdpserver/licenses NAME_ON_CD OpenSSL-LICENSE FOR all)

# A private rdpserver.ini, with its certificate and key for a test controller, replaces the in-tree one.
if(RDPSERVER_CONFIG_DIR)
    if(NOT EXISTS "${RDPSERVER_CONFIG_DIR}/rdpserver.ini")
        message(FATAL_ERROR "RDPSERVER_CONFIG_DIR has no rdpserver.ini: ${RDPSERVER_CONFIG_DIR}")
    endif()
    file(GLOB _rdpserver_config LIST_DIRECTORIES false
        "${RDPSERVER_CONFIG_DIR}/rdpserver.ini"
        "${RDPSERVER_CONFIG_DIR}/*.crt"
        "${RDPSERVER_CONFIG_DIR}/*.key"
        "${RDPSERVER_CONFIG_DIR}/*.pem")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_rdpserver_config})
else()
    set(_rdpserver_config "${CMAKE_CURRENT_SOURCE_DIR}/rdpserver.ini")
endif()
add_cd_file(FILE ${_rdpserver_config} DESTINATION reactos/system32/rdpserver FOR all)

add_registry_inf(rdpserver_reg.inf)
