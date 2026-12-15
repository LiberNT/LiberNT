#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A fence an engine reset aborted completes nothing new when the miniport names it afterwards
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
policy = (root / 'drivers/directx/dxgkrnl/vidsch_policy_core.h').read_text()
vidsch = (root / 'drivers/directx/dxgkrnl/vidsch.c').read_text()
timeline = (root / 'drivers/directx/dxgmms2/timeline_core.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


def extract(source, name):
    match = re.search(r'(?ms)^FORCEINLINE\nBOOLEAN\n' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL ' + name + ' not found')
        sys.exit(1)
    return match.group(0) + '\n'


notify = re.search(r'(?ms)^VidSchNotifyInterrupt\(.*?^\}\n', vidsch)
check(notify is not None, 'VidSchNotifyInterrupt found')
body = notify.group(0) if notify else ''
terminal = body.find('NodeLastTerminalFenceId[NodeOrdinal]')
aborted = body.find('VidSchPolicyFenceAbortedByReset(FenceId, CurrentCompletedFence, TerminalFence)')
identity = body.find('!DxgkIsSubmittedFenceIdentity(Adapter, NodeOrdinal, FenceId)')
check(terminal >= 0, 'the interrupt path reads the node terminal fence')
check(aborted >= 0, 'the interrupt path applies the reset boundary')
check(0 <= terminal < aborted < identity, 'the reset boundary is applied before the submitted-identity check')
if aborted >= 0:
    branch = body[aborted:aborted + 200]
    check(re.search(r'if \(!PreemptionNotification\)\s*return;\s*FenceId = 0;', branch) is not None,
          'a completion naming an aborted fence is dropped and a preemption keeps no completed fence')

cond = re.search(r'(?ms)Dxgmms2TimelineNotifyFenceCompletion\(.*?CurrentCompletedFence = [^\n]*\n\s*if \((.*?)\)\n\s*\{\n\s*Status = STATUS_DATA_ERROR;', timeline)
check(cond is not None, 'timeline fence validation found')
condition = cond.group(1) if cond else '1'
preempted = re.search(r'#define DXGMMS2_TIMELINE_NOTIFY_PREEMPTED\s+(\S+)', (root / 'sdk/include/libernt/drivers/directx/dxgmms2.h').read_text())
check(preempted is not None, 'timeline preempted flag found')

fixture = r'''
#include <stdio.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
typedef int LONG;
#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
#define DXGMMS2_TIMELINE_NOTIFY_PREEMPTED @PREEMPTED@
static BOOLEAN Published;
static BOOLEAN Dxgmms2TimelineFenceReached(ULONG Completed, ULONG Target) { return (LONG)(Completed - Target) >= 0; }
static BOOLEAN Dxgmms2TimelineLookupPublished(void *Timeline, ULONG Node, ULONG Fence) { (void)Timeline; (void)Node; (void)Fence; return Published; }
''' + extract(policy, 'VidSchPolicyFenceAbortedByReset') + extract(policy, 'VidSchPolicyCompletionAlreadyRetired') + r'''
static int TimelineRejects(ULONG Flags, ULONG FenceId, ULONG LastSubmittedFence, ULONG CurrentCompletedFence, BOOLEAN IsPublished)
{
    void *Timeline = 0;
    ULONG NodeOrdinal = 0;
    Published = IsPublished;
    return (''' + condition + r''') ? 1 : 0;
}
static int Failures;
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
int main(void)
{
    /* Measured on the K12: reset aborted through fence 249 after 248 completed, then the miniport preempted with
     * LastCompletedFenceId 249 while 269 was the last submitted fence. */
    Check(VidSchPolicyFenceAbortedByReset(249, 248, 249), "fence 249 is the reset boundary");
    Check(!VidSchPolicyCompletionAlreadyRetired(TRUE, 249, 248), "the completed fence alone does not cover it");
    Check(TimelineRejects(DXGMMS2_TIMELINE_NOTIFY_PREEMPTED, 249, 269, 248, FALSE), "the timeline rejects the aborted fence itself");
    Check(!TimelineRejects(DXGMMS2_TIMELINE_NOTIFY_PREEMPTED, 0, 269, 248, FALSE), "the timeline accepts a preemption with no completed packet");
    Check(!VidSchPolicyFenceAbortedByReset(270, 248, 249), "a fence past the boundary is not aborted");
    Check(!VidSchPolicyFenceAbortedByReset(248, 248, 249), "the last successful completion is not aborted");
    Check(!VidSchPolicyFenceAbortedByReset(249, 248, 0), "without a reset nothing is aborted");
    Check(VidSchPolicyFenceAbortedByReset(0x10, 0xFFFFFFF0, 0x20), "the boundary survives fence wrap");
    return Failures != 0;
}
'''

fixture = fixture.replace('@PREEMPTED@', preempted.group(1) if preempted else '1')

with tempfile.TemporaryDirectory() as temp:
    source = pathlib.Path(temp) / 'reset_fence.c'
    binary = pathlib.Path(temp) / 'reset_fence'
    source.write_text(fixture)
    build = subprocess.run([args.cc, '-std=c99', '-Wall', '-Wno-unused-function', '-o', str(binary), str(source)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    if run.returncode != 0:
        failures += 1

print('reset fence: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
