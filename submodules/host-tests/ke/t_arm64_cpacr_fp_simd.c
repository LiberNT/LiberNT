/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM64 EL1 entry paths enable base FP/SIMD and keep SVE/SME trapped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t UINT64;
#define _In_
#define TRUE 1
#define FALSE 0

#include "arm64_cpacr_fp_simd.h"

#ifndef LIBERNT_SOURCE_ROOT
#error "LIBERNT_SOURCE_ROOT must name the source tree"
#endif

static int Failures;
#define CHECK(e) do { if (!(e)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

static void CheckSource(const char *RelativePath, const char *const *Needles)
{
    char Path[1024];
    FILE *File;
    char *Text;
    long Size;
    size_t Read;
    const char *const *Needle;

    snprintf(Path, sizeof(Path), "%s/%s", LIBERNT_SOURCE_ROOT, RelativePath);
    File = fopen(Path, "rb");
    CHECK(File != NULL);
    if (!File)
        return;
    if (fseek(File, 0, SEEK_END) != 0)
    {
        fclose(File);
        CHECK(FALSE);
        return;
    }
    Size = ftell(File);
    rewind(File);
    if (Size <= 0)
    {
        fclose(File);
        CHECK(FALSE);
        return;
    }
    Text = (char *)malloc((size_t)Size + 1);
    CHECK(Text != NULL);
    if (!Text)
    {
        fclose(File);
        return;
    }
    Read = fread(Text, 1, (size_t)Size, File);
    fclose(File);
    Text[Read] = '\0';

    for (Needle = Needles; *Needle; Needle++)
    {
        if (!strstr(Text, *Needle))
        {
            Failures++;
            printf("FAIL %s: missing '%s'\n", RelativePath, *Needle);
        }
    }
    free(Text);
}

int main(void)
{
    static const char *const LoaderNeedles[] = {
        "mrs x1, cpacr_el1",
        "mov x2, #3",
        "orr x1, x1, x2, lsl #20",
        "bic x1, x1, x2, lsl #16",
        "bic x1, x1, x2, lsl #24",
        "msr cpacr_el1, x1",
        "isb",
        NULL
    };
    static const char *const TrampolineNeedles[] = {
        "mrs x0, cpacr_el1",
        "mov x1, #3",
        "orr x0, x0, x1, lsl #20",
        "bic x0, x0, x1, lsl #16",
        "bic x0, x0, x1, lsl #24",
        "msr cpacr_el1, x0",
        "isb",
        NULL
    };
    static const UINT64 Inputs[] = {
        0ULL,
        0x0000000000000000ULL,
        0x0000000003030000ULL,
        0x0000000000F00000ULL,
        0x00000000A5A5A5A5ULL,
        0xFFFFFFFFFFFFFFFFULL
    };
    const UINT64 Keep = ~((3ULL << 16) | (3ULL << 20) | (3ULL << 24));
    unsigned Index;

    for (Index = 0; Index < sizeof(Inputs) / sizeof(Inputs[0]); Index++)
    {
        UINT64 Input = Inputs[Index];
        UINT64 Output = HalpArm64CpacrWithBaseFpSimd(Input);

        CHECK((Output & (3ULL << 20)) == (3ULL << 20));
        CHECK((Output & (3ULL << 16)) == 0);
        CHECK((Output & (3ULL << 24)) == 0);
        CHECK((Output & Keep) == (Input & Keep));
    }

    /* Firmware leaving FPEN=0 must still enter EL1 with base FP/SIMD enabled. */
    CHECK(HalpArm64CpacrWithBaseFpSimd(0) == (3ULL << 20));
    CHECK(HalpArm64CpacrWithBaseFpSimd((3ULL << 16) | (3ULL << 24)) == (3ULL << 20));

    CheckSource("bootloader/arch/arm64/entry.S", LoaderNeedles);
    CheckSource("ntos/hal/arm64/smp_trampoline.S", TrampolineNeedles);

    if (Failures)
    {
        printf("arm64_cpacr_fp_simd: %d failure(s)\n", Failures);
        return 1;
    }
    printf("arm64_cpacr_fp_simd: PASS\n");
    return 0;
}
