#
# PROJECT:     LiberNT build configuration
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Orange Pi RV2 (Ky X1) rosconfig profile
# COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
#

set(ROSCONFIG_PROFILE_PACKAGES)
set(ROSCONFIG_PROFILE_CONFIGS
    "SPACEMIT_K1_SUPPORT:BOOL=ON"
    "ORANGEPI_RV2_SUPPORT:BOOL=ON"
    "STARFIVE_JH7110_SUPPORT:BOOL=OFF"
    "ENABLE_RTW8852BS:BOOL=OFF"
    "OARCH:STRING=rva22u64"
    "RISCV64_FAST_MISALIGNED_ACCESS:BOOL=ON"
    "RISCV64_VECTOR:BOOL=ON")
