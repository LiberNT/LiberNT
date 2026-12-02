# PROJECT:     LiberNT
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Build the unchanged Raspberry Pi LAN MAC updater service sources
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

spec2def(RpiLanPropertyChange.dll rpilanpropertychange.spec)

add_library(rpilanpropertychange MODULE
    dllmain.cpp
    RpiLanPropertyChange.cpp
    service.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/RpiLanPropertyChange.def)

set_module_type(rpilanpropertychange win32dll UNICODE)
get_filename_component(_rpi3winsync_root "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
target_include_directories(rpilanpropertychange BEFORE PRIVATE ${_rpi3winsync_root}/reactos-compat/lanpropertychange)
set_target_properties(rpilanpropertychange PROPERTIES OUTPUT_NAME "RpiLanPropertyChange")
target_link_libraries(rpilanpropertychange cpprt)
set_target_cpp_properties(rpilanpropertychange WITH_EXCEPTIONS)
add_importlibs(rpilanpropertychange cfgmgr32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET rpilanpropertychange DESTINATION reactos/system32 FOR all)

add_registry_inf("${_rpi3winsync_root}/reactos-compat/lanpropertychange/rpilanpropertychange_reg.inf")

set_target_properties(rpilanpropertychange PROPERTIES FOLDER "Drivers/Platform/Raspberry Pi 3")
