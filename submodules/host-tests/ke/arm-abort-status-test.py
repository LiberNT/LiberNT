# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verifies that the ARMv7 abort handler decodes short-descriptor DFSR/IFSR values (ARM ARM B3.13.3)
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import ke_timer_fixture as kt

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
src = kt.Sources(args.root)
trapc = (root / 'ntos/ke/arm/trapc.c').read_text()
mm = (root / 'ntos/include/internal/arm/mm.h').read_text()
src.text['trapc.c'] = trapc

fsr = re.search(r'^#define FSR_STATUS\(s\).*?^#define FSR_DEBUG .*?\n', trapc, re.M | re.S)
faults = re.search(r'^#define MI_ARM_FAULT_PRESENT .*?^#define MI_ARM_FAULT_EXECUTE .*?\n', mm, re.M | re.S)
if not fsr or not faults or '\nKiArmHandleAbort(' not in trapc:
    print('FAIL trapc.c or arm/mm.h has no short-descriptor abort decode')
    sys.exit(1)

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID;
typedef enum { KernelMode, UserMode } KPROCESSOR_MODE;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define _Out_
#define APC_LEVEL 1
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_DATATYPE_MISALIGNMENT ((NTSTATUS)0x80000002L)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005L)
#define STATUS_GUARD_PAGE_VIOLATION ((NTSTATUS)0x80000001L)
#define STATUS_STACK_OVERFLOW ((NTSTATUS)0xC00000FDL)
#define STATUS_IN_PAGE_ERROR ((NTSTATUS)0xC0000006L)
#define KERNEL_DATA_INPAGE_ERROR 0x7A
#define IRQL_NOT_LESS_OR_EQUAL 0x0A
#define CPSR_IRQ_DISABLE 0x00000080

typedef struct _KTRAP_FRAME { ULONG Cpsr, Pc, FaultStatus, FaultAddress; } KTRAP_FRAME, *PKTRAP_FRAME;

enum { NONE, FAULT, ALIGN, BUGCHECK };
static int Action;
static ULONG Code;

static BOOLEAN KiIsUserModeTrap(PKTRAP_FRAME TrapFrame) { (void)TrapFrame; return TRUE; }
static KIRQL KeGetCurrentIrql(void) { return 0; }
static void _enable(void) { }
static void KeInvalidateTlbEntry(PVOID Address) { (void)Address; }
static NTSTATUS KiArmEmulateUnalignedAccess(PKTRAP_FRAME TrapFrame, ULONG *Address, BOOLEAN *Write)
{ (void)TrapFrame; (void)Address; (void)Write; Action = ALIGN; return STATUS_SUCCESS; }
static void KiArmRaiseException(PKTRAP_FRAME TrapFrame, NTSTATUS Status, ULONG Count, ULONG_PTR P0, ULONG_PTR P1, ULONG_PTR P2)
{ (void)TrapFrame; (void)Status; (void)Count; (void)P0; (void)P1; (void)P2; }
static void KeBugCheckEx(ULONG Code, ULONG_PTR P0, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3)
{ (void)Code; (void)P0; (void)P1; (void)P2; (void)P3; Action = BUGCHECK; }
static NTSTATUS MmAccessFault(ULONG FaultCode, PVOID Address, KPROCESSOR_MODE Mode, PVOID TrapInformation)
{ (void)Address; (void)Mode; (void)TrapInformation; if (Action == NONE) { Action = FAULT; Code = FaultCode; } return STATUS_SUCCESS; }

%(faults)s
%(fsr)s
%(function)s

static unsigned Checks, Failures;
#define CHECK(e, s) do { Checks++; if (!(e)) { Failures++; if (Failures < 20) printf("FAIL status 0x%%04X: %%s\n", (s), #e); } } while (0)

/* FS[4] is FSR[10], FS[3:0] is FSR[3:0] (ARM ARM B3.13.3, table B3-23). */
static ULONG Encode(ULONG Fs) { return (Fs & 0x0F) | ((Fs & 0x10) << 6); }

static int Abort(ULONG Status, BOOLEAN Instruction)
{
    KTRAP_FRAME Frame = { 0 };
    Action = NONE;
    Code = 0;
    KiArmHandleAbort(&Frame, 0x1000, Status, Instruction);
    if (Frame.FaultStatus != Status || Frame.FaultAddress != 0x1000) return -1;
    return Action;
}

int main(void)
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
                CHECK(Abort(Status, FALSE) == ALIGN, Status);
                CHECK(Abort(Status | 0x800, FALSE) == ALIGN, Status | 0x800);
            }
            else if (Translation || Present)
            {
                ULONG Base = Present ? MI_ARM_FAULT_PRESENT : 0;
                CHECK(Abort(Status, FALSE) == FAULT && Code == Base, Status);
                CHECK(Abort(Status | 0x800, FALSE) == FAULT && Code == (Base | MI_ARM_FAULT_WRITE), Status | 0x800);
                CHECK(Abort(Status, TRUE) == FAULT && Code == (Base | MI_ARM_FAULT_EXECUTE), Status);
                CHECK(Abort(Status | 0x800, TRUE) == FAULT && Code == (Base | MI_ARM_FAULT_EXECUTE), Status | 0x800);
            }
            else
            {
                CHECK(Abort(Status, FALSE) == BUGCHECK, Status);
                CHECK(Abort(Status, TRUE) == BUGCHECK, Status);
            }
        }
    }

    for (Fs = 0; Fs < sizeof(Others) / sizeof(Others[0]); Fs++)
        CHECK(Abort(Encode(Others[Fs]) | 0x800, FALSE) == BUGCHECK, Encode(Others[Fs]) | 0x800);

    printf("%%s: %%u checks, %%u failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    (temp / 'test.c').write_text(fixture % {
        'faults': faults.group(0),
        'fsr': fsr.group(0),
        'function': src.definition('trapc.c', 'KiArmHandleAbort'),
    })
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-unused-macros',
                    str(temp / 'test.c'), '-o', str(temp / 'test')], check=True)
    result = subprocess.run([str(temp / 'test')], capture_output=True, text=True)
    sys.stdout.write(result.stdout)
    sys.exit(result.returncode)
