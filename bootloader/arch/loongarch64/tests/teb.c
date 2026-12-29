/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Read the test thread pointer inside the boot probe DLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/psfuncs.h>

struct _TEB *
NtCurrentTeb(VOID)
{
    return (struct _TEB *)__builtin_thread_pointer();
}
