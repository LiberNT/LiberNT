/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Functions game overlays hook begin with an instruction a 5-byte jump can replace
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#if defined(_M_AMD64) && !defined(_M_ARM64EC)
static BOOL BeginsWithLongInstruction(const UCHAR *Code)
{
    if ((Code[0] & 0xF0) == 0x40 && Code[1] == 0x89 && (Code[2] & 0xC7) == 0x44 && Code[3] == 0x24)
        return TRUE;
    if (Code[0] == 0x48 && Code[1] == 0xFF && Code[2] == 0x25)
        return TRUE;
    if (Code[0] == 0xFF && Code[1] == 0x25)
        return TRUE;
    return Code[0] == 0x0F && Code[1] == 0x1F && Code[2] == 0x44;
}

static void TestEntry(PCWSTR Library, PCSTR Function)
{
    const UCHAR *Code = (const UCHAR *)GetProcAddress(GetModuleHandleW(Library), Function);

    ok(Code != NULL, "%s is missing\n", Function);
    if (Code)
    {
        ok(BeginsWithLongInstruction(Code), "%s begins with %02x %02x %02x %02x %02x %02x %02x\n", Function,
           Code[0], Code[1], Code[2], Code[3], Code[4], Code[5], Code[6]);
    }
}
#endif

START_TEST(HookEntry)
{
#if defined(_M_AMD64) && !defined(_M_ARM64EC)
    TestEntry(L"user32.dll", "PeekMessageA");
    TestEntry(L"user32.dll", "PeekMessageW");
    TestEntry(L"kernel32.dll", "VirtualAllocEx");
#else
    skip("The entry form is only known for amd64\n");
#endif
}
