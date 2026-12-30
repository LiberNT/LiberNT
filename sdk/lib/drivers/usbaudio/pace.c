/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sizes of isochronous packets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <usbaudio/usbaudio.h>

NTSTATUS
UaPaceStart(
    _Out_ PUA_PACE Pace,
    _In_ ULONG Rate,
    _In_ ULONG PacketsPerSecond,
    _In_ ULONG FrameBytes,
    _In_ ULONG MaximumPacket)
{
    RtlZeroMemory(Pace, sizeof(*Pace));
    if (Rate == 0 || Rate > 0xFFFFFF || PacketsPerSecond == 0 || PacketsPerSecond > 8000 || FrameBytes == 0)
        return STATUS_INVALID_PARAMETER;
    Pace->Rate = Rate;
    Pace->PacketsPerSecond = PacketsPerSecond;
    Pace->FrameBytes = FrameBytes;
    Pace->MaximumFrames = MaximumPacket / FrameBytes;

    /* The endpoint must hold the largest packet that the rate needs */
    return Pace->MaximumFrames >= (Rate + PacketsPerSecond - 1) / PacketsPerSecond ? STATUS_SUCCESS : STATUS_NO_MATCH;
}

ULONG
UaPaceNext(
    _Inout_ PUA_PACE Pace)
{
    ULONG Frames;

    ASSERT(Pace->PacketsPerSecond != 0);
    if (Pace->Feedback != 0)
    {
        Pace->Owed += Pace->Feedback;
        Frames = Pace->Owed >> 16;
        Pace->Owed &= 0xFFFF;
    }
    else
    {
        Pace->Owed += Pace->Rate;
        Frames = Pace->Owed / Pace->PacketsPerSecond;
        Pace->Owed %= Pace->PacketsPerSecond;
    }
    ASSERT(Frames <= Pace->MaximumFrames);
    return min(Frames, Pace->MaximumFrames);
}

BOOLEAN
UaPaceFeedback(
    _Inout_ PUA_PACE Pace,
    _In_reads_bytes_(Length) const UCHAR *Value,
    _In_ ULONG Length)
{
    const ULONGLONG Nominal = ((ULONGLONG)Pace->Rate << 16) / Pace->PacketsPerSecond;
    ULONGLONG Candidate;
    ULONG Raw, i;

    if (Length < 3)
        return FALSE;
    Raw = Value[0] | (Value[1] << 8) | ((ULONG)Value[2] << 16) | (Length >= 4 ? (ULONG)Value[3] << 24 : 0);

    /*
     * Full speed devices count frames with 14 binary digits, high speed ones with 16. Devices that confuse the two exist, and a high
     * speed device counts for one microframe even when its packets are further apart. Only one of these readings is near the nominal rate.
     */
    for (i = 0; i < 6; i++)
    {
        Candidate = (ULONGLONG)Raw << i;
        if (Candidate < Nominal - Nominal / 8 || Candidate > Nominal + Nominal / 4 || Candidate > (ULONGLONG)Pace->MaximumFrames << 16)
            continue;

        /* What is owed changes its unit when the first value arrives */
        if (Pace->Feedback == 0)
            Pace->Owed = (ULONG)(((ULONGLONG)Pace->Owed << 16) / Pace->PacketsPerSecond);
        Pace->Feedback = (ULONG)Candidate;
        return TRUE;
    }
    return FALSE;
}
