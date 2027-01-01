/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a debug message nobody reads costs nothing to prepare
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>

#include "../../../sdk/lib/3rdparty/vkd3d/include/private/vkd3d_common.h"

static unsigned Checks, Failures;
static unsigned Prepared, Printed;
static uint8_t Enabled;

#define CHECK(Condition) do { Checks++; if (!(Condition)) { Failures++; printf("%s:%d: classes %#x: %s\n", __FILE__, __LINE__, Enabled, #Condition); } } while (0)

uint8_t
vkd3d_debug_channel_get_flags(struct vkd3d_debug_channel *channel, const char *vkd3d_dbg_env_name)
{
    CHECK(channel == vkd3d_debug_channel_default);
    return Enabled;
}

void
vkd3d_debug_channel_printf(struct vkd3d_debug_channel *channel, const char *vkd3d_dbg_env_name,
                           enum vkd3d_debug_class cls, const char *function, const char *fmt, ...)
{
    CHECK(channel == vkd3d_debug_channel_default);
    if (Enabled & (1u << cls))
        Printed++;
}

static const char *
Prepare(void)
{
    Prepared++;
    return "";
}

static void
Log(uint8_t Classes, unsigned Expected)
{
    Enabled = Classes;
    Prepared = 0;
    Printed = 0;
    TRACE("%s.\n", Prepare());
    WARN("%s.\n", Prepare());
    FIXME("%s.\n", Prepare());
    ERR("%s.\n", Prepare());
    CHECK(Prepared == Expected);
    CHECK(Printed == Expected);
}

int
main(void)
{
    Log(0, 0);
    Log(1u << VKD3D_DEBUG_CLASS_ERR, 1);
    Log((1u << VKD3D_DEBUG_CLASS_ERR) | (1u << VKD3D_DEBUG_CLASS_FIXME), 2);
    Log((1u << VKD3D_DEBUG_CLASS_ERR) | (1u << VKD3D_DEBUG_CLASS_FIXME)
        | (1u << VKD3D_DEBUG_CLASS_WARN) | (1u << VKD3D_DEBUG_CLASS_TRACE), 4);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
