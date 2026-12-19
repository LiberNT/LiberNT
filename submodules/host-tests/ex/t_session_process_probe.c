/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ExpQuerySessionProcessInformation must probe its nested user output buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The function under test is extracted verbatim from the production
 * ntos/ex/exsysproc.c at build time. This file supplies only the user-range,
 * exception and process-writer shims around it. A kernel-range nested buffer
 * must never reach the writer; a valid user buffer must reach it unchanged.
 */

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef ULONG *PULONG;
typedef uintptr_t ULONG_PTR;
typedef uintptr_t SIZE_T;
typedef void *PVOID;
typedef int KPROCESSOR_MODE;
typedef int BOOLEAN;

#define NTAPI
#define _Inout_
#define _Out_
#define _In_
#define _In_opt_
#define _Out_opt_
#define KernelMode 0
#define FALSE 0
#define TRUE 1
#define UserMode 1
#define EXCEPTION_EXECUTE_HANDLER 1
#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_DATATYPE_MISALIGNMENT ((NTSTATUS)0x80000002)
#define MM_USER_PROBE_ADDRESS ((ULONG_PTR)0x00007ffffffeffffULL)
#define PAGED_CODE() do { } while (0)

typedef struct _SYSTEM_SESSION_PROCESS_INFORMATION
{
    ULONG SessionId;
    ULONG SizeOfBuf;
    PVOID Buffer;
} SYSTEM_SESSION_PROCESS_INFORMATION, *PSYSTEM_SESSION_PROCESS_INFORMATION;

typedef struct _SEH_FRAME
{
    jmp_buf Jump;
    int Code;
    struct _SEH_FRAME *Previous;
} SEH_FRAME;

static SEH_FRAME *SehTop;

static void SehRaise(int Code)
{
    if (SehTop == NULL)
    {
        fprintf(stderr, "exception outside SEH frame: %x\n", Code);
        exit(90);
    }
    longjmp(SehTop->Jump, Code);
}

#define _SEH2_TRY \
    do { \
        SEH_FRAME frame; \
        frame.Previous = SehTop; \
        SehTop = &frame; \
        frame.Code = setjmp(frame.Jump); \
        if (frame.Code == 0) {
#define _SEH2_EXCEPT(filter) \
        } \
        if (frame.Code != 0) {
#define _SEH2_YIELD(statement) \
            do { \
                SehTop = frame.Previous; \
                statement; \
            } while (0)
#define _SEH2_END \
        } \
        SehTop = frame.Previous; \
    } while (0)
#define _SEH2_GetExceptionCode() (frame.Code)

static int __attribute__((unused)) ExSystemExceptionFilter(void)
{
    return EXCEPTION_EXECUTE_HANDLER;
}

static KPROCESSOR_MODE __attribute__((unused)) ExGetPreviousMode(void)
{
    return UserMode;
}

static int ProbeReadCalls;
static int ProbeWriteCalls;

static void __attribute__((unused)) ProbeForRead(const void *Address, SIZE_T Length, ULONG Alignment)
{
    ULONG_PTR Start = (ULONG_PTR)Address;
    ProbeReadCalls++;
    if (Length == 0) return;
    if ((Start & (Alignment - 1)) != 0) SehRaise(STATUS_DATATYPE_MISALIGNMENT);
    if ((Start + Length < Start) || (Start + Length > MM_USER_PROBE_ADDRESS))
        SehRaise(STATUS_ACCESS_VIOLATION);
}

static void __attribute__((unused)) ProbeForWrite(void *Address, SIZE_T Length, ULONG Alignment)
{
    ProbeWriteCalls++;
    ProbeForRead(Address, Length, Alignment);
    ProbeReadCalls--;
}

static int WriterCalls;
static void *WriterBuffer;
static ULONG WriterLength;
static ULONG WriterSession;

static NTSTATUS ExpQueryProcessInformation(void *Buffer,
                                           ULONG Length,
                                           ULONG *ReturnLength,
                                           BOOLEAN Extended,
                                           BOOLEAN WithExtension,
                                           ULONG SessionId,
                                           BOOLEAN OneSessionOnly)
{
    (void)Extended;
    (void)WithExtension;
    (void)OneSessionOnly;
    WriterCalls++;
    WriterBuffer = Buffer;
    WriterLength = Length;
    WriterSession = SessionId;
    *ReturnLength = 128;
    return STATUS_SUCCESS;
}

#include "session_process_extracted.inc"

int main(void)
{
    SYSTEM_SESSION_PROCESS_INFORMATION Bad;
    SYSTEM_SESSION_PROCESS_INFORMATION Good;
    ULONG ReturnLength = 0;
    NTSTATUS Status;
    void *Valid = malloc(4096);
    int Failed = 0;

    if (Valid == NULL) return 91;
    if ((ULONG_PTR)Valid + 4096 > MM_USER_PROBE_ADDRESS)
    {
        fprintf(stderr, "host allocation does not fit the modelled user range\n");
        return 92;
    }

    Bad.SessionId = 1;
    Bad.SizeOfBuf = 4096;
    Bad.Buffer = (void *)(ULONG_PTR)0x0000800000000000ULL;
    Status = ExpQuerySessionProcessInformation(&Bad, &ReturnLength);
    if (WriterCalls != 0)
    {
        printf("FAIL kernel-range nested buffer reached the process-record writer (status=0x%lx)\n",
               (unsigned long)Status);
        Failed = 1;
    }
    else if (Status != STATUS_ACCESS_VIOLATION)
    {
        printf("FAIL invalid nested buffer rejected with unexpected status 0x%lx\n",
               (unsigned long)Status);
        Failed = 1;
    }
    else
    {
        printf("PASS invalid nested buffer rejected before the writer\n");
    }

    WriterCalls = 0;
    WriterBuffer = NULL;
    WriterLength = 0;
    WriterSession = 0;
    ProbeReadCalls = 0;
    ProbeWriteCalls = 0;

    Good.SessionId = 3;
    Good.SizeOfBuf = 4096;
    Good.Buffer = Valid;
    Status = ExpQuerySessionProcessInformation(&Good, &ReturnLength);
    if ((Status != STATUS_SUCCESS) || (WriterCalls != 1) ||
        (WriterBuffer != Valid) || (WriterLength != 4096) || (WriterSession != 3) ||
        (Good.SizeOfBuf != 128) ||
        (ReturnLength != (ULONG)sizeof(SYSTEM_SESSION_PROCESS_INFORMATION)))
    {
        printf("FAIL valid nested buffer contract changed: status=0x%lx writer=%d buffer=%p length=%u session=%u size=%u returned=%u\n",
               (unsigned long)Status, WriterCalls, WriterBuffer, WriterLength,
               WriterSession, Good.SizeOfBuf, ReturnLength);
        Failed = 1;
    }
    else
    {
        printf("PASS valid nested buffer reaches the writer with the captured input\n");
    }

    free(Valid);
    if (Failed)
    {
        printf("ex.session_process_probe: FAIL\n");
        return 1;
    }
    printf("PASS: session process information probes its nested user buffer\n");
    return 0;
}
