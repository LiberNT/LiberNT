# PROJECT:     LiberNT NTDLL
# LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
# PURPOSE:     Native loader and runtime sources shared by NTDLL builds
# COPYRIGHT:   Copyright 2026 LiberNT

set(NTDLL_COMMON_SOURCES
    alpc.c
    rtl/capability.c
    dbg/dbgui.c
    ldr/ldrapi.c
    ldr/ldrcfg.c
    ldr/ldremul.c
    ldr/ldrfind.c
    ldr/ldrguard.c
    ldr/ldrimgidx.c
    ldr/ldrinit.c
    ldr/ldrnotify.c
    ldr/ldrmui.c
    ldr/ldrpath.c
    ldr/ldrpe.c
    ldr/ldrddag.c
    ldr/ldrutils.c
    ldr/verifier.c
    rtl/barrier.c
    rtl/exit.c
    rtl/mui.c
    rtl/nls.c
    rtl/placeholder.c
    rtl/reflect.c
    rtl/secmem.c
    rtl/sku.c
    rtl/telemetry.c
    rtl/transaction.c
    rtl/userpfn.c
    rtl/wnf.c
    rtl/time.c
    rtl/virtual.c
    rtl/xstate.c
    rtl/xstate_wow64.c)
