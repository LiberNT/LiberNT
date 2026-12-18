
add_library(usbaudio_lib
    control.c
    descriptor.c
    device.c
    midi.c
    name.c
    pace.c
    pipe.c
    topology.c)

add_dependencies(usbaudio_lib bugcodes xdk)
