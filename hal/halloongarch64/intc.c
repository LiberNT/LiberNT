/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     Line interrupt ownership: EIOINTC, PCH-PIC, PCH-MSI, LIOINTC, IPI
 *
 * The core records thirteen line interrupts in ESTAT.IS [V1-6.1.1]; this file
 * owns everything behind the eight hardware lines (HWI0..HWI7, IS[9:2]). The
 * board controllers are not part of the architecture manual:
 *
 *   EIOINTC   Loongson's extended I/O controller, an IOCSR device with 256
 *             sources. Register map and the "32 sources per HWI pin" routing
 *             are those of Loongson's own drivers (irq-loongson-eiointc.c) and
 *             match QEMU's model (hw/intc/loongarch_extioi.c).
 *   PCH-PIC   the 7A1000 bridge interrupt controller, MMIO, 64 sources:
 *             7A1000 user manual chapter 5.2 Table 65.
 *   PCH-MSI   the bridge MSI receiver: a write of the vector in bits 7:0 to
 *             the window raises the matching EIOINTC source (7A1000 chapter 22,
 *             QEMU loongarch_pch_msi.c).
 *   LIOINTC   the SoC-local controller of 3A/7A boards; absent from QEMU's
 *             virt machine, so it is only used when a platform description
 *             names it. Offsets: irq-loongson-liointc.c.
 *
 * Vector numbering. The HAL publishes the hardware source number as the NT
 * vector, so a driver sees the same number it would in a resource descriptor:
 *   0..255    EIOINTC source, split at PchMsiFirstVector
 *   256..287  LIOINTC source, when that controller exists
 *
 * Provenance: no port source (the HAL's own layout); EIOINTC/PCH-PIC/PCH-MSI/
 * LIOINTC register facts only from drivers/irqchip/irq-loongson-*.c, the
 * 7A1000 manual and QEMU's models; no code copied.
 */

#include <ntifs.h>
#include <ioaccess.h>
#include <ndk/halfuncs.h>
#include <libernt/hal/msi.h>
#include <libernt/hal/acpi_pci.h>
#include "halp.h"

#define HALP_LA64_INVALID_VECTOR      MAXULONG
/* Secondary (GPIO-style) interrupt controllers own 512 vectors above the
 * platform's own 0..287 range; 288..511 stay unused so a future controller
 * with more sources has room. */
#define HALP_LA64_SECONDARY_BASE      512UL

static PUCHAR HalpLa64PchPic;

typedef struct _HALP_LA64_PIN_SHAPE
{
    BOOLEAN Seen;
    BOOLEAN Conflict;
    BOOLEAN Low;
    BOOLEAN Edge;
    BOOLEAN ActiveEdge;
} HALP_LA64_PIN_SHAPE;

static HALP_LA64_PIN_SHAPE HalpLa64Pins[HALP_LA64_PCH_PIC_SOURCES];
static volatile ULONG *HalpLa64LioIntc;
static KSPIN_LOCK HalpLa64PchLock;
static KSPIN_LOCK HalpLa64MsiLock;
static ULONG HalpLa64MsiUsed[HALP_LA64_EIOINTC_GROUPS];
static BOOLEAN HalpLa64EioIntcReady;
static BOOLEAN HalpLa64LioIntcReady;
static BOOLEAN HalpLa64EncodedPins;
static BOOLEAN HalpLa64EncodedCpus;
static ULONG HalpLa64EioEnabled[HALP_LA64_EIOINTC_GROUPS];
static UCHAR HalpLa64MsiBaseVector[HALP_LA64_EIOINTC_SOURCES];
static UCHAR HalpLa64MsiDestination[HALP_LA64_EIOINTC_SOURCES];

static
ULONG
HalpLa64IocsrRead32(
    _In_ ULONG Address)
{
    ULONG Value;

    /* IOCSRRD.W rd, rj: rj holds the 32-bit IOCSR address [V1-4.2.2.1]. */
    __asm__ __volatile__("iocsrrd.w %0, %1" : "=r"(Value) : "r"(Address));
    return Value;
}

static
VOID
HalpLa64IocsrWrite32(
    _In_ ULONG Address,
    _In_ ULONG Value)
{
    __asm__ __volatile__("iocsrwr.w %0, %1"
                         :
                         : "r"(Value), "r"(Address)
                         : "memory");
}

static
ULONG64
HalpLa64IocsrRead64(
    _In_ ULONG Address)
{
    ULONG64 Value;

    __asm__ __volatile__("iocsrrd.d %0, %1" : "=r"(Value) : "r"(Address) : "memory");
    return Value;
}

static
VOID
HalpLa64IocsrWrite64(
    _In_ ULONG Address,
    _In_ ULONG64 Value)
{
    __asm__ __volatile__("iocsrwr.d %0, %1" : : "r"(Value), "r"(Address) : "memory");
}

static
VOID
HalpLa64PchWrite(
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    WRITE_REGISTER_ULONG((volatile ULONG *)(HalpLa64PchPic + Offset), Value);
}

static
ULONG
HalpLa64PchRead(
    _In_ ULONG Offset)
{
    return READ_REGISTER_ULONG((volatile ULONG *)(HalpLa64PchPic + Offset));
}

/* ---------------------------------------------------------------------------
 * Controller programming
 * ------------------------------------------------------------------------ */

VOID
HalpLa64InitializeLocalEio(_In_ ULONG Id)
{
    ULONG Group, Word, Pin;
    BOOLEAN EncodedPins = FALSE;

    if (Id && (HalpLa64Platform.Kind != HALP_LA64_PLATFORM_QA612N0 || Id != HALP_LA64_EIO_NODE_WIDTH))
        goto ClearPending;

    if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0)
    {
        ULONG64 Misc = HalpLa64IocsrRead64(HALP_LA64_IOCSR_MISC_FUNC);

        EncodedPins = (Misc & HALP_LA64_INT_PIN_ENCODE) != 0;
        if (!Id)
            HalpLa64EncodedPins = EncodedPins;
        HalpLa64IocsrWrite64(HALP_LA64_IOCSR_MISC_FUNC, Misc | HALP_LA64_EXT_IOI_ENABLE);
        for (Group = 0; Group < HALP_LA64_EIOINTC_GROUPS; ++Group)
            HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_NODEMAP + Group * 4, 0x00020001u << (2 * Group));
    }

    for (Word = 0; Word < HALP_LA64_EIOINTC_GROUPS / 4; ++Word)
    {
        ULONG Data = 0;

        for (Pin = 0; Pin < 4; ++Pin)
        {
            Group = Word * 4 + Pin;
            ULONG Line = HalpLa64IrqlForVector(Group * 32) - HALP_LA64_IRQL_HWI0;
            Data |= (EncodedPins ? Line : (1u << Line)) << (Pin * 8);
        }
        HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_IPMAP + Word * 4, Data);
    }

    for (Word = 0; Word < HALP_LA64_EIOINTC_SOURCES / 4; ++Word)
        HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_ROUTE + Word * 4, HalpLa64EncodedCpus ? 0 : 0x01010101UL);

    /* Enable all 256 sources in the controller. The per-device gate is the
     * PCH-PIC mask register, which starts fully masked and is opened by
     * HalEnableSystemInterrupt; MSI sources have no second gate. */
    for (Group = 0; Group < HALP_LA64_EIOINTC_GROUPS; ++Group)
    {
        if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0)
            HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_BOUNCE + Group * 4, MAXULONG);
        HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_ENABLE + Group * 4, MAXULONG);
    }

ClearPending:
    /* Retire anything the firmware left pending in this core's in-service
     * register. A stale bit would hold an HWI line asserted with no device
     * behind it, and the first claim would then return a vector no driver
     * owns. */
    for (Group = 0; Group < HALP_LA64_EIOINTC_GROUPS; ++Group)
        HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_COREISR + Group * 4, 0xFFFFFFFFUL);
}

BOOLEAN
HalpLa64InitializeInterruptControllers(VOID)
{
    ULONG Group, Config;

    if (HalpLa64Platform.PchPicBase == 0 && HalpLa64Platform.LioIntcBase == 0)
        return FALSE;
    HalpLa64EncodedCpus = FALSE;
    if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QEMU_VIRT &&
        HalpLa64ReadCpucfg(HALP_LA64_KVM_CPUCFG) == HALP_LA64_KVM_SIGNATURE &&
        (HalpLa64ReadCpucfg(HALP_LA64_KVM_CPUCFG + 4) & HALP_LA64_KVM_EXTIOI) &&
        (HalpLa64IocsrRead32(HALP_LA64_VIRT_FEATURES) & HALP_LA64_VIRT_CPU_ENCODE))
    {
        Config = HalpLa64IocsrRead32(HALP_LA64_VIRT_CONFIG);
        if (!(Config & HALP_LA64_VIRT_ENABLE))
            HalpLa64IocsrWrite32(HALP_LA64_VIRT_CONFIG, Config | HALP_LA64_VIRT_CPU_ENCODE);
        HalpLa64EncodedCpus = (HalpLa64IocsrRead32(HALP_LA64_VIRT_CONFIG) & HALP_LA64_VIRT_CPU_ENCODE) != 0;
    }
    RtlZeroMemory(HalpLa64MsiDestination, sizeof(HalpLa64MsiDestination));
    HalpLa64InitializeLocalEio(0);
    for (Group = 0; Group < HALP_LA64_EIOINTC_GROUPS; ++Group)
        HalpLa64EioEnabled[Group] = MAXULONG;
    KeInitializeSpinLock(&HalpLa64MsiLock);
    HalpLa64EioIntcReady = TRUE;
    return TRUE;
}

BOOLEAN
HalpLa64MapPlatform(VOID)
{
    PHYSICAL_ADDRESS Address;
    ULONG Pin, Offset;

    if (HalpLa64Platform.PchPicBase)
    {
        if (HalpLa64Platform.PchPicLength < 0x400)
            return FALSE;
        Address.QuadPart = (LONGLONG)HalpLa64Platform.PchPicBase;
        HalpLa64PchPic = MmMapIoSpace(Address, HalpLa64Platform.PchPicLength, MmNonCached);
        if (!HalpLa64PchPic)
            return FALSE;

        if ((HalpLa64PchRead(HALP_LA64_PCH_PIC_ID) & 0xFF000000UL) !=
            HALP_LA64_PCH_PIC_ID_VALUE)
        {
            static const CHAR Message[] =
                "\r\nHAL: unexpected Loongson PCH-PIC INT_ID.\r\n";
            const SIZE_T Length = sizeof(Message) - 1;

            DbgPrint("%.*s", (int)Length, Message);
            HalpLa64UartWrite(Message, Length);
            return FALSE;
        }

        /* Everything masked, level triggered, fixed distribution. */
        KeInitializeSpinLock(&HalpLa64PchLock);
        RtlZeroMemory(HalpLa64Pins, sizeof(HalpLa64Pins));
        for (Offset = 0; Offset < HALP_LA64_PCH_PIC_SOURCES / 8; Offset += sizeof(ULONG))
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_MASK + Offset, MAXULONG);
        for (Pin = 0; Pin < HalpLa64Platform.PchMsiFirstVector; ++Pin)
        {
            WRITE_REGISTER_UCHAR(HalpLa64PchPic + HALP_LA64_PCH_PIC_ROUTE + Pin, 1);
            WRITE_REGISTER_UCHAR(HalpLa64PchPic + HALP_LA64_PCH_PIC_HTVEC + Pin, (UCHAR)Pin);
        }
        for (Offset = 0; Offset < HALP_LA64_PCH_PIC_SOURCES / 8; Offset += sizeof(ULONG))
        {
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_CLR + Offset, MAXULONG);
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_EDGE + Offset, 0);
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_POL + Offset, 0);
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_AUTO0 + Offset, 0);
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_AUTO1 + Offset, 0);
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_HTMSI_EN + Offset, MAXULONG);
        }
    }

    if (HalpLa64Platform.LioIntcBase)
    {
        if (HalpLa64Platform.UartFirstIrq - HALP_LA64_LIOINTC_VECTOR_BASE >= HALP_LA64_LIOINTC_SOURCES)
            return FALSE;
        Address.QuadPart = (LONGLONG)HalpLa64Platform.LioIntcBase;
        HalpLa64LioIntc = MmMapIoSpace(Address, HalpLa64Platform.LioIntcLength,
                                       MmNonCached);
        if (!HalpLa64LioIntc)
            return FALSE;
        WRITE_REGISTER_ULONG((volatile ULONG *)((PUCHAR)HalpLa64LioIntc + HALP_LA64_LIOINTC_DISABLE), MAXULONG);
        WRITE_REGISTER_ULONG((volatile ULONG *)((PUCHAR)HalpLa64LioIntc + HALP_LA64_LIOINTC_EDGE),
                             1u << (HalpLa64Platform.UartFirstIrq - HALP_LA64_LIOINTC_VECTOR_BASE));
        HalpLa64LioIntcReady = TRUE;
    }

    return TRUE;
}

BOOLEAN
HalpLa64MapInterruptControllers(VOID)
{
    /* The IPI receiver: accept vector 0 and clear any stale status left by the
     * firmware. Anything else in the status register would raise IS[12] with
     * no owner to clear it. */
    HalpLa64InitializeIpi();
    return TRUE;
}

/* ---------------------------------------------------------------------------
 * Secondary controller vector space
 *
 * halsecondary.h asks the architecture where its secondary-interrupt range
 * starts. The HAL defines that here: the platform's own sources use 0..287, so
 * a registered secondary controller's GSI and internal-vector numbering starts
 * at 512.
 * ------------------------------------------------------------------------ */

ULONG
HalpSecondaryArchGsivBase(VOID)
{
    return HALP_LA64_SECONDARY_BASE;
}

ULONG
HalpSecondaryArchVectorBase(VOID)
{
    return HALP_LA64_SECONDARY_BASE;
}

/* ---------------------------------------------------------------------------
 * Per-source enable/disable
 * ------------------------------------------------------------------------ */

static
VOID
HalpLa64WriteEioNode(ULONG Node, ULONG Register, ULONG Value, ULONG Preserve)
{
    ULONG Target = Node * HALP_LA64_EIO_NODE_WIDTH;
    ULONG64 Command = ((ULONG64)Value << 32) | HALP_LA64_SEND_BLOCKING |
                      (Preserve << HALP_LA64_ANY_SEND_MASK_SHIFT) |
                      (Target << HALP_LA64_IPI_TARGET_SHIFT) | Register;

    HalpLa64IocsrWrite64(HALP_LA64_IOCSR_ANY_SEND, Command);
}

static
VOID
HalpLa64WriteEioEnable(ULONG Group, ULONG Enabled)
{
    ULONG Register = HALP_LA64_EIOINTC_ENABLE + Group * sizeof(ULONG);

    if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0)
        HalpLa64WriteEioNode(0, Register, Enabled, 0);
    else
        HalpLa64IocsrWrite32(Register, Enabled);
}

static
VOID
HalpLa64SetEioEnabled(ULONG Vector, BOOLEAN Enable)
{
    ULONG Group = Vector / 32, Bit = 1u << (Vector % 32);
    KIRQL OldIrql = KeAcquireSpinLockRaiseToSynch(&HalpLa64MsiLock);

    if (Enable)
        HalpLa64EioEnabled[Group] |= Bit;
    else
        HalpLa64EioEnabled[Group] &= ~Bit;
    HalpLa64WriteEioEnable(Group, HalpLa64EioEnabled[Group]);
    KeReleaseSpinLock(&HalpLa64MsiLock, OldIrql);
}

static
VOID
HalpLa64RouteMessage(ULONG Vector, ULONG Id, BOOLEAN SecondNode)
{
    ULONG Group = Vector / 32, Byte = Vector % 4, Shift = Byte * 8;
    ULONG Register = HALP_LA64_EIOINTC_ROUTE + (Vector & ~3u);
    ULONG Node = Id / HALP_LA64_EIO_NODE_WIDTH;
    ULONG Route = (Node << 4) | (1u << (Id % HALP_LA64_EIO_NODE_WIDTH));
    ULONG Enabled = HalpLa64EioEnabled[Group];

    if (HalpLa64MsiDestination[Vector] == Id)
        return;
    HalpLa64WriteEioEnable(Group, Enabled & ~(1u << (Vector % 32)));
    if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0)
    {
        ULONG Preserve = 15u ^ (1u << Byte);

        if (SecondNode)
            HalpLa64WriteEioNode(1, Register, (Route | 0x10u) << Shift, Preserve);
        HalpLa64WriteEioNode(0, Register, Route << Shift, Preserve);
    }
    else
    {
        ULONG Data = HalpLa64IocsrRead32(Register) & ~(0xffu << Shift);

        HalpLa64IocsrWrite32(Register, Data | ((HalpLa64EncodedCpus ? Id : Route) << Shift));
    }
    KeMemoryBarrier();
    HalpLa64WriteEioEnable(Group, Enabled);
    HalpLa64MsiDestination[Vector] = (UCHAR)Id;
}

static
BOOLEAN
HalpLa64IsPchPin(ULONG Vector)
{
    return Vector < HALP_LA64_PCH_PIC_SOURCES && Vector < HalpLa64Platform.PchMsiFirstVector;
}

static
ULONG
HalpLa64WiredVector(ULONG Gsi, BOOLEAN InternalBus)
{
    ULONG Pin = Gsi - HalpLa64Platform.PchGsiBase;

    if (HalpLa64IsPchPin(Pin))
        return Pin;
    if (InternalBus && HalpLa64Platform.LioIntcBase)
    {
        Pin = Gsi - HALP_LA64_LIOINTC_GSI_BASE;
        if (Pin < HALP_LA64_LIOINTC_SOURCES)
            return HALP_LA64_LIOINTC_VECTOR_BASE + Pin;
    }
    return HALP_LA64_INVALID_VECTOR;
}

VOID
NTAPI
HalpSetAcpiInterruptShape(
    _In_ ULONG Gsi,
    _In_ UCHAR Polarity,
    _In_ UCHAR TriggerMode)
{
    ULONG Vector = HalpLa64WiredVector(Gsi, FALSE);
    HALP_LA64_PIN_SHAPE *Shape;
    BOOLEAN Low = Polarity == HAL_ACPI_POLARITY_LOW;
    BOOLEAN Edge = TriggerMode == HAL_ACPI_TRIGGER_EDGE;
    KIRQL OldIrql;

    if (Vector == HALP_LA64_INVALID_VECTOR || !HalpLa64PchPic)
        return;

    OldIrql = KeAcquireSpinLockRaiseToSynch(&HalpLa64PchLock);
    Shape = &HalpLa64Pins[Vector];
    if ((!Low && Polarity != HAL_ACPI_POLARITY_HIGH) ||
        (!Edge && TriggerMode != HAL_ACPI_TRIGGER_LEVEL) ||
        (Shape->Seen && (Shape->Low != Low || Shape->Edge != Edge)))
        Shape->Conflict = TRUE;
    Shape->Seen = TRUE;
    Shape->Low = Low;
    Shape->Edge = Edge;
    KeReleaseSpinLock(&HalpLa64PchLock, OldIrql);
}

static
VOID
HalpLa64UnmaskPin(ULONG Vector)
{
    ULONG Offset = (Vector / 32) * sizeof(ULONG);
    ULONG Bit = 1u << (Vector % 32);
    ULONG Mask = HalpLa64PchRead(HALP_LA64_PCH_PIC_MASK + Offset);
    HALP_LA64_PIN_SHAPE *Shape = &HalpLa64Pins[Vector];
    ULONG Edge, Polarity, NewEdge, NewPolarity;

    if (!(Mask & Bit))
        return;
    if (Shape->Seen)
    {
        Edge = HalpLa64PchRead(HALP_LA64_PCH_PIC_EDGE + Offset);
        Polarity = HalpLa64PchRead(HALP_LA64_PCH_PIC_POL + Offset);
        NewEdge = Shape->Edge && !Shape->Conflict ? Edge | Bit : Edge & ~Bit;
        NewPolarity = Shape->Low && !Shape->Conflict ? Polarity | Bit : Polarity & ~Bit;
        if (NewPolarity != Polarity)
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_POL + Offset, NewPolarity);
        if (NewEdge != Edge)
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_EDGE + Offset, NewEdge);
        if (NewEdge != Edge || NewPolarity != Polarity)
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_CLR + Offset, Bit);
        WriteBooleanRelease(&Shape->ActiveEdge, (NewEdge & Bit) != 0);
    }
    HalpLa64PchWrite(HALP_LA64_PCH_PIC_MASK + Offset, Mask & ~Bit);
}

VOID
HalpLa64EnableControllerSource(
    _In_ ULONG Vector)
{
    KIRQL OldIrql;

    if (Vector < HALP_LA64_EIOINTC_SOURCES && HalpLa64EioIntcReady)
    {
        HalpLa64SetEioEnabled(Vector, TRUE);
        if (HalpLa64IsPchPin(Vector) && HalpLa64PchPic)
        {
            /* PCH-PIC mask: 0 enables. The two 32-bit words cover 64 pins. */
            OldIrql = KeAcquireSpinLockRaiseToSynch(&HalpLa64PchLock);
            HalpLa64UnmaskPin(Vector);
            KeReleaseSpinLock(&HalpLa64PchLock, OldIrql);
        }
    }
    else if (Vector >= HALP_LA64_LIOINTC_VECTOR_BASE &&
             Vector < HALP_LA64_LIOINTC_VECTOR_BASE + HALP_LA64_LIOINTC_SOURCES &&
             HalpLa64LioIntcReady)
    {
        ULONG Source = Vector - HALP_LA64_LIOINTC_VECTOR_BASE;
        ULONG Parent = HalpLa64IrqlForVector(Vector) - HALP_LA64_IRQL_HWI0;
        PUCHAR Base = (PUCHAR)HalpLa64LioIntc;

        WRITE_REGISTER_UCHAR(Base + HALP_LA64_LIOINTC_MAP + Source,
                             (UCHAR)(((HalpLa64EncodedPins ? Parent : (1u << Parent)) << 4) | 1));
        WRITE_REGISTER_ULONG((volatile ULONG *)(Base + HALP_LA64_LIOINTC_ENABLE),
                             1u << Source);
    }
}

VOID
HalpLa64DisableControllerSource(
    _In_ ULONG Vector)
{
    KIRQL OldIrql;

    if (Vector < HALP_LA64_EIOINTC_SOURCES && HalpLa64EioIntcReady)
    {
        if (HalpLa64IsPchPin(Vector) && HalpLa64PchPic)
        {
            OldIrql = KeAcquireSpinLockRaiseToSynch(&HalpLa64PchLock);
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_MASK + (Vector / 32) * 4,
                             HalpLa64PchRead(HALP_LA64_PCH_PIC_MASK +
                                             (Vector / 32) * 4) |
                             (1u << (Vector % 32)));
            KeReleaseSpinLock(&HalpLa64PchLock, OldIrql);
        }
        HalpLa64SetEioEnabled(Vector, FALSE);
    }
    else if (Vector >= HALP_LA64_LIOINTC_VECTOR_BASE &&
             Vector < HALP_LA64_LIOINTC_VECTOR_BASE + HALP_LA64_LIOINTC_SOURCES &&
             HalpLa64LioIntcReady)
    {
        ULONG Source = Vector - HALP_LA64_LIOINTC_VECTOR_BASE;

        WRITE_REGISTER_ULONG((volatile ULONG *)((PUCHAR)HalpLa64LioIntc +
                                                HALP_LA64_LIOINTC_DISABLE),
                             1u << Source);
    }
}

/* ---------------------------------------------------------------------------
 * Claim and complete
 * ------------------------------------------------------------------------ */

/* Called from the kernel's IS[9:2] dispatch with interrupts masked at
 * SYNCH_LEVEL. Returns the source number, or HALP_LA64_INVALID_VECTOR when no
 * source is pending (a shared-line notification from a source another CPU
 * already acknowledged). */
ULONG
NTAPI
HalpLa64ClaimInterrupt(VOID)
{
    ULONG Group, Pending, Bit, Vector;

    if (HalpLa64EioIntcReady)
    {
        for (Group = 0; Group < HALP_LA64_EIOINTC_GROUPS; ++Group)
        {
            Pending = HalpLa64IocsrRead32(HALP_LA64_EIOINTC_COREISR + Group * 4);
            if (!Pending)
                continue;
            Bit = 0;
            while (!(Pending & (1u << Bit)))
                ++Bit;
            Vector = Group * 32 + Bit;
            if (HalpLa64IsPchPin(Vector))
            {
                if (!ReadBooleanAcquire(&HalpLa64Pins[Vector].ActiveEdge))
                    return Vector;
                HalpLa64PchWrite(HALP_LA64_PCH_PIC_CLR + Group * 4, 1u << Bit);
            }
            HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_COREISR + Group * 4, 1u << Bit);
            return Vector;
        }
    }

    if (HalpLa64LioIntcReady && KeGetCurrentProcessorNumber() == 0)
    {
        ULONG Core = (ULONG)(HalpLa64BootCpuId % HALP_LA64_LIOINTC_CORES);

        Pending = READ_REGISTER_ULONG((volatile ULONG *)((PUCHAR)HalpLa64LioIntc +
                                                         HALP_LA64_LIOINTC_STATUS(Core)));
        if (Pending)
        {
            Bit = 0;
            while (!(Pending & (1u << Bit)))
                ++Bit;
            if (HALP_LA64_LIOINTC_VECTOR_BASE + Bit == HalpLa64Platform.UartFirstIrq)
                WRITE_REGISTER_ULONG((volatile ULONG *)((PUCHAR)HalpLa64LioIntc + HALP_LA64_LIOINTC_DISABLE),
                                     1u << Bit);
            return HALP_LA64_LIOINTC_VECTOR_BASE + Bit;
        }
    }
    return HALP_LA64_INVALID_VECTOR;
}

/* Write one to the source's bit in the per-core in-service register. That is
 * how EIOINTC drops the source and, with no other bit of the group pending,
 * lowers the HWI line (hw/intc/loongarch_extioi.c COREISR write path). */
VOID
NTAPI
HalpLa64CompleteInterrupt(
    _In_ ULONG Vector)
{
    if (HalpLa64IsPchPin(Vector) && HalpLa64EioIntcReady)
    {
        if (ReadBooleanAcquire(&HalpLa64Pins[Vector].ActiveEdge))
            return;
        HalpLa64IocsrWrite32(HALP_LA64_EIOINTC_COREISR + (Vector / 32) * 4,
                             1u << (Vector % 32));
        if (HalpLa64PchPic)
        {
            /* Edge-triggered PCH-PIC inputs latch in INTIRR and need the
             * write-one-to-clear register; for level inputs this write has no
             * effect and the line drops when the device acknowledges. */
            HalpLa64PchWrite(HALP_LA64_PCH_PIC_CLR + (Vector / 32) * 4,
                             1u << (Vector % 32));
        }
    }
    else if (HalpLa64LioIntcReady && Vector == HalpLa64Platform.UartFirstIrq &&
             Vector - HALP_LA64_LIOINTC_VECTOR_BASE < HALP_LA64_LIOINTC_SOURCES)
    {
        ULONG Bit = 1u << (Vector - HALP_LA64_LIOINTC_VECTOR_BASE);
        PUCHAR Base = (PUCHAR)HalpLa64LioIntc;

        WRITE_REGISTER_ULONG((volatile ULONG *)(Base + HALP_LA64_LIOINTC_ENABLE), Bit);
    }
}

/* ---------------------------------------------------------------------------
 * IPI
 * ------------------------------------------------------------------------ */

VOID
HalpLa64InitializeIpi(VOID)
{
    HalpLa64IocsrWrite32(HALP_LA64_IPI_CLEAR, MAXULONG);
    HalpLa64IocsrWrite32(HALP_LA64_IPI_ENABLE, 1u << HALP_LA64_IPI_VECTOR);
}

VOID
HalpLa64StartCore(
    _In_ ULONG Id,
    _In_ ULONG64 Entry)
{
    ULONG Target = HALP_LA64_SEND_BLOCKING | (Id << HALP_LA64_IPI_TARGET_SHIFT);

    KeMemoryBarrier();
    HalpLa64IocsrWrite64(HALP_LA64_MBOX_SEND, (Entry & 0xFFFFFFFF00000000ULL) | Target | HALP_LA64_MBOX_HIGH);
    HalpLa64IocsrWrite64(HALP_LA64_MBOX_SEND, (Entry << 32) | Target);
    KeMemoryBarrier();
    HalpLa64IocsrWrite32(HALP_LA64_IPI_SEND, Target | HALP_LA64_IPI_VECTOR);
}

VOID
NTAPI
HalpLa64IpiSend(
    _In_ KAFFINITY Targets)
{
    ULONG Cpu;

    for (Cpu = 0; Cpu < MAXIMUM_PROCESSORS; ++Cpu)
    {
        ULONG Id, Value;

        if (!(Targets & ((KAFFINITY)1 << Cpu)))
            continue;
        Id = HalpLa64QueryProcessorId(Cpu);
        if (Id == MAXULONG)
            continue;
        Value = HALP_LA64_SEND_BLOCKING | (Id << HALP_LA64_IPI_TARGET_SHIFT) |
                (HALP_LA64_IPI_VECTOR & HALP_LA64_IPI_VECTOR_MASK);
        HalpLa64IocsrWrite32(HALP_LA64_IPI_SEND, (ULONG)Value);
    }
}

BOOLEAN
NTAPI
HalpLa64IpiAcknowledge(VOID)
{
    /* The status register is per-core and reached at its own address; writing
     * one to a status bit clears it and drops IS[12]. */
    ULONG Status = HalpLa64IocsrRead32(HALP_LA64_IPI_STATUS);

    HalpLa64IocsrWrite32(HALP_LA64_IPI_CLEAR, Status);
    KeMemoryBarrier();
    return (Status & (1u << HALP_LA64_IPI_VECTOR)) != 0;
}

VOID
NTAPI
HalRequestIpi(
    _In_ KAFFINITY Targets)
{
    HalpLa64IpiSend(Targets);
}

/* ---------------------------------------------------------------------------
 * Line-interrupt HAL entry points
 * ------------------------------------------------------------------------ */

NTSTATUS
NTAPI
HalpGetMessageRoutingInfo(
    _Inout_ PHAL_MESSAGE_ROUTING_INFO RoutingInfo)
{
    KIRQL OldIrql;
    ULONG Count, Vector, Mask, Cpu = 0, Id = 0, Limit, Index;
    KAFFINITY Candidates = 0;
    ULONG Choices = 0, Choice;
    BOOLEAN SecondNode = FALSE;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (!RoutingInfo || RoutingInfo->Version != HAL_MESSAGE_ROUTING_INFO_VERSION)
        return STATUS_INVALID_PARAMETER;
    if (!HalpLa64EioIntcReady || !HalpLa64Platform.PchMsiBase)
        return STATUS_NOT_SUPPORTED;

    Count = RoutingInfo->MessageCount;
    if (!Count || (Count & (Count - 1)))
        return STATUS_INVALID_PARAMETER;
    if (Count > 32)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (RoutingInfo->Flags != HAL_MSI_ROUTING_RELEASE_VECTOR)
    {
        Candidates = KeQueryActiveProcessors();
        if (HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0)
        {
            for (Cpu = 0; Cpu < MAXIMUM_PROCESSORS; ++Cpu)
            {
                if ((Candidates & ((KAFFINITY)1 << Cpu)) &&
                    HalpLa64QueryProcessorId(Cpu) == HALP_LA64_EIO_NODE_WIDTH)
                {
                    SecondNode = TRUE;
                    break;
                }
            }
            Limit = SecondNode ? 2 * HALP_LA64_EIO_NODE_WIDTH : HALP_LA64_EIO_NODE_WIDTH;
        }
        else
        {
            Limit = HalpLa64EncodedCpus ? 256 : HALP_LA64_EIO_NODE_WIDTH;
        }
        if (RoutingInfo->TargetProcessors)
            Candidates &= RoutingInfo->TargetProcessors;
        for (Cpu = 0; Cpu < MAXIMUM_PROCESSORS; ++Cpu)
        {
            if (!(Candidates & ((KAFFINITY)1 << Cpu)))
                continue;
            if (HalpLa64QueryProcessorId(Cpu) < Limit)
                ++Choices;
            else
                Candidates &= ~((KAFFINITY)1 << Cpu);
        }
        if (!Choices)
            return STATUS_NOT_SUPPORTED;
    }

    Vector = RoutingInfo->Vector;
    Mask = MAXULONG >> (32 - Count);
    OldIrql = KeAcquireSpinLockRaiseToSynch(&HalpLa64MsiLock);
    if (RoutingInfo->Flags == HAL_MSI_ROUTING_ALLOCATE_VECTOR)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        for (Vector = HalpLa64Platform.PchMsiFirstVector;
             Vector <= HALP_LA64_EIOINTC_SOURCES - Count;
             Vector += Count)
        {
            if (HalpLa64MsiUsed[Vector / 32] & (Mask << (Vector % 32)))
                continue;
            HalpLa64MsiUsed[Vector / 32] |= Mask << (Vector % 32);
            for (Index = 0; Index < Count; ++Index)
                HalpLa64MsiBaseVector[Vector + Index] = (UCHAR)Vector;
            Status = STATUS_SUCCESS;
            break;
        }
    }
    else if (Vector >= HalpLa64Platform.PchMsiFirstVector &&
             Vector <= HALP_LA64_EIOINTC_SOURCES - Count && !(Vector & (Count - 1)))
    {
        Mask <<= Vector % 32;
        if ((HalpLa64MsiUsed[Vector / 32] & Mask) == Mask)
        {
            if (RoutingInfo->Flags == HAL_MSI_ROUTING_RELEASE_VECTOR && Count == 1)
            {
                HalpLa64MsiUsed[Vector / 32] &= ~Mask;
                Status = STATUS_SUCCESS;
            }
            else if (RoutingInfo->Flags == 0)
            {
                Status = STATUS_SUCCESS;
            }
        }
    }
    if (NT_SUCCESS(Status) && RoutingInfo->Flags != HAL_MSI_ROUTING_RELEASE_VECTOR)
    {
        Choice = (HalpLa64MsiBaseVector[Vector] - HalpLa64Platform.PchMsiFirstVector) % Choices;
        for (Cpu = 0; Cpu < MAXIMUM_PROCESSORS; ++Cpu)
        {
            if (!(Candidates & ((KAFFINITY)1 << Cpu)))
                continue;
            if (!Choice)
                break;
            --Choice;
        }
        Id = HalpLa64QueryProcessorId(Cpu);
        for (Index = 0; Index < Count; ++Index)
            HalpLa64RouteMessage(Vector + Index, Id, SecondNode);
    }
    KeReleaseSpinLock(&HalpLa64MsiLock, OldIrql);
    if (!NT_SUCCESS(Status) || RoutingInfo->Flags == HAL_MSI_ROUTING_RELEASE_VECTOR)
        return Status;

    RoutingInfo->Vector = Vector;
    RoutingInfo->Irql = (KIRQL)HalpLa64IrqlForVector(Vector);
    RoutingInfo->TargetProcessors = (KAFFINITY)1 << Cpu;
    RoutingInfo->DestinationId = Id;
    RoutingInfo->MessageAddress.QuadPart = (LONGLONG)HalpLa64Platform.PchMsiBase;
    RoutingInfo->MessageData = (USHORT)Vector;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalGetMessageRoutingInfo(
    _Inout_ PHAL_MESSAGE_ROUTING_INFO RoutingInfo)
{
    return HalpGetMessageRoutingInfo(RoutingInfo);
}

BOOLEAN
NTAPI
HalEnableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql,
    _In_ KINTERRUPT_MODE InterruptMode)
{
    UNREFERENCED_PARAMETER(Irql);
    UNREFERENCED_PARAMETER(InterruptMode);
    if (!HalpLa64ValidVector(Vector))
        return FALSE;
    HalpLa64EnableControllerSource(Vector);
    return TRUE;
}

VOID
NTAPI
HalDisableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql)
{
    UNREFERENCED_PARAMETER(Irql);
    if (HalpLa64ValidVector(Vector))
        HalpLa64DisableControllerSource(Vector);
}

BOOLEAN
NTAPI
HalBeginSystemInterrupt(
    _In_ KIRQL Irql,
    _In_ ULONG Vector,
    _Out_ PKIRQL OldIrql)
{
    UNREFERENCED_PARAMETER(Vector);

    if (Irql <= KeGetCurrentIrql())
        return FALSE;
    *OldIrql = KfRaiseIrql(Irql);
    return TRUE;
}

VOID
NTAPI
HalEndSystemInterrupt(
    _In_ KIRQL OldIrql,
    _In_ PKTRAP_FRAME TrapFrame)
{
    UNREFERENCED_PARAMETER(TrapFrame);
    KfLowerIrql(OldIrql);
}

ULONG
NTAPI
HalGetInterruptVector(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ ULONG BusInterruptLevel,
    _In_ ULONG BusInterruptVector,
    _Out_ PKIRQL Irql,
    _Out_ PKAFFINITY Affinity)
{
    ULONG FirstBus, LastBus, Vector;

    if (Irql && Affinity && InterfaceType == Internal)
    {
        Vector = HalpSecondaryTranslateGsi(BusInterruptLevel);
        if (Vector != (ULONG)-1)
        {
            *Irql = HalpSecondaryIrql(Vector);
            *Affinity = 1;
            return Vector;
        }
    }
    if (!Irql || !Affinity || BusInterruptLevel != BusInterruptVector)
        return 0;
    Vector = BusInterruptLevel;
    if (InterfaceType == PCIBus)
    {
        if (!HalpLa64GetPciBusRange(&FirstBus, &LastBus) ||
            BusNumber < FirstBus || BusNumber > LastBus)
            return 0;
    }
    else if (InterfaceType != Internal)
    {
        return 0;
    }
    Vector = HalpLa64WiredVector(Vector, InterfaceType == Internal);
    if (!HalpLa64ValidVector(Vector))
        return 0;

    *Irql = HalpLa64IrqlForVector(Vector);
    *Affinity = 1; /* Every external source is routed to core 0. */
    return Vector;
}

/* The software-interrupt lines are the two ESTAT.IS bits the core marks RW
 * [V1-7.4.6]; every other IS bit is read-only. SWI0 carries APC delivery and
 * SWI1 carries DISPATCH delivery, so the kernel can still distinguish "APC
 * pending" from "DPC pending" from ESTAT alone. */
VOID
FASTCALL
HalRequestSoftwareInterrupt(
    _In_ KIRQL Irql)
{
    ULONG Bit = (Irql <= APC_LEVEL) ? HALP_LA64_IRQ_SWI0 : HALP_LA64_IRQ_SWI1;

    ULONG Value = 1u << Bit;

    __asm__ __volatile__("csrxchg %0, %1, %2"
                         : "+r"(Value)
                         : "r"(1u << Bit),
                           "i"(HALP_LA64_CSR_ESTAT)
                         : "memory");
}

VOID
FASTCALL
HalClearSoftwareInterrupt(
    _In_ KIRQL Irql)
{
    ULONG Bit = (Irql <= APC_LEVEL) ? HALP_LA64_IRQ_SWI0 : HALP_LA64_IRQ_SWI1;

    ULONG Value = 0;

    /* csrxchg with a zero value and a one-bit mask clears only that bit. */
    __asm__ __volatile__("csrxchg %0, %1, %2"
                         : "+r"(Value)
                         : "r"(1u << Bit), "i"(HALP_LA64_CSR_ESTAT)
                         : "memory");
}

VOID NTAPI KiLa64SendSoftwareInterrupt(_In_ KAFFINITY TargetSet, _In_ KIRQL Irql);

VOID
NTAPI
HalSendSoftwareInterrupt(
    _In_ KAFFINITY TargetSet,
    _In_ KIRQL Irql)
{
    KiLa64SendSoftwareInterrupt(TargetSet, Irql);
}
