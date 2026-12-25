#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     KERNEL32 host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME kernel32.copy_same_file SOURCE t_copy_same_file.c COMPONENT kernel32)
host_c_test(NAME kernel32.server_copy SOURCE t_server_copy.c)
