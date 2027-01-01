#[=[
PROJECT:     LiberNT
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the event log host tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

host_c_test(NAME eventlog.backup SOURCE t_backup.c COMPONENT wevtsvc DEFINES WIN32_LEAN_AND_MEAN OPTIONS -ftrivial-auto-var-init=pattern)
host_c_test(NAME eventlog.disk_error SOURCE t_disk_error.c COMPONENT wevtsvc DEFINES WIN32_LEAN_AND_MEAN OPTIONS -ftrivial-auto-var-init=pattern)
