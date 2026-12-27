# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the boot registry data host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME bootdata.safeboot_whitelist SOURCE t_safeboot_whitelist.c)
target_compile_definitions(bootdata_safeboot_whitelist PRIVATE REACTOS_SOURCE_ROOT="${REACTOS_HOST_SOURCE_ROOT}")
