/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A security descriptor read from disk passes only if every ACE holds its whole SID
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>

#include <ntfslib_new.h>
#include <ntfslib_new_internal.h>

static UCHAR Sd[256];
static ULONG SdLength;
static ULONG AclStart;
static ULONG AceCursor;

static void
Put16(ULONG Offset, USHORT Value)
{
    memcpy(Sd + Offset, &Value, sizeof(Value));
}

static void
Put32(ULONG Offset, ULONG Value)
{
    memcpy(Sd + Offset, &Value, sizeof(Value));
}

/* O:SY with a DACL that follows it */
static void
Begin()
{
    memset(Sd, 0, sizeof(Sd));
    Sd[0] = 1;
    Put16(2, 0x8004);
    Put32(4, 20);
    Put32(16, 32);
    Sd[20] = 1;
    Sd[21] = 1;
    Sd[27] = 5;
    Put32(28, 18);
    AclStart = 32;
    Sd[AclStart] = 2;
    AceCursor = AclStart + 8;
}

/* An ACE of Type and Size whose SID starts at SidOffset and claims SubAuthorities */
static void
Ace(UCHAR Type, USHORT Size, ULONG SidOffset, UCHAR SubAuthorities, ULONG ObjectFlags = 0)
{
    ULONG Ace = AceCursor;

    Sd[Ace] = Type;
    Put16(Ace + 2, Size);
    Put32(Ace + 4, 0x1F01FF);
    if (ObjectFlags)
        Put32(Ace + 8, ObjectFlags);
    if (SidOffset + 2 <= Size)
    {
        Sd[Ace + SidOffset] = 1;
        Sd[Ace + SidOffset + 1] = SubAuthorities;
    }
    AceCursor += Size;
}

static void
End(USHORT AceCount)
{
    Put16(AclStart + 2, (USHORT)(AceCursor - AclStart));
    Put16(AclStart + 4, AceCount);
    SdLength = AceCursor;
}

static int Failures;

static void
Expect(const char* What, BOOLEAN Expected)
{
    BOOLEAN Valid = ValidateSecurityDescriptor(Sd, SdLength);

    if (Valid != Expected)
    {
        printf("FAIL %s: %s\n", What, Valid ? "accepted" : "rejected");
        Failures++;
    }
}

int
main()
{
    Begin();
    Ace(0, 20, 8, 1);
    Ace(1, 24, 8, 2);
    End(2);
    Expect("allowed and denied ACEs holding their SIDs", TRUE);

    Begin();
    Ace(0, 12, 8, 5);
    End(1);
    Expect("an allowed ACE whose SID runs past it", FALSE);

    Begin();
    Ace(0, 20, 8, 1);
    Ace(1, 16, 8, 15);
    End(2);
    Expect("a denied ACE whose SID runs past the descriptor", FALSE);

    Begin();
    Ace(0, 8, 8, 0);
    End(1);
    Expect("an allowed ACE too short for a SID header", FALSE);

    Begin();
    Ace(0x11, 12, 8, 1);
    End(1);
    Expect("a mandatory label ACE whose SID runs past it", FALSE);

    Begin();
    Ace(5, 52, 44, 0, 3);
    End(1);
    Expect("an object ACE with both GUIDs and its SID", TRUE);

    Begin();
    Ace(5, 32, 28, 1, 1);
    End(1);
    Expect("an object ACE whose SID runs past it after one GUID", FALSE);

    Begin();
    Ace(0x80, 4, 8, 0);
    End(1);
    Expect("an ACE of a type without a SID", TRUE);

    printf("8 cases, %d failed\n", Failures);
    return Failures != 0;
}
