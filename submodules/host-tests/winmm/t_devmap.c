/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default device moved to the front of winmm's wave device map on a default device change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include "dll/win32/winmm/devmap.h"
#include <hostcheck.h>

struct device
{
    const WCHAR *id;
};

static const WCHAR IdA[] = {'{', 'A', '}', 0};
static const WCHAR IdB[] = {'{', 'B', '}', 0};
static const WCHAR IdC[] = {'{', 'C', '}', 0};
static const WCHAR IdX[] = {'{', 'X', '}', 0};

static const WCHAR *DeviceId(const void *entry)
{
    return ((const struct device *)entry)->id;
}

static void TestNoDevices(void)
{
    HOST_CHECK(!WINMM_DevMapSetDefault(NULL, 0, IdA, DeviceId));
    HOST_CHECK(!WINMM_DevMapSetDefault(NULL, 0, NULL, DeviceId));
}

static void TestNoDefault(void)
{
    struct device a = {IdA}, b = {IdB}, c = {IdC};
    void *map[3] = {&a, &b, &c};

    HOST_CHECK(!WINMM_DevMapSetDefault(map, 3, NULL, DeviceId));
    HOST_CHECK(map[0] == &a && map[1] == &b && map[2] == &c);
}

static void TestMoveToFront(void)
{
    struct device a = {IdA}, b = {IdB}, c = {IdC};
    void *map[3] = {&a, &b, &c};

    HOST_CHECK(WINMM_DevMapSetDefault(map, 3, IdC, DeviceId));
    HOST_CHECK(map[0] == &c && map[1] == &a && map[2] == &b);
    HOST_CHECK(WINMM_DevMapSetDefault(map, 3, IdC, DeviceId));
    HOST_CHECK(map[0] == &c && map[1] == &a && map[2] == &b);
    HOST_CHECK(WINMM_DevMapSetDefault(map, 3, IdB, DeviceId));
    HOST_CHECK(map[0] == &b && map[1] == &c && map[2] == &a);
}

static void TestUnknownDefault(void)
{
    struct device a = {IdA}, b = {IdB};
    void *map[2] = {&a, &b};

    HOST_CHECK(!WINMM_DevMapSetDefault(map, 2, IdX, DeviceId));
    HOST_CHECK(map[0] == &a && map[1] == &b);
}

int main(void)
{
    TestNoDevices();
    TestNoDefault();
    TestMoveToFront();
    TestUnknownDefault();
    return HOST_CHECK_DONE();
}
