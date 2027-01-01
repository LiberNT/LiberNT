/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Include it right before a source of an architecture no host has: every asm statement calls HostInstruction with its text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>

/* An output operand keeps the value it had. <hostasmsourceend.h> ends it, as the host headers use asm as well. */
#define __asm__
#define __volatile__(...) HostInstruction(#__VA_ARGS__)
