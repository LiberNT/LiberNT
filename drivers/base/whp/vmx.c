/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Translate WHP register state to and from the Intel VMCS
 */

#include <ntifs.h>
#include <libernt/whpdevice.h>
#include "vpstate.h"
#include "vmx.h"

/* VMCS encodings from the Intel SDM, appendix B. */
enum
{
    WhpVmcsEsSelector = 0x0800,
    WhpVmcsEfer = 0x2806,
    WhpVmcsEsLimit = 0x4800,
    WhpVmcsGdtrLimit = 0x4810,
    WhpVmcsIdtrLimit = 0x4812,
    WhpVmcsEsAccess = 0x4814,
    WhpVmcsCr0Mask = 0x6000,
    WhpVmcsCr4Mask = 0x6002,
    WhpVmcsCr0Shadow = 0x6004,
    WhpVmcsCr4Shadow = 0x6006,
    WhpVmcsCr0 = 0x6800,
    WhpVmcsCr3 = 0x6802,
    WhpVmcsCr4 = 0x6804,
    WhpVmcsEsBase = 0x6806,
    WhpVmcsGdtrBase = 0x6816,
    WhpVmcsIdtrBase = 0x6818,
    WhpVmcsRsp = 0x681c,
    WhpVmcsRip = 0x681e,
    WhpVmcsRflags = 0x6820
};

typedef struct
{
    WHP_REGISTER_SLOT Index;
    ULONG Field;
} WHP_VMX_REGISTER;

static const WHP_VMX_REGISTER WhpVmxScalar[] =
{
    {WhpRsp, WhpVmcsRsp},
    {WhpRip, WhpVmcsRip},
    {WhpRflags, WhpVmcsRflags},
    {WhpCr3, WhpVmcsCr3},
    {WhpEfer, WhpVmcsEfer}
};

static ULONG
WhpVmxSegmentAccess(USHORT Attributes)
{
    if (!(Attributes & 0x80))
        return 1u << 16; /* VMCS unusable flag */
    return Attributes & 0xf0ff;
}

BOOLEAN
WhpVmxLoadState(const WHP_VP_STATE *State, const WHP_VMX_FIXED_BITS *Fixed)
{
    const WHP_REGISTER_VALUE *Reg = State->Registers;
    /* Unrestricted guest execution allows clearing CR0.PE and CR0.PG. */
    ULONG64 Cr0Fixed0 = Fixed->Cr0Fixed0 & ~((1ULL << 31) | 1);
    ULONG64 Cr0Mask = Cr0Fixed0 | ~Fixed->Cr0Fixed1;
    /* Retain control of host-managed extended state features. */
    ULONG64 Cr4Mask = Fixed->Cr4Fixed0 | ~0x7ffULL | ~Fixed->Cr4Fixed1;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(WhpVmxScalar); Index++)
    {
        if (WhpVmxWrite(WhpVmxScalar[Index].Field, Reg[WhpVmxScalar[Index].Index].Scalar))
            return FALSE;
    }

    for (Index = WhpEs; Index <= WhpTr; Index++)
    {
        const WHP_SEGMENT *Segment = &Reg[Index].Segment;
        ULONG Offset = 2 * (Index - WhpEs);
        ULONG Access = WhpVmxSegmentAccess(Segment->Attributes);

        /* Intel permits type 3 for real-mode CS only with unrestricted guest. */
        if (Index == WhpCs && !(Reg[WhpCr0].Scalar & 1))
            Access = (Access & ~0xfu) | 3;

        if (WhpVmxWrite(WhpVmcsEsSelector + Offset, Segment->Selector) ||
            WhpVmxWrite(WhpVmcsEsBase + Offset, Segment->Base) ||
            WhpVmxWrite(WhpVmcsEsLimit + Offset, Segment->Limit) ||
            WhpVmxWrite(WhpVmcsEsAccess + Offset, Access))
            return FALSE;
    }

    return !(WhpVmxWrite(WhpVmcsGdtrBase, Reg[WhpGdtr].Table.Base) ||
             WhpVmxWrite(WhpVmcsGdtrLimit, Reg[WhpGdtr].Table.Limit) ||
             WhpVmxWrite(WhpVmcsIdtrBase, Reg[WhpIdtr].Table.Base) ||
             WhpVmxWrite(WhpVmcsIdtrLimit, Reg[WhpIdtr].Table.Limit) ||
             WhpVmxWrite(WhpVmcsCr0Mask, Cr0Mask) ||
             WhpVmxWrite(WhpVmcsCr4Mask, Cr4Mask) ||
             WhpVmxWrite(WhpVmcsCr0Shadow, Reg[WhpCr0].Scalar) ||
             WhpVmxWrite(WhpVmcsCr4Shadow, Reg[WhpCr4].Scalar) ||
             WhpVmxWrite(WhpVmcsCr0, (Reg[WhpCr0].Scalar | Cr0Fixed0) & Fixed->Cr0Fixed1) ||
             WhpVmxWrite(WhpVmcsCr4, ((Reg[WhpCr4].Scalar & 0x7ff) |
                                        Fixed->Cr4Fixed0) & Fixed->Cr4Fixed1));
}

static BOOLEAN
WhpVmxReadControl(ULONG ValueField, ULONG MaskField, ULONG ShadowField, ULONG64 *Value)
{
    ULONG_PTR Active, Mask, Shadow;

    if (WhpVmxRead(ValueField, &Active) ||
        WhpVmxRead(MaskField, &Mask) ||
        WhpVmxRead(ShadowField, &Shadow))
        return FALSE;
    *Value = (Active & ~Mask) | (Shadow & Mask);
    return TRUE;
}

BOOLEAN
WhpVmxSaveState(WHP_VP_STATE *State)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG_PTR GdtrLimit, IdtrLimit;
    ULONG Index;


    if (!WhpVmxReadControl(WhpVmcsCr0, WhpVmcsCr0Mask, WhpVmcsCr0Shadow, &Reg[WhpCr0].Scalar) ||
        !WhpVmxReadControl(WhpVmcsCr4, WhpVmcsCr4Mask, WhpVmcsCr4Shadow, &Reg[WhpCr4].Scalar))
        return FALSE;

    for (Index = 0; Index < RTL_NUMBER_OF(WhpVmxScalar); Index++)
    {
        if (WhpVmxRead(WhpVmxScalar[Index].Field, &Reg[WhpVmxScalar[Index].Index].Scalar))
            return FALSE;
    }

    for (Index = WhpEs; Index <= WhpTr; Index++)
    {
        WHP_SEGMENT *Segment = &Reg[Index].Segment;
        ULONG Offset = 2 * (Index - WhpEs);
        ULONG_PTR Selector, Limit, Access;

        if (WhpVmxRead(WhpVmcsEsSelector + Offset, &Selector) ||
            WhpVmxRead(WhpVmcsEsBase + Offset, &Segment->Base) ||
            WhpVmxRead(WhpVmcsEsLimit + Offset, &Limit) ||
            WhpVmxRead(WhpVmcsEsAccess + Offset, &Access))
            return FALSE;
        Segment->Selector = (USHORT)Selector;
        Segment->Limit = (ULONG)Limit;
        Segment->Attributes = (Access & (1u << 16)) ? 0 : (USHORT)(Access & 0xf0ff);
        if (Index == WhpCs && !(Reg[WhpCr0].Scalar & 1) && (Segment->Attributes & 0x80))
            Segment->Attributes |= 8;
    }

    if (WhpVmxRead(WhpVmcsGdtrBase, &Reg[WhpGdtr].Table.Base) ||
        WhpVmxRead(WhpVmcsGdtrLimit, &GdtrLimit) ||
        WhpVmxRead(WhpVmcsIdtrBase, &Reg[WhpIdtr].Table.Base) ||
        WhpVmxRead(WhpVmcsIdtrLimit, &IdtrLimit))
        return FALSE;
    Reg[WhpGdtr].Table.Limit = (USHORT)GdtrLimit;
    Reg[WhpIdtr].Table.Limit = (USHORT)IdtrLimit;
    return TRUE;
}
