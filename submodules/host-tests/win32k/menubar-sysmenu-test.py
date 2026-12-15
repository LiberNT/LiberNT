# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that GetMenuBarInfo reports a window's own system menu, also once its popup is gone
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define APIENTRY
#define TRACE(...) ((void)0)
#define WARN(...) ((void)0)
#define ERR(...) ((void)0)
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define OBJID_SYSMENU ((LONG)0xFFFFFFFF)
#define OBJID_MENU ((LONG)0xFFFFFFFD)
#define OBJID_CLIENT ((LONG)0xFFFFFFFC)
#define WS_CHILD 0x40000000
#define WS_SYSMENU 0x00080000
#define FNID_MENU 0x029C
#define MN_GETHMENU 0x01E1
#define ERROR_INVALID_WINDOW_HANDLE 1400
#define ERROR_INVALID_MENU_HANDLE 1401
#define UserHMGetHandle(obj) ((obj)->head.h)
#define UlongToHandle(u) ((HANDLE)(unsigned long)(u))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef int BOOL, LONG, NTSTATUS;
typedef unsigned int UINT, DWORD;
typedef void *HANDLE, *HWND, *HMENU;
typedef struct { LONG left, top, right, bottom; } RECT, RECTL;
typedef struct { DWORD cbSize; RECT rcBar; HMENU hMenu; HWND hwndMenu; BOOL fBarFocused:1; BOOL fFocused:1; } MENUBARINFO, *PMENUBARINFO;
typedef struct { struct { HANDLE h; } head; } MENU, *PMENU;
typedef struct { PMENU spmenu; } POPUPMENU, *PPOPUPMENU;
typedef struct { int fnid; } CLS;
typedef struct { CLS *pcls; DWORD style; UINT IDMenu; HMENU SystemMenu; } WND, *PWND;
typedef struct { WND wnd; PPOPUPMENU ppopupmenu; } MENUWND, *PMENUWND;
typedef struct { int Unused; } USER_REFERENCE_ENTRY;

static WND Window;
static CLS Class;
static PMENU Popup;
static HMENU Built;
static void UserEnterExclusive(void) { }
static void UserLeave(void) { }
static PWND UserGetWindowObject(HWND h) { return &Window; }
static void UserRefObjectCo(PWND w, USER_REFERENCE_ENTRY *r) { }
static void UserDerefObjectCo(PWND w) { }
static void RECTL_vSetEmptyRect(RECT *r) { memset(r, 0, sizeof(*r)); }
static void EngSetLastError(DWORD e) { }
static HANDLE co_IntSendMessage(HWND h, UINT m, unsigned long w, long l) { return NULL; }
/* Like IntGetSystemMenu: builds the window's system menu if it has none, and returns the popup it opens */
static PMENU IntGetSystemMenu(PWND w, BOOL Revert)
{
    if (!w->SystemMenu)
        w->SystemMenu = Built;
    return w->SystemMenu ? Popup : NULL;
}
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

static int Run(HMENU Expected)
{
    MENUBARINFO Info;
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(MenuBarSlice((HWND)1, OBJID_SYSMENU, 0, &Info) == Expected ? 0 : 2);
    waitpid(Pid, &Status, 0);
    return WIFEXITED(Status) && WEXITSTATUS(Status) == 0;
}

int main(void)
{
    static MENU PopupMenu = { { (HANDLE)0x1234 } };
    HMENU Outer = (HMENU)0x5678;

    Window.pcls = &Class;
    Window.style = WS_SYSMENU;
    Built = Outer;
    Popup = &PopupMenu;
    Check(Run(Outer), "GetMenuBarInfo reported the system menu's popup instead of the window's system menu");

    Window.SystemMenu = Outer;
    Popup = NULL;
    Check(Run(Outer), "a window whose system menu popup is gone did not report its system menu");

    Window.SystemMenu = NULL;
    Built = NULL;
    Check(Run(NULL), "a window whose system menu could not be built reported one");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def menubar_slice(source):
    start = source.index('NtUserGetMenuBarInfo(\n')
    start = source.rfind('\nBOOL', 0, start) + 1
    end = source.index('   if (!hMenu)\n      goto Cleanup;', start)
    body = source[start:end]
    body = body.replace('BOOL APIENTRY\nNtUserGetMenuBarInfo(', 'static HMENU\nMenuBarSlice(', 1)
    return body + '   return hMenu;\nCleanup:\n   return NULL;\n}\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'subsystems/win/win32k/user/ntuser/menu.c').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + menubar_slice(source) + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
