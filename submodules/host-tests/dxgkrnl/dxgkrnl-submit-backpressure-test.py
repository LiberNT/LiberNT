#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A full context stream holds D3DKMTSubmitCommand back instead of failing it with STATUS_DEVICE_BUSY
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
d3dkmt = (root / 'drivers/directx/dxgkrnl/d3dkmt.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


rule = re.search(r'(?ms)^FORCEINLINE\nNTSTATUS\nVidSchPolicySubmitRoomStatus\(.*?^\}\n', policy)
check(rule is not None, 'VidSchPolicySubmitRoomStatus found')

submit = re.search(r'(?ms)^DxgkSubmitCommand\(.*?^\}\n', d3dkmt)
check(submit is not None, 'DxgkSubmitCommand found')
body = submit.group(0) if submit else ''
retry = re.search(r'(?ms)if \(Status == STATUS_RETRY\)\s*\{(.*?)\bcontinue;', body)
check(retry is not None, 'the submit loop has a full-stream branch')
branch = retry.group(1) if retry else ''
check('DxgkYieldKmdTransactionForContextRoom(' in branch, 'a full stream waits for room')
check(re.search(r'if \(!NT_SUCCESS\(Status\) && Status != STATUS_DEVICE_BUSY\)\s*break;', branch) is not None,
      'a room wait whose slice runs out does not end the submission')
check('VidSchPolicySubmitRoomStatus(' in branch, 'the full-stream branch asks the room rule whether to keep waiting')
check(re.search(r'Deadline = KeQueryInterruptTime\(\)', branch) is not None, 'the next room wait gets a new slice')
check('DxgkBeginKmdTransactionPastMonitorPower(Adapter)' in branch, 'the transaction the room wait released is taken back')

tail = body[body.find('continue;', body.find('if (Status == STATUS_RETRY)')):] if retry else ''
check(re.search(r'KeQueryInterruptTime\(\)\s*>=\s*Deadline\)\s*\n\s*break;', tail) is None,
      'a busy scheduler does not end the submission when the slice runs out')
check(tail.count('VidSchPolicySubmitRoomStatus(') == 1, 'a busy scheduler asks the room rule whether to keep waiting')
wait = tail.find('KeWaitForSingleObject(&Adapter->FenceProgressEvent')
clear = tail.find('KeClearEvent(&Adapter->FenceProgressEvent)')
check(wait >= 0, 'a busy scheduler waits for fence progress instead of spinning')
check(0 <= wait < clear, 'the progress event is cleared after each wait, before the retry it guards')
check(tail.find('DxgkEndKmdTransaction(Adapter)') in range(0, wait if wait >= 0 else 0),
      'the KMD transaction is released before the progress wait')
check('FIXME: a full scheduler queue' not in body, 'no busy path is left failing the submission')

fixture = r'''
#include <stdio.h>
typedef unsigned char BOOLEAN;
typedef long NTSTATUS;
#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
#define STATUS_PENDING ((NTSTATUS)0x00000103L)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6L)
#define STATUS_THREAD_IS_TERMINATING ((NTSTATUS)0xC000004BL)
''' + (rule.group(0) if rule else '') + r'''
static int Failures;
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
int main(void)
{
    /* Measured on the UHD 770: the GL context stream sat full (depth 8, 8 queued) past the 100 ms slice while the
     * device kept completing work; the refused submissions were lost and the final fence never reached. */
    Check(VidSchPolicySubmitRoomStatus(TRUE, FALSE, FALSE) == STATUS_PENDING, "a draining device keeps the submission waiting");
    Check(VidSchPolicySubmitRoomStatus(FALSE, FALSE, FALSE) == STATUS_DEVICE_REMOVED, "a lost device ends the wait as removed");
    Check(VidSchPolicySubmitRoomStatus(TRUE, TRUE, FALSE) == STATUS_DEVICE_REMOVED, "a destroyed context ends the wait as removed");
    Check(VidSchPolicySubmitRoomStatus(FALSE, TRUE, TRUE) == STATUS_DEVICE_REMOVED, "device loss outranks thread termination");
    Check(VidSchPolicySubmitRoomStatus(TRUE, FALSE, TRUE) == STATUS_THREAD_IS_TERMINATING, "a terminating caller stops waiting");
    return Failures != 0;
}
'''

if rule is not None:
    with tempfile.TemporaryDirectory() as temp:
        source = pathlib.Path(temp) / 'submit_backpressure.c'
        binary = pathlib.Path(temp) / 'submit_backpressure'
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

print('submit backpressure: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
