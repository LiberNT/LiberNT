#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the windows.storage host tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME windowsstorage.drivestate SOURCE t_drivestate.c)
host_c_test(NAME windowsstorage.slow_path SOURCE t_slow_path.c)
