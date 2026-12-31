#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     KERNEL32 host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME kernel32.copy_same_file SOURCE t_copy_same_file.c COMPONENT kernel32)
host_c_test(NAME kernel32.copy_restart SOURCE t_copy_restart.c COMPONENT kernel32)
host_c_test(NAME kernel32.unhandled_log SOURCE t_unhandled_log.c COMPONENT kernel32)
host_c_test(NAME kernel32.nls_display SOURCE t_nls_display.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
    DEFINES __WINESRC__ _WINE _KERNELBASE_)
