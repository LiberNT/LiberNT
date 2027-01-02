/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#define PROCESSOR_POWER_STATE_LEGACY_AREA_SIZE 0x1A8
#include <xdk/alpha/ketypes.h>
#ifndef NTOS_MODE_USER
#include <ndk/potypes.h>
#endif
#include <reactos/alpha/boot.h>
#ifdef EXCEPTION_MAXIMUM_PARAMETERS
#include <ndk/alpha/exception.h>
#endif

#ifndef IPI_FROZEN_STATE_RUNNING
#define IPI_FROZEN_STATE_RUNNING        0
#define IPI_FROZEN_STATE_FROZEN         2
#define IPI_FROZEN_STATE_THAW           3
#define IPI_FROZEN_STATE_OWNER          4
#define IPI_FROZEN_STATE_TARGET_FREEZE  5
#define IPI_FROZEN_STATE_SAVING         6
#define IPI_FROZEN_FLAG_ACTIVE          0x20
#endif

enum AlphaEntryKind { AlphaInterrupt, AlphaArithmetic, AlphaMemory, AlphaInstruction, AlphaUnaligned, AlphaSyscall };
#define ALPHA_FPCR_MASK UINT64_C(0xffff800000000000)
typedef struct ALPHA_ALIGN16 _KTRAP_FRAME
{
    CONTEXT Context;
    AlphaOsfFrame Pal;
    uint64_t Arguments[3];
    struct _KTRAP_FRAME *Previous;
    uint64_t Unique, UserSp;
    uint32_t EntryKind, Flags;
    uint64_t Fen;
} KTRAP_FRAME, *PKTRAP_FRAME;
/* A complete trap bank is authoritative. This separate nonvolatile bank is
 * for future call-time unwind/switch consumers, not a second trap producer. */
typedef struct ALPHA_ALIGN16 _KEXCEPTION_FRAME
{
    uint64_t F[8], S[7], Ra, Gp, Reserved;
} KEXCEPTION_FRAME, *PKEXCEPTION_FRAME;
typedef KEXCEPTION_FRAME KCALLOUT_FRAME, *PKCALLOUT_FRAME;
typedef struct _UCALLOUT_FRAME
{
    PVOID Buffer;
    ULONG Length;
    ULONG ApiNumber;
    ULONG64 Sp;
    ULONG64 Pc;
    PVOID OutputBuffer;
    ULONG OutputLength;
    ULONG Reserved;
} UCALLOUT_FRAME, *PUCALLOUT_FRAME;
typedef struct ALPHA_ALIGN16 _KSTART_FRAME
{
    uint64_t SystemRoutine, StartRoutine, StartContext, Return;
} KSTART_FRAME;
typedef struct ALPHA_ALIGN16 _KSWITCH_FRAME
{
    uint64_t S[7], Ra, Gp, F[8], Fpcr, Unique, UserSp;
} KSWITCH_FRAME;
ALPHA_STATIC_ASSERT(sizeof(KTRAP_FRAME)==672 && offsetof(KTRAP_FRAME,Pal)==560 &&
               offsetof(KTRAP_FRAME,Arguments)==608 && offsetof(KTRAP_FRAME,Previous)==632 &&
               offsetof(KTRAP_FRAME,EntryKind)==656, "private OSF trap frame");
ALPHA_STATIC_ASSERT(sizeof(KEXCEPTION_FRAME)==144 && sizeof(KSWITCH_FRAME)==160 && sizeof(KSTART_FRAME)==32, "switch/call frame geometry");

int KiAlphaContextToTrap(const CONTEXT *Source, KTRAP_FRAME *Destination, uint32_t Flags, int UserMode);
int KiAlphaTrapToContext(const KTRAP_FRAME *Source, CONTEXT *Destination, uint32_t Flags);
int KiAlphaValidateTrapReturn(const KTRAP_FRAME *Frame, uint64_t OriginalKernelSp);
