# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Storport NVMe miniport host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME stornvme.flush_verify SOURCE t_flush_verify.c COMPONENT stornvme)
