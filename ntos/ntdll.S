/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Nt and Zw system call stubs ntdll.dll exports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#if defined(_M_IX86) && defined(WOW64_I386_RUNTIME)
#include <wow64syscalls.inc>
#else
#include <syscalls.inc>
#endif

#define SVC_(Name, ArgCount) STUB_U Name, ArgCount

#if defined(SYSCALLS_GNU_AS_STUBS)

    .text

#define SVC_WRAP_(Name, ArgCount) STUB_WRAP Name, ArgCount

#include <sysfuncs.h>

#else

.code

#define SVC_WRAP_(Name, ArgCount) STUB_U Name, ArgCount

#include <sysfuncs.h>

#ifndef _M_ARM64
    END
#endif
#endif
