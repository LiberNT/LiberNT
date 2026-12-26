#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the windows.storage host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

# winsock2.h declares these itself; the C library of the host must not
host_c_test(NAME windowsstorage.drivestate SOURCE t_drivestate.c
    DEFINES __u_char_defined _SYS_SELECT_H __timeval_defined)
host_c_test(NAME windowsstorage.slow_path SOURCE t_slow_path.c)
