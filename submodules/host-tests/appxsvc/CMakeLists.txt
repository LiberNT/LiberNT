# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the package deployment service host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME appxsvc.index SOURCE t_index.c COMPONENT appxsvc)
host_c_test(NAME appxsvc.manifest SOURCE t_manifest.c COMPONENT appxsvc
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/xmllite ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/wine)
