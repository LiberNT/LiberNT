/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NdisGetSystemUpTimeEx returns milliseconds
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 *
 * NdisGetSystemUpTimeEx is documented to give the milliseconds that elapsed since the computer restarted.
 */

#include "drivers/network/ndis/ndis/60util.c"
#include <hostrt.h>

static ULONG Increment;

ULONG NTAPI KeQueryTimeIncrement(VOID) { return Increment; }

static VOID
Check(PCSTR Name, LONG64 TickCount, ULONG TimeIncrement, LONG64 Milliseconds)
{
    LARGE_INTEGER UpTime = {{-1, -1}};

    SharedUserData->TickCountQuad = TickCount;
    Increment = TimeIncrement;
    NdisGetSystemUpTimeEx(&UpTime);
    HOST_CHECK_MSG(UpTime.QuadPart == Milliseconds, "%s: %lld ms, expected %lld", Name, (long long)UpTime.QuadPart, (long long)Milliseconds);
}

int main(void)
{
    NdisGetSystemUpTimeEx(NULL);
    Check("zero_ticks", 0, 156250, 0);
    Check("one_tick_rounds_down", 1, 156250, 15);
    Check("one_second_at_64_hz", 64, 156250, 1000);
    Check("one_second_at_100_hz", 100, 100000, 1000);
    Check("result_above_32_bits", 552960000LL, 156250, 8640000000LL);
    Check("tick_count_above_32_bits", 0x100000001LL, 156250, 67108864015LL);
    return HOST_CHECK_DONE();
}
