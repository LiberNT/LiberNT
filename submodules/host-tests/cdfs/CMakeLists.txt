# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     CD-ROM file system driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME cdfs.verify_flag SOURCE t_verify_flag.c COMPONENT cdfs)
