# PROJECT:     LiberNT Build System
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the FreeRDP Windows client from the freerdp feed
# COPYRIGHT:   Copyright 2026 LiberNT

set(_wfreerdp_dir "${REACTOS_SOURCE_DIR}/submodules/freerdp/client/Windows")

add_executable(wfreerdp
    ${_wfreerdp_dir}/cli/wfreerdp.c
    ${_wfreerdp_dir}/wf_channels.c
    ${_wfreerdp_dir}/wf_client.c
    ${_wfreerdp_dir}/wf_cliprdr.c
    ${_wfreerdp_dir}/wf_defaults.c
    ${_wfreerdp_dir}/wf_event.c
    ${_wfreerdp_dir}/wf_floatbar.c
    ${_wfreerdp_dir}/wf_gdi.c
    ${_wfreerdp_dir}/wf_graphics.c
    ${_wfreerdp_dir}/wf_rail.c
    ${_wfreerdp_dir}/resource/wfreerdp.rc)
target_include_directories(wfreerdp PRIVATE ${_wfreerdp_dir} ${_wfreerdp_dir}/resource)
target_compile_definitions(wfreerdp PRIVATE
    __STDC_NO_THREADS__=1
    NONAMELESSUNION
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    WINPR_DEFINE_ATTR_NODISCARD
    WITH_PROGRESS_BAR
    WITH_WINDOWS_CERT_STORE
    WITH_WIN_CONSOLE)
if(NOT MSVC)
    target_compile_options(wfreerdp PRIVATE -w -std=gnu11)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(wfreerdp PRIVATE -fno-autolink)
endif()
target_link_libraries(wfreerdp freerdp-client freerdp winpr libssl libcrypto uuid oldnames)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(wfreerdp libgcc_eh)
endif()
set_module_type(wfreerdp win32cui)
add_importlibs(wfreerdp advapi32 credui crypt32 dbghelp gdi32 msimg32 ncrypt ole32 rpcrt4 shell32 shlwapi user32 winmm ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wfreerdp DESTINATION reactos/system32 FOR all)
add_cd_file(FILE "${REACTOS_SOURCE_DIR}/submodules/freerdp/LICENSE" DESTINATION reactos/3rdParty NAME_ON_CD FreeRDP-LICENSE.txt FOR all)
add_cd_file(FILE "${REACTOS_SOURCE_DIR}/submodules/openssl/LICENSE.txt" DESTINATION reactos/3rdParty NAME_ON_CD OpenSSL-LICENSE.txt FOR all)
