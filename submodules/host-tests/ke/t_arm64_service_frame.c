/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Check that an ARM64 service has its trap frame linked whenever an interrupt can arrive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRUE 1
#define FALSE 0
#define VOID void
#define NTAPI
#define FORCEINLINE static inline
#define DECLSPEC_NORETURN
#define UNREACHABLE
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define RtlCopyMemory memcpy
#define ARM64_PSTATE_IRQ_MASK 0x080UL

typedef void *PVOID;
typedef signed char CHAR;
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef unsigned int ULONG;
typedef int NTSTATUS;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef enum { KernelMode, UserMode } KPROCESSOR_MODE;
enum { USER_VECTOR = 8, KERNEL_VECTOR = 4 };

typedef struct _KTRAP_FRAME
{
    ULONG64 X[19], TrapFrame, Reserved;
    ULONG Spsr, Esr;
    CHAR PreviousMode;
    UCHAR SavedIrql;
} KTRAP_FRAME, *PKTRAP_FRAME;

typedef struct { ULONG64 X19[10]; } KEXCEPTION_FRAME, *PKEXCEPTION_FRAME;

typedef struct
{
    struct { BOOLEAN Minimal; } Header;
    struct { BOOLEAN UserApcPending; } ApcState;
    PKTRAP_FRAME TrapFrame;
} KTHREAD, *PKTHREAD;

typedef struct
{
    struct { ULONG64 VectorId, ExceptionSyndrome; } State;
    KTRAP_FRAME TrapFrame;
    KEXCEPTION_FRAME ExceptionFrame;
    PKTRAP_FRAME TrapFramePointer;
    PKEXCEPTION_FRAME ExceptionFramePointer;
} ARM64_EARLY_SYNC_CONTEXT, *PARM64_EARLY_SYNC_CONTEXT;

typedef struct
{
    KEXCEPTION_FRAME ExceptionFrame;
    struct { struct { ULONG64 Low; } V[16]; } VfpState;
} KI_ARM64_SERVICE_CONTEXT, *PKI_ARM64_SERVICE_CONTEXT;

static KTHREAD Thread0;
static KTRAP_FRAME Outer;
static PKTRAP_FRAME Expected;
static BOOLEAN InterruptsOn, Returned;
static unsigned Windows, Unlinked, Enables;

static VOID InterruptMayArrive(VOID)
{
    if (!InterruptsOn)
        return;
    Windows++;
    Unlinked += Thread0.TrapFrame != Expected;
}

static VOID _enable(VOID) { InterruptsOn = TRUE; Enables++; InterruptMayArrive(); }
static VOID _disable(VOID) { InterruptMayArrive(); InterruptsOn = FALSE; }
static PKTHREAD KeGetCurrentThread(VOID) { InterruptMayArrive(); return &Thread0; }
static KIRQL KeGetCurrentIrql(VOID) { InterruptMayArrive(); return 0; }
static PKTRAP_FRAME KiGetLinkedTrapFrame(PKTRAP_FRAME Frame) { return (PKTRAP_FRAME)(ULONG_PTR)Frame->TrapFrame; }
static KPROCESSOR_MODE KiArm64PreviousModeFromVector(ULONG64 Vector) { return Vector >= USER_VECTOR ? UserMode : KernelMode; }
static VOID KiArm64SavePreviousModeForTrap(PKTHREAD Thread, PKTRAP_FRAME Frame) { (void)Thread; (void)Frame; InterruptMayArrive(); }
static VOID KiArm64RestorePreviousModeForTrap(PKTHREAD Thread, PKTRAP_FRAME Frame) { (void)Thread; (void)Frame; InterruptMayArrive(); }
static VOID KiArm64ClearTrapActive(VOID) { InterruptMayArrive(); }
static BOOLEAN KiSystemService(PKTHREAD Thread, PKTRAP_FRAME Frame, ULONG Instruction) { (void)Thread; (void)Frame; (void)Instruction; InterruptMayArrive(); return FALSE; }
static VOID KiSystemServiceConvertInPlace(PKTHREAD Thread, ULONG Instruction) { (void)Thread; (void)Instruction; abort(); }
static VOID PspPicoSystemCallDispatch(PKTRAP_FRAME Frame, PKEXCEPTION_FRAME Exception) { (void)Frame; (void)Exception; abort(); }
static VOID KiArm64DeliverPendingUserApc(PKEXCEPTION_FRAME Exception, PKTRAP_FRAME Frame, BOOLEAN Clear) { (void)Exception; (void)Frame; (void)Clear; InterruptMayArrive(); }
static VOID KiArm64DeliverUserApcOnExceptionExit(PKEXCEPTION_FRAME Exception, PKTRAP_FRAME Frame) { (void)Exception; (void)Frame; InterruptMayArrive(); }
static PKEXCEPTION_FRAME KiArm64FillServiceContext(PKTRAP_FRAME Frame, PKI_ARM64_SERVICE_CONTEXT Context, ULONG64 *X, ULONG64 *V) { (void)Frame; (void)X; (void)V; InterruptMayArrive(); return &Context->ExceptionFrame; }
static VOID KiTrapReturn(PKTRAP_FRAME Frame, PKEXCEPTION_FRAME Exception) { (void)Frame; (void)Exception; InterruptMayArrive(); Returned = TRUE; }

#include "arm64_service_leave.h"
#include "arm64_service_exit.h"
#include "arm64_service_frame_code.h"

static unsigned Checks, Failures;

static VOID Check(BOOLEAN Good, const char *Path, const char *What)
{
    Checks++;
    Failures += !Good;
    printf("%s %s: %s\n", Good ? "ok  " : "FAIL", Path, What);
}

/* Whether the vector turns interrupts on itself before it calls the C routine */
static BOOLEAN VectorEnables(const char *Source, const char *Label, const char *Call)
{
    const char *Start, *End, *Enable;

    Start = strstr(Source, Label);
    End = Start ? strstr(Start, Call) : NULL;
    if (!End)
    {
        printf("FAIL %s does not lead to %s\n", Label, Call);
        exit(1);
    }
    Enable = strstr(Start, "msr daifclr");
    return Enable && Enable < End;
}

static VOID Begin(PKTRAP_FRAME Frame, BOOLEAN Masked, BOOLEAN AtVector)
{
    memset(&Thread0, 0, sizeof(Thread0));
    Thread0.TrapFrame = &Outer;
    Expected = Frame;
    Frame->Spsr = Masked ? ARM64_PSTATE_IRQ_MASK : 0;
    Windows = Unlinked = Enables = 0;
    Returned = FALSE;
    InterruptsOn = AtVector && !Masked;
}

static VOID End(const char *Name, BOOLEAN Masked)
{
    char Path[96];

    snprintf(Path, sizeof(Path), "%s, caller %s", Name, Masked ? "masked" : "open");
    Check(Unlinked == 0, Path, "no interrupt finds the frame missing");
    Check(!InterruptsOn, Path, "interrupts are off when it leaves");
    Check(Thread0.TrapFrame == &Outer, Path, "the outer frame is back");
    if (Masked)
        Check(Windows == 0 && Enables == 0, Path, "interrupts stay off");
    else
        Check(Windows != 0, Path, "interrupts were on in between");
}

int main(int argc, char **argv)
{
    static ARM64_EARLY_SYNC_CONTEXT Early;
    static KI_ARM64_SERVICE_CONTEXT Service;
    static KTRAP_FRAME Frame;
    static char Source[1 << 20];
    BOOLEAN CommonEnables, FastEnables;
    int Masked, Apc, Kernel;
    FILE *File;

    File = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!File || !fread(Source, 1, sizeof(Source) - 1, File))
        return 1;
    fclose(File);
    CommonEnables = VectorEnables(Source, "\nKiArm64SvcVectorCommon:", "bl KiArm64HandleSystemService");
    FastEnables = VectorEnables(Source, "\nKiArm64UserServiceEntry:", "bl KiArm64UserServiceDispatch");

    for (Masked = 0; Masked <= 1; Masked++)
    {
        for (Kernel = 0; Kernel <= 1; Kernel++)
        {
            for (Apc = 0; Apc <= !Kernel; Apc++)
            {
                memset(&Early, 0, sizeof(Early));
                Begin(&Early.TrapFrame, Masked, CommonEnables);
                Early.State.VectorId = Kernel ? KERNEL_VECTOR : USER_VECTOR;
                Thread0.ApcState.UserApcPending = Apc;
                InterruptMayArrive();
                KiArm64HandleSystemService(&Early);
                End(Kernel ? "common entry from the kernel" : Apc ? "common entry with an APC" : "common entry", Masked);
            }
        }

        for (Apc = 0; Apc <= 1; Apc++)
        {
            memset(&Frame, 0, sizeof(Frame));
            Begin(&Frame, Masked, FastEnables);
            Thread0.ApcState.UserApcPending = Apc;
            InterruptMayArrive();
            KiArm64UserServiceDispatch(&Frame);
            if (KiArm64UserServiceComplete(&Frame))
                KiArm64DeliverServiceUserApc(&Service, &Frame);
            End(Apc ? "user entry with an APC" : "user entry", Masked);
        }
    }

    memset(&Frame, 0, sizeof(Frame));
    Begin(&Frame, FALSE, FastEnables);
    KiArm64UserServiceDispatch(&Frame);
    KiLeaveServiceException(&Thread0, &Frame);
    KiExceptionExit(&Frame, NULL);
    Check(Returned, "continue", "it returns through the trap exit");
    End("continue", FALSE);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
