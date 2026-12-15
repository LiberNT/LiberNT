#!/usr/bin/env python3
"""
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     A WM_SYSTIMER finds only the thread's own system timer with that window and id
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
"""

import argparse
import re
import subprocess
import tempfile
from pathlib import Path

SOURCE = "subsystems/win/win32k/user/ntuser/timer.c"

HARNESS = r"""
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define FASTCALL
#define TMRF_READY   0x0001
#define TMRF_SYSTEM  0x0002
#define TMRF_RIT     0x0004
#define TMRF_INIT    0x0008
#define TMRF_ONESHOT 0x0010
#define TMRF_WAITING 0x0020
#define TMRF_TIFROMWND 0x0040
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); exit(1); } } while (0)

typedef unsigned int UINT;
typedef unsigned long FLONG;
typedef unsigned long long UINT_PTR, WPARAM;
typedef long long LPARAM;
typedef void *HWND;
typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, unsigned int);
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Id; } THREADINFO, *PTHREADINFO;
typedef struct { HWND Handle; } WND, *PWND;
typedef struct { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; } MSG, *PMSG;
typedef struct _TIMER
{
    LIST_ENTRY ptmrList;
    PTHREADINFO pti;
    PWND pWnd;
    UINT_PTR nID;
    FLONG flags;
    TIMERPROC pfn;
} TIMER, *PTIMER;

static LIST_ENTRY TimersListHead;
static PTHREADINFO CurrentThread;
static int LockDepth;

#define PsGetCurrentThreadWin32Thread() (CurrentThread)
#define UserHMGetHandle(w) ((w)->Handle)
static void TimerEnterExclusive(void) { ASSERT(LockDepth == 0); ++LockDepth; }
static void TimerLeave(void) { ASSERT(LockDepth == 1); --LockDepth; }

@FUNCTION@

static void KernelCaretProc(HWND h, UINT m, UINT_PTR i, unsigned int t) { (void)h; (void)m; (void)i; (void)t; }
static void UserTimerProc(HWND h, UINT m, UINT_PTR i, unsigned int t) { (void)h; (void)m; (void)i; (void)t; }

static void Append(PTIMER Timer)
{
    Timer->ptmrList.Flink = &TimersListHead;
    Timer->ptmrList.Blink = TimersListHead.Blink;
    TimersListHead.Blink->Flink = &Timer->ptmrList;
    TimersListHead.Blink = &Timer->ptmrList;
}

static int Failures;

static void Expect(HWND hwnd, WPARAM wParam, LPARAM lParam, PTIMER Expected, const char *What)
{
    MSG Msg = { hwnd, 0x118, wParam, lParam };
    PTIMER Found = FindSystemTimer(&Msg);
    if (Found != Expected)
    {
        printf("%s: found timer %p (id %llu), expected %p\n", What, (void *)Found, Found ? Found->nID : 0ull, (void *)Expected);
        ++Failures;
    }
    if (LockDepth != 0)
    {
        printf("%s: the timer lock is still held\n", What);
        ++Failures;
    }
}

int main(void)
{
    THREADINFO Installer = { 1 }, Other = { 2 };
    WND Edit = { (HWND)0x10232 }, OtherEdit = { (HWND)0x20444 };
    TIMER Caret = { { 0 }, &Installer, &Edit, 0xffff, TMRF_SYSTEM, KernelCaretProc };
    TIMER Normal = { { 0 }, &Installer, &Edit, 7, 0, UserTimerProc };
    TIMER OtherCaret = { { 0 }, &Other, &OtherEdit, 0xffff, TMRF_SYSTEM, KernelCaretProc };
    TIMER Windowless = { { 0 }, &Installer, NULL, 0xffff, 0, UserTimerProc };
    LPARAM Truncated = (LPARAM)(int)(UINT_PTR)KernelCaretProc;

    TimersListHead.Flink = TimersListHead.Blink = &TimersListHead;
    CurrentThread = &Installer;
    Expect(Edit.Handle, 0xffff, (LPARAM)KernelCaretProc, NULL, "no timers at all");

    Append(&Caret);
    Append(&Normal);
    Append(&OtherCaret);
    Append(&Windowless);

    Expect(Edit.Handle, 0xffff, (LPARAM)KernelCaretProc, &Caret, "the caret's own message");
    Expect(Edit.Handle, 0xffff, Truncated, &Caret, "the caret's message after a 32-bit thread copied it");
    Expect(Edit.Handle, 7, 0x1234, NULL, "a normal timer's id");
    Expect(Edit.Handle, 7, (LPARAM)UserTimerProc, NULL, "a normal timer's id and procedure");
    Expect(Edit.Handle, 0x55, (LPARAM)KernelCaretProc, NULL, "an id the window has no timer for");
    Expect(NULL, 0xffff, (LPARAM)KernelCaretProc, NULL, "no window");
    Expect(OtherEdit.Handle, 0xffff, (LPARAM)KernelCaretProc, NULL, "another thread's caret");
    return Failures != 0;
}
"""


def function(text, name):
    match = re.search(r"^PTIMER\nFASTCALL\n" + name + r"\(.*?^\}\n", text, re.S | re.M)
    if match is None:
        raise SystemExit(f"{name} not found")
    return match.group(0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", required=True)
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    text = (args.root / SOURCE).read_text(encoding="utf-8").replace("\r\n", "\n")
    code = HARNESS.replace("@FUNCTION@", function(text, "FindSystemTimer"))
    with tempfile.TemporaryDirectory() as directory:
        source, program = Path(directory) / "test.c", Path(directory) / "test"
        source.write_text(code, encoding="utf-8")
        subprocess.run([args.cc, "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined", "-Wall", "-Wno-unused", "-Wno-format",
                        str(source), "-o", str(program)], check=True)
        raise SystemExit(subprocess.run([str(program)], check=False).returncode)


if __name__ == "__main__":
    main()
