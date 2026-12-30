# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Plug and Play service host tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME umpnpmgr.install_without_logon SOURCE t_install_without_logon.c COMPONENT umpnpmgr
    DEFINES _POSIX_C_SOURCE=200809L)
host_c_test(NAME umpnpmgr.swdevice_close_create SOURCE t_swdevice_close_create.c COMPONENT umpnpmgr
    DEFINES _POSIX_C_SOURCE=200809L swprintf=_snwprintf)
host_c_test(NAME umpnpmgr.software_device_ids SOURCE t_software_device_ids.c COMPONENT umpnpmgr)
