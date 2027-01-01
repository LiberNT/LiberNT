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
#define HOST_CHECK(e) do { __atomic_add_fetch(&HostChecks, 1, __ATOMIC_RELAXED); if (!(e)) { __atomic_add_fetch(&HostCheckFailures, 1, __ATOMIC_RELAXED); fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define HOST_CHECK_MSG(e, ...) do { __atomic_add_fetch(&HostChecks, 1, __ATOMIC_RELAXED); if (!(e)) { __atomic_add_fetch(&HostCheckFailures, 1, __ATOMIC_RELAXED); fprintf(stderr, "%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define HOST_CHECK_DONE() (printf("%u checks, %u failures\n", HostChecks, HostCheckFailures), HostCheckFailures ? 1 : 0)

/* The symbol Name is the function Target of the same file, whatever the headers declare Name to be */
#ifdef __APPLE__
#define HOST_ALIAS(Name, Target) HOST_ALIAS_SYMBOLS(Name, Target)
#define HOST_ALIAS_SYMBOLS(Name, Target) __asm__(".globl _" #Name "\n.set _" #Name ", _" #Target)
#else
#define HOST_ALIAS(Name, Target) extern __typeof__(Name) Name __attribute__((alias(#Target)))
#endif

#endif
