/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host names of the intrinsics that are compiler builtins on some host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _InterlockedAdd HostIntrinsic_InterlockedAdd
#define _InterlockedAdd64 HostIntrinsic_InterlockedAdd64
#define __dmb HostIntrinsic__dmb
#define __dsb HostIntrinsic__dsb
#define __isb HostIntrinsic__isb
#define __yield HostIntrinsic__yield
#define __emit HostIntrinsic__emit
