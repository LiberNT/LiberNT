#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     vkd3d host regression tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

host_c_test(NAME vkd3d.debug_messages SOURCE t_debug_messages.c
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/vkd3d/include/private
                     ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/vkd3d/include
                     ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/vkd3d)
