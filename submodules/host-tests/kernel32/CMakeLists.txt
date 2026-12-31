#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     KERNEL32 host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME kernel32.copy_same_file SOURCE t_copy_same_file.c COMPONENT kernel32)
host_c_test(NAME kernel32.copy_restart SOURCE t_copy_restart.c COMPONENT kernel32 OPTIONS -O2)
host_c_test(NAME kernel32.copy_restart_streams SOURCE t_copy_restart_streams.c COMPONENT kernel32)
host_c_test(NAME kernel32.temp_file_name SOURCE t_temp_file_name.c COMPONENT kernel32)
host_c_test(NAME kernel32.unhandled_log SOURCE t_unhandled_log.c COMPONENT kernel32)
host_c_test(NAME kernel32.server_copy SOURCE t_server_copy.c)
