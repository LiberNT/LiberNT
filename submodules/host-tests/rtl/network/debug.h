/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Armed ASSERT macro for compiling sdk/lib/rtl/network.c on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdio.h>
#include <stdlib.h>

#define ASSERT(x) \
    do \
    { \
        if (!(x)) \
        { \
            fprintf(stderr, "ASSERT failed %s:%d: %s\n", __FILE__, __LINE__, #x); \
            abort(); \
        } \
    } while (0)
