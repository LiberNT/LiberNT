/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetThreadSelectorEntry where a thread has no descriptor table
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"

START_TEST(GetThreadSelectorEntry)
{
    LDT_ENTRY Entry;
    BOOL Ret;

    if (sizeof(PVOID) != sizeof(ULONG64))
    {
        skip("An x86 thread has a descriptor table\n");
        return;
    }

    memset(&Entry, 0x11, sizeof(Entry));
    SetLastError(0xdeadbeef);
    Ret = GetThreadSelectorEntry(GetCurrentThread(), 0x23, &Entry);
    ok(!Ret, "GetThreadSelectorEntry succeeded\n");
    ok_err(ERROR_NOT_SUPPORTED);
    ok(*(PULONG)&Entry == 0x11111111 && *((PULONG)&Entry + 1) == 0x11111111, "the entry was written\n");

    SetLastError(0xdeadbeef);
    Ret = GetThreadSelectorEntry(GetCurrentThread(), 0, &Entry);
    ok(!Ret, "GetThreadSelectorEntry succeeded\n");
    ok_err(ERROR_NOT_SUPPORTED);

    SetLastError(0xdeadbeef);
    Ret = GetThreadSelectorEntry((HANDLE)0x1234568, 0x23, &Entry);
    ok(!Ret, "GetThreadSelectorEntry succeeded\n");
    ok_err(ERROR_NOT_SUPPORTED);
}
