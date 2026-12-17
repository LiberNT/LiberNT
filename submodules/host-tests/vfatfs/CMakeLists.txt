# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     FAT driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME vfatfs.posted_read SOURCE t_posted_read.c COMPONENT vfatfs)
