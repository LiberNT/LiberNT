# PROJECT:     LiberNT Core Audio
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Audio devices, their properties and their topology
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(mmdevapi.dll mmdevapi.spec ADD_IMPORTLIB)

add_library(mmdevapi MODULE
    builder.c
    device.c
    effectstore.c
    devicechanges.c
    dllmain.c
    endpointkey.c
    enumerator.c
    guid.c
    guidbag.c
    ksdevice.c
    propertystore.c
    propertyvalue.c
    reactos_devicetopology.c
    mmdevapi.rc
    ${CMAKE_CURRENT_BINARY_DIR}/mmdevapi_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/mmdevapi.def)

set_module_type(mmdevapi win32dll)
target_compile_definitions(mmdevapi PRIVATE CONST_VTABLE)
target_link_libraries(mmdevapi uuid wine)
add_importlibs(mmdevapi ole32 oleaut32 advapi32 setupapi cfgmgr32 ksuser msvcrt kernel32 ntdll)
add_dependencies(mmdevapi dxsdk)
add_cd_file(TARGET mmdevapi DESTINATION reactos/system32 FOR all)
