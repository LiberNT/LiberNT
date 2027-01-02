/*
 * PROJECT:     LiberNT Native Development Kit
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validated page and reservation geometry for the native Alpha64 profile
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#ifndef PAGE_SIZE
#define PAGE_SIZE 0x2000
#endif
#ifndef PAGE_SHIFT
#define PAGE_SHIFT 13
#endif
#ifndef MM_ALLOCATION_GRANULARITY
#define MM_ALLOCATION_GRANULARITY 0x10000
#endif
#ifndef MM_ALLOCATION_GRANULARITY_SHIFT
#define MM_ALLOCATION_GRANULARITY_SHIFT 16
#endif
#ifndef MI_HIGHEST_USER_ADDRESS
#define MI_HIGHEST_USER_ADDRESS ((PVOID)0x000003FFFFFEFFFFULL)
#endif

#if PAGE_SIZE != 0x2000 || PAGE_SHIFT != 13 || \
    MM_ALLOCATION_GRANULARITY != 0x10000 || MM_ALLOCATION_GRANULARITY_SHIFT != 16
#error "Alpha64 NDK geometry must match the native 8 KiB page and 64 KiB reservation profile"
#endif

#ifndef NTOS_MODE_USER
typedef struct _MMPTE MMPTE, *PMMPTE, *PMMPDE;
#endif
