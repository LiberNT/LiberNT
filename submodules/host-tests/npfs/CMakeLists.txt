# PROJECT:     LiberNT host tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the tests of the named pipe file system
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME npfs.locks SOURCE t_locks.c COMPONENT npfs)
