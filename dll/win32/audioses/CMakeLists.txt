# PROJECT:     LiberNT Core Audio
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Audio streams, sessions, volume and spatial audio
# COPYRIGHT:   Copyright 2026 LiberNT

include_directories(${REACTOS_SOURCE_DIR}/dll/win32/mmdevapi)

spec2def(audioses.dll audioses.spec)

add_library(audioses MODULE
    dllmain.c
    endpointvolume.c
    channelmix.c
    enhancements.c
    ksbackend.c
    listen.c
    reactos_capture_engine.c
    reactos_render_engine.c
    reactos_session.c
    reactos_software_volume.c
    reactos_volume_notify.c
    sessionnotify.c
    sessions.c
    spatial.c
    streamclient.c
    ../mmdevapi/endpointkey.c
    ../mmdevapi/guid.c
    ../mmdevapi/ksdevice.c
    ../mmdevapi/propertyvalue.c
    audioses.rc
    ${CMAKE_CURRENT_BINARY_DIR}/audioses.def)

set_module_type(audioses win32dll)
target_compile_definitions(audioses PRIVATE CONST_VTABLE)
target_link_libraries(audioses uuid wine)
add_importlibs(audioses ole32 oleaut32 advapi32 setupapi cfgmgr32 ksuser msvcrt kernel32 ntdll)
add_dependencies(audioses dxsdk)
add_cd_file(TARGET audioses DESTINATION reactos/system32 FOR all)
