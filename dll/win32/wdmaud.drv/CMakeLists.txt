
spec2def(wdmaud.drv wdmaud.spec)

include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/fluidsynth/include)

add_library(wdmaud.drv MODULE
    device.c
    midi.c
    synth.c
    wdmaud.c
    wdmaud.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wdmaud.def)

set_module_type(wdmaud.drv win32dll UNICODE)
set_target_properties(wdmaud.drv PROPERTIES SUFFIX "")
target_link_libraries(wdmaud.drv fluidsynth_standard wine)
add_importlibs(wdmaud.drv winmm setupapi ksuser advapi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wdmaud.drv DESTINATION reactos/system32 FOR all)

add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gm.dls
    COMMAND native-mkgmbank ${CMAKE_CURRENT_BINARY_DIR}/gm.dls
    DEPENDS native-mkgmbank)
add_custom_target(gmbank DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/gm.dls)
add_cd_file(TARGET gmbank FILE ${CMAKE_CURRENT_BINARY_DIR}/gm.dls DESTINATION reactos/system32/drivers FOR all)
if(ENABLE_WOW64)
    add_cd_file(TARGET gmbank FILE ${CMAKE_CURRENT_BINARY_DIR}/gm.dls DESTINATION reactos/SysWOW64/drivers FOR all)
endif()
