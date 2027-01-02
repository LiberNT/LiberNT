/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The system call stubs of the graphical subsystem's services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#if defined(_M_IX86) && defined(WOW64_I386_RUNTIME)
#include <wow64syscalls.inc>
#else
#include <syscalls.inc>
#endif

#define W32KSVC(Name, Args, Provider, Failure, Kind) STUB_U Name, Args

#if defined(SYSCALLS_GNU_AS_STUBS)

    .text
#if defined(_M_ALPHA64) || defined(_M_ALPHA)
    SyscallId = 0x1000
#else
    .set SyscallId, 0x1000
#endif

#include <w32ksvc.h>

#else

.code

SyscallId = HEX(1000)

#include <w32ksvc.h>

#ifndef _M_ARM64
    END
#endif
#endif
