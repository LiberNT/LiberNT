/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pointer information of a 32-bit program is converted, and a failed allocation changes nothing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <string.h>

#define POINTERS 2
#define UNTOUCHED 0xCC
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s\n", Case, __LINE__, #e); } } while (0)

enum { ArgumentEntries = 1, ArgumentPointers, ArgumentInfo };

static const char *Case;
static unsigned Checks, Failures, Calls;
static UINT Entries, Pointers;
static UCHAR Temp[POINTERS * sizeof(POINTER_TOUCH_INFO)];
static BOOL AllocationFails;
static DWORD LastError32;
static void *Arguments[ArgumentInfo + 1];

static ULONG get_ulong(UINT **args) { return *(*args)++; }
static void *get_ptr(UINT **args) { return Arguments[*(*args)++]; }
static void set_last_error32(DWORD err) { LastError32 = err; }

void * WINAPI Wow64AllocateTemp(SIZE_T Size)
{
    return AllocationFails || Size > sizeof(Temp) ? NULL : Temp;
}

static BOOL NtUserGetPointerInfoList(UINT Id, POINTER_INPUT_TYPE Type, ULONG_PTR Unknown0, ULONG_PTR Unknown1, SIZE_T Size,
                                     UINT *EntryCount, UINT *PointerCount, void *Info)
{
    POINTER_TOUCH_INFO *Touch = Info;
    UINT i;

    Calls++;
    if (Info == NULL || Size != sizeof(*Touch))
    {
        LastError32 = ERROR_INVALID_PARAMETER;
        return FALSE;
    }
    memset(Touch, 0, POINTERS * sizeof(*Touch));
    for (i = 0; i < POINTERS; i++)
    {
        Touch[i].pointerInfo.pointerId = Id + i;
        Touch[i].pointerInfo.sourceDevice = (HANDLE)(ULONG_PTR)(0x10001 + i);
        Touch[i].pointerInfo.PerformanceCount = 0x123456789ULL + i;
        Touch[i].pressure = 512 + i;
    }
    *EntryCount = 1;
    *PointerCount = POINTERS;
    return TRUE;
}

typedef struct
{
#include "wow64_pointer_info_code.h"

static BOOL Query(POINTER_TOUCH_INFO32 *Info)
{
    UINT Args[] = { 7, PT_TOUCH, 0, 0, sizeof(*Info), ArgumentEntries, ArgumentPointers, ArgumentInfo };

    Entries = 1;
    Pointers = POINTERS;
    Arguments[ArgumentEntries] = &Entries;
    Arguments[ArgumentPointers] = &Pointers;
    Arguments[ArgumentInfo] = Info;
    memset(Info, UNTOUCHED, POINTERS * sizeof(*Info));
    Calls = 0;
    LastError32 = 0xdeadbeef;
    return wow64_NtUserGetPointerInfoList(Args);
}

int main(void)
{
    POINTER_TOUCH_INFO32 Info[POINTERS], Before[POINTERS];
    UINT i;

    Case = "two pointers";
    CHECK(sizeof(Info[0]) == 136);
    CHECK(Query(Info));
    CHECK(Calls == 1 && LastError32 == 0xdeadbeef);
    CHECK(Entries == 1 && Pointers == POINTERS);
    for (i = 0; i < POINTERS; i++)
    {
        CHECK(Info[i].pointerInfo.pointerId == 7 + i);
        CHECK(Info[i].pointerInfo.sourceDevice == 0x10001 + i);
        CHECK(Info[i].pointerInfo.PerformanceCount == 0x123456789ULL + i);
        CHECK(Info[i].pressure == 512 + i);
    }

    Case = "no memory";
    memset(Before, UNTOUCHED, sizeof(Before));
    AllocationFails = TRUE;
    CHECK(!Query(Info));
    CHECK(Calls == 0);
    CHECK(LastError32 == ERROR_NOT_ENOUGH_MEMORY);
    CHECK(Entries == 1 && Pointers == POINTERS);
    CHECK(memcmp(Info, Before, sizeof(Info)) == 0);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
