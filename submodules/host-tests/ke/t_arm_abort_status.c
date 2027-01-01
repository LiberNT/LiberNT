/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that the ARMv7 abort handler decodes short-descriptor DFSR/IFSR values (ARM ARM B3.13.3)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasmsource.h>
#include "ntos/ke/arm/trapc.c"
#include <hostasmsourceend.h>
#include <hostrt.h>
#include <setjmp.h>

enum { NONE, FAULT, ALIGN, BUGCHECK, RAISE };
static int Action;
static ULONG Code, Recoveries;
static jmp_buf Stopped;

VOID HostWriteCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2, ULONG64 Value) { (void)Op1; (void)Crm; (void)Op2; (void)Value; HOST_CHECK(Crn == 8); }
BOOLEAN NTAPI KiArmRecoverFirmwareFault(PKTRAP_FRAME TrapFrame) { HOST_CHECK(!KiIsUserModeTrap(TrapFrame)); Recoveries++; return FALSE; }
NTSTATUS NTAPI KiArmEmulateUnalignedAccess(PKTRAP_FRAME TrapFrame, PULONG Address, PBOOLEAN Write)
{
    (void)TrapFrame; (void)Address; (void)Write;
    Action = ALIGN;
    return STATUS_SUCCESS;
}
VOID NTAPI KiDispatchException(PEXCEPTION_RECORD Record, PKEXCEPTION_FRAME ExceptionFrame, PKTRAP_FRAME TrapFrame, KPROCESSOR_MODE Mode, BOOLEAN First)
{
    (void)Record; (void)ExceptionFrame; (void)TrapFrame; (void)Mode; (void)First;
    Action = RAISE;
}
VOID NTAPI KeBugCheckEx(ULONG BugCheck, ULONG_PTR P0, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3)
{
    HOST_CHECK(BugCheck == KERNEL_DATA_INPAGE_ERROR && P1 == 0x1000);
    (void)P0; (void)P2; (void)P3;
    Action = BUGCHECK;
    longjmp(Stopped, 1);
}
NTSTATUS NTAPI MmAccessFault(ULONG FaultCode, PVOID Address, KPROCESSOR_MODE Mode, PVOID TrapInformation)
{
    HOST_CHECK(Address == (PVOID)0x1000 && Mode == (KiIsUserModeTrap((PKTRAP_FRAME)TrapInformation) ? UserMode : KernelMode));
    Action = FAULT;
    Code = FaultCode;
    return STATUS_SUCCESS;
}

/* FS[4] is FSR[10], FS[3:0] is FSR[3:0] (ARM ARM B3.13.3, table B3-23). */
static ULONG Encode(ULONG Fs) { return (Fs & 0x0F) | ((Fs & 0x10) << 6); }

static int Abort(ULONG Mode, ULONG Status, BOOLEAN Instruction)
{
    static KTRAP_FRAME Frame;

    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Cpsr = Mode;
    Action = NONE;
    Code = Recoveries = 0;
    if (setjmp(Stopped) == 0)
        KiArmHandleAbort(&Frame, 0x1000, Status, Instruction);
    HOST_CHECK(Recoveries == (Action == BUGCHECK && Mode != CPSR_MODE_USER));
    if (Frame.FaultStatus != Status || Frame.FaultAddress != 0x1000) return -1;
    return Action;
}

static void CheckMode(ULONG Mode)
{
    ULONG Fs, Extra, Status;
    static const ULONG Others[] = { 0x02, 0x04, 0x08, 0x09, 0x0B, 0x0C, 0x0E, 0x10, 0x14, 0x16, 0x18, 0x19, 0x1A, 0x1C, 0x1E };
    /* Domain (FSR[7:4]), ExT (FSR[12]) and CM (FSR[13]) never change the fault class. */
    static const ULONG Extras[] = { 0, 0xF0, 0x1000, 0x2000, 0x30F0 };

    for (Extra = 0; Extra < sizeof(Extras) / sizeof(Extras[0]); Extra++)
    {
        for (Fs = 0; Fs < 0x20; Fs++)
        {
            BOOLEAN Translation = Fs == 0x05 || Fs == 0x07;
            BOOLEAN Present = Fs == 0x03 || Fs == 0x06 || Fs == 0x0D || Fs == 0x0F;
            Status = Encode(Fs) | Extras[Extra];

            if (Fs == 0x01)
            {
                HOST_CHECK_MSG(Abort(Mode, Status, FALSE) == ALIGN, "status %#x", Status);
                HOST_CHECK_MSG(Abort(Mode, Status | 0x800, FALSE) == ALIGN, "status %#x", Status | 0x800);
            }
            else if (Translation || Present)
            {
                ULONG Base = Present ? MI_ARM_FAULT_PRESENT : 0;
                HOST_CHECK_MSG(Abort(Mode, Status, FALSE) == FAULT && Code == Base, "status %#x", Status);
                HOST_CHECK_MSG(Abort(Mode, Status | 0x800, FALSE) == FAULT && Code == (Base | MI_ARM_FAULT_WRITE), "status %#x", Status | 0x800);
                HOST_CHECK_MSG(Abort(Mode, Status, TRUE) == FAULT && Code == (Base | MI_ARM_FAULT_EXECUTE), "status %#x", Status);
                HOST_CHECK_MSG(Abort(Mode, Status | 0x800, TRUE) == FAULT && Code == (Base | MI_ARM_FAULT_EXECUTE), "status %#x", Status | 0x800);
            }
            else
            {
                HOST_CHECK_MSG(Abort(Mode, Status, FALSE) == BUGCHECK, "status %#x", Status);
                HOST_CHECK_MSG(Abort(Mode, Status, TRUE) == BUGCHECK, "status %#x", Status);
            }
        }
    }

    for (Fs = 0; Fs < sizeof(Others) / sizeof(Others[0]); Fs++)
        HOST_CHECK_MSG(Abort(Mode, Encode(Others[Fs]) | 0x800, FALSE) == BUGCHECK, "status %#x", Encode(Others[Fs]) | 0x800);
}

int main(void)
{
    CheckMode(CPSR_MODE_USER);
    CheckMode(CPSR_MODE_SVC);
    return HOST_CHECK_DONE();
}
