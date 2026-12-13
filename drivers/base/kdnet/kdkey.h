/*
 * PROJECT:     LiberNT Network Kernel Debugger Transport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Generate the remote assistance key
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

typedef VOID (*KDNET_RANDOM_ROUTINE)(_Out_writes_bytes_(Length) PUCHAR Data, _In_ ULONG Length);

#define KDNET_KEY_GROUPS        4
#define KDNET_KEY_GROUP_LENGTH  5
#define KDNET_KEY_BITS          (KDNET_KEY_GROUPS * KDNET_KEY_GROUP_LENGTH * 5)
#define KDNET_KEY_LENGTH        (KDNET_KEY_GROUPS * (KDNET_KEY_GROUP_LENGTH + 1))

static inline
VOID
KdNetGenerateKey(
    _In_ KDNET_RANDOM_ROUTINE Random,
    _Out_writes_z_(Size) PCHAR Text,
    _In_ ULONG Size)
{
    static const CHAR Alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    UCHAR Bytes[(KDNET_KEY_BITS + 7) / 8];
    ULONG Bit = 0, Character, Length = 0, Value;

    C_ASSERT(sizeof(Alphabet) - 1 == 32);
    if (Size < KDNET_KEY_LENGTH)
    {
        if (Size)
            *Text = ANSI_NULL;
        return;
    }

    Random(Bytes, sizeof(Bytes));
    for (Character = 0; Character < KDNET_KEY_GROUPS * KDNET_KEY_GROUP_LENGTH; Character++)
    {
        if (Character && !(Character % KDNET_KEY_GROUP_LENGTH))
            Text[Length++] = '-';
        for (Value = 0; Bit < (Character + 1) * 5; Bit++)
            Value = (Value << 1) | ((Bytes[Bit / 8] >> (7 - Bit % 8)) & 1);
        Text[Length++] = Alphabet[Value];
    }
    Text[Length] = ANSI_NULL;
    RtlSecureZeroMemory(Bytes, sizeof(Bytes));
    RtlSecureZeroMemory(&Value, sizeof(Value));
}
