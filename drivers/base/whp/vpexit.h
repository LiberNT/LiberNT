/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     WHP virtual processor exit ABI
 */

#pragma once

typedef enum
{
    WhpExitNone,
    WhpExitMemory,
    WhpExitIo,
    WhpExitUnrecoverable = 4,
    WhpExitInvalidRegisters,
    WhpExitUnsupported,
    WhpExitInterruptWindow,
    WhpExitHalt,
    WhpExitCancelled = 0x2001
} WHP_EXIT_REASON;

typedef struct
{
    USHORT ExecutionState;
    UCHAR LengthCr8;
    UCHAR Reserved[5];
    WHP_SEGMENT Cs;
    ULONG64 Rip;
    ULONG64 Rflags;
} WHP_EXIT_VP;

typedef struct
{
    UCHAR ByteCount;
    UCHAR Reserved[3];
    UCHAR Bytes[16];
    ULONG AccessInfo;
    ULONG64 Gpa;
    ULONG64 Gva;
} WHP_EXIT_MEMORY;

typedef struct
{
    UCHAR ByteCount;
    UCHAR Reserved[3];
    UCHAR Bytes[16];
    ULONG AccessInfo;
    USHORT Port;
    USHORT Reserved2[3];
    ULONG64 Rax, Rcx, Rsi, Rdi;
    WHP_SEGMENT Ds, Es;
} WHP_EXIT_IO;

typedef struct
{
    ULONG Reason;
    ULONG Reserved;
    WHP_EXIT_VP Vp;
    union
    {
        WHP_EXIT_MEMORY Memory;
        WHP_EXIT_IO Io;
    } Detail;
} WHP_EXIT_CONTEXT;

C_ASSERT(sizeof(WHP_EXIT_VP) == 40);
C_ASSERT(FIELD_OFFSET(WHP_EXIT_VP, Rip) == 24);
C_ASSERT(FIELD_OFFSET(WHP_EXIT_CONTEXT, Detail) == 48);
C_ASSERT(sizeof(WHP_EXIT_MEMORY) == 40);
C_ASSERT(sizeof(WHP_EXIT_IO) == 96);
C_ASSERT(FIELD_OFFSET(WHP_EXIT_IO, Rax) == 32);
C_ASSERT(sizeof(WHP_EXIT_CONTEXT) == 144);

UCHAR WhpMmioInstructionLength(const UCHAR *Bytes, ULONG Count, BOOLEAN Default32);
