/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The checks of a test: hostrt.h brings them, a test of a user mode source includes them alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTCHECK_H
#define _HOSTCHECK_H

#include <stdio.h>
#include <stdlib.h>

/* A check that counts, prints its expression and keeps going; HOST_CHECK_DONE() turns the count into the exit code */
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned int HostChecks, HostCheckFailures;
#ifdef __cplusplus
}
#endif
#define HOST_CHECK(e) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define HOST_CHECK_MSG(e, ...) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define HOST_CHECK_DONE() (printf("%u checks, %u failures\n", HostChecks, HostCheckFailures), HostCheckFailures ? 1 : 0)

#endif
