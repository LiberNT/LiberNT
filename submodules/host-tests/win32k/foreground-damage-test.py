#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Switching foreground queues invalidates both affected window frames
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
desktop = args.root / 'subsystems/win/win32k/user/ntuser/desktop.c'
switch = re.search(r'(?ms)^VOID FASTCALL\nIntSetFocusMessageQueue\(.*?^}\n', desktop.read_text())
if not switch:
    raise RuntimeError('IntSetFocusMessageQueue not found')

fixture = r'''
#include <assert.h>
#include <stdio.h>
#define VOID void
#define FASTCALL
#define TRACE(...)
#define ASSERT assert
#define UserIsEnteredExclusive() 1
#define InterlockedExchangePointer(p, v) Exchange(p, v)
typedef void *PVOID;
typedef struct { int Destroyed, Damaged; } WINDOW, *PWND;
typedef struct { PVOID Desktop; PWND spwndActive; int References; } QUEUE, *PUSER_MESSAGE_QUEUE;
typedef struct { PUSER_MESSAGE_QUEUE ActiveMessageQueue; } DESKTOP, *PDESKTOP;

static DESKTOP Desktop;
static PUSER_MESSAGE_QUEUE gpqForeground, gpqForegroundPrev;
static PVOID ptiLastInput;
static PDESKTOP IntGetActiveDesktop(void) { return &Desktop; }
static PWND VerifyWnd(PWND Wnd) { return Wnd && !Wnd->Destroyed ? Wnd : NULL; }
static void IntCompositionDamageWindowMetadata(PWND Wnd)
{
    assert(VerifyWnd(Wnd));
    ++Wnd->Damaged;
}
static void IntReferenceMessageQueue(QUEUE *Queue) { ++Queue->References; }
static void IntDereferenceMessageQueue(QUEUE *Queue)
{
    assert(Queue->References > 0);
    if (--Queue->References == 0)
        Queue->spwndActive = NULL;
}
static PVOID Exchange(PVOID *Target, PVOID Value)
{
    PVOID Old = *Target;
    *Target = Value;
    return Old;
}
'''

test = r'''
int main(void)
{
    WINDOW A = {0}, B = {0}, Dying = {1, 0};
    QUEUE Old = {&Desktop, &A, 1}, New = {NULL, &B, 1}, Empty = {NULL, NULL, 1};
    int Failures = 0;

    Desktop.ActiveMessageQueue = gpqForeground = &Old;
    IntSetFocusMessageQueue(&New);
    assert(gpqForeground == &New && Desktop.ActiveMessageQueue == &New);
    assert(Old.References == 0 && Old.Desktop == NULL);
    assert(New.References == 2 && New.Desktop == &Desktop);
    if (!A.Damaged || !B.Damaged)
    {
        printf("FAIL queue switch: previous frame damage=%d, next=%d\n", A.Damaged, B.Damaged);
        ++Failures;
    }
    B.Damaged = 0;
    IntSetFocusMessageQueue(&New);
    assert(!B.Damaged && New.References == 2);
    IntSetFocusMessageQueue(NULL);
    assert(!gpqForeground && New.References == 1 && !New.Desktop);
    if (!B.Damaged)
    {
        puts("FAIL clearing the foreground left its active frame unchanged");
        ++Failures;
    }
    B.Damaged = 0;
    IntSetFocusMessageQueue(&Empty);
    IntSetFocusMessageQueue(&New);
    if (!B.Damaged)
    {
        puts("FAIL an already active window gained the foreground without frame damage");
        ++Failures;
    }
    New.spwndActive = &Dying;
    IntSetFocusMessageQueue(NULL);
    assert(!Dying.Damaged);
    printf("foreground damage: %d failures\n", Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    work = pathlib.Path(directory)
    source = work / 'test.c'
    source.write_text(fixture + switch.group() + test)
    subprocess.run([args.cc, '-std=c11', '-fno-strict-aliasing', source, '-o', work / 'test'], check=True)
    raise SystemExit(subprocess.run([work / 'test']).returncode)
