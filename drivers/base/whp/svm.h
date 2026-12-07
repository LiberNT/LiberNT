/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD SVM virtual machine control block
 */

#pragma once

#define WHP_SVM_EFER_SVME (1ULL << 12)

typedef struct
{
    USHORT Selector;
    USHORT Attributes;
    ULONG Limit;
    ULONG64 Base;
} WHP_SVM_SEGMENT;

/* Offsets follow the VMCB layout in AMD APM volume 2, appendix B. */
typedef struct
{
    ULONG CrIntercept;
    ULONG DrIntercept;
    ULONG ExceptionIntercept;
    ULONG Intercept;
    ULONG InterceptExtended;
    UCHAR Reserved014[0x2c];
    ULONG64 IoPermissions;
    ULONG64 MsrPermissions;
    ULONG64 TscOffset;
    ULONG Asid;
    UCHAR TlbControl;
    UCHAR Reserved05D[0x3];
    ULONG InterruptControl;
    ULONG InterruptVector;
    ULONG InterruptState;
    UCHAR Reserved06C[0x4];
    ULONG64 ExitCode;
    ULONG64 ExitInfo1;
    ULONG64 ExitInfo2;
    ULONG64 ExitInterrupt;
    ULONG64 NestedControl;
    UCHAR Reserved098[0x10];
    ULONG64 EventInjection;
    ULONG64 NestedRoot;
    UCHAR Reserved0B8[0x10];
    ULONG64 NextRip;
    UCHAR InstructionLength;
    UCHAR InstructionBytes[15];
    UCHAR Reserved0E0[0x320];
    WHP_SVM_SEGMENT Es;
    WHP_SVM_SEGMENT Cs;
    WHP_SVM_SEGMENT Ss;
    WHP_SVM_SEGMENT Ds;
    WHP_SVM_SEGMENT Fs;
    WHP_SVM_SEGMENT Gs;
    WHP_SVM_SEGMENT Gdtr;
    WHP_SVM_SEGMENT Ldtr;
    WHP_SVM_SEGMENT Idtr;
    WHP_SVM_SEGMENT Tr;
    UCHAR Reserved4A0[0x2b];
    UCHAR Cpl;
    UCHAR Reserved4CC[0x4];
    ULONG64 Efer;
    UCHAR Reserved4D8[0x70];
    ULONG64 Cr4;
    ULONG64 Cr3;
    ULONG64 Cr0;
    ULONG64 Dr7;
    ULONG64 Dr6;
    ULONG64 Rflags;
    ULONG64 Rip;
    UCHAR Reserved580[0x58];
    ULONG64 Rsp;
    UCHAR Reserved5E0[0x18];
    ULONG64 Rax;
    ULONG64 Star;
    ULONG64 Lstar;
    ULONG64 Cstar;
    ULONG64 Sfmask;
    ULONG64 KernelGsBase;
    ULONG64 SysenterCs;
    ULONG64 SysenterEsp;
    ULONG64 SysenterEip;
    ULONG64 Cr2;
    UCHAR Reserved648[0x20];
    ULONG64 Pat;
    UCHAR Reserved670[0x990];
} WHP_SVM_VMCB;

C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, CrIntercept) == 0x0);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, DrIntercept) == 0x4);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, ExceptionIntercept) == 0x8);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Intercept) == 0xc);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, InterceptExtended) == 0x10);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, IoPermissions) == 0x40);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, MsrPermissions) == 0x48);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, TscOffset) == 0x50);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Asid) == 0x58);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, TlbControl) == 0x5c);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, InterruptControl) == 0x60);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, InterruptVector) == 0x64);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, InterruptState) == 0x68);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, ExitCode) == 0x70);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, ExitInfo1) == 0x78);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, ExitInfo2) == 0x80);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, ExitInterrupt) == 0x88);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, NestedControl) == 0x90);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, EventInjection) == 0xa8);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, NestedRoot) == 0xb0);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, NextRip) == 0xc8);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, InstructionLength) == 0xd0);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, InstructionBytes) == 0xd1);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Es) == 0x400);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Cs) == 0x410);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Ss) == 0x420);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Ds) == 0x430);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Fs) == 0x440);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Gs) == 0x450);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Gdtr) == 0x460);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Ldtr) == 0x470);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Idtr) == 0x480);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Tr) == 0x490);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Cpl) == 0x4cb);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Efer) == 0x4d0);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Cr4) == 0x548);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Cr3) == 0x550);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Cr0) == 0x558);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Dr7) == 0x560);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Dr6) == 0x568);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Rflags) == 0x570);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Rip) == 0x578);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Rsp) == 0x5d8);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Rax) == 0x5f8);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Star) == 0x600);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, KernelGsBase) == 0x620);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, SysenterEip) == 0x638);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Cr2) == 0x640);
C_ASSERT(FIELD_OFFSET(WHP_SVM_VMCB, Pat) == 0x668);
C_ASSERT(sizeof(WHP_SVM_VMCB) == PAGE_SIZE);

VOID WhpSvmLoadState(WHP_SVM_VMCB *Vmcb, const WHP_VP_STATE *State);
VOID WhpSvmSaveState(WHP_VP_STATE *State, const WHP_SVM_VMCB *Vmcb);

VOID WhpSvmDecodeExit(WHP_VP_STATE *State, const WHP_SVM_VMCB *Vmcb,
                      ULONG64 ExtendedExits, BOOLEAN DecodeAssist,
                      WHP_EXIT_CONTEXT *Exit);

typedef struct
{
    WHP_SVM_VMCB Guest;
    UCHAR HostVmload[PAGE_SIZE];
    UCHAR HostSave[PAGE_SIZE];
    UCHAR IoBitmap[3 * PAGE_SIZE];
    UCHAR MsrBitmap[2 * PAGE_SIZE];
    UCHAR GuestFx[PAGE_SIZE];
} WHP_SVM_PAGES;

C_ASSERT(FIELD_OFFSET(WHP_SVM_PAGES, HostVmload) == PAGE_SIZE);
C_ASSERT(FIELD_OFFSET(WHP_SVM_PAGES, HostSave) == 2 * PAGE_SIZE);
C_ASSERT(FIELD_OFFSET(WHP_SVM_PAGES, IoBitmap) == 3 * PAGE_SIZE);
C_ASSERT(FIELD_OFFSET(WHP_SVM_PAGES, MsrBitmap) == 6 * PAGE_SIZE);
C_ASSERT(FIELD_OFFSET(WHP_SVM_PAGES, GuestFx) == 8 * PAGE_SIZE);
C_ASSERT(sizeof(WHP_SVM_PAGES) == 9 * PAGE_SIZE);

WHP_SVM_PAGES *WhpSvmAllocate(ULONG64 NestedRoot);


BOOLEAN WhpSvmAvailable(VOID);
BOOLEAN WhpSvmHasNextRip(VOID);
NTSTATUS WhpSvmRun(WHP_SVM_PAGES *Pages, WHP_VP_STATE *State,
                   ULONG64 ExtendedExits, ULONG ExceptionBitmap, WHP_EXIT_CONTEXT *Exit);
