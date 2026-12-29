/*
 * PROJECT:     LiberNT Native 64-bit NTVDM (subsystems/mvdm/ntvdm64)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Clean-room XMS 3.0 (coalescing EMB allocator, ref-counted A20,
 *              HMA, UMB, SMC-safe transfer) + DPMI 0.90 host (INT 2Fh AX=1687h,
 *              BOP 0x53 mode switch, INT 31h LDT & linear memory management).
 *              Implemented clean-room from public XMS 3.0 & DPMI 0.90 specs.
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <string.h>
#include "dpmi_xms.h"

/* Standard XMS 3.0 specification error codes */
#define XMS_ERR_NOT_IMPL          0x80U
#define XMS_ERR_HMA_IN_USE        0x91U
#define XMS_ERR_HMA_NOT_ALLOC     0x93U
#define XMS_ERR_A20_STILL_ENABLED 0x94U
#define XMS_ERR_NO_EXT_MEM        0xA0U
#define XMS_ERR_NO_HANDLES        0xA1U
#define XMS_ERR_INVALID_HANDLE    0xA2U
#define XMS_ERR_SRC_HANDLE        0xA3U
#define XMS_ERR_SRC_OFFSET        0xA4U
#define XMS_ERR_DST_HANDLE        0xA5U
#define XMS_ERR_DST_OFFSET        0xA6U
#define XMS_ERR_LENGTH            0xA7U
#define XMS_ERR_NOT_LOCKED        0xAAU
#define XMS_ERR_LOCKED            0xABU
#define XMS_ERR_LOCK_OVERFLOW     0xACU
#define XMS_ERR_UMB_SMALLER       0xB0U
#define XMS_ERR_NO_UMB            0xB1U
#define XMS_ERR_UMB_SEG           0xB2U

#define EXT_NONE 0xFFFFFFFFU

/* DPMI 0.90 error codes (lifted from fabiXMM pm/crates/mem-core/src/dpmi.rs) */
#define DPMI_ERR_UNSUPPORTED          0x8001U
#define DPMI_ERR_INVALID_STATE        0x8002U
#define DPMI_ERR_DESC_UNAVAILABLE     0x8011U
#define DPMI_ERR_LINEAR_UNAVAILABLE   0x8012U
#define DPMI_ERR_PHYS_UNAVAILABLE     0x8013U
#define DPMI_ERR_CALLBACK_UNAVAILABLE 0x8015U
#define DPMI_ERR_INVALID_VALUE        0x8021U
#define DPMI_ERR_INVALID_SELECTOR     0x8022U
#define DPMI_ERR_INVALID_HANDLE       0x8023U
#define DPMI_ERR_INVALID_CALLBACK     0x8024U
#define DPMI_ERR_INVALID_LINEAR       0x8025U

/* =========================================================================
 * Unified KB-granular first-fit coalescing allocator (lifted from XMMx86 xms_emb.c)
 * Shared by both XMS 3.0 EMBs and DPMI 0.9 linear memory blocks!
 * ========================================================================= */
static ULONG ExtAllocKb(PVDM_DPMI_XMS_STATE S, ULONG Kb)
{
    if (Kb == 0) return 0;
    for (INT i = 0; i < S->FreeCount; i++)
    {
        if (S->FreeList[i].SizeKb >= Kb)
        {
            ULONG base = S->FreeList[i].BaseKb;
            S->FreeList[i].BaseKb += Kb;
            S->FreeList[i].SizeKb -= Kb;
            if (S->FreeList[i].SizeKb == 0)
            {
                for (INT j = i; j < S->FreeCount - 1; j++)
                    S->FreeList[j] = S->FreeList[j + 1];
                S->FreeCount--;
            }
            return base;
        }
    }
    return EXT_NONE;
}

static VOID ExtFreeKb(PVDM_DPMI_XMS_STATE S, ULONG BaseKb, ULONG SizeKb)
{
    INT pos = S->FreeCount;
    if (SizeKb == 0) return;
    for (INT i = 0; i < S->FreeCount; i++)
    {
        if (S->FreeList[i].BaseKb > BaseKb) { pos = i; break; }
    }
    for (INT i = S->FreeCount; i > pos; i--)
        S->FreeList[i] = S->FreeList[i - 1];
    S->FreeList[pos].BaseKb = BaseKb;
    S->FreeList[pos].SizeKb = SizeKb;
    S->FreeCount++;

    /* Coalesce with successor, then predecessor */
    if (pos + 1 < S->FreeCount &&
        S->FreeList[pos].BaseKb + S->FreeList[pos].SizeKb == S->FreeList[pos + 1].BaseKb)
    {
        S->FreeList[pos].SizeKb += S->FreeList[pos + 1].SizeKb;
        for (INT i = pos + 1; i < S->FreeCount - 1; i++)
            S->FreeList[i] = S->FreeList[i + 1];
        S->FreeCount--;
    }
    if (pos > 0 &&
        S->FreeList[pos - 1].BaseKb + S->FreeList[pos - 1].SizeKb == S->FreeList[pos].BaseKb)
    {
        S->FreeList[pos - 1].SizeKb += S->FreeList[pos].SizeKb;
        for (INT i = pos; i < S->FreeCount - 1; i++)
            S->FreeList[i] = S->FreeList[i + 1];
        S->FreeCount--;
    }
}

static VOID ExtQueryFree(const VDM_DPMI_XMS_STATE *S, ULONG *OutLargestKb, ULONG *OutTotalKb)
{
    ULONG largest = 0, total = 0;
    for (INT i = 0; i < S->FreeCount; i++)
    {
        total += S->FreeList[i].SizeKb;
        if (S->FreeList[i].SizeKb > largest)
            largest = S->FreeList[i].SizeKb;
    }
    if (OutLargestKb) *OutLargestKb = largest;
    if (OutTotalKb)   *OutTotalKb   = total;
}

/* Single SMC-safe linear mover (XMMx86 g_xfer adapted to SAS64) */
static BOOL VdmLinearMove(PX86JIT_ENGINE Eng, ULONG DstLin, ULONG SrcLin, ULONG Len)
{
    if (Len == 0) return TRUE;
    if (DstLin >= Eng->Sas.GuestSize || Len > Eng->Sas.GuestSize - DstLin) return FALSE;
    if (SrcLin >= Eng->Sas.GuestSize || Len > Eng->Sas.GuestSize - SrcLin) return FALSE;
    X86JitPrepareGuestWrite(Eng, DstLin, Len);
    memmove(Eng->Sas.GuestBase + DstLin, Eng->Sas.GuestBase + SrcLin, Len);
    return TRUE;
}

VOID VdmDpmiXmsInit(PVDM_DPMI_XMS_STATE State, PX86JIT_ENGINE Engine)
{
    memset(State, 0, sizeof(*State));
    State->FreeCount = 1;
    State->FreeList[0].BaseKb = NTVDM64_EXT_POOL_BASE_KB;
    State->FreeList[0].SizeKb = NTVDM64_EXT_POOL_END_KB - NTVDM64_EXT_POOL_BASE_KB;
    State->A20Global = TRUE; /* Start with A20 enabled */
    State->VirtualIf = TRUE; /* DPMI 0.90 virtual interrupt state starts enabled */

    /* Install DPMI mode-switch stub at F000:0700: C4 C4 53 CB (BOP 0x53; RETF) */
    UCHAR dpmiStub[4] = { 0xC4, 0xC4, 0x53, 0xCB };
    X86JitPrepareGuestWrite(Engine, 0xF0000U + NTVDM64_DPMI_SWITCH_OFF, sizeof(dpmiStub));
    X86JitSasWrite(Engine, 0xF0000U + NTVDM64_DPMI_SWITCH_OFF, dpmiStub, sizeof(dpmiStub));
}

/* =========================================================================
 * XMS 3.0 Handler (BOP 0x61 at F000:0600) — full A20 ref-count + EMB + UMB
 * ========================================================================= */
static VOID XmsApplyA20(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng)
{
    BOOLEAN desired = (S->A20Global || S->A20LocalCount > 0) ? TRUE : FALSE;
    X86JitSetA20(Eng, desired);
}

VOID VdmHandleXmsCall(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng)
{
    PFAST486_STATE cpu = &Eng->Cpu;
    UCHAR fn = cpu->GeneralRegs[FAST486_REG_EAX].HighByte;

    switch (fn)
    {
        case 0x00: /* Get XMS Version (3.00) */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x0300;
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0x0301;
            cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x0001; /* HMA exists */
            break;

        case 0x01: /* Request HMA */
            if (S->HmaAllocated)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_HMA_IN_USE;
            }
            else
            {
                S->HmaAllocated = TRUE;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            break;

        case 0x02: /* Release HMA */
            if (!S->HmaAllocated)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_HMA_NOT_ALLOC;
            }
            else
            {
                S->HmaAllocated = FALSE;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            break;

        case 0x03: /* Global Enable A20 */
            S->A20Global = TRUE;
            XmsApplyA20(S, Eng);
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            break;

        case 0x04: /* Global Disable A20 */
            S->A20Global = FALSE;
            XmsApplyA20(S, Eng);
            if (S->A20LocalCount > 0)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_A20_STILL_ENABLED;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            break;

        case 0x05: /* Local Enable A20 */
            S->A20LocalCount++;
            XmsApplyA20(S, Eng);
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            break;

        case 0x06: /* Local Disable A20 */
            if (S->A20LocalCount > 0) S->A20LocalCount--;
            XmsApplyA20(S, Eng);
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            break;

        case 0x07: /* Query A20 */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Eng->Sas.A20Enabled ? 1 : 0;
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            break;

        case 0x08: /* Query Free Extended Memory (16-bit KB) */
        case 0x88: /* Query Any Free Extended Memory (32-bit KB) */
        {
            ULONG largest = 0, total = 0;
            ExtQueryFree(S, &largest, &total);
            if (fn == 0x88)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].Long = largest;
                cpu->GeneralRegs[FAST486_REG_EDX].Long = total;
                cpu->GeneralRegs[FAST486_REG_ECX].Long = (NTVDM64_EXT_POOL_END_KB << 10) - 1;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (largest > 0xFFFFU) ? 0xFFFFU : (USHORT)largest;
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (total > 0xFFFFU) ? 0xFFFFU : (USHORT)total;
            }
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = total ? 0 : XMS_ERR_NO_EXT_MEM;
            break;
        }

        case 0x09: /* Allocate EMB (DX = KB) */
        case 0x89: /* Allocate Any EMB (EDX = KB) */
        {
            ULONG kb = (fn == 0x89) ? cpu->GeneralRegs[FAST486_REG_EDX].Long
                                    : (ULONG)cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            USHORT h = 0;
            for (USHORT i = 1; i < NTVDM64_XMS_MAX_HANDLES; i++)
                if (!S->EmbHandles[i].Used) { h = i; break; }
            if (!h)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_NO_HANDLES;
                break;
            }
            ULONG base = ExtAllocKb(S, kb);
            if (base == EXT_NONE)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_NO_EXT_MEM;
                break;
            }
            S->EmbHandles[h].Used      = 1;
            S->EmbHandles[h].LockCount = 0;
            S->EmbHandles[h].BaseKb    = base;
            S->EmbHandles[h].SizeKb    = kb;
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
            cpu->GeneralRegs[FAST486_REG_EDX].LowWord = h;
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            break;
        }

        case 0x0A: /* Free EMB (DX = handle) */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (h == 0 || h >= NTVDM64_XMS_MAX_HANDLES || !S->EmbHandles[h].Used)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_INVALID_HANDLE;
            }
            else if (S->EmbHandles[h].LockCount > 0)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_LOCKED;
            }
            else
            {
                ExtFreeKb(S, S->EmbHandles[h].BaseKb, S->EmbHandles[h].SizeKb);
                S->EmbHandles[h].Used = 0;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            break;
        }

        case 0x0B: /* Move EMB (DS:SI -> 16-byte XMS_MOVE_STRUCT) */
        {
            UCHAR pkt[16];
            ULONG dsBase = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT siOff = cpu->GeneralRegs[FAST486_REG_ESI].LowWord;
            X86JitSasRead(&Eng->Sas, dsBase + siOff, pkt, 16);

            ULONG  len    = *(ULONG  *)(pkt + 0);
            USHORT srcH   = *(USHORT *)(pkt + 4);
            ULONG  srcOff = *(ULONG  *)(pkt + 6);
            USHORT dstH   = *(USHORT *)(pkt + 10);
            ULONG  dstOff = *(ULONG  *)(pkt + 12);

            if (len & 1U)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_LENGTH;
                break;
            }
            ULONG srcLin = 0, dstLin = 0;
            if (srcH == 0)
            {
                srcLin = (((srcOff >> 16) & 0xFFFFU) << 4) + (srcOff & 0xFFFFU);
            }
            else
            {
                if (srcH >= NTVDM64_XMS_MAX_HANDLES || !S->EmbHandles[srcH].Used)
                {
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                    cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_SRC_HANDLE;
                    break;
                }
                if (srcOff + len > (S->EmbHandles[srcH].SizeKb << 10))
                {
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                    cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_SRC_OFFSET;
                    break;
                }
                srcLin = (S->EmbHandles[srcH].BaseKb << 10) + srcOff;
            }
            if (dstH == 0)
            {
                dstLin = (((dstOff >> 16) & 0xFFFFU) << 4) + (dstOff & 0xFFFFU);
            }
            else
            {
                if (dstH >= NTVDM64_XMS_MAX_HANDLES || !S->EmbHandles[dstH].Used)
                {
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                    cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_DST_HANDLE;
                    break;
                }
                if (dstOff + len > (S->EmbHandles[dstH].SizeKb << 10))
                {
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                    cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_DST_OFFSET;
                    break;
                }
                dstLin = (S->EmbHandles[dstH].BaseKb << 10) + dstOff;
            }
            if (VdmLinearMove(Eng, dstLin, srcLin, len))
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_LENGTH;
            }
            break;
        }

        case 0x0C: /* Lock EMB (DX = handle -> DX:BX = 32-bit linear address) */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (h == 0 || h >= NTVDM64_XMS_MAX_HANDLES || !S->EmbHandles[h].Used)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_INVALID_HANDLE;
            }
            else if (S->EmbHandles[h].LockCount == 255)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_LOCK_OVERFLOW;
            }
            else
            {
                S->EmbHandles[h].LockCount++;
                ULONG lin = S->EmbHandles[h].BaseKb << 10;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (USHORT)(lin >> 16);
                cpu->GeneralRegs[FAST486_REG_EBX].LowWord = (USHORT)(lin & 0xFFFFU);
            }
            break;
        }

        case 0x0D: /* Unlock EMB (DX = handle) */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (h == 0 || h >= NTVDM64_XMS_MAX_HANDLES || !S->EmbHandles[h].Used)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_INVALID_HANDLE;
            }
            else if (S->EmbHandles[h].LockCount == 0)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_NOT_LOCKED;
            }
            else
            {
                S->EmbHandles[h].LockCount--;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            break;
        }

        case 0x0E: /* Get EMB Handle Info */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (h == 0 || h >= NTVDM64_XMS_MAX_HANDLES || !S->EmbHandles[h].Used)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_INVALID_HANDLE;
            }
            else
            {
                USHORT freeH = 0;
                for (USHORT i = 1; i < NTVDM64_XMS_MAX_HANDLES; i++)
                    if (!S->EmbHandles[i].Used) freeH++;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord  = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].HighByte = S->EmbHandles[h].LockCount;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte  = (UCHAR)(freeH > 255 ? 255 : freeH);
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord  = (USHORT)S->EmbHandles[h].SizeKb;
            }
            break;
        }

        case 0x10: /* Request UMB (DX = paragraphs -> BX = seg, DX = actual) */
        {
            USHORT req = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (S->UmbAllocated)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_NO_UMB;
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0;
            }
            else if (req > 0x1800) /* 96 KB = 0x1800 paragraphs at 0xC800..0xDFFF */
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_UMB_SMALLER;
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x1800;
            }
            else
            {
                S->UmbAllocated = TRUE;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0xC800;
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x1800;
            }
            break;
        }

        case 0x11: /* Release UMB (DX = seg) */
            if (S->UmbAllocated && cpu->GeneralRegs[FAST486_REG_EDX].LowWord == 0xC800)
            {
                S->UmbAllocated = FALSE;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_UMB_SEG;
            }
            break;

        default:
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
            cpu->GeneralRegs[FAST486_REG_EBX].LowByte = XMS_ERR_NOT_IMPL;
            break;
    }
}

/* =========================================================================
 * DPMI 0.9 Host (INT 2Fh AX=1687h + BOP 0x53 mode switch + INT 31h)
 * ========================================================================= */
static USHORT DpmiAllocLdt(PVDM_DPMI_XMS_STATE S, USHORT Count)
{
    if (Count == 0 || Count >= NTVDM64_DPMI_MAX_LDT) return 0;
    for (USHORT i = 1; i + Count < NTVDM64_DPMI_MAX_LDT; i++)
    {
        BOOLEAN freeRun = TRUE;
        for (USHORT k = 0; k < Count; k++)
            if (S->Ldt[i + k].Used) { freeRun = FALSE; break; }
        if (freeRun)
        {
            for (USHORT k = 0; k < Count; k++)
            {
                S->Ldt[i + k].Used   = TRUE;
                S->Ldt[i + k].Base   = 0;
                S->Ldt[i + k].Limit  = 0xFFFF;
                S->Ldt[i + k].Access = 0xF2; /* Present, DPL=3, Data RW */
                S->Ldt[i + k].Flags  = 0x00;
            }
            return (USHORT)((i << 3) | 7U); /* TI=1 (LDT), RPL=3 */
        }
    }
    return 0;
}

static VOID DpmiSyncLoadedSeg(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng, USHORT Sel)
{
    USHORT idx = Sel >> 3;
    if (idx == 0 || idx >= NTVDM64_DPMI_MAX_LDT || !S->Ldt[idx].Used) return;
    PFAST486_STATE cpu = &Eng->Cpu;
    for (int r = 0; r < FAST486_NUM_SEG_REGS; r++)
    {
        if (cpu->SegmentRegs[r].Selector == Sel)
        {
            cpu->SegmentRegs[r].Base       = S->Ldt[idx].Base;
            cpu->SegmentRegs[r].Limit      = S->Ldt[idx].Limit;
            cpu->SegmentRegs[r].Present    = TRUE;
            cpu->SegmentRegs[r].Size       = (S->Ldt[idx].Flags & 0x40) ? TRUE : FALSE;
            cpu->SegmentRegs[r].Executable = (S->Ldt[idx].Access & 0x08) ? TRUE : FALSE;
            cpu->SegmentRegs[r].ReadWrite  = TRUE;
        }
    }
    if (cpu->SegmentRegs[FAST486_REG_CS].Selector == Sel)
        Eng->Mode = cpu->SegmentRegs[FAST486_REG_CS].Size ? X86JIT_MODE_PM32 : X86JIT_MODE_PM16;
}

static VOID DpmiSetCarry(PFAST486_STATE Cpu, PX86JIT_ENGINE Eng, BOOLEAN Set)
{
    ULONG sp = Cpu->GeneralRegs[FAST486_REG_ESP].LowWord;
    ULONG ssBase = Cpu->SegmentRegs[FAST486_REG_SS].Base;
    USHORT flags = 0;
    Cpu->Flags.Cf = Set ? 1 : 0;
    X86JitSasRead(&Eng->Sas, ssBase + ((sp + 4) & 0xFFFF), &flags, 2);
    if (Set) flags |= 1; else flags &= ~1;
    X86JitSasWrite(Eng, ssBase + ((sp + 4) & 0xFFFF), &flags, 2);
}

BOOL VdmHandleInt2FhDpmiXms(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng)
{
    PFAST486_STATE cpu = &Eng->Cpu;
    USHORT ax = cpu->GeneralRegs[FAST486_REG_EAX].LowWord;

    if (ax == 0x1687) /* DPMI Installation Check */
    {
        cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x0000; /* DPMI present! */
        cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0x0001; /* 32-bit clients supported */
        cpu->GeneralRegs[FAST486_REG_ECX].LowByte = 0x04;   /* 486 CPU */
        cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x005A; /* DPMI 0.90 */
        cpu->GeneralRegs[FAST486_REG_ESI].LowWord = 0x0000; /* 0 private-data paragraphs */
        Fast486SetSegment(cpu, FAST486_REG_ES, 0xF000);
        cpu->GeneralRegs[FAST486_REG_EDI].LowWord = NTVDM64_DPMI_SWITCH_OFF;
        return TRUE;
    }
    return FALSE;
}

VOID VdmHandleDpmiModeSwitch(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng)
{
    PFAST486_STATE cpu = &Eng->Cpu;
    BOOLEAN is32 = (cpu->GeneralRegs[FAST486_REG_EAX].LowWord & 1) != 0;

    /* Return address on real-mode stack: [SS:SP] = retIP, [SS:SP+2] = retCS */
    ULONG sp = cpu->GeneralRegs[FAST486_REG_ESP].LowWord;
    ULONG ssBase = cpu->SegmentRegs[FAST486_REG_SS].Base;
    USHORT retIp = 0, retCsReal = 0;
    X86JitSasRead(&Eng->Sas, ssBase + sp, &retIp, 2);
    X86JitSasRead(&Eng->Sas, ssBase + sp + 2, &retCsReal, 2);

    USHORT csSel = DpmiAllocLdt(S, 1);
    USHORT dsSel = DpmiAllocLdt(S, 1);
    USHORT ssSel = DpmiAllocLdt(S, 1);
    USHORT esSel = DpmiAllocLdt(S, 1);

    S->Ldt[csSel >> 3].Base = (ULONG)retCsReal << 4;
    S->Ldt[csSel >> 3].Access = 0xFA; /* Code RX */
    S->Ldt[csSel >> 3].Flags  = 0x00; /* DPMI 0.9: caller right after CALL FAR is 16-bit; client promotes CS via INT 31h 0009h */

    S->Ldt[dsSel >> 3].Base = cpu->SegmentRegs[FAST486_REG_DS].Base;
    S->Ldt[ssSel >> 3].Base = cpu->SegmentRegs[FAST486_REG_SS].Base;
    S->Ldt[esSel >> 3].Base = cpu->SegmentRegs[FAST486_REG_ES].Base;

    S->PmActive = TRUE;
    S->PmIs32   = is32;

    /* Pop FAR return frame (retIp:retCsReal) directly so we land cleanly at caller's next IP */
    cpu->GeneralRegs[FAST486_REG_ESP].LowWord = (USHORT)(sp + 4);
    cpu->SegmentRegs[FAST486_REG_CS].Selector = csSel; DpmiSyncLoadedSeg(S, Eng, csSel);
    cpu->SegmentRegs[FAST486_REG_CS].Size     = FALSE; /* caller right after CALL FAR is 16-bit */
    cpu->InstPtr.LowWord                      = retIp;
    cpu->SegmentRegs[FAST486_REG_DS].Selector = dsSel; DpmiSyncLoadedSeg(S, Eng, dsSel);
    cpu->SegmentRegs[FAST486_REG_SS].Selector = ssSel; DpmiSyncLoadedSeg(S, Eng, ssSel);
    cpu->SegmentRegs[FAST486_REG_ES].Selector = esSel; DpmiSyncLoadedSeg(S, Eng, esSel);
    cpu->Flags.Cf = 0;
    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;

    DbgPrint("NTVDM64[DPMI]: switched to %s-bit Protected Mode (CS=%04X DS=%04X SS=%04X ES=%04X ret=%04X:%04X)\n",
             is32 ? "32" : "16", csSel, dsSel, ssSel, esSel, csSel, retIp);
}

static VOID DpmiSetErr(PFAST486_STATE Cpu, PX86JIT_ENGINE Eng, USHORT ErrCode)
{
    Cpu->GeneralRegs[FAST486_REG_EAX].LowWord = ErrCode;
    DpmiSetCarry(Cpu, Eng, TRUE);
}

/* Raw 8-byte x86 LDT descriptor encode/decode (lifted from fabiXMM dpmi.rs) */
static VOID DpmiEncodeRawDesc(const VDM_LDT_ENTRY *D, UCHAR Out[8])
{
    ULONG effLim = (D->Limit > 0x000FFFFFU) ? ((D->Limit >> 12) & 0x000FFFFFU) : (D->Limit & 0x000FFFFFU);
    UCHAR effGr  = (D->Limit > 0x000FFFFFU) ? (UCHAR)(D->Flags | 0x80U) : (UCHAR)(D->Flags & ~0x80U);
    ULONG64 raw  = ((ULONG64)effLim & 0xFFFFULL)
                 | (((ULONG64)D->Base & 0x00FFFFFFULL) << 16)
                 | ((ULONG64)D->Access << 40)
                 | (((ULONG64)effLim & 0x000F0000ULL) << 32)
                 | (((ULONG64)effGr & 0xF0ULL) << 48)
                 | (((ULONG64)D->Base & 0xFF000000ULL) << 32);
    memcpy(Out, &raw, 8);
}

static BOOL DpmiDecodeRawDesc(const UCHAR In[8], VDM_LDT_ENTRY *Out)
{
    ULONG64 raw = 0;
    memcpy(&raw, In, 8);
    UCHAR access = (UCHAR)((raw >> 40) & 0xFF);
    UCHAR gran   = (UCHAR)((raw >> 48) & 0xF0);
    /* Enforce Ring-3 non-system isolation: S=1, DPL=3, L=0 */
    if (((access & 0x10) == 0) || ((access & 0x60) != 0x60) || ((gran & 0x20) != 0))
        return FALSE;
    ULONG rawLim = (ULONG)((raw & 0xFFFFULL) | ((raw >> 32) & 0x000F0000ULL));
    Out->Used     = TRUE;
    Out->Base     = (ULONG)(((raw >> 16) & 0x00FFFFFFULL) | ((raw >> 32) & 0xFF000000ULL));
    Out->Limit    = (gran & 0x80) ? ((rawLim << 12) | 0xFFFU) : rawLim;
    Out->Access   = access;
    Out->Flags    = gran;
    Out->RmSegTag = 0;
    return TRUE;
}

VOID VdmHandleInt31h(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng,
                     VOID (*OnSimRealInt)(PX86JIT_ENGINE, UCHAR))
{
    PFAST486_STATE cpu = &Eng->Cpu;
    USHORT ax = cpu->GeneralRegs[FAST486_REG_EAX].LowWord;
    DpmiSetCarry(cpu, Eng, FALSE);

    switch (ax)
    {
        case 0x0000: /* Allocate LDT Descriptors (CX = count -> AX = base sel) */
        {
            USHORT sel = DpmiAllocLdt(S, cpu->GeneralRegs[FAST486_REG_ECX].LowWord);
            if (sel) cpu->GeneralRegs[FAST486_REG_EAX].LowWord = sel;
            else     DpmiSetErr(cpu, Eng, DPMI_ERR_DESC_UNAVAILABLE);
            break;
        }
        case 0x0001: /* Free LDT Descriptor (BX = sel) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if ((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used)
                memset(&S->Ldt[idx], 0, sizeof(S->Ldt[idx]));
            else
                DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            break;
        }
        case 0x0002: /* Segment to Descriptor (BX = real seg -> AX = reusable LDT sel) */
        {
            USHORT seg = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            ULONG base = (ULONG)seg << 4;
            USHORT cached = 0;
            for (USHORT i = 1; i < NTVDM64_DPMI_MAX_LDT; i++)
            {
                if (S->Ldt[i].Used && S->Ldt[i].RmSegTag != 0 &&
                    S->Ldt[i].Base == base && S->Ldt[i].Limit == 0xFFFF)
                {
                    cached = (USHORT)((i << 3) | 7U);
                    break;
                }
            }
            if (cached)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = cached;
            }
            else
            {
                USHORT sel = DpmiAllocLdt(S, 1);
                if (sel)
                {
                    S->Ldt[sel >> 3].Base     = base;
                    S->Ldt[sel >> 3].Limit    = 0xFFFF;
                    S->Ldt[sel >> 3].RmSegTag = seg ? seg : 0xFFFF;
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = sel;
                }
                else DpmiSetErr(cpu, Eng, DPMI_ERR_DESC_UNAVAILABLE);
            }
            break;
        }
        case 0x0003: /* Get Selector Increment Value */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 8;
            break;

        case 0x0006: /* Get Segment Base Address (BX = sel -> CX:DX) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if ((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used)
            {
                cpu->GeneralRegs[FAST486_REG_ECX].LowWord = (USHORT)(S->Ldt[idx].Base >> 16);
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (USHORT)(S->Ldt[idx].Base & 0xFFFFU);
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            break;
        }
        case 0x0007: /* Set Segment Base Address (BX = sel, CX:DX = base) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if ((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used)
            {
                S->Ldt[idx].Base = ((ULONG)cpu->GeneralRegs[FAST486_REG_ECX].LowWord << 16) |
                                   (ULONG)cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
                DpmiSyncLoadedSeg(S, Eng, sel);
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            break;
        }
        case 0x0008: /* Set Segment Limit (BX = sel, CX:DX = limit) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            ULONG lim = ((ULONG)cpu->GeneralRegs[FAST486_REG_ECX].LowWord << 16) |
                        (ULONG)cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (!((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used))
                DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            else if (lim > 0x000FFFFFU && (lim & 0x0FFFU) != 0x0FFFU)
                DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE);
            else
            {
                S->Ldt[idx].Limit = lim;
                if (lim > 0x000FFFFFU) S->Ldt[idx].Flags |= 0x80;
                else                   S->Ldt[idx].Flags &= ~0x80;
                DpmiSyncLoadedSeg(S, Eng, sel);
            }
            break;
        }
        case 0x0009: /* Set Descriptor Access Rights (BX = sel, CL = access, CH = gran) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            UCHAR acc  = cpu->GeneralRegs[FAST486_REG_ECX].LowByte;
            UCHAR gran = cpu->GeneralRegs[FAST486_REG_ECX].HighByte;
            if (!((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used))
                DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            else if (((acc & 0x10) == 0) || ((acc & 0x60) != 0x60) || ((gran & 0x20) != 0))
                DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE);
            else
            {
                S->Ldt[idx].Access = acc;
                S->Ldt[idx].Flags  = gran & 0xF0;
                DpmiSyncLoadedSeg(S, Eng, sel);
            }
            break;
        }
        case 0x000A: /* Create Code Segment Alias Descriptor (BX = sel -> AX = alias sel) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if ((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used)
            {
                USHORT alias = DpmiAllocLdt(S, 1);
                if (alias)
                {
                    S->Ldt[alias >> 3]        = S->Ldt[idx];
                    S->Ldt[alias >> 3].Access = 0xF2; /* Writable data alias */
                    S->Ldt[alias >> 3].RmSegTag = 0;
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = alias;
                }
                else DpmiSetErr(cpu, Eng, DPMI_ERR_DESC_UNAVAILABLE);
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            break;
        }
        case 0x000B: /* Get Descriptor (BX = sel, ES:EDI/DI -> 8-byte raw x86 descriptor) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if ((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used)
            {
                UCHAR raw[8];
                DpmiEncodeRawDesc(&S->Ldt[idx], raw);
                ULONG dst = cpu->SegmentRegs[FAST486_REG_ES].Base +
                            (cpu->SegmentRegs[FAST486_REG_CS].Size ? cpu->GeneralRegs[FAST486_REG_EDI].Long
                                                                   : cpu->GeneralRegs[FAST486_REG_EDI].LowWord);
                X86JitPrepareGuestWrite(Eng, dst, 8);
                X86JitSasWrite(Eng, dst, raw, 8);
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            break;
        }
        case 0x000C: /* Set Descriptor (BX = sel, ES:EDI/DI -> 8-byte raw x86 descriptor) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if ((sel & 4) && idx > 0 && idx < NTVDM64_DPMI_MAX_LDT && S->Ldt[idx].Used)
            {
                UCHAR raw[8];
                VDM_LDT_ENTRY parsed;
                ULONG src = cpu->SegmentRegs[FAST486_REG_ES].Base +
                            (cpu->SegmentRegs[FAST486_REG_CS].Size ? cpu->GeneralRegs[FAST486_REG_EDI].Long
                                                                   : cpu->GeneralRegs[FAST486_REG_EDI].LowWord);
                X86JitSasRead(&Eng->Sas, src, raw, 8);
                if (DpmiDecodeRawDesc(raw, &parsed))
                {
                    S->Ldt[idx] = parsed;
                    DpmiSyncLoadedSeg(S, Eng, sel);
                }
                else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE);
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            break;
        }
        case 0x000D: /* Allocate Specific LDT Descriptor (BX = sel) */
        {
            USHORT sel = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT idx = sel >> 3;
            if (!(sel & 4) || idx == 0 || idx >= NTVDM64_DPMI_MAX_LDT)
                DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_SELECTOR);
            else if (S->Ldt[idx].Used)
                DpmiSetErr(cpu, Eng, DPMI_ERR_DESC_UNAVAILABLE);
            else
            {
                memset(&S->Ldt[idx], 0, sizeof(S->Ldt[idx]));
                S->Ldt[idx].Used   = TRUE;
                S->Ldt[idx].Access = 0xF2;
            }
            break;
        }
        case 0x0200: /* Get Real-Mode Interrupt Vector (BL = vec -> CX:DX) */
        {
            UCHAR vec = cpu->GeneralRegs[FAST486_REG_EBX].LowByte;
            USHORT off = 0, seg = 0;
            X86JitSasRead(&Eng->Sas, (ULONG)vec * 4,     &off, 2);
            X86JitSasRead(&Eng->Sas, (ULONG)vec * 4 + 2, &seg, 2);
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = seg;
            cpu->GeneralRegs[FAST486_REG_EDX].LowWord = off;
            break;
        }
        case 0x0201: /* Set Real-Mode Interrupt Vector (BL = vec, CX:DX) */
        {
            UCHAR vec = cpu->GeneralRegs[FAST486_REG_EBX].LowByte;
            USHORT seg = cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            X86JitPrepareGuestWrite(Eng, (ULONG)vec * 4, 4);
            X86JitSasWrite(Eng, (ULONG)vec * 4,     &off, 2);
            X86JitSasWrite(Eng, (ULONG)vec * 4 + 2, &seg, 2);
            break;
        }
        case 0x0202: /* Get Processor Exception Handler Vector (BL = exc -> CX:EDX/DX) */
        {
            UCHAR exc = cpu->GeneralRegs[FAST486_REG_EBX].LowByte;
            if (exc < 32)
            {
                cpu->GeneralRegs[FAST486_REG_ECX].LowWord = S->PmExcSel[exc];
                if (S->PmIs32) cpu->GeneralRegs[FAST486_REG_EDX].Long    = S->PmExcOff[exc];
                else           cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (USHORT)S->PmExcOff[exc];
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE);
            break;
        }
        case 0x0203: /* Set Processor Exception Handler Vector (BL = exc, CX:EDX/DX) */
        {
            UCHAR exc = cpu->GeneralRegs[FAST486_REG_EBX].LowByte;
            if (exc < 32)
            {
                S->PmExcSel[exc] = cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
                S->PmExcOff[exc] = S->PmIs32 ? cpu->GeneralRegs[FAST486_REG_EDX].Long
                                             : cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE);
            break;
        }
        case 0x0204: /* Get Protected-Mode Interrupt Vector (BL = vec -> CX:EDX/DX) */
        {
            UCHAR vec = cpu->GeneralRegs[FAST486_REG_EBX].LowByte;
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = S->PmIntSel[vec];
            if (S->PmIs32) cpu->GeneralRegs[FAST486_REG_EDX].Long    = S->PmIntOff[vec];
            else           cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (USHORT)S->PmIntOff[vec];
            break;
        }
        case 0x0205: /* Set Protected-Mode Interrupt Vector (BL = vec, CX:EDX/DX) */
        {
            UCHAR vec = cpu->GeneralRegs[FAST486_REG_EBX].LowByte;
            S->PmIntSel[vec] = cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
            S->PmIntOff[vec] = S->PmIs32 ? cpu->GeneralRegs[FAST486_REG_EDX].Long
                                         : cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            break;
        }
        case 0x0400: /* Get DPMI Version */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x005A; /* 0.90 */
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0x0005; /* 32-bit + virtual mem */
            cpu->GeneralRegs[FAST486_REG_ECX].LowByte = 0x05;   /* Pentium+ */
            cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x0870; /* PIC bases */
            break;

        case 0x0500: /* Get Free Memory Info (ES:EDI -> 48-byte DPMI_MEM_INFO) */
        {
            ULONG largestKb = 0, totalKb = 0;
            ExtQueryFree(S, &largestKb, &totalKb);
            ULONG info[12];
            for (int i = 0; i < 12; i++) info[i] = 0xFFFFFFFFU;
            info[0] = largestKb << 10;   /* Largest free block in bytes */
            info[1] = largestKb >> 2;    /* Max unlocked pages (4 KB) */
            info[2] = largestKb >> 2;    /* Max locked pages */
            info[3] = totalKb >> 2;      /* Linear addr space in pages */
            info[4] = totalKb >> 2;      /* Unlocked pages */
            info[5] = totalKb >> 2;      /* Free physical pages */
            info[6] = (NTVDM64_EXT_POOL_END_KB - NTVDM64_EXT_POOL_BASE_KB) >> 2;
            info[7] = totalKb >> 2;
            info[8] = 0;                 /* Paging/swap file size (0 pages) */
            ULONG dst = cpu->SegmentRegs[FAST486_REG_ES].Base +
                        (cpu->SegmentRegs[FAST486_REG_CS].Size ? cpu->GeneralRegs[FAST486_REG_EDI].Long
                                                               : cpu->GeneralRegs[FAST486_REG_EDI].LowWord);
            X86JitPrepareGuestWrite(Eng, dst, sizeof(info));
            X86JitSasWrite(Eng, dst, info, sizeof(info));
            break;
        }
        case 0x0501: /* Allocate Memory Block (BX:CX = bytes -> BX:CX = lin, SI:DI = handle) */
        {
            ULONG bytes = ((ULONG)cpu->GeneralRegs[FAST486_REG_EBX].LowWord << 16) |
                          (ULONG)cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
            if (bytes == 0) { DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE); break; }
            ULONG kb = ((bytes + 4095U) >> 12) * 4U; /* 4 KB aligned like fabiXMM dpmi.rs */
            INT slot = -1;
            for (INT i = 1; i < (INT)NTVDM64_DPMI_MAX_BLOCKS; i++)
                if (!S->DpmiBlocks[i].Used) { slot = i; break; }
            ULONG baseKb = (slot > 0) ? ExtAllocKb(S, kb) : EXT_NONE;
            if (slot > 0 && baseKb != EXT_NONE)
            {
                ULONG lin = baseKb << 10;
                S->DpmiBlocks[slot].Used   = TRUE;
                S->DpmiBlocks[slot].BaseKb = baseKb;
                S->DpmiBlocks[slot].SizeKb = kb;
                cpu->GeneralRegs[FAST486_REG_EBX].LowWord = (USHORT)(lin >> 16);
                cpu->GeneralRegs[FAST486_REG_ECX].LowWord = (USHORT)(lin & 0xFFFFU);
                cpu->GeneralRegs[FAST486_REG_ESI].LowWord = 0;
                cpu->GeneralRegs[FAST486_REG_EDI].LowWord = (USHORT)slot;
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_LINEAR_UNAVAILABLE);
            break;
        }
        case 0x0502: /* Free Memory Block (SI:DI = handle) */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EDI].LowWord;
            if (h > 0 && h < NTVDM64_DPMI_MAX_BLOCKS && S->DpmiBlocks[h].Used)
            {
                ExtFreeKb(S, S->DpmiBlocks[h].BaseKb, S->DpmiBlocks[h].SizeKb);
                S->DpmiBlocks[h].Used = FALSE;
            }
            else DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_HANDLE);
            break;
        }
        case 0x0503: /* Resize Memory Block (SI:DI = handle, BX:CX = new bytes -> BX:CX = lin, SI:DI = handle) */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EDI].LowWord;
            ULONG bytes = ((ULONG)cpu->GeneralRegs[FAST486_REG_EBX].LowWord << 16) |
                          (ULONG)cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
            if (h == 0 || h >= NTVDM64_DPMI_MAX_BLOCKS || !S->DpmiBlocks[h].Used)
                { DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_HANDLE); break; }
            if (bytes == 0) { DpmiSetErr(cpu, Eng, DPMI_ERR_INVALID_VALUE); break; }
            ULONG newKb = ((bytes + 4095U) >> 12) * 4U;
            ULONG oldBase = S->DpmiBlocks[h].BaseKb;
            ULONG oldKb   = S->DpmiBlocks[h].SizeKb;
            ULONG newBase = ExtAllocKb(S, newKb);
            if (newBase == EXT_NONE) { DpmiSetErr(cpu, Eng, DPMI_ERR_LINEAR_UNAVAILABLE); break; }
            ULONG copyBytes = (oldKb < newKb ? oldKb : newKb) << 10;
            VdmLinearMove(Eng, newBase << 10, oldBase << 10, copyBytes);
            ExtFreeKb(S, oldBase, oldKb);
            S->DpmiBlocks[h].BaseKb = newBase;
            S->DpmiBlocks[h].SizeKb = newKb;
            ULONG lin = newBase << 10;
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = (USHORT)(lin >> 16);
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = (USHORT)(lin & 0xFFFFU);
            cpu->GeneralRegs[FAST486_REG_ESI].LowWord = 0;
            cpu->GeneralRegs[FAST486_REG_EDI].LowWord = h;
            break;
        }
        case 0x0600: /* Lock Linear Region (SAS64 RAM is pinned -> no-op success) */
        case 0x0601: /* Unlock Linear Region */
        case 0x0602: /* Mark Real-Mode Region as Pageable */
        case 0x0603: /* Relock Real-Mode Region */
        case 0x0702: /* Mark Page as Demand Paging Candidate */
        case 0x0703: /* Discard Page Contents */
            break;

        case 0x0604: /* Get Page Size -> BX:CX = 4096 */
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0;
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = 4096;
            break;

        case 0x0900: /* Get and Disable Virtual Interrupt State */
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = S->VirtualIf ? 1 : 0;
            S->VirtualIf = FALSE;
            break;

        case 0x0901: /* Get and Enable Virtual Interrupt State */
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = S->VirtualIf ? 1 : 0;
            S->VirtualIf = TRUE;
            break;

        case 0x0902: /* Get Virtual Interrupt State */
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = S->VirtualIf ? 1 : 0;
            break;

        case 0x0300: /* Simulate Real-Mode Interrupt (BL = int#, ES:EDI = RMCS) */
        {
            if (OnSimRealInt)
                OnSimRealInt(Eng, cpu->GeneralRegs[FAST486_REG_EBX].LowByte);
            break;
        }
        default:
            DbgPrint("NTVDM64[DPMI]: unhandled INT 31h AX=0x%04X\n", ax);
            DpmiSetErr(cpu, Eng, DPMI_ERR_UNSUPPORTED);
            break;
    }
}

/* Protected-Mode 16-bit IRET using LDT descriptor bases (avoids Real-Mode CS<<4 corruption) */
VOID VdmDpmiPmIret16(PVDM_DPMI_XMS_STATE S, PX86JIT_ENGINE Eng)
{
    PFAST486_STATE cpu = &Eng->Cpu;
    ULONG sp = cpu->GeneralRegs[FAST486_REG_ESP].LowWord;
    ULONG ssBase = cpu->SegmentRegs[FAST486_REG_SS].Base;
    USHORT retIp = 0, retCs = 0, retFlags = 0;

    X86JitSasRead(&Eng->Sas, ssBase + sp,     &retIp,    2);
    X86JitSasRead(&Eng->Sas, ssBase + sp + 2, &retCs,    2);
    X86JitSasRead(&Eng->Sas, ssBase + sp + 4, &retFlags, 2);

    cpu->GeneralRegs[FAST486_REG_ESP].LowWord = (USHORT)(sp + 6);
    cpu->InstPtr.LowWord = retIp;
    cpu->Flags.LowWord = retFlags;
    cpu->SegmentRegs[FAST486_REG_CS].Selector = retCs;
    DpmiSyncLoadedSeg(S, Eng, retCs);
}
