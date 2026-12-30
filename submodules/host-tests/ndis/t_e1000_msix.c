/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The e1000e driver handles an "other causes" message as what its cause register says it is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/dd/e1000e/e1000.h"

static ULONG ReadRegister(volatile ULONG *Register);
static VOID WriteRegister(volatile ULONG *Register, ULONG Value);

#undef READ_REGISTER_ULONG
#define READ_REGISTER_ULONG ReadRegister
#undef WRITE_REGISTER_ULONG
#define WRITE_REGISTER_ULONG WriteRegister
#include "drivers/network/dd/e1000e/interrupt_ndis6.c"
#include <hostrt.h>

#define ACK_CAUSE (1u << 17)

static E1000_ADAPTER Adapter;
static UCHAR Registers[0x20000];
static ULONG Cause, CauseReads, Enabled, Disabled;

static ULONG ReadRegister(volatile ULONG *Register)
{
    ULONG Value;

    if ((PUCHAR)Register - Registers != E1000_REG_ICR)
        return 0;
    CauseReads++;
    Value = Cause;
    Cause = 0;
    return Value;
}

static VOID WriteRegister(volatile ULONG *Register, ULONG Value)
{
    if ((PUCHAR)Register - Registers == E1000_REG_IMS)
        Enabled |= Value;
    if ((PUCHAR)Register - Registers == E1000_REG_IMC)
        Disabled |= Value;
}

static VOID Message(ULONG Id, ULONG Icr, ULONG Expected, PCSTR Name)
{
    BOOLEAN Queue = TRUE, Ours;
    ULONG Processors = 0;

    Cause = Icr;
    CauseReads = Enabled = Disabled = 0;
    Adapter.InterruptPending = 0;
    Ours = E1000MiniportMessageInterrupt(&Adapter, Id, &Queue, &Processors);
    HOST_CHECK_MSG(Ours, "%s: the message was not claimed", Name);
    HOST_CHECK_MSG(Queue == (Expected != 0), "%s: DPC %s", Name, Queue ? "queued" : "not queued");
    HOST_CHECK_MSG((ULONG)Adapter.InterruptPending == Expected, "%s: pending causes %#x, expected %#x", Name,
                   (unsigned)Adapter.InterruptPending, (unsigned)Expected);
    HOST_CHECK_MSG(Expected || ((Enabled & E1000_IMS_OTHER) && !Disabled),
                   "%s: without a DPC the vector must stay enabled, set %#x, cleared %#x", Name, (unsigned)Enabled,
                   (unsigned)Disabled);
}

int main(void)
{
    ULONG Asserted = E1000_IMS_INT_ASSERTED | E1000_IMS_OTHER;

    Adapter.IoBase = (PVOID)Registers;
    Adapter.InterruptMode = E1000InterruptModeMsix;
    Adapter.MsixInfo.VectorCount = 3;

    Message(2, Asserted | ACK_CAUSE | E1000_IMS_TXQE, 0, "a received ACK");
    Message(2, 0, 0, "a cause already read");
    Message(2, Asserted | E1000_IMS_LSC, E1000_IMS_OTHER | E1000_IMS_LSC, "a link change");
    Message(2, Asserted | ACK_CAUSE | E1000_IMS_LSC, E1000_IMS_OTHER | E1000_IMS_LSC, "a link change and an ACK");
    Message(2, Asserted | E1000_IMS_RXO, E1000_IMS_OTHER | E1000_IMS_RXO, "a receive overrun");

    Message(0, 0, E1000_IMS_RXQ0, "a receive message");
    HOST_CHECK_MSG(!CauseReads, "a receive message read the cause register");
    Message(1, 0, E1000_IMS_TXQ0, "a transmit message");
    HOST_CHECK_MSG(!CauseReads, "a transmit message read the cause register");
    return HOST_CHECK_DONE();
}
