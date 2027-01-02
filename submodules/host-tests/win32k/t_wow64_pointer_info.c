/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pointer information of a 32-bit program is converted, and a failed allocation changes nothing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "ntuser.h"
static struct { TEB Teb; TEB32 Teb32; } Thread;
#define NtCurrentTeb() (&Thread.Teb)
/* A pointer of this process has more than 32 bits: an argument is the index of one */
#define get_ptr ArgumentPointer
#include "dll/win32/wow64win/wow64win_private.h"
#undef get_ptr
static void *get_ptr(UINT **Values);
#include "dll/win32/wow64win/user.c"
#include <hostcheck.h>

#define POINTERS 2
#define UNTOUCHED 0xCC
#define CHECK HOST_CHECK

enum { ArgumentEntries = 1, ArgumentPointers, ArgumentInfo };

static unsigned Calls;
static UINT Entries, Pointers;
static UCHAR Temp[POINTERS * sizeof(POINTER_TOUCH_INFO)];
static BOOL AllocationFails;
#define LastError32 Thread.Teb32.LastErrorValue
static void *Arguments[ArgumentInfo + 1];

static void *get_ptr(UINT **Values) { return Arguments[*(*Values)++]; }

void * WINAPI Wow64AllocateTemp(SIZE_T Size)
{
    return AllocationFails || Size > sizeof(Temp) ? NULL : Temp;
}

BOOL WINAPI NtUserGetPointerInfoList(UINT Id, POINTER_INPUT_TYPE Type, ULONG_PTR Unknown0, ULONG_PTR Unknown1, SIZE_T Size,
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

    Thread.Teb.WowTebOffset = FIELD_OFFSET(__typeof__(Thread), Teb32);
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

    memset(Before, UNTOUCHED, sizeof(Before));
    AllocationFails = TRUE;
    CHECK(!Query(Info));
    CHECK(Calls == 0);
    CHECK(LastError32 == ERROR_NOT_ENOUGH_MEMORY);
    CHECK(Entries == 1 && Pointers == POINTERS);
    CHECK(memcmp(Info, Before, sizeof(Info)) == 0);

    return HOST_CHECK_DONE();
}
