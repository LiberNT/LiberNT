#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     The logic of the security page
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

host_c_test(NAME aclui.acledit SOURCE t_acledit.c COMPONENT rtl
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/acl.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sid.c
            ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/accessmask.c)
