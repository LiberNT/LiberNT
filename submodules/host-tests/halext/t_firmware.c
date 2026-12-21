/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct UEFI runtime calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef void VOID, *PVOID;
typedef unsigned char UCHAR, BOOLEAN;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef ULONG_PTR (*PHALP_EFI_RUNTIME_SERVICE)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);
#define NTAPI
#define TRUE 1
#define HALP_EFI_ARGUMENTS 5
#define _In_
#define _Out_
#define _In_reads_(n)
#define ASSERT assert
#define CHECK(x) do { if (!(x)) { printf("Failed line %d: %s\n", __LINE__, #x); return 1; } } while (0)

#include "efi_call.h"

static ULONG_PTR
Service(ULONG_PTR A, ULONG_PTR B, ULONG_PTR C, ULONG_PTR D, ULONG_PTR E)
{
    return A + 2 * B + 3 * C + 4 * D + 5 * E;
}

int main(void)
{
    ULONG_PTR Arguments[5] = {1, 2, 3, 4, 5}, Status;

    CHECK(HalpArchCallEfiRuntime(Service, Arguments, &Status));
    CHECK(Status == 55);
    return 0;
}
