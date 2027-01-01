/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for unwinding inside x64 epilogs and for unusual unwind data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FUNCTION_BEGIN 0x1100
#define FUNCTION_END   0x1200
#define UNWIND_INFO    0x2000
#define PRIMARY_INFO   0x2100
#define FRAME_SLOT     8
#define KEPT           0xFF

#define V1 1
#define V2 2
#define CHAINED (UNW_FLAG_CHAININFO << 3)
#define RBP_FRAME 5

/* sub rsp, 20h; push rbp */
#define CODES "\x05\x32\x01\x50"
/* mov rbp, rsp; push rbp */
#define FRAME_CODES "\x04\x03\x01\x50"
/* sub rsp, 20h; push r12; push rdi; push rbp */
#define PUSH_CODES "\x08\x32\x04\xC0\x02\x70\x01\x50"

static DECLSPEC_ALIGN(4096) UCHAR Image[0x3000];
static DECLSPEC_ALIGN(16) ULONG64 Stack[64];

/* Rbp, Rdi, R12 and the return address are the stack slots they are loaded from, Frame is one as well */
typedef struct _EPILOG_CASE
{
    UCHAR VersionAndFlags;
    UCHAR PrologSize;
    UCHAR FrameRegister;
    UCHAR Position;
    PCSTR Codes;
    UCHAR CodesSize;
    PCSTR Instructions;
    UCHAR InstructionsSize;
    UCHAR Rbp, Rdi, R12, Rip, Frame;
} EPILOG_CASE;

#define BYTES(String) String, sizeof(String) - 1

static const EPILOG_CASE Cases[] =
{
    /* Instructions that end a function */
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x90"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xC3"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xC2\x08\x00"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF3\xC3"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF2\xC3"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF2\xC2\x08\x00"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF3\xC2\x08\x00"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x48\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xCB"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xE9\x00\x10\x00\x00"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF2\xE9\x00\x10\x00\x00"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF3\xE9\x00\x10\x00\x00"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xE9\x10\x00\x00\x00"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF2\xE9\x10\x00\x00\x00"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xE9\xBB\xFF\xFF\xFF"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0xF0, BYTES(CODES), BYTES("\xEB\x20"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xEB\x10"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF2\xFF\x25\x00\x00\x00\x00"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF3\xFF\x25\x00\x00\x00\x00"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xF2\x48\xFF\xE0"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xE8\x00\x00\x00\x00"), 4, KEPT, KEPT, 5, 0 },

    /* Instructions before the end */
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x48\x83\xC4\x20\x5D\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x40\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x48\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x5F\x5D\xC3"), 1, 0, KEPT, 2, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x41\x5C\x5D\xC3"), 1, KEPT, 0, 2, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\x5D\x90\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V1, 5, 0, 0x40, BYTES(CODES), BYTES("\xC9\xC3"), 4, KEPT, KEPT, 5, 0 },

    /* A record without codes has no epilog, unless it continues another one */
    { V1, 0, 0, 0x40, BYTES(""), BYTES("\x5D\xC3"), KEPT, KEPT, KEPT, 0, 0 },
    { V1 | CHAINED, 0, 0, 0x40, BYTES(""), BYTES("\x90"), 4, KEPT, KEPT, 5, 0 },
    { V1 | CHAINED, 0, 0, 0x40, BYTES(""), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V1 | CHAINED, 0, 0, 0x40, BYTES("\x00\x02"), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },

    /* An epilog counts inside the prolog as well */
    { V1, 5, 0, 0x00, BYTES(CODES), BYTES("\xC3"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 5, 0, 0x03, BYTES(CODES), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V1, 8, 0, 0x06, BYTES(CODES), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V1, 5, 0, 0x03, BYTES(CODES), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },

    /* The frame of a function with a frame register is where the return address is in an epilog */
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x90"), 8, KEPT, KEPT, 9, 8 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x48\x8D\x65\x00\x5D\xC3"), 8, KEPT, KEPT, 9, 9 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x48\x8D\x65\x10\x5D\xC3"), 10, KEPT, KEPT, 11, 11 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x48\x8D\xA5\x00\x00\x00\x00\x5D\xC3"), 8, KEPT, KEPT, 9, 9 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x48\x83\xC4\x20\x5D\xC3"), 4, KEPT, KEPT, 5, 5 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 1 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\xC3"), KEPT, KEPT, KEPT, 0, 0 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x48\x8D\x63\x00\x5D\xC3"), 8, KEPT, KEPT, 9, 8 },
    { V1, 4, RBP_FRAME, 0x40, BYTES(FRAME_CODES), BYTES("\x49\x8D\x65\x00\x5D\xC3"), 8, KEPT, KEPT, 9, 8 },
    { V1, 4, RBP_FRAME, 0x02, BYTES(FRAME_CODES), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },
    { V1, 4, RBP_FRAME, 0x02, BYTES(FRAME_CODES), BYTES("\x5D\xC3"), 0, KEPT, KEPT, 1, 0 },
    { V2, 4, RBP_FRAME, 0x02, BYTES("\x02\x06\xFE\x06" FRAME_CODES), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },

    /* Version 2 has the places of the epilogs, their instructions do not count */
    { V2, 5, 0, 0x40, BYTES(CODES), BYTES("\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V2, 5, 0, 0x40, BYTES("\x01\x16\x00\x06" CODES), BYTES("\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V2, 5, 0, 0xFF, BYTES("\x01\x16\x00\x06" CODES), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },
    { V2, 5, 0, 0xFF, BYTES("\x01\x06\x00\x06" CODES), BYTES("\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V2, 5, 0, 0xFF, BYTES("\x01\x26\x00\x06" CODES), BYTES("\xC3"), 4, KEPT, KEPT, 5, 0 },
    { V2, 5, 0, 0x40, BYTES("\x01\x06\xC0\x06" CODES), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },
    { V2, 5, 0, 0x41, BYTES("\x01\x06\xC0\x06" CODES), BYTES("\x90"), 4, KEPT, KEPT, 5, 0 },
    { V2, 8, 0, 0xFB, BYTES("\x05\x16\x00\x06" PUSH_CODES), BYTES("\x90"), 2, 1, 0, 3, 0 },
    { V2, 8, 0, 0xFC, BYTES("\x05\x16\x00\x06" PUSH_CODES), BYTES("\x90"), 1, 0, KEPT, 2, 0 },
    { V2, 8, 0, 0xFD, BYTES("\x05\x16\x00\x06" PUSH_CODES), BYTES("\x90"), 1, 0, KEPT, 2, 0 },
    { V2, 8, 0, 0xFE, BYTES("\x05\x16\x00\x06" PUSH_CODES), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },
    { V2, 8, 0, 0xFF, BYTES("\x05\x16\x00\x06" PUSH_CODES), BYTES("\x90"), KEPT, KEPT, KEPT, 0, 0 },
    { V2, 5, RBP_FRAME, 0xFC, BYTES("\x04\x16\x00\x06\x05\x03\x05\x72\x02\x70\x01\x50"), BYTES("\x90"), 1, 0, KEPT, 2, 2 },
    { V2, 5, RBP_FRAME, 0xFD, BYTES("\x04\x16\x00\x06\x05\x03\x05\x72\x02\x70\x01\x50"), BYTES("\x90"), 0, KEPT, KEPT, 1, 1 },
    /* push rdi; sub rsp, 8; push rbp in the prolog */
    { V2, 5, 0, 0xFD, BYTES("\x03\x16\x00\x06\x05\x70\x04\x02\x01\x50"), BYTES("\x90"), KEPT, 0, KEPT, 2, 0 },
    { V2, 5, 0, 0xFE, BYTES("\x03\x16\x00\x06\x05\x70\x04\x02\x01\x50"), BYTES("\x90"), KEPT, KEPT, KEPT, 1, 0 },
    { V2, 5, 0, 0xFF, BYTES("\x03\x16\x00\x06\x05\x70\x04\x02\x01\x50"), BYTES("\x90"), KEPT, KEPT, KEPT, 0, 0 },
    /* The pushes can be in the primary part of a function */
    { V2 | CHAINED, 0, 0, 0xFE, BYTES("\x02\x16\x00\x06"), BYTES("\x90"), 0, KEPT, KEPT, 1, 0 },
    { V2 | CHAINED, 0, 0, 0xFF, BYTES("\x02\x16\x00\x06"), BYTES("\x90"), KEPT, KEPT, KEPT, 0, 0 },
    { V2 | CHAINED, 0, 0, 0x40, BYTES("\x02\x16\x00\x06"), BYTES("\x90"), 4, KEPT, KEPT, 5, 0 },

    /* Epilog codes have two slots and spare ones three, in every version */
    { V1, 0, 0, 0x40, BYTES("\x00\x06\x00\x00\x00\x70"), BYTES("\x90"), KEPT, 0, KEPT, 1, 0 },
    { V1, 0, 0, 0x40, BYTES("\x00\x06\x00\x70"), BYTES("\x90"), KEPT, KEPT, KEPT, 0, 0 },
    { V2, 0, 0, 0x40, BYTES("\x00\x07\x00\x00\x00\x00\x00\x70"), BYTES("\x90"), KEPT, 0, KEPT, 1, 0 },
    { V2, 0, 0, 0x40, BYTES("\x00\x07\x00\x00\x00\x70"), BYTES("\x90"), KEPT, KEPT, KEPT, 0, 0 },
    { 0, 5, 0, 0x40, BYTES(CODES), BYTES("\x90"), 4, KEPT, KEPT, 5, 0 },
    { 3, 5, 0, 0x40, BYTES(CODES), BYTES("\x90"), 4, KEPT, KEPT, 5, 0 },
};

static ULONG64 Slot(UCHAR Index)
{
    return Index == KEPT ? 0x4B45505400000000ULL : 0xA000000000000000ULL + Index;
}

static void PutInfo(ULONG Offset, UCHAR VersionAndFlags, UCHAR PrologSize, UCHAR FrameRegister, PCSTR Codes, UCHAR Size)
{
    PRUNTIME_FUNCTION Primary;

    RtlZeroMemory(&Image[Offset], 0x40);
    Image[Offset] = VersionAndFlags;
    Image[Offset + 1] = PrologSize;
    Image[Offset + 2] = Size / 2;
    Image[Offset + 3] = FrameRegister;
    RtlCopyMemory(&Image[Offset + 4], Codes, Size);
    if (VersionAndFlags & CHAINED)
    {
        Primary = (PRUNTIME_FUNCTION)&Image[Offset + 4 + ALIGN_UP_BY(Size, 4)];
        Primary->BeginAddress = FUNCTION_BEGIN - 0x100;
        Primary->EndAddress = FUNCTION_BEGIN - 0x80;
        Primary->UnwindData = PRIMARY_INFO;
    }
}

static void Unwind(const EPILOG_CASE *Case, PCONTEXT Context, PULONG64 Frame)
{
    RUNTIME_FUNCTION Function = { FUNCTION_BEGIN, FUNCTION_END, UNWIND_INFO };
    PVOID HandlerData = NULL;
    ULONG i;

    RtlFillMemory(&Image[0x1000], 0x1000, 0x90);
    RtlCopyMemory(&Image[FUNCTION_BEGIN + Case->Position], Case->Instructions, Case->InstructionsSize);
    PutInfo(UNWIND_INFO, Case->VersionAndFlags, Case->PrologSize, Case->FrameRegister, Case->Codes, Case->CodesSize);
    PutInfo(PRIMARY_INFO, V1, 5, 0, CODES, sizeof(CODES) - 1);
    for (i = 0; i < _countof(Stack); i++)
        Stack[i] = Slot((UCHAR)i);

    RtlZeroMemory(Context, sizeof(*Context));
    Context->Rip = (ULONG64)&Image[FUNCTION_BEGIN + Case->Position];
    Context->Rsp = (ULONG64)Stack;
    Context->Rbp = Case->FrameRegister != 0 ? (ULONG64)&Stack[FRAME_SLOT] : Slot(KEPT);
    Context->Rbx = (ULONG64)&Stack[FRAME_SLOT * 2];
    Context->R13 = (ULONG64)&Stack[FRAME_SLOT * 3];
    Context->Rdi = Slot(KEPT);
    Context->R12 = Slot(KEPT);
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, (ULONG64)Image, Context->Rip, &Function, Context, &HandlerData, Frame, NULL);
}

static void TestInvalidCode(void)
{
    static const EPILOG_CASE Case = { V1, 1, 0, 0x40, BYTES("\x01\x0B"), BYTES("\x90"), 0, 0, 0, 0, 0 };
    CONTEXT Context;
    ULONG64 Frame;

    StartSeh()
        Unwind(&Case, &Context, &Frame);
    EndSeh(STATUS_BAD_FUNCTION_TABLE);
}

START_TEST(RtlVirtualUnwindEpilog)
{
    CONTEXT Context;
    ULONG64 Frame, Rbp;
    ULONG i;

    for (i = 0; i < _countof(Cases); i++)
    {
        const EPILOG_CASE *Case = &Cases[i];

        Unwind(Case, &Context, &Frame);
        Rbp = Case->Rbp == KEPT && Case->FrameRegister != 0 ? (ULONG64)&Stack[FRAME_SLOT] : Slot(Case->Rbp);
        ok(Context.Rip == Slot(Case->Rip), "%lu: Rip %I64x\n", i, Context.Rip);
        ok(Context.Rsp == (ULONG64)&Stack[Case->Rip + 1], "%lu: Rsp +%I64x\n", i, Context.Rsp - (ULONG64)Stack);
        ok(Context.Rbp == Rbp, "%lu: Rbp %I64x\n", i, Context.Rbp);
        ok(Context.Rdi == Slot(Case->Rdi), "%lu: Rdi %I64x\n", i, Context.Rdi);
        ok(Context.R12 == Slot(Case->R12), "%lu: R12 %I64x\n", i, Context.R12);
        ok(Frame == (ULONG64)&Stack[Case->Frame], "%lu: Frame +%I64x\n", i, Frame - (ULONG64)Stack);
    }
    TestInvalidCode();
}
