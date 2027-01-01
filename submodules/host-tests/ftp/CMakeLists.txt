# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     FTP client host tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(Name reply command names netrc)
    host_c_test(NAME ftp.${Name} SOURCE t_${Name}.c COMPONENT ftp OPTIONS -fsanitize=address LIBS -fsanitize=address)
endforeach()
