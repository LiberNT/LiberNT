# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Local APIC error-vector registration and ESR ordering regression
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()

hal = args.root / "hal/halx86/apic"
source = (hal / "apic.c").read_text()
header = (hal / "apicp.h").read_text()
traps = (hal / "apictrap.S").read_text()


def body(name):
    match = re.search(r"(?m)^(?:static\s+)?(?:VOID|ULONG)\s+(?:(?:NTAPI|FASTCALL)\s+)*" + name + r"\s*\(", source)
    if not match:
        raise RuntimeError(f"{name} is missing from apic.c")
    start = source.index("{", match.end())
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start + 1:end - 1]


def definition(name):
    match = re.search(r"(?m)^(?:static\s+)?(?:VOID|ULONG)\s+(?:(?:NTAPI|FASTCALL)\s+)*" + name + r"\s*\(", source)
    if not match:
        raise RuntimeError(f"{name} is missing from apic.c")
    start = source.index("{", match.end())
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


def enum_value(name):
    match = re.search(r"\b" + name + r"\s*=\s*(0x[0-9A-Fa-f]+|[0-9]+)", header)
    if not match:
        raise RuntimeError(f"{name} is missing from apicp.h")
    return int(match.group(1), 0)


helper = definition("ApicInitializeLocalErrorInterrupt")
read_status = definition("ApicReadLocalErrorStatus")
handler_definition = definition("HalpInterruptLocalErrorServiceHandler")
init = body("ApicInitializeLocalApic")
handler = body("HalpInterruptLocalErrorServiceHandler")
if "ApicInitializeLocalErrorInterrupt()" not in init:
    raise RuntimeError("local APIC initialization does not install the error-vector setup")
if "ApicWrite(APIC_ERRLVTR" in init:
    raise RuntimeError("local APIC initialization still programs the error vector outside its ordered helper")
if not (handler.find("ApicReadLocalErrorStatus()") < handler.find("KiEndInterrupt(")):
    raise RuntimeError("the local APIC error handler must sample ESR before ending the interrupt")
if "TRAP_ENTRY HalpInterruptLocalErrorService, 0" not in traps:
    raise RuntimeError("AMD64 local APIC error trap entry is missing")
if "TRAP_ENTRY HalpInterruptLocalErrorService, KI_PUSH_FAKE_ERROR_CODE" not in traps:
    raise RuntimeError("i386 local APIC error trap entry is missing")

lvt_match = re.search(r"typedef union _LVT_REGISTER\s*\{.*?\}\s*LVT_REGISTER;", header, re.S)
if not lvt_match:
    raise RuntimeError("LVT_REGISTER is missing from apicp.h")
lvt_type = lvt_match.group(0)
vectors = re.findall(r"#define APIC_ERROR_VECTOR\s+(0x[0-9A-Fa-f]+)", header)
if len(vectors) != 2:
    raise RuntimeError("expected AMD64 and i386 APIC error vectors")
esr = enum_value("APIC_ESR")
errlvtr = enum_value("APIC_ERRLVTR")

fixture = r"""
#include <assert.h>
#include <stdint.h>
typedef unsigned char UCHAR;
typedef unsigned int ULONG;
typedef unsigned int UINT32;
typedef void VOID;
typedef void (*PVOID)(void);
typedef unsigned char KIRQL;
typedef struct { ULONG ErrorCode; } KTRAP_FRAME, *PKTRAP_FRAME;
#define _In_
#define FASTCALL
#define IPI_LEVEL 14
#define ASSERT(x) assert(x)
#define DPRINT1(...) ((void)0)
@LVT_TYPE@
#define APIC_ESR @ESR@
#define APIC_ERRLVTR @ERRLVTR@
#define APIC_MT_Fixed 0
#define APIC_TGM_Edge 0
static int Events[8], EventCount;
static ULONG PendingError;
static PVOID RegisteredHandler;
static ULONG WrittenLvt[2], LvtWriteCount;
static KIRQL CurrentIrql;
static void HalpInterruptLocalErrorService(void) {}
static void KiEnterInterruptTrap(PKTRAP_FRAME Frame) { (void)Frame; Events[EventCount++] = 6; }
static KIRQL ApicGetCurrentIrql(void) { Events[EventCount++] = 7; return CurrentIrql; }
static void ApicRaiseIrql(KIRQL Irql) { assert(Irql == IPI_LEVEL); Events[EventCount++] = 8; }
static void KiEndInterrupt(KIRQL Irql, PKTRAP_FRAME Frame)
{
    assert(Irql == CurrentIrql);
    (void)Frame;
#ifdef _M_AMD64
    assert(Frame->ErrorCode == 0xc10c4);
#endif
    Events[EventCount++] = 9;
}
static void KeRegisterInterruptHandler(UCHAR Vector, PVOID Handler)
{
    assert(Vector == APIC_ERROR_VECTOR);
    assert(Handler == HalpInterruptLocalErrorService);
    RegisteredHandler = Handler;
    Events[EventCount++] = 2;
}
static void ApicWrite(ULONG Register, ULONG Value)
{
    if (Register == APIC_ESR)
    {
        assert(Value == 0);
        Events[EventCount++] = 3;
        return;
    }
    assert(Register == APIC_ERRLVTR && LvtWriteCount < 2);
    WrittenLvt[LvtWriteCount++] = Value;
    Events[EventCount++] = (Value & (1u << 16)) ? 1 : 5;
}
static ULONG ApicRead(ULONG Register)
{
    assert(Register == APIC_ESR);
    Events[EventCount++] = 4;
    return PendingError;
}
@READ_STATUS@
@HELPER@
@HANDLER@
int main(void)
{
    ULONG Status;
    const unsigned ExpectedVector = APIC_ERROR_VECTOR;
    KTRAP_FRAME TrapFrame = {0};
    PendingError = 0x41;
    Status = ApicInitializeLocalErrorInterrupt();
    assert(Status == 0x41);
    assert(RegisteredHandler == HalpInterruptLocalErrorService);
    assert(EventCount == 5);
    assert(Events[0] == 1 && Events[1] == 2 && Events[2] == 3 && Events[3] == 4 && Events[4] == 5);
    assert(LvtWriteCount == 2);
    assert((WrittenLvt[0] & (1u << 16)) != 0);
    assert((WrittenLvt[1] & (1u << 16)) == 0);
    assert((WrittenLvt[1] & 0xff) == ExpectedVector);

    EventCount = 0;
    CurrentIrql = 3;
    PendingError = 0x22;
    HalpInterruptLocalErrorServiceHandler(&TrapFrame);
    assert(EventCount == 6);
    assert(Events[0] == 6 && Events[1] == 7 && Events[2] == 8);
    assert(Events[3] == 3 && Events[4] == 4 && Events[5] == 9);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    for index, vector in enumerate(vectors):
        source_text = fixture.replace("@LVT_TYPE@", lvt_type)
        source_text = source_text.replace("@ESR@", hex(esr)).replace("@ERRLVTR@", hex(errlvtr))
        source_text = source_text.replace("@READ_STATUS@", read_status).replace("@HELPER@", helper)
        source_text = source_text.replace("@HANDLER@", handler_definition)
        architecture = "_M_AMD64" if index == 0 else "_M_IX86"
        source_text = "#define " + architecture + "\n#define APIC_ERROR_VECTOR " + vector + "\n" + source_text
        exe = Path(temp) / f"apic-error-vector-{index}"
        subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-o", str(exe)],
                       input=source_text, text=True, check=True)
        subprocess.run([str(exe)], check=True)

print("APIC error vector: pass")
