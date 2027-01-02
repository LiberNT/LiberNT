# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test the NT layer of the memory manager on the real sources
# COPYRIGHT:   Copyright 2026 LiberNT

add_subdirectory(bootstrap)
add_subdirectory(atomic)

foreach(name IN ITEMS copymemory forcesectionclosed imagesectionwait mdlcache mdlmapuser)
    host_c_test(NAME mm.${name} SOURCE t_${name}.c COMPONENT ntoskrnl)
endforeach()
foreach(arch IN ITEMS amd64 arm64)
    host_c_test(NAME mm.directcache.${arch} SOURCE t_directcache.c COMPONENT ntoskrnl ARCH ${arch})
    host_c_test(NAME mm.mdlprotect.${arch} SOURCE t_mdlprotect.c COMPONENT ntoskrnl ARCH ${arch})
endforeach()
