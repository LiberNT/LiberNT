/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validate the direct-map limit shared by the LoongArch loader and HAL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrt.h>
#include <arc/loongarch64.h>

int main(void)
{
    ULONG Field;

    HOST_CHECK(La64PhysicalLimitFromCpuCfg1(0x07f2f2fe) == 0x1000000000000ULL);
    HOST_CHECK(La64PhysicalLimitFromCpuCfg1(0x0002f2e2) == 0x800000000000ULL);
    for (Field = 0; Field < 256; Field++)
    {
        if (Field != 46 && Field != 47)
            HOST_CHECK(La64PhysicalLimitFromCpuCfg1(0x2f000 | (Field << 4)) == 0);
        if (Field != 47)
            HOST_CHECK(La64PhysicalLimitFromCpuCfg1(0x2f0 | (Field << 12)) == 0);
    }
    return HOST_CHECK_DONE();
}
