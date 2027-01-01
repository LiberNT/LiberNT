# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Kernel-stack reservation host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

foreach(Model amd64 arm64 arm ppc riscv64)
    host_c_test(NAME mm.kernel_stack_reserve.${Model} SOURCE t_kernel_stack_reserve.c COMPONENT ntoskrnl ARCH ${Model})
endforeach()
