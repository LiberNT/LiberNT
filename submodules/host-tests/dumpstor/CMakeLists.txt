# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Crash dump interface host regression tests of the storage drivers
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(Driver usbstor scsiport storport atapi sdbus)
    host_c_test(NAME dumpstor.${Driver} SOURCE t_${Driver}.c COMPONENT ${Driver})
endforeach()
