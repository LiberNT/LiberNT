/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Enable the ARM AES dispatch path for host execution
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#define MBEDTLS_AES_C
#define MBEDTLS_AESCE_C
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_ARCH_IS_ARMV8_A
#define MBEDTLS_HAVE_NEON_INTRINSICS
#define MBEDTLS_ALIGNMENT_DISABLE_EFFICENT_UNALIGNED_ACCESS
