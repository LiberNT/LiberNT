# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Remote Desktop client protocol host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(Client session.c)
foreach(Source asn bitmap bsops cache channels licence mppc orders pstcache rdp rdp5 secure uimain)
    list(APPEND Client ${LIBERNT_HOST_SOURCE_ROOT}/base/applications/mstsc/${Source}.c)
endforeach()

foreach(Name packet_bounds surface_bounds desktop_format bitmap_depth bitmap_decode redirect)
    host_c_test(NAME mstsc.${Name} SOURCE t_${Name}.c COMPONENT mstsc SOURCES ${Client}
        OPTIONS -fsanitize=address LIBS -fsanitize=address TIMEOUT 60)
endforeach()

host_c_test(NAME mstsc.settings SOURCE t_settings.c COMPONENT mstsc)
