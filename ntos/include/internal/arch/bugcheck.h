/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Select private architecture crash-unwind contracts
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#if defined(_M_ALPHA64)
#include <internal/alpha/bugcheck.h>
#elif defined(_M_AMD64)
#include <internal/amd64/bugcheck.h>
#elif defined(_M_ARM64) || defined(__aarch64__)
#include <internal/arm64/bugcheck.h>
#elif defined(_M_RISCV64)
#include <internal/riscv64/bugcheck.h>
#elif defined(_M_IX86) || defined(_M_ARM) || defined(_M_PPC) || defined(_M_MIPS)
#include <internal/arch/bugcheck-frame.h>
#else
#error Unknown processor
#endif
