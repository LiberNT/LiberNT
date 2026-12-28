# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     USB Attached SCSI driver host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME lntuas.null_mdl_range SOURCE t_null_mdl_range.c COMPONENT lntuas
    OPTIONS -ffunction-sections -fdata-sections -fsanitize=undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined
    LIBS -Wl,--gc-sections -fsanitize=undefined)
