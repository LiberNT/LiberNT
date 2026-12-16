/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the WoW64 address ceiling when the caller supplies only a lower bound or alignment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include "dll/win32/wow64/virtual.c"

ULONG_PTR highest_user_address;
static MEM_ADDRESS_REQUIREMENTS32 Request;
static unsigned Checks, Failures;

void *WINAPI Wow64AllocateTemp(SIZE_T Size)
{
    static MEM_EXTENDED_PARAMETER Storage[4];

    if (Size > sizeof(Storage))
        abort();
    memset(Storage, 0xcc, sizeof(Storage));
    return Storage;
}

static void Check(BOOL Limit, BOOL Supply, ULONG Low, ULONG High, NTSTATUS Expected, ULONG ExpectedHigh)
{
    MEM_EXTENDED_PARAMETER32 Input = {0};
    MEM_EXTENDED_PARAMETER *Output = NULL;
    MEM_ADDRESS_REQUIREMENTS *Bounds;
    ULONG Count = Supply;
    NTSTATUS Status;

    Request.LowestStartingAddress = Low;
    Request.HighestEndingAddress = High;
    Request.Alignment = 0x10000;
    Input.Type = MemExtendedParameterAddressRequirements;
    Input.Pointer = PtrToUlong(&Request);
    Status = mem_extended_parameters_32to64(&Output, Supply ? &Input : NULL, &Count, Limit);
    Checks++;
    if (Status != Expected)
    {
        fprintf(stderr, "check failed: range %#x-%#x, limit %#x, status %#x expected %#x\n",
                Low, High, (ULONG)highest_user_address, (ULONG)Status, (ULONG)Expected);
        Failures++;
        return;
    }
    if (Status != STATUS_SUCCESS)
        return;
    Bounds = Output && Count == 1 ? Output[0].Pointer : NULL;
    if (!Bounds || Output[0].Type != MemExtendedParameterAddressRequirements ||
        Bounds->LowestStartingAddress != ULongToPtr(Low) ||
        Bounds->HighestEndingAddress != ULongToPtr(ExpectedHigh) || Bounds->Alignment != (Supply ? Request.Alignment : 0))
    {
        fprintf(stderr, "check failed: range %#x-%#x, limit %#x, expected end %#x\n",
                Low, High, (ULONG)highest_user_address, ExpectedHigh);
        Failures++;
    }
}

static void CheckLimit(ULONG Limit)
{
    highest_user_address = Limit;
    Check(TRUE, FALSE, 0, 0, STATUS_SUCCESS, Limit);
    Check(TRUE, TRUE, 0, 0, STATUS_SUCCESS, Limit);
    Check(TRUE, TRUE, 0x10000, 0, STATUS_SUCCESS, Limit);
    Check(TRUE, TRUE, 0x10000, 0xffffff, STATUS_SUCCESS, 0xffffff);
    Check(TRUE, TRUE, 0, Limit, STATUS_SUCCESS, Limit);
    Check(TRUE, TRUE, 0, Limit + 1, STATUS_INVALID_PARAMETER, 0);
    Check(TRUE, TRUE, Limit + 1, 0, STATUS_INVALID_PARAMETER, 0);
    Check(FALSE, TRUE, 0x10000, 0, STATUS_SUCCESS, 0);
}

int main(void)
{
    if (ULongToPtr(PtrToUlong(&Request)) != &Request)
        return 1;
    CheckLimit(0x7ffeffff);
    CheckLimit(0xfffeffff);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
