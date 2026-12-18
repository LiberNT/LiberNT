
add_library(usbaudio MODULE
    driver.c
    frame.c
    midi.c
    property.c
    stream.c
    topology.c
    usbaudio.rc)

set_module_type(usbaudio kernelmodedriver)
target_link_libraries(usbaudio usbaudio_lib)
add_importlibs(usbaudio ks usbd ntoskrnl hal)
add_cd_file(TARGET usbaudio DESTINATION reactos/system32/drivers FOR all)
