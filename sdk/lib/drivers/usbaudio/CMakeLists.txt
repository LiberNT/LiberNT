
add_library(usbaudio_lib
    descriptor.c
    device.c
    midi.c
    pace.c
    pipe.c)

add_dependencies(usbaudio_lib bugcodes xdk)
