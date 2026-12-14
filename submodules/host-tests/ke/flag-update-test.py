# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that changing one flag keeps the flags another processor changes at the same time
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# The flag words are C++ types here, so that a plain store can be split into its read and its write
PREFIX = r'''
#include <stdio.h>
#include <string.h>
#define NTAPI
#define VOID void
#define FORCEINLINE static inline
#define _In_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
typedef unsigned int ULONG, *PULONG;
typedef int LONG, *PLONG;
typedef unsigned char BOOLEAN;
static ULONG *Word, Own, Others;
static int Fired;
static void OtherProcessor(ULONG *Flags)
{
    Word = Flags;
    if (!Fired++) *Flags ^= Others;
}
static LONG InterlockedOr(volatile LONG *p, ULONG v) { OtherProcessor((ULONG *)p); LONG o = *p; *p |= v; return o; }
static LONG InterlockedAnd(volatile LONG *p, ULONG v) { OtherProcessor((ULONG *)p); LONG o = *p; *p &= v; return o; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG n, LONG c)
{
    OtherProcessor((ULONG *)p);
    LONG o = *p;
    if (o == c) *p = n;
    return o;
}
static LONG ReadNoFence(volatile LONG *p) { return *p; }
static void Store(ULONG *Flags, ULONG Mask, ULONG Bits)
{
    ULONG Old = *Flags;
    OtherProcessor(Flags);
    *Flags = (Old & ~Mask) | (Bits & Mask);
}
template<int Shift, int Width> struct FIELD
{
    ULONG V;
    operator ULONG() const { return (V >> Shift) & ((1u << Width) - 1); }
    void operator=(ULONG n) { Store(&V, ((1u << Width) - 1) << Shift, n << Shift); }
};
struct PLAIN
{
    ULONG V;
    operator ULONG() const { return V; }
    void operator|=(ULONG n) { Store(&V, n, n); }
    void operator&=(ULONG n) { Store(&V, ~n, 0); }
};
'''

TYPES = r'''
typedef struct { union { ULONG Flags; %s }; union { ULONG Flags2; %s }; } EPROCESS, *PEPROCESS;
typedef struct { union { ULONG CrossThreadFlags; %s }; } ETHREAD, *PETHREAD;
typedef struct { union { volatile LONG ProcessFlags; %s }; } KPROCESS, *PKPROCESS;
typedef struct { PLAIN Flags; } USBPORT_TRANSFER, *PUSBPORT_TRANSFER;
'''

MAIN = r'''
static int Updates, Failures;
static void Run(const char *What, int Index, ULONG Mask, ULONG (*Expected)(ULONG), void (*Update)(void *, ULONG))
{
    int Lost = 0, Wrong = 0;
    for (ULONG Value = 0; Value < 2; Value++)
    {
        for (int Set = 0; Set < 2; Set++)
        {
            ULONG Start = Set ? ~0u : 0, Memory[2] = {Start, Start};
            Word = NULL;
            Fired = 0;
            Others = ~Mask;
            Update(Memory, Value);
            if (Word != &Memory[Index]) { Wrong++; continue; }
            Lost += (*Word & ~Mask) != (~Start & ~Mask);
            Wrong += (*Word & Mask) != Expected(Value) * (Mask & -Mask);
        }
    }
    Updates++;
    Failures += Lost || Wrong;
    if (Lost) printf("FAIL %%s loses a change of another processor\n", What);
    if (Wrong) printf("FAIL %%s does not set the right value\n", What);
}
int main(void)
{
    %s
    printf("%%d updates, %%d failures\n", Updates, Failures);
    return Failures != 0;
}
'''

P, T, K, U = 'PEPROCESS Process', 'PETHREAD Thread', 'PKPROCESS Process', 'PUSBPORT_TRANSFER Transfer'
PS, USB = 'ntos/ps/', 'drivers/usb/usbport/'
ON, OFF, VALUE, NOT = '1', '0', 'Value', '!Value'
SITES = [
    (PS + 'psexit.c', 'PspExitThread', P, [('Terminated', ON), ('ProcessExiting', ON)]),
    (PS + 'psexit.c', 'PspExitProcess', P, [('ProcessExiting', ON), ('CreateReported', OFF), ('ExitProcessReported', ON)]),
    (PS + 'psexit.c', 'PspTerminateProcessThreads', P, [('ProcessExiting', ON)]),
    (PS + 'psprocess.c', 'PspUnlinkProcess', P, [('ProcessInserted', OFF)]),
    (PS + 'psprocess.c', 'PspInsertProcess', P, [('ProcessInserted', ON)]),
    (PS + 'psaccessors.c', 'PspSetWorkingSetWatch', P, [('WriteWatch', OFF), ('WriteWatch', ON)]),
    (PS + 'psinfoprocessset.c', 'NtSetInformationProcess', P, [
        ('VmTopDown', VALUE), ('BreakOnTermination', VALUE), ('NoDebugInherit', NOT), ('DefaultIoPriority', VALUE),
        ('DefaultPagePriority', VALUE), ('FailFastOnCommitFail', VALUE), ('DisableSystemAllowedCpuSet', VALUE), ('InPrivate', ON),
        ('VdmAllowed', VALUE)]),
    (PS + 'pshandletrace.c', 'PspSetHandleTracing', P, [('RefTraceEnabled', OFF), ('RefTraceEnabled', ON)]),
    (PS + 'pssecurity.c', 'PspSetPrimaryToken', P, [('PrimaryTokenFrozen', ON)]),
    (PS + 'psthread.c', 'PspInsertThread', T, [('ThreadInserted', ON)]),
    (PS + 'psthread.c', 'PspReportThreadCreation', P, [('CreateReported', ON)]),
    (PS + 'psthread.c', 'PspCreateThread', T, [('SystemThread', ON), ('HideFromDebugger', ON), ('PicoNotifyExit', ON), ('Terminated', ON)]),
    ('ntos/io/iomgr/ioerrlog.c', 'IoSetThreadHardErrorMode', T, [('HardErrorsAreDisabled', NOT)]),
    ('ntos/ke/procctrl.c', 'KeSetDisableBoostProcess', K, [('DisableBoost', VALUE)]),
    ('ntos/ke/procctrl.c', 'KeSetAutoAlignmentProcess', K, [('AutoAlignment', VALUE)]),
    ('ntos/ke/procctrl.c', 'KeSetCheckStackExtentsProcess', K, [('CheckStackExtents', VALUE)]),
    (USB + 'endpoint.c', 'USBPORT_DmaEndpointActive', U, [('SUBMITED', ON)]),
    (USB + 'queue.c', 'USBPORT_CancelActiveTransferIrp', U, [('CANCELED', ON), ('CANCELED', ON), ('MAP_QUEUED', OFF)]),
    (USB + 'queue.c', 'USBPORT_MarkStartedTransfers', U, [('ABORTED', ON), ('ABORTED', ON)]),
    (USB + 'queue.c', 'USBPORT_AbortEndpoint', U, [('ABORTED', ON), ('ABORTED', ON), ('DEVICE_GONE', ON), ('ABORTED', ON), ('DEVICE_GONE', ON)]),
    (USB + 'usbport.c', 'USBPORT_MapTransfer', U, [('HIGH_SPEED', ON), ('DMA_MAPPED', ON)]),
]

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def read(path):
    return (options.root / path).read_text(errors='replace').replace('\r\n', '\n')


def function(source, name):
    match = re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S)
    assert match, name
    return match.group(0)


def fields(header, word):
    """The bit fields next to a flag word, in either order inside their union"""
    block = next(b for b in re.findall(r'union\s*\{(?:[^{}]|\{[^{}]*\})*\};', header) if re.search(r'\b' + word + r';', b))
    result, shift = {}, 0
    for name, width in re.findall(r'(?:ULONG|LONG) (\w+)\s*:\s*(\d+);', block):
        result[name] = (shift, int(width))
        shift += int(width)
    assert shift == 32, (word, shift)
    return result


ps, ke, usb = read('sdk/include/ndk/pstypes.h'), read('sdk/include/ndk/ketypes.h'), read(USB + 'usbport.h')
eprocess = ps[ps.index('typedef struct _EPROCESS\n'):]
layouts = [fields(eprocess, 'Flags'), fields(eprocess, 'Flags2'), fields(ps[ps.index('typedef struct _ETHREAD\n'):], 'CrossThreadFlags'),
           fields(ke[ke.index('typedef struct _KPROCESS\n'):], 'ProcessFlags')]
names = {name: place for layout in layouts for name, place in layout.items()}
flags = {name: int(value, 16) for name, value in re.findall(r'#define TRANSFER_FLAG_(\w+)\s+(0x\w+)', usb)}

internal = read('ntos/include/internal/ps_x.h')
inlines = [m for m in re.findall(r'(?m)^FORCEINLINE\n(?:[^\n]+\n)+?\{\n.*?^\}\n', internal, re.S) if 'PspSetProcessPriorityField(' in m]
defines = '\n'.join(line for text in (ps, read('ntos/include/internal/ps.h'), internal, usb)
                    for line in re.findall(r'(?m)^#define (?:K?PSF2?_|CT_|TRANSFER_FLAG_|Psp(?:Set|Clear)(?:ProcessFlag|CrossThreadFlag)).*$', text))
hard = 'VOID ' + function(read(PS + 'psaccessors.c'), 'PsSetThreadHardErrorsAreDisabled')
code = [PREFIX, TYPES % tuple(' '.join(f'FIELD<{s}, {w}> {n};' for n, (s, w) in layout.items()) for layout in layouts),
        defines, *inlines, hard]

# One flag is set inside a condition that asks for its old value, so a call can end without a semicolon
WRITE = (r'(?:\w+->(?:' + '|'.join(names) + r') = [^;]+;|\w+->Flags (?:\||&)= [^;]+;|'
         r'(?:Psp(?:Set|Clear)(?:ProcessFlag2?|CrossThreadFlag|ProcessPriorityField)|PsSetThreadHardErrorsAreDisabled)\((?:[^();]|\([^()]*\))*\);?|'
         r'Interlocked(?:Or|And)\((?:\(PLONG\)&\w*Transfer->Flags|&Process->ProcessFlags), [^;]+;)')
UNIT = re.compile(r'if \([^\n]*\)\n\s*' + WRITE + r'\s*else\n\s*' + WRITE + '|' + WRITE)
runs = []
for path, name, declaration, expected in SITES:
    found = UNIT.findall(function(read(path), name))
    assert len(found) == len(expected), (path, name, found)
    for update, (field, value) in zip(found, expected):
        # A process and a thread both have a BreakOnTermination, so the declared type is asked first
        shift, width = {P: {**names, **layouts[0], **layouts[1]}, T: {**names, **layouts[2]}, K: {**names, **layouts[3]}, U: {}}[declaration].get(field, (0, 0))
        mask = ((1 << width) - 1) << shift if width else flags[field]
        variable = declaration.split()
        thread = '' if declaration == T else '    PETHREAD Thread = (PETHREAD)Memory;\n'
        update = re.sub(r'\b(?:Split|Pending|Active)Transfer\b', 'Transfer', update)
        code.append(f'static void Update{len(runs)}(void *Memory, ULONG Value)\n{{\n    {variable[0]} {variable[1]} = ({variable[0]})Memory;\n{thread}'
                    '    ULONG Pair[2] = {0, Value};\n    BOOLEAN Boolean = Value, Enable = Value, Disable = Value, EnableHardErrors = Value;\n'
                    f'    {update};\n}}\n')
        runs.append(f'Run("{name}: {field}", {int(declaration == P and field in layouts[1])}, {mask:#x}u, [](ULONG Value) -> ULONG {{ return {value}; }}, Update{len(runs)});')
code.append(MAIN % '\n    '.join(runs))

with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.cpp', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-x', 'c++', '-std=gnu++17', '-w', '-fno-exceptions', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
