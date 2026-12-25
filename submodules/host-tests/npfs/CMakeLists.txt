#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Named pipe file system host regression tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

host_c_test(NAME npfs.driver_entry SOURCE t_driver_entry.c COMPONENT npfs)
