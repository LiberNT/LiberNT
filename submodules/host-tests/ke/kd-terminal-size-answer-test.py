# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A terminal answering the debugger's size query does not count as a host answering file requests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/kd/kdconsole.c').read_text()


def body(name):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define KEY_ESC 27
#define KDP_TERMINAL_RETRY 10
#define KDP_ESCAPE_RETRY 50

#define _In_
#define _Out_
typedef unsigned char BOOLEAN;
typedef char CHAR;
typedef long LONG;
typedef unsigned int ULONG, *PULONG;
typedef struct { LONG cx, cy; } SIZE, *PSIZE;
static struct { BOOLEAN Net, Serial, Screen; } KdpDebugMode;
static BOOLEAN KdTermSerial = TRUE, KdTermConnected, KdTermReportsSize = TRUE, KdTermCrashMode;
static SIZE KdTermSize = { 80, 24 };

static BOOLEAN KdpTerminalAnswered;
static const char *Line = "";
static int Asked;
static CHAR KdbpTryGetCharSerial(ULONG Retry) { (void)Retry; return (Asked && *Line) ? *Line++ : (CHAR)-1; }
static CHAR KdbpTryGetCharKeyboard(PULONG ScanCode, ULONG Retry) { (void)ScanCode; (void)Retry; return (CHAR)-1; }
static CHAR KdpUsbKeyboardTryGetChar(PULONG ScanCode) { (void)ScanCode; return (CHAR)-1; }
static BOOLEAN KdpNetQueryAttached(PULONG Columns, PULONG Rows) { (void)Columns; (void)Rows; return FALSE; }
static void KdbpSendCommandSerial(const char *Command) { if (strstr(Command, "\x1b[6n")) Asked = 1; }
static CHAR KdpTryGetChar(PULONG ScanCode, ULONG Retry) { @TRYGET@ }
static BOOLEAN KdpReadCursorReport(PULONG Rows, PULONG Columns) { @REPORT@ }
static void KdpFlushTerminalInput(void) { @FLUSH@ }
static BOOLEAN KdpUpdateTerminalSize(PSIZE TermSize) { @UPDATE@ }
static BOOLEAN KdpTerminalHasAnswered(void) { @ANSWERED@ }
int main(void) {
    SIZE Size;

    /* A terminal program answers the cursor report by itself, with nobody at the keyboard */
    KdTermConnected = TRUE;
    Line = "\x1b[24;132R";
    if (!KdpUpdateTerminalSize(&Size)) { printf("the size report was not read\n"); return 1; }
    if (Size.cx != 132 || Size.cy != 24) { printf("size %ldx%ld\n", Size.cx, Size.cy); return 1; }
    if (KdpTerminalHasAnswered()) { printf("the terminal's own size report counted as someone answering\n"); return 1; }

    /* A byte typed while the system runs still makes the terminal answered */
    Asked = 1;
    Line = "x";
    KdpFlushTerminalInput();
    if (!KdpTerminalHasAnswered()) { printf("a typed byte did not count\n"); return 1; }

    /* Once answered, asking the size again keeps it answered */
    Asked = 0;
    Line = "\x1b[30;100R";
    if (!KdpUpdateTerminalSize(&Size) || !KdpTerminalHasAnswered()) { printf("a later size query lost the answer\n"); return 1; }
    return 0;
}
'''
for marker, name in (('@TRYGET@', 'KdpTryGetChar'), ('@REPORT@', 'KdpReadCursorReport'),
                     ('@FLUSH@', 'KdpFlushTerminalInput'), ('@UPDATE@', 'KdpUpdateTerminalSize'),
                     ('@ANSWERED@', 'KdpTerminalHasAnswered')):
    fixture = fixture.replace(marker, body(name))
with tempfile.TemporaryDirectory(prefix='kd-terminal-size-answer-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                    '-Wno-unused-function', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True, timeout=10)
