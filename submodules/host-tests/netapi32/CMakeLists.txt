#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     NETAPI32 host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME netapi32.local_group_page SOURCE t_local_group_page.c COMPONENT netapi32)
host_c_test(NAME netapi32.local_group_size SOURCE t_local_group_size.c COMPONENT netapi32)
host_c_test(NAME netapi32.cldap SOURCE t_cldap.c)
