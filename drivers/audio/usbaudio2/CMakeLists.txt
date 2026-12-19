
add_library(usbaudio2 MODULE
    driver.cpp
    guid.cpp
    stream.cpp
    topology.cpp
    wave.cpp
    usbaudio2.rc)

set_module_type(usbaudio2 kernelmodedriver)
target_link_libraries(usbaudio2 usbaudio_lib stdunk libcntpr ${PSEH_LIB})
add_importlibs(usbaudio2 portcls usbd ntoskrnl hal)
add_cd_file(TARGET usbaudio2 DESTINATION reactos/system32/drivers FOR all)
