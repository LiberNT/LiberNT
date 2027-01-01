/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Releasing a TLS index clears the cell the thread's own code uses, never an emulation layer's
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ps/psinfothreadset.c"
#include <hostrt.h>

#define NATIVE ((PVOID)(ULONG_PTR)0x1111)

static struct
{
    TEB Teb;
    UCHAR Gap[4096];
    TEB32 Teb32;
} Block;
static ULONG Expansion32[TLS_EXPANSION_SLOTS];

static VOID Reset(LONG WowTebOffset)
{
    RtlZeroMemory(&Block, sizeof(Block));
    RtlZeroMemory(Expansion32, sizeof(Expansion32));
    Block.Teb.TlsSlots[10] = NATIVE;
    Block.Teb32.TlsSlots[10] = 0x2222;
    Block.Teb.WowTebOffset = WowTebOffset;
}

int main(void)
{
    static PVOID Expansion[TLS_EXPANSION_SLOTS];

    /* native thread */
    Reset(0);
    HOST_CHECK(PspZeroTebTlsCell(&Block.Teb, FALSE, 10) == STATUS_SUCCESS);
    HOST_CHECK(Block.Teb.TlsSlots[10] == NULL);

    /* native thread, expansion index */
    Reset(0);
    Block.Teb.TlsExpansionSlots = Expansion;
    Expansion[3] = NATIVE;
    HOST_CHECK(PspZeroTebTlsCell(&Block.Teb, FALSE, TLS_MINIMUM_AVAILABLE + 3) == STATUS_SUCCESS);
    HOST_CHECK(Expansion[3] == NULL);
    HOST_CHECK(Block.Teb.TlsSlots[3] == NULL && Block.Teb.TlsSlots[10] == NATIVE);

    /* emulated thread */
    Reset((LONG)FIELD_OFFSET(__typeof__(Block), Teb32));
    HOST_CHECK(PspZeroTebTlsCell(&Block.Teb, TRUE, 10) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Block.Teb32.TlsSlots[10] == 0, "the x86 cell was left set");
    HOST_CHECK_MSG(Block.Teb.TlsSlots[10] == NATIVE, "the emulation layer's native cell was cleared");

    /* emulated thread, expansion index: the x86 block holds a 32-bit pointer to its expansion cells */
    Reset((LONG)FIELD_OFFSET(__typeof__(Block), Teb32));
#ifndef __APPLE__
    HOST_CHECK((ULONG_PTR)Expansion32 < 0x100000000ULL);
#endif
    /* macOS maps nothing that a 32-bit pointer reaches */
    if ((ULONG_PTR)Expansion32 < 0x100000000ULL)
    {
        Block.Teb32.TlsExpansionSlots = (ULONG)(ULONG_PTR)Expansion32;
        Expansion32[3] = 0x3333;
        HOST_CHECK(PspZeroTebTlsCell(&Block.Teb, TRUE, TLS_MINIMUM_AVAILABLE + 3) == STATUS_SUCCESS);
        HOST_CHECK(Expansion32[3] == 0 && Block.Teb32.TlsSlots[3] == 0 && Block.Teb.TlsSlots[10] == NATIVE);
    }

    /* The process cleared its own offset: the x86 block cannot be found, and the native cell is not its code's */
    Reset(0);
    HOST_CHECK(PspZeroTebTlsCell(&Block.Teb, TRUE, 10) == STATUS_SUCCESS);
    HOST_CHECK(Block.Teb.TlsSlots[10] == NATIVE);
    HOST_CHECK(Block.Teb32.TlsSlots[10] == 0x2222);
    return HOST_CHECK_DONE();
}
