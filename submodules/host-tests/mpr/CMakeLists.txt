#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the mpr host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME mpr.net_drive_path SOURCE t_net_drive_path.c)
host_c_test(NAME mpr.nfs_options SOURCE t_nfs_options.c)
host_c_test(NAME mpr.providers SOURCE t_providers.c)
host_c_test(NAME mpr.connect SOURCE t_connect.c)
host_c_test(NAME mpr.map_drive SOURCE t_map_drive.c)
