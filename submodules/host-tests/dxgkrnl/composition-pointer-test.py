#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     GDI's software cursor is hidden in the driver whenever DWM draws the pointer
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser/composition.c').read_text()
match = re.search(r'(?ms)^static VOID\nIntCompositionUpdateCursorSuppression\(.*?^\}\n', source)
helper = match.group(0) if match else ''
outside = source.replace(helper, '') if helper else source
if re.search(r'(?m)^(?!static ).*\bg_DwmPointerComposed\s*=[^=]', outside):
    raise RuntimeError('g_DwmPointerComposed changes without telling the driver to hide the GDI cursor')
if not helper:
    raise RuntimeError('IntCompositionUpdateCursorSuppression not found')
if len(re.findall(r'IntCompositionUpdateCursorSuppression\(Input\.PointerComposed != 0\);', outside)) != 1 or \
   len(re.findall(r'IntCompositionUpdateCursorSuppression\(FALSE\);', outside)) != 1:
    raise RuntimeError('frame pulls and compositor teardown must both go through IntCompositionUpdateCursorSuppression')

fixture = r'''
#include <assert.h>
#include <stddef.h>
typedef int BOOL, LONG;
typedef unsigned int ULONG;
typedef void VOID, *PVOID, *HDC;
#define TRUE 1
#define FALSE 0
#define _In_
#define CDD_ESCAPE_SUPPRESS_CURSOR 0x44574D01
typedef struct { int Id; } SURFOBJ;
typedef struct { SURFOBJ SurfObj; } SURFACE;
typedef ULONG (*PFN_ESCAPE)(SURFOBJ *, ULONG, ULONG, PVOID, ULONG, PVOID);
typedef struct { struct { PFN_ESCAPE Escape; } DriverFunctions; SURFACE *pSurface; } PDEVOBJ, *PPDEVOBJ;
typedef struct { int Id; } CURICON_OBJECT, *PCURICON_OBJECT;
typedef struct { PCURICON_OBJECT CurrentCursorObject; int ShowingCursor; } SYSTEM_CURSORINFO, *PSYSTEM_CURSORINFO;

static BOOL g_DwmPointerComposed, user_lock = TRUE, dev_locked, device_present = TRUE, has_escape = TRUE;
static SURFACE primary;
static PDEVOBJ device = {{NULL}, &primary};
static SYSTEM_CURSORINFO cursor_info;
static CURICON_OBJECT arrow;
static int screen_dc = 1, escapes, last_suppress = -1, shapes;
static HDC screen = &screen_dc;
#define ASSERT assert
static BOOL UserIsEnteredExclusive(void) { return user_lock; }
static ULONG Escape(SURFOBJ *pso, ULONG code, ULONG in_size, PVOID in, ULONG out_size, PVOID out)
{
    assert(dev_locked && pso == &primary.SurfObj && code == CDD_ESCAPE_SUPPRESS_CURSOR);
    assert(in_size == sizeof(LONG) && in != NULL && !out_size && !out);
    last_suppress = *(LONG *)in;
    ++escapes;
    return 1;
}
static PPDEVOBJ IntCompositionLockDevice(void)
{
    assert(!dev_locked);
    if (!device_present) return NULL;
    device.DriverFunctions.Escape = has_escape ? Escape : NULL;
    dev_locked = TRUE;
    return &device;
}
static void IntCompositionUnlockDevice(PPDEVOBJ ppdev)
{
    if (ppdev == NULL) return;
    assert(ppdev == &device && dev_locked);
    dev_locked = FALSE;
}
static PSYSTEM_CURSORINFO IntGetSysCursorInfo(void) { return &cursor_info; }
static HDC IntGetScreenDC(void) { return screen; }
static void IntSetPointerShape(HDC hdc, PCURICON_OBJECT pcur)
{
    assert(!dev_locked && hdc == screen && pcur == cursor_info.CurrentCursorObject && pcur != NULL);
    ++shapes;
}
'''

cases = r'''
static void reset(BOOL composed)
{
    g_DwmPointerComposed = composed;
    escapes = shapes = 0;
    last_suppress = -1;
    device_present = has_escape = TRUE;
    cursor_info.CurrentCursorObject = &arrow;
    cursor_info.ShowingCursor = 0;
    screen = &screen_dc;
}

int main(void)
{
    reset(FALSE);
    IntCompositionUpdateCursorSuppression(TRUE);
    assert(g_DwmPointerComposed && escapes == 1 && last_suppress == 1 && shapes == 1 && !dev_locked);
    IntCompositionUpdateCursorSuppression(TRUE);
    assert(escapes == 1 && shapes == 1);
    IntCompositionUpdateCursorSuppression(FALSE);
    assert(!g_DwmPointerComposed && escapes == 2 && last_suppress == 0 && shapes == 2 && !dev_locked);
    IntCompositionUpdateCursorSuppression(FALSE);
    assert(escapes == 2 && shapes == 2);

    reset(FALSE);
    cursor_info.ShowingCursor = -1;
    IntCompositionUpdateCursorSuppression(TRUE);
    assert(escapes == 1 && last_suppress == 1 && !shapes);

    reset(TRUE);
    cursor_info.CurrentCursorObject = NULL;
    IntCompositionUpdateCursorSuppression(FALSE);
    assert(escapes == 1 && last_suppress == 0 && !shapes);

    reset(FALSE);
    screen = NULL;
    IntCompositionUpdateCursorSuppression(TRUE);
    assert(g_DwmPointerComposed && escapes == 1 && !shapes);

    reset(FALSE);
    has_escape = FALSE;
    IntCompositionUpdateCursorSuppression(TRUE);
    assert(g_DwmPointerComposed && !escapes && shapes == 1 && !dev_locked);

    reset(TRUE);
    device_present = FALSE;
    IntCompositionUpdateCursorSuppression(FALSE);
    assert(!g_DwmPointerComposed && !escapes && shapes == 1);
    return 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    exe = pathlib.Path(temp) / 'pointer-test'
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-x', 'c', '-', '-o', str(exe)],
                   input=fixture + helper + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
