/*
 * PROJECT:     LiberNT Alpha64 Native 64-bit NTVDM (subsystems/mvdm/ntvdm64)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Stage 1 native Alpha64 16-bit MS-DOS Virtual Machine built on
 *              sdk/lib/x86jit (Tier 0 fast486 + SAS64 + clean-room DOS/BIOS/XMS).
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <ndk/ntndk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <x86jit.h>
#include <x86jit_tier2.h>
#include <wow16to64.h>
#include "dpmi_xms.h"

/* Custom internal BOP for IVT BIOS/DOS interrupt stubs in F000:xxxx */
#define BOP_NTVDM64_INT      0x60
#define BOP_NTVDM64_XMS_CALL 0x61
#define BOP_NT_DOS           0x50
#define BOP_NT_WOW           0x51
#define BOP_NT_XMS           0x52
#define BOP_NT_DPMI          0x53
#define BOP_NT_CMD           0x54
#define BOP_NT_UNSIMULATE    0xFE

/* Memory map constants (paragraphs = 16-byte units) */
#define ROM_SEG              0xF000
#define IVT_STUB_BASE        0x0000 /* 256 * 5 bytes = 0x0500 bytes at F000:0000 */
#define XMS_ENTRY_OFF        0x0600 /* F000:0600: C4 C4 61 CB (BOP XMS; RETF) */
#define SYSVARS_SEG          0x0070
#define SYSVARS_OFF          0x0026 /* List of Lists (INT 21h AH=52h -> ES:BX) */
#define FIRST_MCB_SEG        0x0200 /* Conventional memory starts at 0200:0000 (8 KB) */
#define TOP_CONV_SEG         0xA000 /* 640 KB conventional top */

#define MAX_DOS_HANDLES      64

typedef struct _NTVDM64_STATE
{
    X86JIT_ENGINE Engine;
    USHORT CurrentPsp;
    USHORT DtaSeg;
    USHORT DtaOff;
    UCHAR  ExitCode;
    BOOLEAN Exited;
    HANDLE DosHandles[MAX_DOS_HANDLES];
    char   LineBuf[256];
    ULONG  LineLen;
    ULONG  XmsFreeKb;
    /* Virtual 8254 PIT (1.193182 MHz QPC-backed) for CheckIt/Landmark/TopBench */
    LARGE_INTEGER PitQpcStart;
    LARGE_INTEGER PitQpcFreq;
    USHORT PitLatch[3];
    UCHAR  PitLatched[3];
    UCHAR  PitReadHi[3];
    USHORT PitReload[3];
    /* Clean-room XMS 3.0 + DPMI 0.90 host */
    VDM_DPMI_XMS_STATE DpmiXms;
    /* Optional FreeDOS virtual FAT16 disk (INT 13h) + INT 2Fh host-folder redirector (Z:) */
    HANDLE DiskFile;
    ULONG  DiskSectors;
    char   MountDir[MAX_PATH];
    HANDLE RedirFiles[16];
    HANDLE RedirFindHandle;
} NTVDM64_STATE, *PNTVDM64_STATE;

static USHORT VdmPitReadCounter(PNTVDM64_STATE Vdm, int ch)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    ULONG64 elapsedQpc = (ULONG64)(now.QuadPart - Vdm->PitQpcStart.QuadPart);
    ULONG64 freq = Vdm->PitQpcFreq.QuadPart ? (ULONG64)Vdm->PitQpcFreq.QuadPart : 1000000ULL;
    /* 1,193,182 Hz countdown timer (modulo 65536 or PitReload[ch]) */
    ULONG64 ticks = (elapsedQpc * 1193182ULL) / freq;
    ULONG reload = Vdm->PitReload[ch] ? (ULONG)Vdm->PitReload[ch] : 65536U;
    return (USHORT)(reload - (ticks % reload));
}

static VOID VdmOnIoRead(PX86JIT_ENGINE Engine, USHORT Port, PVOID Buffer, ULONG DataCount, UCHAR DataSize)
{
    PNTVDM64_STATE vdm = (PNTVDM64_STATE)Engine->UserContext;
    PUCHAR dst = (PUCHAR)Buffer;
    if (!dst || !DataCount || !DataSize) return;
    if (Port >= 0x40 && Port <= 0x42 && DataSize == 1)
    {
        int ch = Port - 0x40;
        for (ULONG i = 0; i < DataCount; i++)
        {
            USHORT val = vdm->PitLatched[ch] ? vdm->PitLatch[ch] : VdmPitReadCounter(vdm, ch);
            if (!vdm->PitReadHi[ch])
            {
                dst[i] = (UCHAR)(val & 0xFF);
                vdm->PitReadHi[ch] = 1;
            }
            else
            {
                dst[i] = (UCHAR)((val >> 8) & 0xFF);
                vdm->PitReadHi[ch] = 0;
                vdm->PitLatched[ch] = 0;
            }
        }
        return;
    }
    memset(Buffer, 0xFF, (SIZE_T)DataCount * DataSize);
}

static VOID VdmOnIoWrite(PX86JIT_ENGINE Engine, USHORT Port, PVOID Buffer, ULONG DataCount, UCHAR DataSize)
{
    PNTVDM64_STATE vdm = (PNTVDM64_STATE)Engine->UserContext;
    const UCHAR *src = (const UCHAR *)Buffer;
    if (!src || !DataCount || !DataSize) return;
    if (Port == 0x43 && DataSize == 1)
    {
        UCHAR cmd = src[DataCount - 1];
        int ch = (cmd >> 6) & 3;
        if (ch < 3 && ((cmd & 0x30) == 0))
        {
            /* Counter latch command */
            vdm->PitLatch[ch]   = VdmPitReadCounter(vdm, ch);
            vdm->PitLatched[ch] = 1;
            vdm->PitReadHi[ch]  = 0;
        }
        else if (ch < 3)
        {
            vdm->PitReadHi[ch]  = 0;
            vdm->PitLatched[ch] = 0;
        }
    }
    else if (Port >= 0x40 && Port <= 0x42 && DataSize == 1)
    {
        int ch = Port - 0x40;
        for (ULONG i = 0; i < DataCount; i++)
        {
            if (!vdm->PitReadHi[ch]) { vdm->PitReload[ch] = (vdm->PitReload[ch] & 0xFF00) | src[i]; vdm->PitReadHi[ch] = 1; }
            else                     { vdm->PitReload[ch] = (vdm->PitReload[ch] & 0x00FF) | ((USHORT)src[i] << 8); vdm->PitReadHi[ch] = 0; }
        }
    }
}

static VOID VdmFlushLine(PNTVDM64_STATE Vdm)
{
    if (Vdm->LineLen > 0)
    {
        Vdm->LineBuf[Vdm->LineLen] = '\0';
        DbgPrint("NTVDM64[DOS]: %s\n", Vdm->LineBuf);
        Vdm->LineLen = 0;
    }
}

static VOID VdmPutChar(PNTVDM64_STATE Vdm, char ch)
{
    DWORD written = 0;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut && hOut != INVALID_HANDLE_VALUE)
        WriteFile(hOut, &ch, 1, &written, NULL);

    if (ch == '\r')
        return;
    if (ch == '\n')
    {
        VdmFlushLine(Vdm);
        return;
    }
    if (Vdm->LineLen < sizeof(Vdm->LineBuf) - 1)
        Vdm->LineBuf[Vdm->LineLen++] = ch;
    else
    {
        VdmFlushLine(Vdm);
        Vdm->LineBuf[Vdm->LineLen++] = ch;
    }
}

static VOID VdmSetCarry(PFAST486_STATE Cpu, BOOLEAN Set)
{
    /* Update CF in the IRET frame on the guest stack so IRET preserves it! */
    ULONG sp = Cpu->GeneralRegs[FAST486_REG_ESP].LowWord;
    ULONG ssBase = Cpu->SegmentRegs[FAST486_REG_SS].Base;
    USHORT flags = 0;
    PX86JIT_ENGINE eng = (PX86JIT_ENGINE)((PUCHAR)Cpu - FIELD_OFFSET(X86JIT_ENGINE, Cpu));

    Cpu->Flags.Cf = Set ? 1 : 0;
    X86JitSasRead(&eng->Sas, ssBase + ((sp + 4) & 0xFFFF), &flags, 2);
    if (Set) flags |= 1; else flags &= ~1;
    X86JitSasWrite(eng, ssBase + ((sp + 4) & 0xFFFF), &flags, 2);
}

/* -------------------------------------------------------------------------
 * MCB Conventional Memory Manager (640 KB chain starting at FIRST_MCB_SEG)
 * ------------------------------------------------------------------------- */
#pragma pack(push, 1)
typedef struct _DOS_MCB
{
    UCHAR  Type;  /* 'M' = more blocks, 'Z' = last block */
    USHORT Owner; /* 0 = free, PSP segment = owned */
    USHORT Size;  /* Size in paragraphs (excluding MCB paragraph itself) */
    UCHAR  Reserved[3];
    CHAR   Name[8];
} DOS_MCB;
#pragma pack(pop)

static VOID VdmWriteMcb(PX86JIT_ENGINE Eng, USHORT Seg, const DOS_MCB *Mcb)
{
    X86JitSasWrite(Eng, (ULONG)Seg << 4, Mcb, sizeof(*Mcb));
}

static VOID VdmReadMcb(const X86JIT_ENGINE *Eng, USHORT Seg, DOS_MCB *Mcb)
{
    X86JitSasRead(&Eng->Sas, (ULONG)Seg << 4, Mcb, sizeof(*Mcb));
}

static VOID VdmInitDosMemoryAndBios(PNTVDM64_STATE Vdm)
{
    PX86JIT_ENGINE eng = &Vdm->Engine;
    DOS_MCB mcb;

    /* 1. Install 256 IVT vectors -> F000:(vec*5) = C4 C4 60 <vec> CF (BOP_INT; IRET) */
    for (ULONG vec = 0; vec < 256; vec++)
    {
        USHORT off = (USHORT)(IVT_STUB_BASE + vec * 5);
        USHORT seg = ROM_SEG;
        UCHAR stub[5] = { 0xC4, 0xC4, BOP_NTVDM64_INT, (UCHAR)vec, 0xCF };
        X86JitSasWrite(eng, vec * 4, &off, 2);
        X86JitSasWrite(eng, vec * 4 + 2, &seg, 2);
        X86JitSasWrite(eng, ((ULONG)ROM_SEG << 4) + off, stub, sizeof(stub));
    }

    /* 2. XMS 3.0 entry stub at F000:0600 -> C4 C4 61 CB (BOP_XMS_CALL; RETF) */
    {
        UCHAR xmsStub[4] = { 0xC4, 0xC4, BOP_NTVDM64_XMS_CALL, 0xCB };
        X86JitSasWrite(eng, ((ULONG)ROM_SEG << 4) + XMS_ENTRY_OFF, xmsStub, sizeof(xmsStub));
    }

    /* 3. Minimal BIOS Data Area (BDA at 0040:0000) */
    {
        USHORT equip = 0x0021; /* VGA + floppy/keyboard */
        USHORT memKb = 640;
        UCHAR  vidMode = 0x03; /* 80x25 color text */
        USHORT vidCols = 80;
        USHORT crtcPort = 0x03D4;
        UCHAR  rowsMinus1 = 24;
        X86JitSasWrite(eng, 0x0410, &equip, 2);
        X86JitSasWrite(eng, 0x0413, &memKb, 2);
        X86JitSasWrite(eng, 0x0449, &vidMode, 1);
        X86JitSasWrite(eng, 0x044A, &vidCols, 2);
        X86JitSasWrite(eng, 0x0463, &crtcPort, 2);
        X86JitSasWrite(eng, 0x0484, &rowsMinus1, 1);
    }

    /* 4. DOS List of Lists (SYSVARS at 0070:0026; [ES:BX-2] = first MCB segment) */
    {
        USHORT firstMcb = FIRST_MCB_SEG;
        ULONG  sysAddr = ((ULONG)SYSVARS_SEG << 4) + SYSVARS_OFF;
        X86JitSasWrite(eng, sysAddr - 2, &firstMcb, 2);
    }

    /* 5. Initialize single free MCB spanning FIRST_MCB_SEG..TOP_CONV_SEG */
    memset(&mcb, 0, sizeof(mcb));
    mcb.Type  = 'Z';
    mcb.Owner = 0;
    mcb.Size  = (USHORT)(TOP_CONV_SEG - FIRST_MCB_SEG - 1);
    VdmWriteMcb(eng, FIRST_MCB_SEG, &mcb);

    /* Standard DOS handles 0..4 */
    Vdm->DosHandles[0] = GetStdHandle(STD_INPUT_HANDLE);
    Vdm->DosHandles[1] = GetStdHandle(STD_OUTPUT_HANDLE);
    Vdm->DosHandles[2] = GetStdHandle(STD_ERROR_HANDLE);
    Vdm->DosHandles[3] = GetStdHandle(STD_OUTPUT_HANDLE);
    Vdm->DosHandles[4] = GetStdHandle(STD_OUTPUT_HANDLE);
    Vdm->XmsFreeKb = 15360; /* 15 MB XMS */
}

static USHORT VdmAllocMcb(PNTVDM64_STATE Vdm, USHORT Paras, USHORT Owner, const char *Tag, USHORT *MaxAvail)
{
    USHORT cur = FIRST_MCB_SEG;
    USHORT maxFree = 0;
    DOS_MCB mcb;

    for (int guard = 0; guard < 1024; guard++)
    {
        VdmReadMcb(&Vdm->Engine, cur, &mcb);
        if (mcb.Type != 'M' && mcb.Type != 'Z') break;
        if (mcb.Owner == 0)
        {
            if (mcb.Size > maxFree) maxFree = mcb.Size;
            if (mcb.Size >= Paras)
            {
                if (mcb.Size > Paras + 1)
                {
                    DOS_MCB next;
                    memset(&next, 0, sizeof(next));
                    next.Type  = mcb.Type;
                    next.Owner = 0;
                    next.Size  = (USHORT)(mcb.Size - Paras - 1);
                    VdmWriteMcb(&Vdm->Engine, (USHORT)(cur + 1 + Paras), &next);
                    mcb.Type = 'M';
                    mcb.Size = Paras;
                }
                mcb.Owner = Owner ? Owner : (USHORT)(cur + 1);
                memset(mcb.Name, 0, 8);
                if (Tag) strncpy(mcb.Name, Tag, 8);
                VdmWriteMcb(&Vdm->Engine, cur, &mcb);
                return (USHORT)(cur + 1);
            }
        }
        if (mcb.Type == 'Z') break;
        cur = (USHORT)(cur + 1 + mcb.Size);
    }
    if (MaxAvail) *MaxAvail = maxFree;
    return 0;
}

/* -------------------------------------------------------------------------
 * Clean-room BIOS / MS-DOS / XMS Interrupt & BOP Handlers
 * ------------------------------------------------------------------------- */
static VOID VdmHandleInt10(PNTVDM64_STATE Vdm)
{
    PFAST486_STATE cpu = &Vdm->Engine.Cpu;
    UCHAR ah = cpu->GeneralRegs[FAST486_REG_EAX].HighByte;
    switch (ah)
    {
        case 0x03: /* Get cursor position */
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = 0x0607;
            cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x0000;
            break;
        case 0x0E: /* Teletype output */
            VdmPutChar(Vdm, (char)cpu->GeneralRegs[FAST486_REG_EAX].LowByte);
            break;
        case 0x0F: /* Get video mode */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x5003; /* 80 cols, mode 3 */
            cpu->GeneralRegs[FAST486_REG_EBX].HighByte = 0;
            break;
        default:
            break;
    }
}

static VOID VdmHandleInt21(PNTVDM64_STATE Vdm)
{
    PFAST486_STATE cpu = &Vdm->Engine.Cpu;
    PX86JIT_ENGINE eng = &Vdm->Engine;
    UCHAR ah = cpu->GeneralRegs[FAST486_REG_EAX].HighByte;
    UCHAR al = cpu->GeneralRegs[FAST486_REG_EAX].LowByte;

    VdmSetCarry(cpu, FALSE);

    switch (ah)
    {
        case 0x02: /* Write char DL */
            VdmPutChar(Vdm, (char)cpu->GeneralRegs[FAST486_REG_EDX].LowByte);
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = cpu->GeneralRegs[FAST486_REG_EDX].LowByte;
            break;

        case 0x06: /* Direct console I/O */
            if (cpu->GeneralRegs[FAST486_REG_EDX].LowByte != 0xFF)
                VdmPutChar(Vdm, (char)cpu->GeneralRegs[FAST486_REG_EDX].LowByte);
            break;

        case 0x09: /* Write '$'-terminated string at DS:DX */
        {
            ULONG base = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            for (ULONG i = 0; i < 65536; i++)
            {
                UCHAR ch = 0;
                X86JitSasRead(&eng->Sas, base + ((off + i) & 0xFFFF), &ch, 1);
                if (ch == '$') break;
                VdmPutChar(Vdm, (char)ch);
            }
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = '$';
            break;
        }

        case 0x19: /* Get current default drive (2 = C:) */
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = 2;
            break;

        case 0x1A: /* Set DTA DS:DX */
            Vdm->DtaSeg = cpu->SegmentRegs[FAST486_REG_DS].Selector;
            Vdm->DtaOff = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            break;

        case 0x25: /* Set interrupt vector AL = DS:DX */
        {
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            USHORT seg = cpu->SegmentRegs[FAST486_REG_DS].Selector;
            X86JitSasWrite(eng, (ULONG)al * 4, &off, 2);
            X86JitSasWrite(eng, (ULONG)al * 4 + 2, &seg, 2);
            break;
        }

        case 0x2A: /* Get date */
        {
            SYSTEMTIME st;
            GetLocalTime(&st);
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = st.wYear;
            cpu->GeneralRegs[FAST486_REG_EDX].HighByte = (UCHAR)st.wMonth;
            cpu->GeneralRegs[FAST486_REG_EDX].LowByte  = (UCHAR)st.wDay;
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte  = (UCHAR)st.wDayOfWeek;
            break;
        }

        case 0x0E: /* Select default drive (DL = drive 0=A, 2=C) -> AL = num drives */
            cpu->GeneralRegs[FAST486_REG_EAX].LowByte = 26;
            break;

        case 0x2C: /* Get time */
        {
            SYSTEMTIME st;
            GetLocalTime(&st);
            cpu->GeneralRegs[FAST486_REG_ECX].HighByte = (UCHAR)st.wHour;
            cpu->GeneralRegs[FAST486_REG_ECX].LowByte  = (UCHAR)st.wMinute;
            cpu->GeneralRegs[FAST486_REG_EDX].HighByte = (UCHAR)st.wSecond;
            cpu->GeneralRegs[FAST486_REG_EDX].LowByte  = (UCHAR)(st.wMilliseconds / 10);
            break;
        }

        case 0x30: /* Get DOS version -> 5.00 */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x0005; /* AL=5, AH=0 */
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0xFF00; /* BH=0xFF (MS-DOS) */
            cpu->GeneralRegs[FAST486_REG_ECX].LowWord = 0x0000;
            break;

        case 0x33: /* Ctrl-Break / True DOS version (AL=06h) */
            if (al == 0x06)
            {
                cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 0x0005; /* BL=5, BH=0 */
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x1000; /* DH=0x10 (in HMA) */
            }
            break;

        case 0x35: /* Get interrupt vector AL -> ES:BX */
        {
            USHORT off = 0, seg = 0;
            X86JitSasRead(&eng->Sas, (ULONG)al * 4, &off, 2);
            X86JitSasRead(&eng->Sas, (ULONG)al * 4 + 2, &seg, 2);
            Fast486SetSegment(cpu, FAST486_REG_ES, seg);
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = off;
            break;
        }

        case 0x3B: /* Set current directory (DS:DX = ASCIZ path) */
        {
            char dirBuf[MAX_PATH];
            ULONG base = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            int i = 0;
            for (; i < MAX_PATH - 1; i++)
            {
                UCHAR ch = 0;
                X86JitSasRead(&eng->Sas, base + ((off + i) & 0xFFFF), &ch, 1);
                dirBuf[i] = (char)ch;
                if (!ch) break;
            }
            dirBuf[i] = '\0';
            if (!SetCurrentDirectoryA(dirBuf))
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 3; /* Path not found */
                VdmSetCarry(cpu, TRUE);
            }
            break;
        }

        case 0x3C: /* Create/truncate file (DS:DX = ASCIZ path) */
        {
            char fnBuf[MAX_PATH];
            ULONG base = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            int i = 0;
            for (; i < MAX_PATH - 1; i++)
            {
                UCHAR ch = 0;
                X86JitSasRead(&eng->Sas, base + ((off + i) & 0xFFFF), &ch, 1);
                fnBuf[i] = (char)ch;
                if (!ch) break;
            }
            fnBuf[i] = '\0';
            HANDLE hf = CreateFileA(fnBuf, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                    NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hf == INVALID_HANDLE_VALUE)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 5;
                VdmSetCarry(cpu, TRUE);
            }
            else
            {
                USHORT slot = 0;
                for (USHORT s = 5; s < MAX_DOS_HANDLES; s++)
                    if (!Vdm->DosHandles[s] || Vdm->DosHandles[s] == INVALID_HANDLE_VALUE) { slot = s; break; }
                if (slot) { Vdm->DosHandles[slot] = hf; cpu->GeneralRegs[FAST486_REG_EAX].LowWord = slot; }
                else { CloseHandle(hf); cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 4; VdmSetCarry(cpu, TRUE); }
            }
            break;
        }

        case 0x41: /* Delete file (DS:DX = ASCIZ path) */
        {
            char fnBuf[MAX_PATH];
            ULONG base = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            int i = 0;
            for (; i < MAX_PATH - 1; i++)
            {
                UCHAR ch = 0;
                X86JitSasRead(&eng->Sas, base + ((off + i) & 0xFFFF), &ch, 1);
                fnBuf[i] = (char)ch;
                if (!ch) break;
            }
            fnBuf[i] = '\0';
            if (!DeleteFileA(fnBuf))
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 2;
                VdmSetCarry(cpu, TRUE);
            }
            break;
        }

        case 0x47: /* Get current directory into DS:SI (no drive or leading backslash) */
        {
            char dirBuf[MAX_PATH];
            DWORD len = GetCurrentDirectoryA(MAX_PATH, dirBuf);
            const char *rel = (len >= 3 && dirBuf[1] == ':' && dirBuf[2] == '\\') ? (dirBuf + 3) : dirBuf;
            ULONG base = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT off = cpu->GeneralRegs[FAST486_REG_ESI].LowWord;
            ULONG n = (ULONG)strlen(rel) + 1;
            if (n > 64) n = 64;
            X86JitPrepareGuestWrite(eng, base + off, n);
            X86JitSasWrite(eng, base + off, rel, n);
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x0100;
            break;
        }

        case 0x40: /* Write to handle BX, CX bytes from DS:DX */
        {
            USHORT h = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            USHORT cnt = cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
            ULONG base = cpu->SegmentRegs[FAST486_REG_DS].Base;
            USHORT off = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
            if (h == 1 || h == 2)
            {
                for (USHORT i = 0; i < cnt; i++)
                {
                    UCHAR ch = 0;
                    X86JitSasRead(&eng->Sas, base + ((off + i) & 0xFFFF), &ch, 1);
                    VdmPutChar(Vdm, (char)ch);
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = cnt;
            }
            else if (h < MAX_DOS_HANDLES && Vdm->DosHandles[h] && Vdm->DosHandles[h] != INVALID_HANDLE_VALUE)
            {
                UCHAR tmp[1024];
                USHORT rem = cnt, total = 0;
                while (rem > 0)
                {
                    USHORT chunk = rem > sizeof(tmp) ? (USHORT)sizeof(tmp) : rem;
                    DWORD wr = 0;
                    X86JitSasRead(&eng->Sas, base + ((off + total) & 0xFFFF), tmp, chunk);
                    if (!WriteFile(Vdm->DosHandles[h], tmp, chunk, &wr, NULL)) break;
                    total += (USHORT)wr;
                    rem -= chunk;
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = total;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 6; /* Invalid handle */
                VdmSetCarry(cpu, TRUE);
            }
            break;
        }

        case 0x44: /* IOCTL */
            if (al == 0x00)
            {
                USHORT h = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
                HANDLE wh = (h < MAX_DOS_HANDLES) ? Vdm->DosHandles[h] : INVALID_HANDLE_VALUE;
                DWORD ft = (wh && wh != INVALID_HANDLE_VALUE) ? GetFileType(wh) : FILE_TYPE_UNKNOWN;
                /* Bit 7=char device, bit 0=stdin, bit 1=stdout; pipes/files report 0x0000 */
                if (h <= 2 && (ft == FILE_TYPE_CHAR || ft == FILE_TYPE_UNKNOWN))
                    cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x0083;
                else
                    cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x0000;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                VdmSetCarry(cpu, TRUE);
            }
            break;

        case 0x48: /* Allocate memory (BX paragraphs) */
        {
            USHORT maxAvail = 0;
            USHORT seg = VdmAllocMcb(Vdm, cpu->GeneralRegs[FAST486_REG_EBX].LowWord, Vdm->CurrentPsp, NULL, &maxAvail);
            if (seg)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = seg;
            }
            else
            {
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 8; /* Insufficient memory */
                cpu->GeneralRegs[FAST486_REG_EBX].LowWord = maxAvail;
                VdmSetCarry(cpu, TRUE);
            }
            break;
        }

        case 0x49: /* Free memory block (ES) */
        {
            USHORT seg = cpu->SegmentRegs[FAST486_REG_ES].Selector;
            if (seg > FIRST_MCB_SEG)
            {
                DOS_MCB mcb;
                VdmReadMcb(eng, (USHORT)(seg - 1), &mcb);
                if (mcb.Type == 'M' || mcb.Type == 'Z')
                {
                    mcb.Owner = 0;
                    VdmWriteMcb(eng, (USHORT)(seg - 1), &mcb);
                }
            }
            break;
        }

        case 0x4A: /* Resize memory block (ES, BX new paragraphs) */
        {
            USHORT seg = cpu->SegmentRegs[FAST486_REG_ES].Selector;
            USHORT req = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
            if (seg > FIRST_MCB_SEG)
            {
                DOS_MCB mcb;
                VdmReadMcb(eng, (USHORT)(seg - 1), &mcb);
                if (req <= mcb.Size)
                {
                    if (mcb.Size > req + 1)
                    {
                        DOS_MCB tail;
                        memset(&tail, 0, sizeof(tail));
                        tail.Type  = mcb.Type;
                        tail.Owner = 0;
                        tail.Size  = (USHORT)(mcb.Size - req - 1);
                        VdmWriteMcb(eng, (USHORT)(seg + req), &tail);
                        mcb.Type = 'M';
                        mcb.Size = req;
                        VdmWriteMcb(eng, (USHORT)(seg - 1), &mcb);
                    }
                    break;
                }
                cpu->GeneralRegs[FAST486_REG_EBX].LowWord = mcb.Size;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 8;
                VdmSetCarry(cpu, TRUE);
            }
            break;
        }

        case 0x4C: /* Terminate process with exit code AL */
            VdmFlushLine(Vdm);
            Vdm->ExitCode = al;
            Vdm->Exited = TRUE;
            X86JitStop(eng);
            break;

        case 0x51:
        case 0x62: /* Get current PSP -> BX */
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = Vdm->CurrentPsp;
            break;

        case 0x52: /* Get List of Lists (SYSVARS) -> ES:BX */
            Fast486SetSegment(cpu, FAST486_REG_ES, SYSVARS_SEG);
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = SYSVARS_OFF;
            break;

        case 0x58: /* Allocation strategy / UMB link state */
            if (al == 0x00 || al == 0x02)
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
            break;

        case 0x65: /* Extended country info */
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
            VdmSetCarry(cpu, TRUE);
            break;

        case 0x66: /* Get/set global code page -> 437 */
            cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 437;
            cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 437;
            break;

        default:
            DbgPrint("NTVDM64: unhandled INT 21h AH=0x%02X AL=0x%02X\n", ah, al);
            cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
            VdmSetCarry(cpu, TRUE);
            break;
    }
}

/* -------------------------------------------------------------------------
 * Optional FreeDOS Support: BIOS INT 13h Virtual Disk & INT 2Fh Redirector
 * ------------------------------------------------------------------------- */
static VOID VdmHandleInt13(PNTVDM64_STATE Vdm)
{
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    UCHAR ah = cpu->GeneralRegs[FAST486_REG_EAX].HighByte;
    UCHAR dl = cpu->GeneralRegs[FAST486_REG_EDX].LowByte;

    if (ah == 0x00) /* Reset disk system */
    {
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0;
        VdmSetCarry(cpu, FALSE);
        return;
    }

    if (Vdm->DiskFile == NULL || Vdm->DiskFile == INVALID_HANDLE_VALUE || (dl != 0x80 && dl != 0x00))
    {
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0x01;
        VdmSetCarry(cpu, TRUE);
        return;
    }

    if (ah == 0x08) /* Get drive parameters (16 heads, 63 spt) */
    {
        ULONG cyls = Vdm->DiskSectors / (16U * 63U);
        if (cyls > 1024) cyls = 1024;
        if (cyls == 0) cyls = 1;
        USHORT maxCyl = (USHORT)(cyls - 1);
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0;
        cpu->GeneralRegs[FAST486_REG_ECX].HighByte = (UCHAR)(maxCyl & 0xFF);
        cpu->GeneralRegs[FAST486_REG_ECX].LowByte  = (UCHAR)(63U | ((maxCyl >> 2) & 0xC0U));
        cpu->GeneralRegs[FAST486_REG_EDX].HighByte = 15; /* max head */
        cpu->GeneralRegs[FAST486_REG_EDX].LowByte  = 1;  /* 1 drive */
        VdmSetCarry(cpu, FALSE);
        return;
    }

    if (ah == 0x15) /* Get disk type */
    {
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0x03; /* fixed disk */
        cpu->GeneralRegs[FAST486_REG_ECX].LowWord  = (USHORT)(Vdm->DiskSectors >> 16);
        cpu->GeneralRegs[FAST486_REG_EDX].LowWord  = (USHORT)(Vdm->DiskSectors & 0xFFFF);
        VdmSetCarry(cpu, FALSE);
        return;
    }

    if (ah == 0x41 && cpu->GeneralRegs[FAST486_REG_EBX].LowWord == 0x55AA) /* EDD check */
    {
        cpu->GeneralRegs[FAST486_REG_EBX].LowWord  = 0xAA55;
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0x21;
        cpu->GeneralRegs[FAST486_REG_ECX].LowWord  = 0x0001; /* fixed disk access subset */
        VdmSetCarry(cpu, FALSE);
        return;
    }

    if (ah == 0x02 || ah == 0x03) /* CHS Read / Write sectors */
    {
        UCHAR  cnt  = cpu->GeneralRegs[FAST486_REG_EAX].LowByte;
        UCHAR  cl   = cpu->GeneralRegs[FAST486_REG_ECX].LowByte;
        UCHAR  ch   = cpu->GeneralRegs[FAST486_REG_ECX].HighByte;
        UCHAR  head = cpu->GeneralRegs[FAST486_REG_EDX].HighByte;
        ULONG  cyl  = ch | (((ULONG)cl & 0xC0U) << 2);
        ULONG  sec  = (cl & 0x3FU);
        ULONG  lba  = ((cyl * 16U + head) * 63U) + (sec ? (sec - 1U) : 0U);
        ULONG  bytes = (ULONG)cnt * 512U;
        ULONG  dstAddr = cpu->SegmentRegs[FAST486_REG_ES].Base + cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
        LARGE_INTEGER off;
        DWORD xfer = 0;

        off.QuadPart = (LONGLONG)lba * 512LL;
        if (cnt > 0 && lba + cnt <= Vdm->DiskSectors && dstAddr + bytes <= eng->Sas.GuestSize &&
            SetFilePointerEx(Vdm->DiskFile, off, NULL, FILE_BEGIN))
        {
            BOOL ok;
            if (ah == 0x02)
            {
                X86JitPrepareGuestWrite(eng, dstAddr, bytes);
                ok = ReadFile(Vdm->DiskFile, eng->Sas.GuestBase + dstAddr, bytes, &xfer, NULL);
            }
            else
            {
                ok = WriteFile(Vdm->DiskFile, eng->Sas.GuestBase + dstAddr, bytes, &xfer, NULL);
            }
            if (ok)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0;
                cpu->GeneralRegs[FAST486_REG_EAX].LowByte  = (UCHAR)(xfer / 512U);
                VdmSetCarry(cpu, FALSE);
                return;
            }
        }
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0x04;
        VdmSetCarry(cpu, TRUE);
        return;
    }

    if (ah == 0x42 || ah == 0x43) /* EDD LBA Extended Read / Write */
    {
        ULONG dapAddr = cpu->SegmentRegs[FAST486_REG_DS].Base + cpu->GeneralRegs[FAST486_REG_ESI].LowWord;
        UCHAR dap[16];
        X86JitSasRead(&eng->Sas, dapAddr, dap, 16);
        USHORT cnt = *(USHORT *)(dap + 2);
        USHORT bufOff = *(USHORT *)(dap + 4);
        USHORT bufSeg = *(USHORT *)(dap + 6);
        ULONGLONG lba = *(ULONGLONG *)(dap + 8);
        ULONG bytes = (ULONG)cnt * 512U;
        ULONG guestAddr = ((ULONG)bufSeg << 4) + bufOff;
        LARGE_INTEGER off;
        DWORD xfer = 0;
        off.QuadPart = (LONGLONG)(lba * 512ULL);
        if (cnt > 0 && lba + cnt <= Vdm->DiskSectors && guestAddr + bytes <= eng->Sas.GuestSize &&
            SetFilePointerEx(Vdm->DiskFile, off, NULL, FILE_BEGIN))
        {
            BOOL ok;
            if (ah == 0x42)
            {
                X86JitPrepareGuestWrite(eng, guestAddr, bytes);
                ok = ReadFile(Vdm->DiskFile, eng->Sas.GuestBase + guestAddr, bytes, &xfer, NULL);
            }
            else
            {
                ok = WriteFile(Vdm->DiskFile, eng->Sas.GuestBase + guestAddr, bytes, &xfer, NULL);
            }
            if (ok)
            {
                cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0;
                VdmSetCarry(cpu, FALSE);
                return;
            }
        }
        cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0x04;
        VdmSetCarry(cpu, TRUE);
        return;
    }

    cpu->GeneralRegs[FAST486_REG_EAX].HighByte = 0x01;
    VdmSetCarry(cpu, TRUE);
}

/* INT 2Fh AX=11xxh DOS Network Redirector mapping --mount <host_dir> as drive Z: */
static BOOL VdmHandleInt2FhRedirector(PNTVDM64_STATE Vdm)
{
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    USHORT ax = cpu->GeneralRegs[FAST486_REG_EAX].LowWord;
    if ((ax >> 8) != 0x11 || Vdm->MountDir[0] == '\0')
        return FALSE;

    UCHAR fn = (UCHAR)(ax & 0xFF);
    if (fn == 0x00) /* Installation check -> 0xFF installed */
    {
        cpu->GeneralRegs[FAST486_REG_EAX].LowByte = 0xFF;
        VdmSetCarry(cpu, FALSE);
        return TRUE;
    }
    if (fn == 0x0C) /* Get disk space (Z: -> 64 MB free) */
    {
        cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 64;    /* sectors/cluster */
        cpu->GeneralRegs[FAST486_REG_EBX].LowWord = 2048;  /* total clusters */
        cpu->GeneralRegs[FAST486_REG_ECX].LowWord = 512;   /* bytes/sector */
        cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 2048;  /* free clusters */
        VdmSetCarry(cpu, FALSE);
        return TRUE;
    }
    if (fn == 0x0F || fn == 0x16 || fn == 0x17) /* GetAttr / Open / Create via DS:SI relative path */
    {
        ULONG pAddr = cpu->SegmentRegs[FAST486_REG_DS].Base + cpu->GeneralRegs[FAST486_REG_ESI].LowWord;
        char rel[128], full[MAX_PATH];
        for (int i = 0; i < 127; i++)
        {
            X86JitSasRead(&eng->Sas, pAddr + i, &rel[i], 1);
            if (!rel[i]) break;
        }
        rel[127] = '\0';
        const char *rp = rel;
        if (rp[0] && rp[1] == ':') rp += 2;
        while (*rp == '\\' || *rp == '/') rp++;
        snprintf(full, sizeof(full), "%s\\%s", Vdm->MountDir, rp);

        if (fn == 0x0F)
        {
            DWORD attr = GetFileAttributesA(full);
            if (attr == INVALID_FILE_ATTRIBUTES) { cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 2; VdmSetCarry(cpu, TRUE); }
            else { cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)(attr & 0x3F); VdmSetCarry(cpu, FALSE); }
            return TRUE;
        }
        HANDLE h = CreateFileA(full,
                               (fn == 0x17) ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               (fn == 0x17) ? CREATE_ALWAYS : OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) { cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 2; VdmSetCarry(cpu, TRUE); return TRUE; }
        for (USHORT slot = 1; slot < 16; slot++)
        {
            if (!Vdm->RedirFiles[slot])
            {
                Vdm->RedirFiles[slot] = h;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = slot;
                VdmSetCarry(cpu, FALSE);
                return TRUE;
            }
        }
        CloseHandle(h);
        cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 4;
        VdmSetCarry(cpu, TRUE);
        return TRUE;
    }
    if (fn == 0x06) /* Close SFT slot in BX */
    {
        USHORT slot = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
        if (slot >= 1 && slot < 16 && Vdm->RedirFiles[slot])
        {
            CloseHandle(Vdm->RedirFiles[slot]);
            Vdm->RedirFiles[slot] = NULL;
            VdmSetCarry(cpu, FALSE);
        }
        else { cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 6; VdmSetCarry(cpu, TRUE); }
        return TRUE;
    }
    if (fn == 0x08 || fn == 0x09) /* Read / Write CX bytes at ES:DI for slot BX */
    {
        USHORT slot = cpu->GeneralRegs[FAST486_REG_EBX].LowWord;
        USHORT cnt  = cpu->GeneralRegs[FAST486_REG_ECX].LowWord;
        ULONG  addr = cpu->SegmentRegs[FAST486_REG_ES].Base + cpu->GeneralRegs[FAST486_REG_EDI].LowWord;
        DWORD  xfer = 0;
        if (slot >= 1 && slot < 16 && Vdm->RedirFiles[slot] && addr + cnt <= eng->Sas.GuestSize)
        {
            BOOL ok;
            if (fn == 0x08) { X86JitPrepareGuestWrite(eng, addr, cnt); ok = ReadFile(Vdm->RedirFiles[slot], eng->Sas.GuestBase + addr, cnt, &xfer, NULL); }
            else            { ok = WriteFile(Vdm->RedirFiles[slot], eng->Sas.GuestBase + addr, cnt, &xfer, NULL); }
            if (ok) { cpu->GeneralRegs[FAST486_REG_ECX].LowWord = (USHORT)xfer; VdmSetCarry(cpu, FALSE); return TRUE; }
        }
        cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 5;
        VdmSetCarry(cpu, TRUE);
        return TRUE;
    }
    return FALSE;
}

static BOOL VdmBootFreeDosKernel(PNTVDM64_STATE Vdm, LPCSTR KernelPath)
{
    HANDLE h = CreateFileA(KernelPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
    {
        DbgPrint("NTVDM64: cannot open FreeDOS kernel '%s' (err=%lu)\n", KernelPath, GetLastError());
        return FALSE;
    }
    DWORD sz = GetFileSize(h, NULL), rd = 0;
    if (sz == INVALID_FILE_SIZE || sz == 0 || sz > 0x70000) { CloseHandle(h); return FALSE; }
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    const ULONG loadAddr = 0x0060U << 4; /* Standard FreeDOS kernel.sys load point 0060:0000 */
    X86JitPrepareGuestWrite(eng, loadAddr, sz);
    BOOL ok = ReadFile(h, eng->Sas.GuestBase + loadAddr, sz, &rd, NULL);
    CloseHandle(h);
    if (!ok || rd != sz) return FALSE;

    cpu->GeneralRegs[FAST486_REG_EBX].LowByte = 0x80;
    cpu->GeneralRegs[FAST486_REG_EDX].LowByte = 0x80;
    Fast486SetSegment(cpu, FAST486_REG_DS, 0x0060);
    Fast486SetSegment(cpu, FAST486_REG_ES, 0x0060);
    Fast486SetStack(cpu, 0x0000, 0x7C00);
    Fast486ExecuteAt(cpu, 0x0060, 0x0000);
    DbgPrint("NTVDM64: booting FreeDOS kernel '%s' (%lu bytes) at 0060:0000\n", KernelPath, sz);
    X86JitRun(eng, 50000000ULL);
    return TRUE;
}

static VOID VdmOnBop(PX86JIT_ENGINE Engine, UCHAR BopCode)
{
    PNTVDM64_STATE vdm = (PNTVDM64_STATE)Engine->UserContext;
    PFAST486_STATE cpu = &Engine->Cpu;

    if (BopCode == BOP_NTVDM64_INT)
    {
        /* Fetch vector byte immediately following C4 C4 60 */
        ULONG csBase = cpu->SegmentRegs[FAST486_REG_CS].Base;
        ULONG ip = cpu->InstPtr.LowWord;
        UCHAR vec = 0;
        X86JitSasRead(&Engine->Sas, csBase + ip, &vec, 1);
        cpu->InstPtr.LowWord = (USHORT)(ip + 1);

        switch (vec)
        {
            case 0x10: VdmHandleInt10(vdm); break;
            case 0x12: cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 640; break;
            case 0x13: VdmHandleInt13(vdm); break;
            case 0x15:
                if (cpu->GeneralRegs[FAST486_REG_EAX].HighByte == 0x88)
                {
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)vdm->XmsFreeKb;
                    VdmSetCarry(cpu, FALSE);
                }
                else
                {
                    VdmSetCarry(cpu, TRUE);
                }
                break;
            case 0x1A:
                if (cpu->GeneralRegs[FAST486_REG_EAX].HighByte == 0x00)
                {
                    DWORD ticks = (GetTickCount() * 182) / 10000;
                    cpu->GeneralRegs[FAST486_REG_ECX].LowWord = (USHORT)(ticks >> 16);
                    cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (USHORT)(ticks & 0xFFFF);
                    cpu->GeneralRegs[FAST486_REG_EAX].LowByte = 0;
                }
                break;
            case 0x20:
                VdmFlushLine(vdm);
                vdm->ExitCode = 0;
                vdm->Exited = TRUE;
                X86JitStop(Engine);
                break;
            case 0x21: VdmHandleInt21(vdm); break;
            case 0x2F:
                if (VdmHandleInt2FhRedirector(vdm))
                    break;
                if (cpu->GeneralRegs[FAST486_REG_EAX].LowWord == 0x4300)
                    cpu->GeneralRegs[FAST486_REG_EAX].LowByte = 0x80; /* XMS installed */
                else if (cpu->GeneralRegs[FAST486_REG_EAX].LowWord == 0x4310)
                {
                    Fast486SetSegment(cpu, FAST486_REG_ES, ROM_SEG);
                    cpu->GeneralRegs[FAST486_REG_EBX].LowWord = XMS_ENTRY_OFF;
                }
                else
                {
                    VdmHandleInt2FhDpmiXms(&vdm->DpmiXms, Engine);
                }
                break;
            case 0x31:
                VdmHandleInt31h(&vdm->DpmiXms, Engine, NULL);
                break;
            default:
                break;
        }
        /* If DPMI Protected Mode is active and guest didn't terminate, perform LDT-aware IRET */
        if (vdm->DpmiXms.PmActive && !vdm->Exited)
            VdmDpmiPmIret16(&vdm->DpmiXms, Engine);
        return;
    }

    if (BopCode == BOP_NTVDM64_XMS_CALL)
    {
        VdmHandleXmsCall(&vdm->DpmiXms, Engine);
        return;
    }

    if (BopCode == BOP_NT_DPMI)
    {
        VdmHandleDpmiModeSwitch(&vdm->DpmiXms, Engine);
        return;
    }

    if (BopCode == BOP_NT_WOW)
    {
        Wow16DispatchBop(Engine);
        return;
    }

    if (BopCode == BOP_NT_UNSIMULATE)
    {
        X86JitStop(Engine);
        return;
    }

    DbgPrint("NTVDM64: unhandled BOP 0x%02X at %04X:%04X\n",
             BopCode, cpu->SegmentRegs[FAST486_REG_CS].Selector, cpu->InstPtr.LowWord);
}

/* -------------------------------------------------------------------------
 * 16-bit DOS MZ (.EXE) & .COM Loader
 * ------------------------------------------------------------------------- */
static BOOL VdmLoadAndRunDosFile(PNTVDM64_STATE Vdm, LPCSTR Path, LPCSTR Args)
{
    HANDLE hFile;
    DWORD fileSize, bytesRead = 0;
    PUCHAR img;
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    USHORT envSeg, pspSeg, loadSeg;
    UCHAR psp[256];

    hFile = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        DbgPrint("NTVDM64: cannot open '%s' (err=%lu)\n", Path, GetLastError());
        return FALSE;
    }

    fileSize = GetFileSize(hFile, NULL);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0 || fileSize > 0x90000)
    {
        CloseHandle(hFile);
        return FALSE;
    }

    img = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, fileSize);
    if (!img) { CloseHandle(hFile); return FALSE; }
    if (!ReadFile(hFile, img, fileSize, &bytesRead, NULL) || bytesRead != fileSize)
    {
        HeapFree(GetProcessHeap(), 0, img);
        CloseHandle(hFile);
        return FALSE;
    }
    CloseHandle(hFile);

    /* Allocate small DOS environment block */
    envSeg = VdmAllocMcb(Vdm, 16, 0, "ENV", NULL);
    {
        const char env[] = "COMSPEC=C:\\ntvdm\\COMMAND.COM\0PATH=C:\\ntvdm\0\0\x01\x00C:\\ntvdm\\APP.EXE\0";
        X86JitPrepareGuestWrite(eng, (ULONG)envSeg << 4, sizeof(env));
        X86JitSasWrite(eng, (ULONG)envSeg << 4, env, sizeof(env));
    }

    /* Allocate rest of conventional memory for the DOS program */
    {
        USHORT maxAvail = 0;
        VdmAllocMcb(Vdm, 0xFFFF, 0, NULL, &maxAvail);
        if (maxAvail < 0x100) { HeapFree(GetProcessHeap(), 0, img); return FALSE; }
        pspSeg = VdmAllocMcb(Vdm, maxAvail, 0, "DOSAPP", NULL);
        loadSeg = (USHORT)(pspSeg + 0x10);
    }

    /* Build 256-byte PSP */
    memset(psp, 0, sizeof(psp));
    psp[0] = 0xCD; psp[1] = 0x20; /* INT 20h */
    *(USHORT *)(psp + 0x02) = TOP_CONV_SEG;
    *(USHORT *)(psp + 0x2C) = envSeg;
    if (Args && *Args)
    {
        SIZE_T len = strlen(Args);
        if (len > 125) len = 125;
        psp[0x80] = (UCHAR)len;
        memcpy(psp + 0x81, Args, len);
        psp[0x81 + len] = '\r';
    }
    else
    {
        psp[0x80] = 0;
        psp[0x81] = '\r';
    }
    X86JitPrepareGuestWrite(eng, (ULONG)pspSeg << 4, sizeof(psp));
    X86JitSasWrite(eng, (ULONG)pspSeg << 4, psp, sizeof(psp));

    Vdm->CurrentPsp = pspSeg;
    Vdm->DtaSeg = pspSeg;
    Vdm->DtaOff = 0x80;

    if (fileSize >= 64 && img[0] == 'M' && img[1] == 'Z')
    {
        /* Check if this is a 16-bit Windows NE executable (e_lfanew -> "NE") */
        ULONG neOff = *(ULONG *)(img + 0x3C);
        if (neOff >= 64 && neOff + 64 <= fileSize && img[neOff] == 'N' && img[neOff + 1] == 'E')
        {
            HeapFree(GetProcessHeap(), 0, img);
            Wow16Init(eng);
            BOOL neOk = Wow16LoadAndRunNe(eng, Path);
            Wow16Shutdown();
            Vdm->Exited = TRUE;
            Vdm->ExitCode = neOk ? 0 : 1;
            return neOk;
        }
    }

    if (fileSize >= 28 && img[0] == 'M' && img[1] == 'Z')
    {
        /* Authentic 16-bit MZ .EXE loader */
        USHORT bytesLastPage = *(USHORT *)(img + 2);
        USHORT pages         = *(USHORT *)(img + 4);
        USHORT relocCount    = *(USHORT *)(img + 6);
        USHORT hdrParas      = *(USHORT *)(img + 8);
        USHORT initSS        = *(USHORT *)(img + 14);
        USHORT initSP        = *(USHORT *)(img + 16);
        USHORT initIP        = *(USHORT *)(img + 20);
        USHORT initCS        = *(USHORT *)(img + 22);
        USHORT relocOff      = *(USHORT *)(img + 24);

        ULONG hdrBytes = (ULONG)hdrParas << 4;
        ULONG imgBytes = ((ULONG)pages << 9) - (bytesLastPage ? (512 - bytesLastPage) : 0);
        if (imgBytes > fileSize) imgBytes = fileSize;
        if (imgBytes <= hdrBytes) { HeapFree(GetProcessHeap(), 0, img); return FALSE; }
        ULONG codeBytes = imgBytes - hdrBytes;

        X86JitPrepareGuestWrite(eng, (ULONG)loadSeg << 4, codeBytes);
        X86JitSasWrite(eng, (ULONG)loadSeg << 4, img + hdrBytes, codeBytes);

        /* Apply MZ segment relocations */
        for (USHORT i = 0; i < relocCount; i++)
        {
            ULONG entryOff = (ULONG)relocOff + (ULONG)i * 4;
            if (entryOff + 4 > fileSize) break;
            USHORT rOff = *(USHORT *)(img + entryOff);
            USHORT rSeg = *(USHORT *)(img + entryOff + 2);
            ULONG fixAddr = (((ULONG)(loadSeg + rSeg)) << 4) + rOff;
            USHORT val = 0;
            X86JitSasRead(&eng->Sas, fixAddr, &val, 2);
            val = (USHORT)(val + loadSeg);
            X86JitSasWrite(eng, fixAddr, &val, 2);
        }

        Fast486SetSegment(cpu, FAST486_REG_DS, pspSeg);
        Fast486SetSegment(cpu, FAST486_REG_ES, pspSeg);
        Fast486SetStack(cpu, (USHORT)(loadSeg + initSS), initSP);
        Fast486ExecuteAt(cpu, (USHORT)(loadSeg + initCS), initIP);
        DbgPrint("NTVDM64: loaded MZ '%s' (%lu bytes, %u relocs) entry=%04X:%04X stack=%04X:%04X\n",
                 Path, codeBytes, relocCount,
                 (USHORT)(loadSeg + initCS), initIP, (USHORT)(loadSeg + initSS), initSP);
    }
    else
    {
        /* .COM flat binary at PSP:0100 */
        X86JitPrepareGuestWrite(eng, ((ULONG)pspSeg << 4) + 0x100, fileSize);
        X86JitSasWrite(eng, ((ULONG)pspSeg << 4) + 0x100, img, fileSize);
        Fast486SetSegment(cpu, FAST486_REG_DS, pspSeg);
        Fast486SetSegment(cpu, FAST486_REG_ES, pspSeg);
        Fast486SetStack(cpu, pspSeg, 0xFFFE);
        Fast486ExecuteAt(cpu, pspSeg, 0x0100);
        DbgPrint("NTVDM64: loaded COM '%s' (%lu bytes) entry=%04X:0100\n", Path, fileSize, pspSeg);
    }

    HeapFree(GetProcessHeap(), 0, img);
    X86JitRun(eng, 1000000000ULL);
    VdmFlushLine(Vdm);
    return TRUE;
}

#ifdef NTVDM64_SELFTEST
/* Built-in 16-bit x86 self-test (prints banner via INT 21h AH=09h and exits 0 via AH=4Ch) */
static BOOL VdmRunSelfTest(PNTVDM64_STATE Vdm)
{
    static const UCHAR testCom[] = {
        /* 0100: MOV DX, 010Eh ; MOV AH, 09h ; INT 21h ; MOV AX, 4C00h ; INT 21h */
        0xBA, 0x0E, 0x01,
        0xB4, 0x09,
        0xCD, 0x21,
        0xB8, 0x00, 0x4C,
        0xCD, 0x21,
        0x90, 0x90,
        /* 010E: message */
        'H','e','l','l','o',' ','f','r','o','m',' ','1','6','-','b','i','t',' ',
        'x','8','6',' ','o','n',' ','n','t','v','d','m','6','4',' ','A','X','P','6','4','!','\r','\n','$'
    };
    USHORT pspSeg = VdmAllocMcb(Vdm, 0x1000, 0, "SELFTEST", NULL);
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;

    Vdm->CurrentPsp = pspSeg;
    X86JitPrepareGuestWrite(eng, ((ULONG)pspSeg << 4) + 0x100, sizeof(testCom));
    X86JitSasWrite(eng, ((ULONG)pspSeg << 4) + 0x100, testCom, sizeof(testCom));
    Fast486SetSegment(cpu, FAST486_REG_DS, pspSeg);
    Fast486SetSegment(cpu, FAST486_REG_ES, pspSeg);
    Fast486SetStack(cpu, pspSeg, 0xFFFE);
    Fast486ExecuteAt(cpu, pspSeg, 0x0100);
    X86JitRun(eng, 100000ULL);
    VdmFlushLine(Vdm);
    return Vdm->Exited && Vdm->ExitCode == 0;
}

/* Stage 2 16-bit x86 integer compute benchmark (nested loop: ~3.2M guest x86 instrs) */
static BOOL VdmRunBench16(PNTVDM64_STATE Vdm, BOOLEAN UseJit, DWORD *OutMs, USHORT *OutAx, USHORT *OutDx)
{
    /*
     * 16-bit x86 benchmark:
     *   0100: MOV BX, 16       ; outer = 16
     *   0103: XOR AX, AX       ; sum = 0
     *   0105: MOV DX, 0x1234   ; acc = 0x1234
     *   0108: MOV CX, 40000    ; inner = 40,000 (16 * 40,000 * 5 = 3,200,000 x86 instrs!)
     *   010B: ADD AX, CX       ; sum += cx
     *   010D: XOR DX, AX       ; acc ^= sum
     *   010F: INC SI           ; chained INC (tests CF preservation!)
     *   0110: INC DI
     *   0111: LOOP 010B        ; rel8 = -8 (0xF8)
     *   0113: DEC BX
     *   0114: JNZ 0108         ; rel8 = -14 (0xF2)
     *   0116: MOV SI, AX       ; save AX in SI (INT 21h 4C clobbers AX)
     *   0118: MOV AX, 4C00h
     *   011B: INT 21h
     */
    static const UCHAR benchCom[] = {
        0xBB, 0xA0, 0x00,       /* 0100: MOV BX, 160 (~32M x86 instrs!) */
        0x31, 0xC0,             /* 0103: XOR AX, AX */
        0xBA, 0x34, 0x12,       /* 0105: MOV DX, 0x1234 */
        0xB9, 0x40, 0x9C,       /* 0108: MOV CX, 40000 */
        0x01, 0xC8,             /* 010B: ADD AX, CX */
        0x31, 0xC2,             /* 010D: XOR DX, AX */
        0x46,                   /* 010F: INC SI */
        0x47,                   /* 0110: INC DI */
        0xE2, 0xF8,             /* 0111: LOOP 010B */
        0x4B,                   /* 0113: DEC BX */
        0x75, 0xF2,             /* 0114: JNZ 0108 */
        0x89, 0xC6,             /* 0116: MOV SI, AX */
        0xB8, 0x00, 0x4C,       /* 0118: MOV AX, 4C00h */
        0xCD, 0x21              /* 011B: INT 21h */
    };
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    USHORT pspSeg = VdmAllocMcb(Vdm, 0x100, 0, "BENCH16", NULL);

    eng->JitEnabled = UseJit;
    eng->StepsExecuted = 0;
    Vdm->Exited = FALSE;
    Vdm->ExitCode = 0;
    Vdm->CurrentPsp = pspSeg;

    X86JitPrepareGuestWrite(eng, ((ULONG)pspSeg << 4) + 0x100, sizeof(benchCom));
    X86JitSasWrite(eng, ((ULONG)pspSeg << 4) + 0x100, benchCom, sizeof(benchCom));
    Fast486SetSegment(cpu, FAST486_REG_DS, pspSeg);
    Fast486SetSegment(cpu, FAST486_REG_ES, pspSeg);
    Fast486SetStack(cpu, pspSeg, 0xFFFE);
    Fast486ExecuteAt(cpu, pspSeg, 0x0100);

    DWORD t0 = GetTickCount();
    X86JitRun(eng, 100000000ULL);
    DWORD dt = GetTickCount() - t0;
    if (OutMs) *OutMs = dt;
    if (OutAx) *OutAx = cpu->GeneralRegs[FAST486_REG_ESI].LowWord;
    if (OutDx) *OutDx = cpu->GeneralRegs[FAST486_REG_EDX].LowWord;
    return Vdm->Exited && Vdm->ExitCode == 0;
}

/* 32-bit Protected Mode (MODE_PM32) benchmark: 32-bit ALU, IMUL, CIX BSF/BSR, CMOVNE, mem store */
static BOOL VdmRunBench32(PNTVDM64_STATE Vdm, BOOLEAN UseJit, DWORD *OutMs, ULONG *OutEax, ULONG *OutEdx)
{
    /*
     * Flat 32-bit x86 code at linear 0x00100000 (data scratch at EBP = 0x00102000):
     *   MOV EBP, 0x00102000
     *   MOV EBX, 100           ; outer = 100
     *   MOV EAX, 0x12345678
     *   MOV EDX, 0x9E3779B9
     * outer:
     *   MOV ECX, 20000         ; inner = 20,000 (100 * 20,000 * 8 = 16,000,000 32-bit x86 instrs)
     * inner:
     *   ADD EAX, ECX           ; 01 C8
     *   IMUL EAX, EDX          ; 0F AF C2
     *   BSF ESI, EAX           ; 0F BC F0 (EV67 CIX cttz!)
     *   BSR EDI, EAX           ; 0F BD F8 (EV67 CIX ctlz!)
     *   XOR EDX, ESI           ; 31 F2
     *   ADD EDX, EDI           ; 01 FA
     *   MOV [EBP+0], EAX       ; 89 45 00
     *   LOOP inner             ; E2 ED (-19)
     *   DEC EBX                ; 4B
     *   JNZ outer              ; 75 E5 (-27)
     *   BOP 0xFE (UNSIMULATE)  ; C4 C4 FE
     */
    static const UCHAR code32[] = {
        0xBD, 0x00, 0x20, 0x10, 0x00,     /* MOV EBP, 0x00102000 */
        0xBB, 0x64, 0x00, 0x00, 0x00,     /* MOV EBX, 100 */
        0xB8, 0x78, 0x56, 0x34, 0x12,     /* MOV EAX, 0x12345678 */
        0xBA, 0xB9, 0x79, 0x37, 0x9E,     /* MOV EDX, 0x9E3779B9 */
        /* outer (+20): */
        0xB9, 0x20, 0x4E, 0x00, 0x00,     /* MOV ECX, 20000 */
        /* inner (+25): */
        0x01, 0xC8,                       /* ADD EAX, ECX */
        0x0F, 0xAF, 0xC2,                 /* IMUL EAX, EDX */
        0x0F, 0xBC, 0xF0,                 /* BSF ESI, EAX */
        0x0F, 0xBD, 0xF8,                 /* BSR EDI, EAX */
        0x31, 0xF2,                       /* XOR EDX, ESI */
        0x01, 0xFA,                       /* ADD EDX, EDI */
        0x89, 0x45, 0x00,                 /* MOV [EBP+0], EAX */
        0xE2, 0xEC,                       /* LOOP inner (-20: 45 -> 25) */
        0x4B,                             /* DEC EBX */
        0x75, 0xE4,                       /* JNZ outer (-28: 48 -> 20) */
        0xC4, 0xC4, 0xFE                  /* BOP_UNSIMULATE */
    };
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    X86JIT_CPU_MODE savedMode = eng->Mode;

    X86JitTier1InvalidateAll(eng);
    eng->Mode = X86JIT_MODE_PM32;
    eng->JitEnabled = UseJit;
    eng->StepsExecuted = 0;

    /* Configure flat 32-bit Protected Mode segments in fast486 */
    cpu->ControlRegisters[FAST486_REG_CR0] |= FAST486_CR0_PE;
    for (int s = 0; s < FAST486_NUM_SEG_REGS; s++)
    {
        cpu->SegmentRegs[s].Selector  = (USHORT)((s == FAST486_REG_CS) ? 0x08 : 0x10);
        cpu->SegmentRegs[s].Base      = 0;
        cpu->SegmentRegs[s].Limit     = 0xFFFFFFFFU;
        cpu->SegmentRegs[s].Present   = TRUE;
        cpu->SegmentRegs[s].Size      = TRUE; /* 32-bit default operand/address size! */
        cpu->SegmentRegs[s].ReadWrite = TRUE;
        cpu->SegmentRegs[s].Executable = (s == FAST486_REG_CS);
    }
    cpu->InstPtr.Long = 0x00100000U;
    cpu->SavedInstPtr.Long = 0x00100000U;
    cpu->GeneralRegs[FAST486_REG_ESP].Long = 0x00110000U;

    X86JitPrepareGuestWrite(eng, 0x00100000U, sizeof(code32));
    X86JitSasWrite(eng, 0x00100000U, code32, sizeof(code32));

    DWORD t0 = GetTickCount();
    X86JitRun(eng, 100000000ULL);
    DWORD dt = GetTickCount() - t0;

    if (OutMs)  *OutMs  = dt;
    if (OutEax) *OutEax = cpu->GeneralRegs[FAST486_REG_EAX].Long;
    if (OutEdx) *OutEdx = cpu->GeneralRegs[FAST486_REG_EDX].Long;

    eng->Mode = savedMode;
    return TRUE;
}

/* Pentium II (i686) + MMX verification & Tier 0 vs Tier 1 benchmark (QPC microsecond precision) */
static BOOL VdmRunMmxBench(NTVDM64_STATE *Vdm, BOOL UseJit, ULONG64 *OutUs1, ULONGLONG *OutMm0_1,
                           ULONG64 *OutUs2, ULONGLONG *OutMm0_2, BOOL *OutP2Ok)
{
    static const UCHAR p2checkClean[] = {
        0x31, 0xC0,                       /* XOR EAX, EAX */
        0x0F, 0xA2,                       /* CPUID */
        0x89, 0x5D, 0x00,                 /* MOV [EBP+0], EBX */
        0x89, 0x55, 0x04,                 /* MOV [EBP+4], EDX */
        0x89, 0x4D, 0x08,                 /* MOV [EBP+8], ECX */
        0xB8, 0x01, 0x00, 0x00, 0x00,     /* MOV EAX, 1 */
        0x0F, 0xA2,                       /* CPUID */
        0x89, 0x45, 0x0C,                 /* MOV [EBP+12], EAX */
        0x89, 0x55, 0x10,                 /* MOV [EBP+16], EDX */
        0x0F, 0x31,                       /* RDTSC */
        0x89, 0x45, 0x14,                 /* MOV [EBP+20], EAX */
        0x31, 0xF6,                       /* XOR ESI, ESI */
        0xB8, 0x88, 0x77, 0x66, 0x55,     /* MOV EAX, 0x55667788 */
        0xBA, 0x44, 0x33, 0x22, 0x11,     /* MOV EDX, 0x11223344 */
        0xBB, 0x11, 0x00, 0xFF, 0xEE,     /* MOV EBX, 0xEEFF0011 */
        0xB9, 0xDD, 0xCC, 0xBB, 0xAA,     /* MOV ECX, 0xAABBCCDD */
        0x0F, 0xC7, 0x4D, 0x20,           /* CMPXCHG8B [EBP+32] */
        0x0F, 0x44, 0xF3,                 /* CMOVE ESI, EBX */
        0xC4, 0xC4, 0xFE                  /* BOP_UNSIMULATE */
    };
    /* Kernel 1: 10M-insn Register-Pinned ALU/MVI/Mul MMX Loop */
    static const UCHAR mmxLoop1[] = {
        0xB8, 0x78, 0x56, 0x34, 0x12,     /*  0: MOV EAX, 0x12345678 */
        0xBA, 0xB9, 0x79, 0x37, 0x9E,     /*  5: MOV EDX, 0x9E3779B9 */
        0xBE, 0xEF, 0xCD, 0xAB, 0x89,     /* 10: MOV ESI, 0x89ABCDEF */
        0x0F, 0x6E, 0xC0,                 /* 15: MOVD MM0, EAX */
        0x0F, 0x6E, 0xCA,                 /* 18: MOVD MM1, EDX */
        0x0F, 0x6E, 0xD6,                 /* 21: MOVD MM2, ESI */
        0x0F, 0x73, 0xF0, 0x20,           /* 24: PSLLQ MM0, 32 */
        0x0F, 0xEB, 0xC1,                 /* 28: POR MM0, MM1 */
        0x0F, 0x73, 0xF2, 0x10,           /* 31: PSLLQ MM2, 16 */
        0x0F, 0xEB, 0xD0,                 /* 35: POR MM2, MM0 */
        0xBB, 0x32, 0x00, 0x00, 0x00,     /* 38: MOV EBX, 50 */
        /* outer (43): */
        0xB9, 0x20, 0x4E, 0x00, 0x00,     /* 43: MOV ECX, 20000 */
        /* inner (48): */
        0x0F, 0xFC, 0xC1,                 /* 48: PADDB MM0, MM1 */
        0x0F, 0xFD, 0xC2,                 /* 51: PADDW MM0, MM2 */
        0x0F, 0xFE, 0xC1,                 /* 54: PADDD MM0, MM1 */
        0x0F, 0xDC, 0xC2,                 /* 57: PADDUSB MM0, MM2 (EV67 MVI minub8!) */
        0x0F, 0xD8, 0xC1,                 /* 60: PSUBUSB MM0, MM1 (EV67 MVI maxub8!) */
        0x0F, 0xD5, 0xC2,                 /* 63: PMULLW MM0, MM2 */
        0x0F, 0xEF, 0xC1,                 /* 66: PXOR MM0, MM1 */
        0x0F, 0x71, 0xD0, 0x01,           /* 69: PSRLW MM0, 1 */
        0x0F, 0xFC, 0xCA,                 /* 73: PADDB MM1, MM2 */
        0xE2, 0xE2,                       /* 76: LOOP inner (-30: 78 -> 48) */
        0x4B,                             /* 78: DEC EBX */
        0x75, 0xDA,                       /* 79: JNZ outer (-38: 81 -> 43) */
        0x0F, 0x77,                       /* 81: EMMS */
        0xC4, 0xC4, 0xFE                  /* 83: BOP_UNSIMULATE */
    };
    /* Kernel 2: 8M-insn Multimedia/Codec MMX Loop (MOVQ [mem], PUNPCKLBW, PMADDWD, PACKUSWB, PCMPEQB, PADDUSB) */
    static const UCHAR mmxLoop2[] = {
        0xBD, 0x00, 0x20, 0x10, 0x00,     /*  0: MOV EBP, 0x00102000 */
        0xB8, 0x44, 0x33, 0x22, 0x11,     /*  5: MOV EAX, 0x11223344 */
        0xBA, 0x88, 0x77, 0x66, 0x55,     /* 10: MOV EDX, 0x55667788 */
        0xBE, 0x01, 0x02, 0xFF, 0xFE,     /* 15: MOV ESI, 0xFEFF0201 */
        0x0F, 0x6E, 0xC0,                 /* 20: MOVD MM0, EAX */
        0x0F, 0x6E, 0xCA,                 /* 23: MOVD MM1, EDX */
        0x0F, 0x6E, 0xD6,                 /* 26: MOVD MM2, ESI */
        0x0F, 0x73, 0xF0, 0x20,           /* 29: PSLLQ MM0, 32 */
        0x0F, 0xEB, 0xC1,                 /* 33: POR MM0, MM1 */
        0x0F, 0x7F, 0x45, 0x00,           /* 36: MOVQ [EBP+0], MM0 */
        0xBB, 0x32, 0x00, 0x00, 0x00,     /* 40: MOV EBX, 50 */
        /* outer (45): */
        0xB9, 0x20, 0x4E, 0x00, 0x00,     /* 45: MOV ECX, 20000 */
        /* inner (50): */
        0x0F, 0x6F, 0x45, 0x00,           /* 50: MOVQ MM0, [EBP+0] */
        0x0F, 0x60, 0xC1,                 /* 54: PUNPCKLBW MM0, MM1 (EV67 MVI unpkbw!) */
        0x0F, 0xF5, 0xC2,                 /* 57: PMADDWD MM0, MM2 */
        0x0F, 0x67, 0xC1,                 /* 60: PACKUSWB MM0, MM1 (EV67 MVI maxsw4+minuw4+pkwb!) */
        0x0F, 0x74, 0xCA,                 /* 63: PCMPEQB MM1, MM2 (Alpha cmpbge+zapnot!) */
        0x0F, 0xDC, 0xC1,                 /* 66: PADDUSB MM0, MM1 (EV67 MVI minub8!) */
        0x0F, 0x7F, 0x45, 0x00,           /* 69: MOVQ [EBP+0], MM0 */
        0xE2, 0xE7,                       /* 73: LOOP inner (-25: 75 -> 50) */
        0x4B,                             /* 75: DEC EBX */
        0x75, 0xDF,                       /* 76: JNZ outer (-33: 78 -> 45) */
        0x0F, 0x77,                       /* 78: EMMS */
        0xC4, 0xC4, 0xFE                  /* 80: BOP_UNSIMULATE */
    };

    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    X86JIT_CPU_MODE savedMode = eng->Mode;
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);

    X86JitTier1InvalidateAll(eng);
    eng->Mode = X86JIT_MODE_PM32;
    eng->JitEnabled = UseJit;
    eng->StepsExecuted = 0;

    cpu->ControlRegisters[FAST486_REG_CR0] |= FAST486_CR0_PE;
    for (int s = 0; s < FAST486_NUM_SEG_REGS; s++)
    {
        cpu->SegmentRegs[s].Selector  = (USHORT)((s == FAST486_REG_CS) ? 0x08 : 0x10);
        cpu->SegmentRegs[s].Base      = 0;
        cpu->SegmentRegs[s].Limit     = 0xFFFFFFFFU;
        cpu->SegmentRegs[s].Present   = TRUE;
        cpu->SegmentRegs[s].Size      = TRUE;
        cpu->SegmentRegs[s].ReadWrite = TRUE;
        cpu->SegmentRegs[s].Executable = (s == FAST486_REG_CS);
    }

    if (OutP2Ok)
    {
        ULONGLONG seed64 = 0x1122334455667788ULL;
        ULONG outBuf[6] = {0};
        ULONGLONG swapped64 = 0;
        X86JitPrepareGuestWrite(eng, 0x00102000U, 64);
        X86JitSasWrite(eng, 0x00102020U, &seed64, 8);
        X86JitPrepareGuestWrite(eng, 0x00100000U, sizeof(p2checkClean));
        X86JitSasWrite(eng, 0x00100000U, p2checkClean, sizeof(p2checkClean));
        cpu->GeneralRegs[FAST486_REG_EBP].Long = 0x00102000U;
        cpu->GeneralRegs[FAST486_REG_ESP].Long = 0x00110000U;
        cpu->InstPtr.Long = 0x00100000U;
        cpu->SavedInstPtr.Long = 0x00100000U;
        X86JitRun(eng, 10000ULL);
        X86JitSasRead(&eng->Sas, 0x00102000U, outBuf, sizeof(outBuf));
        X86JitSasRead(&eng->Sas, 0x00102020U, &swapped64, 8);
        *OutP2Ok = (outBuf[0] == 0x756E6547U && outBuf[1] == 0x49656E69U && outBuf[2] == 0x6C65746EU &&
                    outBuf[3] == 0x00000650U && (outBuf[4] & (1U << 23)) && (outBuf[4] & (1U << 15)) &&
                    swapped64 == 0xAABBCCDDEEFF0011ULL &&
                    cpu->GeneralRegs[FAST486_REG_ESI].Long == 0xEEFF0011U);
    }

    /* Kernel 1 */
    eng->StepsExecuted = 0;
    X86JitTier1InvalidateAll(eng);
    X86JitPrepareGuestWrite(eng, 0x00100000U, sizeof(mmxLoop1));
    X86JitSasWrite(eng, 0x00100000U, mmxLoop1, sizeof(mmxLoop1));
    cpu->GeneralRegs[FAST486_REG_ESP].Long = 0x00110000U;
    cpu->InstPtr.Long = 0x00100000U;
    cpu->SavedInstPtr.Long = 0x00100000U;
    QueryPerformanceCounter(&t0);
    X86JitRun(eng, 100000000ULL);
    QueryPerformanceCounter(&t1);
    if (OutUs1)   *OutUs1   = (freq.QuadPart > 0) ? (ULONG64)((t1.QuadPart - t0.QuadPart) * 1000000ULL / (ULONG64)freq.QuadPart) : 0;
    if (OutMm0_1) *OutMm0_1 = cpu->FpuRegisters[0].Mantissa;

    /* Kernel 2 */
    eng->StepsExecuted = 0;
    X86JitTier1InvalidateAll(eng);
    X86JitPrepareGuestWrite(eng, 0x00102000U, 64);
    X86JitPrepareGuestWrite(eng, 0x00100000U, sizeof(mmxLoop2));
    X86JitSasWrite(eng, 0x00100000U, mmxLoop2, sizeof(mmxLoop2));
    cpu->GeneralRegs[FAST486_REG_ESP].Long = 0x00110000U;
    cpu->InstPtr.Long = 0x00100000U;
    cpu->SavedInstPtr.Long = 0x00100000U;
    QueryPerformanceCounter(&t0);
    X86JitRun(eng, 100000000ULL);
    QueryPerformanceCounter(&t1);
    if (OutUs2)   *OutUs2   = (freq.QuadPart > 0) ? (ULONG64)((t1.QuadPart - t0.QuadPart) * 1000000ULL / (ULONG64)freq.QuadPart) : 0;
    if (OutMm0_2) *OutMm0_2 = cpu->FpuRegisters[0].Mantissa;

    eng->Mode = savedMode;
    return TRUE;
}

/* Tier 0 vs Tier 1 vs Tier 2 microsecond benchmark (PM32 Integer/CIX + MMX/MVI) */
static VOID VdmRunTier2Bench(NTVDM64_STATE *Vdm)
{
    static const UCHAR pm32Code[] = {
        0xBD, 0x00, 0x20, 0x10, 0x00,     /*  0: MOV EBP, 0x00102000 */
        0xBB, 0x64, 0x00, 0x00, 0x00,     /*  5: MOV EBX, 100 */
        0xB8, 0x78, 0x56, 0x34, 0x12,     /* 10: MOV EAX, 0x12345678 */
        0xBA, 0xB9, 0x79, 0x37, 0x9E,     /* 15: MOV EDX, 0x9E3779B9 */
        /* outer (20): */
        0xB9, 0x20, 0x4E, 0x00, 0x00,     /* 20: MOV ECX, 20000 */
        /* inner (25): */
        0x01, 0xC8,                       /* 25: ADD EAX, ECX */
        0x0F, 0xAF, 0xC2,                 /* 27: IMUL EAX, EDX */
        0x0F, 0xBC, 0xF0,                 /* 30: BSF ESI, EAX */
        0x0F, 0xBD, 0xF8,                 /* 33: BSR EDI, EAX */
        0x31, 0xF2,                       /* 36: XOR EDX, ESI */
        0x01, 0xFA,                       /* 38: ADD EDX, EDI */
        0x89, 0x45, 0x00,                 /* 40: MOV [EBP+0], EAX */
        0xE2, 0xEC,                       /* 43: LOOP inner (-20 -> 25) */
        0x4B,                             /* 45: DEC EBX */
        0x75, 0xE4,                       /* 46: JNZ outer (-28 -> 20) */
        0xC4, 0xC4, 0xFE                  /* 48: BOP_UNSIMULATE */
    };
    static const UCHAR mmxCode[] = {
        0xB8, 0x78, 0x56, 0x34, 0x12,
        0xBA, 0xB9, 0x79, 0x37, 0x9E,
        0xBE, 0xEF, 0xCD, 0xAB, 0x89,
        0x0F, 0x6E, 0xC0, 0x0F, 0x6E, 0xCA, 0x0F, 0x6E, 0xD6,
        0x0F, 0x73, 0xF0, 0x20, 0x0F, 0xEB, 0xC1,
        0x0F, 0x73, 0xF2, 0x10, 0x0F, 0xEB, 0xD0,
        0xBB, 0x32, 0x00, 0x00, 0x00,     /* MOV EBX, 50 */
        /* outer (43): */
        0xB9, 0x20, 0x4E, 0x00, 0x00,     /* MOV ECX, 20000 */
        /* inner (48): */
        0x0F, 0xFC, 0xC1,                 /* PADDB MM0, MM1 */
        0x0F, 0xFD, 0xC2,                 /* PADDW MM0, MM2 */
        0x0F, 0xFE, 0xC1,                 /* PADDD MM0, MM1 */
        0x0F, 0xDC, 0xC2,                 /* PADDUSB MM0, MM2 */
        0x0F, 0xD8, 0xC1,                 /* PSUBUSB MM0, MM1 */
        0x0F, 0xD5, 0xC2,                 /* PMULLW MM0, MM2 */
        0x0F, 0xEF, 0xC1,                 /* PXOR MM0, MM1 */
        0x0F, 0x71, 0xD0, 0x01,           /* PSRLW MM0, 1 */
        0x0F, 0xFC, 0xCA,                 /* PADDB MM1, MM2 */
        0xE2, 0xE2,                       /* LOOP inner (-30 -> 48) */
        0x4B, 0x75, 0xDA,                 /* DEC EBX; JNZ outer */
        0x0F, 0x77, 0xC4, 0xC4, 0xFE      /* EMMS; BOP */
    };
    PX86JIT_ENGINE eng = &Vdm->Engine;
    PFAST486_STATE cpu = &eng->Cpu;
    X86JIT_CPU_MODE savedMode = eng->Mode;
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);

    eng->Mode = X86JIT_MODE_PM32;
    cpu->ControlRegisters[FAST486_REG_CR0] |= FAST486_CR0_PE;
    for (int s = 0; s < FAST486_NUM_SEG_REGS; s++)
    {
        cpu->SegmentRegs[s].Selector = (USHORT)((s == FAST486_REG_CS) ? 0x08 : 0x10);
        cpu->SegmentRegs[s].Base = 0; cpu->SegmentRegs[s].Limit = 0xFFFFFFFFU;
        cpu->SegmentRegs[s].Present = TRUE; cpu->SegmentRegs[s].Size = TRUE;
        cpu->SegmentRegs[s].ReadWrite = TRUE; cpu->SegmentRegs[s].Executable = (s == FAST486_REG_CS);
    }

    /* --- 1. PM32 Integer/CIX Loop: Tier 1 vs Tier 2 --- */
    ULONG64 usT1 = 0, usT2 = 0;
    ULONG eaxT1 = 0, edxT1 = 0, eaxT2 = 0, edxT2 = 0;
    ULONG t2Insns = 0, t2DeadFl = 0, t2Zaps = 0;

    for (int tier = 1; tier <= 2; tier++)
    {
        X86JitTier1InvalidateAll(eng);
        eng->JitEnabled = TRUE; eng->StepsExecuted = 0;
        X86JitPrepareGuestWrite(eng, 0x00102000U, 64);
        X86JitPrepareGuestWrite(eng, 0x00100000U, sizeof(pm32Code));
        X86JitSasWrite(eng, 0x00100000U, pm32Code, sizeof(pm32Code));
        if (tier == 2)
            X86JitTier2PromoteBlock32(eng, 0, 0x00100000U + 25, &t2Insns, &t2DeadFl, &t2Zaps);
        cpu->GeneralRegs[FAST486_REG_ESP].Long = 0x00110000U;
        cpu->InstPtr.Long = 0x00100000U; cpu->SavedInstPtr.Long = 0x00100000U;
        QueryPerformanceCounter(&t0);
        X86JitRun(eng, 100000000ULL);
        QueryPerformanceCounter(&t1);
        ULONG64 us = (freq.QuadPart > 0) ? (ULONG64)((t1.QuadPart - t0.QuadPart) * 1000000ULL / (ULONG64)freq.QuadPart) : 0;
        if (tier == 1) { usT1 = us; eaxT1 = cpu->GeneralRegs[FAST486_REG_EAX].Long; edxT1 = cpu->GeneralRegs[FAST486_REG_EDX].Long; }
        else           { usT2 = us; eaxT2 = cpu->GeneralRegs[FAST486_REG_EAX].Long; edxT2 = cpu->GeneralRegs[FAST486_REG_EDX].Long; }
    }
    DbgPrint("NTVDM64[TIER2-PM32]: Tier1=%llu us (~%llu MIPS) vs Tier2=%llu us (~%llu MIPS) match=%s gain=%llu.%llux (insns=%lu deadFl=%lu zapsElim=%lu)\n",
             (unsigned long long)usT1, (unsigned long long)(usT1 ? 16000000ULL / usT1 : 0),
             (unsigned long long)usT2, (unsigned long long)(usT2 ? 16000000ULL / usT2 : 0),
             (eaxT1 == eaxT2 && edxT1 == edxT2) ? "EXACT" : "MISMATCH",
             (unsigned long long)(usT2 ? usT1 / usT2 : 0),
             (unsigned long long)(usT2 ? (usT1 * 10 / usT2) % 10 : 0),
             t2Insns, t2DeadFl, t2Zaps);

    /* --- 2. MMX/MVI Loop: Tier 1 vs Tier 2 (LICM hoisted SWAR masks in t4/t5/t6!) --- */
    ULONGLONG mmT1 = 0, mmT2 = 0;
    t2Insns = t2DeadFl = t2Zaps = 0;
    for (int tier = 1; tier <= 2; tier++)
    {
        X86JitTier1InvalidateAll(eng);
        eng->JitEnabled = TRUE; eng->StepsExecuted = 0;
        X86JitPrepareGuestWrite(eng, 0x00100000U, sizeof(mmxCode));
        X86JitSasWrite(eng, 0x00100000U, mmxCode, sizeof(mmxCode));
        if (tier == 2)
            X86JitTier2PromoteBlock32(eng, 0, 0x00100000U + 48, &t2Insns, &t2DeadFl, &t2Zaps);
        cpu->GeneralRegs[FAST486_REG_ESP].Long = 0x00110000U;
        cpu->InstPtr.Long = 0x00100000U; cpu->SavedInstPtr.Long = 0x00100000U;
        QueryPerformanceCounter(&t0);
        X86JitRun(eng, 100000000ULL);
        QueryPerformanceCounter(&t1);
        ULONG64 us = (freq.QuadPart > 0) ? (ULONG64)((t1.QuadPart - t0.QuadPart) * 1000000ULL / (ULONG64)freq.QuadPart) : 0;
        if (tier == 1) { usT1 = us; mmT1 = cpu->FpuRegisters[0].Mantissa; }
        else           { usT2 = us; mmT2 = cpu->FpuRegisters[0].Mantissa; }
    }
    DbgPrint("NTVDM64[TIER2-MMX]: Tier1=%llu us (~%llu MIPS) vs Tier2=%llu us (~%llu MIPS) match=%s gain=%llu.%llux (insns=%lu MM0=%016llX)\n",
             (unsigned long long)usT1, (unsigned long long)(usT1 ? 10000163ULL / usT1 : 0),
             (unsigned long long)usT2, (unsigned long long)(usT2 ? 10000163ULL / usT2 : 0),
             (mmT1 == mmT2) ? "EXACT" : "MISMATCH",
             (unsigned long long)(usT2 ? usT1 / usT2 : 0),
             (unsigned long long)(usT2 ? (usT1 * 10 / usT2) % 10 : 0),
             t2Insns, (unsigned long long)mmT2);

    eng->Mode = savedMode;
}
#endif /* NTVDM64_SELFTEST */

int main(int argc, char **argv)
{
    NTVDM64_STATE *vdm;
    const char *appPath = NULL;
    const char *appArgs = "";
    const char *freeDosKernel = NULL;
    const char *diskImgPath = NULL;
    const char *mountDir = NULL;
    BOOL verifyJit = FALSE;
#ifdef NTVDM64_SELFTEST
    BOOL selfTest = FALSE;
    BOOL runBench = FALSE;
    BOOL runPm32Bench = FALSE;
    BOOL runMmxBench = FALSE;
    BOOL runT2Bench = FALSE;
    BOOL wow16SelfTest = FALSE;
#endif

    for (int i = 1; i < argc; i++)
    {
#ifdef NTVDM64_SELFTEST
        if (!strcmp(argv[i], "--selftest"))
            selfTest = TRUE;
        else if (!strcmp(argv[i], "--bench"))
            runBench = TRUE;
        else if (!strcmp(argv[i], "--pm32-bench"))
            runPm32Bench = TRUE;
        else if (!strcmp(argv[i], "--mmx-bench"))
            runMmxBench = TRUE;
        else if (!strcmp(argv[i], "--t2-bench"))
            runT2Bench = TRUE;
        else if (!strcmp(argv[i], "--wow16-selftest"))
            wow16SelfTest = TRUE;
        else
#endif
        if (!strcmp(argv[i], "--verify-jit"))
            verifyJit = TRUE;
        else if (!strcmp(argv[i], "--freedos") && i + 1 < argc)
            freeDosKernel = argv[++i];
        else if (!strcmp(argv[i], "--disk") && i + 1 < argc)
            diskImgPath = argv[++i];
        else if (!strcmp(argv[i], "--mount") && i + 1 < argc)
            mountDir = argv[++i];
        else if (!strcmp(argv[i], "--app") && i + 1 < argc)
            appPath = argv[++i];
        else if (!strcmp(argv[i], "--cmd") && i + 1 < argc)
            appArgs = argv[++i];
        else if (argv[i][0] != '-' && !appPath)
            appPath = argv[i];
    }

    vdm = (NTVDM64_STATE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*vdm));
    if (!vdm) return 1;

    if (mountDir)
    {
        strncpy(vdm->MountDir, mountDir, MAX_PATH - 1);
        vdm->MountDir[MAX_PATH - 1] = '\0';
    }
    if (diskImgPath)
    {
        vdm->DiskFile = CreateFileA(diskImgPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (vdm->DiskFile != INVALID_HANDLE_VALUE)
        {
            LARGE_INTEGER sz;
            if (GetFileSizeEx(vdm->DiskFile, &sz))
                vdm->DiskSectors = (ULONG)(sz.QuadPart / 512LL);
        }
    }

    QueryPerformanceFrequency(&vdm->PitQpcFreq);
    QueryPerformanceCounter(&vdm->PitQpcStart);
    vdm->DosHandles[0] = GetStdHandle(STD_INPUT_HANDLE);
    vdm->DosHandles[1] = GetStdHandle(STD_OUTPUT_HANDLE);
    vdm->DosHandles[2] = GetStdHandle(STD_ERROR_HANDLE);

    if (!X86JitInit(&vdm->Engine,
                    X86JIT_MODE_REAL16,
                    X86JIT_MEM_POLICY_OFFSET_BASE,
                    VdmOnBop,
                    VdmOnIoRead, VdmOnIoWrite, NULL,
                    vdm))
    {
        DbgPrint("NTVDM64: X86JitInit failed\n");
        HeapFree(GetProcessHeap(), 0, vdm);
        return 1;
    }

    vdm->Engine.VerifyJit = verifyJit ? TRUE : FALSE;

    DbgPrint("NTVDM64: Alpha64 caps amask=0x%llx BWX=%d FIX=%d CIX=%d MVI=%d JIT=%d Verify=%d GuestBase=%p (%u MB)\n",
             (unsigned long long)vdm->Engine.AlphaCaps.AmaskRaw,
             vdm->Engine.AlphaCaps.HasBwx,
             vdm->Engine.AlphaCaps.HasFix,
             vdm->Engine.AlphaCaps.HasCix,
             vdm->Engine.AlphaCaps.HasMvi,
             vdm->Engine.JitEnabled,
             vdm->Engine.VerifyJit,
             vdm->Engine.Sas.GuestBase,
             vdm->Engine.Sas.GuestSize / (1024 * 1024));

    VdmInitDosMemoryAndBios(vdm);
    VdmDpmiXmsInit(&vdm->DpmiXms, &vdm->Engine);

#ifdef NTVDM64_SELFTEST
    /* Stage 2 gate: cross-CPU thread-migration imb test + EV67 FIX/CIX gate */
    {
        BOOL imbOk = X86JitTestCrossCpuImb();
        BOOL fixCixOk = X86JitTestEv67FixCix(&vdm->Engine);
        DbgPrint("NTVDM64: Stage2 cross-CPU imb=%s EV67-FIX/CIX=%s\n",
                 imbOk ? "PASS" : "FAIL", fixCixOk ? "PASS" : "FAIL");
    }

    if (selfTest || (!appPath && !freeDosKernel && !runBench && !runPm32Bench && !runMmxBench && !runT2Bench && !wow16SelfTest))
    {
        BOOL ok = VdmRunSelfTest(vdm);
        DbgPrint("NTVDM64: selftest %s (steps=%llu bops=%llu exit=%u)\n",
                 ok ? "PASS" : "FAIL",
                 (unsigned long long)vdm->Engine.StepsExecuted,
                 (unsigned long long)vdm->Engine.BopCount,
                 vdm->ExitCode);
    }

    if (runBench)
    {
        DWORD msT0 = 0, msT1 = 0;
        USHORT axT0 = 0, dxT0 = 0, axT1 = 0, dxT1 = 0;
        BOOLEAN savedVerify = vdm->Engine.VerifyJit;
        vdm->Engine.VerifyJit = FALSE;

        VdmRunBench16(vdm, FALSE, &msT0, &axT0, &dxT0);
        ULONG64 stepsT0 = vdm->Engine.StepsExecuted;
        VdmRunBench16(vdm, TRUE,  &msT1, &axT1, &dxT1);
        ULONG64 stepsT1 = vdm->Engine.StepsExecuted;

        vdm->Engine.VerifyJit = savedVerify;
        DbgPrint("NTVDM64[BENCH]: Tier0=%lu ms (%llu steps AX=%04X DX=%04X) vs Tier1=%lu ms (%llu steps AX=%04X DX=%04X) match=%s speedup=%lu.%lux\n",
                 msT0, (unsigned long long)stepsT0, axT0, dxT0,
                 msT1, (unsigned long long)stepsT1, axT1, dxT1,
                 (axT0 == axT1 && dxT0 == dxT1) ? "EXACT" : "MISMATCH",
                 msT1 ? (msT0 / msT1) : msT0,
                 msT1 ? ((msT0 * 10 / msT1) % 10) : 0);
    }

    if (runPm32Bench)
    {
        DWORD msT0 = 0, msT1 = 0;
        ULONG eaxT0 = 0, edxT0 = 0, eaxT1 = 0, edxT1 = 0;
        VdmRunBench32(vdm, FALSE, &msT0, &eaxT0, &edxT0);
        ULONG64 stepsT0 = vdm->Engine.StepsExecuted;
        VdmRunBench32(vdm, TRUE,  &msT1, &eaxT1, &edxT1);
        ULONG64 stepsT1 = vdm->Engine.StepsExecuted;
        DbgPrint("NTVDM64[PM32-BENCH]: Tier0=%lu ms (%llu steps EAX=%08lX EDX=%08lX) vs Tier1=%lu ms (%llu steps EAX=%08lX EDX=%08lX) match=%s speedup=%lu.%lux\n",
                 msT0, (unsigned long long)stepsT0, eaxT0, edxT0,
                 msT1, (unsigned long long)stepsT1, eaxT1, edxT1,
                 (eaxT0 == eaxT1 && edxT0 == edxT1) ? "EXACT" : "MISMATCH",
                 msT1 ? (msT0 / msT1) : msT0,
                 msT1 ? ((msT0 * 10 / msT1) % 10) : 0);
    }

    if (runMmxBench)
    {
        ULONG64 us1T0 = 0, us1T1 = 0, us2T0 = 0, us2T1 = 0;
        ULONGLONG mm1T0 = 0, mm1T1 = 0, mm2T0 = 0, mm2T1 = 0;
        BOOL p2Ok = FALSE;
        VdmRunMmxBench(vdm, FALSE, &us1T0, &mm1T0, &us2T0, &mm2T0, &p2Ok);
        VdmRunMmxBench(vdm, TRUE,  &us1T1, &mm1T1, &us2T1, &mm2T1, NULL);
        DbgPrint("NTVDM64[P2+MMX-ALU]: P2-ISA=%s Tier0=%llu us (MM0=%016llX) vs Tier1=%llu us (MM0=%016llX) match=%s speedup=%llu.%llux (~%llu MIPS)\n",
                 p2Ok ? "PASS" : "FAIL",
                 (unsigned long long)us1T0, (unsigned long long)mm1T0,
                 (unsigned long long)us1T1, (unsigned long long)mm1T1,
                 (mm1T0 == mm1T1) ? "EXACT" : "MISMATCH",
                 (unsigned long long)(us1T1 ? (us1T0 / us1T1) : 0),
                 (unsigned long long)(us1T1 ? ((us1T0 * 10 / us1T1) % 10) : 0),
                 (unsigned long long)(us1T1 ? (10000163ULL / us1T1) : 0));
        DbgPrint("NTVDM64[P2+MMX-CODEC]: Tier0=%llu us (MM0=%016llX) vs Tier1=%llu us (MM0=%016llX) match=%s speedup=%llu.%llux (~%llu MIPS)\n",
                 (unsigned long long)us2T0, (unsigned long long)mm2T0,
                 (unsigned long long)us2T1, (unsigned long long)mm2T1,
                 (mm2T0 == mm2T1) ? "EXACT" : "MISMATCH",
                 (unsigned long long)(us2T1 ? (us2T0 / us2T1) : 0),
                 (unsigned long long)(us2T1 ? ((us2T0 * 10 / us2T1) % 10) : 0),
                 (unsigned long long)(us2T1 ? (8000163ULL / us2T1) : 0));
    }

    if (runT2Bench)
    {
        VdmRunTier2Bench(vdm);
    }
#endif /* NTVDM64_SELFTEST */

    if (freeDosKernel)
    {
        if (!VdmBootFreeDosKernel(vdm, freeDosKernel))
            vdm->ExitCode = 2;
    }

    if (appPath)
    {
        vdm->Exited = FALSE;
        vdm->ExitCode = 0;
        vdm->Engine.StepsExecuted = 0;
        vdm->Engine.JitEnabled = TRUE;
        DWORD tStart = GetTickCount();
        if (VdmLoadAndRunDosFile(vdm, appPath, appArgs))
        {
            DWORD tMs = GetTickCount() - tStart;
            DbgPrint("NTVDM64: '%s' finished (exited=%d exit=%u ms=%lu steps=%llu jit=%llu t0=%llu blocks=%llu smc=%llu verify=%llu div=%llu)\n",
                     appPath, vdm->Exited, vdm->ExitCode, tMs,
                     (unsigned long long)vdm->Engine.StepsExecuted,
                     (unsigned long long)vdm->Engine.Tier1.JitInstrsExecuted,
                     (unsigned long long)vdm->Engine.Tier1.Tier0FallbackInstrs,
                     (unsigned long long)vdm->Engine.Tier1.BlocksCompiled,
                     (unsigned long long)vdm->Engine.Tier1.SmcInvalidations,
                     (unsigned long long)vdm->Engine.Tier1.VerifyBlocksChecked,
                     (unsigned long long)vdm->Engine.Tier1.VerifyDivergences);
        }
        else
        {
            vdm->ExitCode = 2;
        }
    }

#ifdef NTVDM64_SELFTEST
    if (wow16SelfTest)
    {
        Wow16Init(&vdm->Engine);
        BOOL ok = Wow16RunGuiSelfTest(&vdm->Engine, 18000);
        DbgPrint("NTVDM64: Stage3 Win16 GUI self-test: %s\n", ok ? "PASS" : "FAIL");
        Wow16Shutdown();
    }
#endif

    for (int i = 1; i < 16; i++)
        if (vdm->RedirFiles[i]) CloseHandle(vdm->RedirFiles[i]);
    if (vdm->DiskFile && vdm->DiskFile != INVALID_HANDLE_VALUE)
        CloseHandle(vdm->DiskFile);

    UCHAR rc = vdm->ExitCode;
    X86JitDestroy(&vdm->Engine);
    HeapFree(GetProcessHeap(), 0, vdm);
    return (int)rc;
}
