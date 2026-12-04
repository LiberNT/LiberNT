/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The default device moved to the front of winmm's wave device map on a default device change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>
#include <stdlib.h>

typedef unsigned short WCHAR;
typedef unsigned int UINT;
typedef int BOOL;
#define TRUE 1
#define FALSE 0

#include "devmap.h"

static int Failures;
static int Checks;

#define CHECK(cond) \
    do \
    { \
        Checks++; \
        if (!(cond)) \
        { \
            Failures++; \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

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
    CHECK(!WINMM_DevMapSetDefault(NULL, 0, IdA, DeviceId));
    CHECK(!WINMM_DevMapSetDefault(NULL, 0, NULL, DeviceId));
}

static void TestNoDefault(void)
{
    struct device a = {IdA}, b = {IdB}, c = {IdC};
    void *map[3] = {&a, &b, &c};

    CHECK(!WINMM_DevMapSetDefault(map, 3, NULL, DeviceId));
    CHECK(map[0] == &a && map[1] == &b && map[2] == &c);
}

static void TestMoveToFront(void)
{
    struct device a = {IdA}, b = {IdB}, c = {IdC};
    void *map[3] = {&a, &b, &c};

    CHECK(WINMM_DevMapSetDefault(map, 3, IdC, DeviceId));
    CHECK(map[0] == &c && map[1] == &a && map[2] == &b);
    CHECK(WINMM_DevMapSetDefault(map, 3, IdC, DeviceId));
    CHECK(map[0] == &c && map[1] == &a && map[2] == &b);
    CHECK(WINMM_DevMapSetDefault(map, 3, IdB, DeviceId));
    CHECK(map[0] == &b && map[1] == &c && map[2] == &a);
}

static void TestUnknownDefault(void)
{
    struct device a = {IdA}, b = {IdB};
    void *map[2] = {&a, &b};

    CHECK(!WINMM_DevMapSetDefault(map, 2, IdX, DeviceId));
    CHECK((map[0] == &a && map[1] == &b) || (map[0] == &b && map[1] == &a));
    CHECK(map[0] != map[1]);
}

int main(void)
{
    TestNoDevices();
    TestNoDefault();
    TestMoveToFront();
    TestUnknownDefault();
    printf("winmm devmap: %d checks, %d failures\n", Checks, Failures);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
