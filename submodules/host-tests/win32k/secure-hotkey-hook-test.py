#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A low-level keyboard hook cannot keep Ctrl+Alt+Del and Win+L from the logon process
# COPYRIGHT:   Copyright 2026 LiberNT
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
ntuser = pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser'
keyboard = (ntuser / 'keyboard.c').read_text(errors='replace')
hotkey = (ntuser / 'hotkey.c').read_text(errors='replace')
header = (ntuser / 'hotkey.h').read_text(errors='replace')


def fail(what):
    print('FAIL ' + what)
    print('secure hot key: FAIL')
    sys.exit(1)


def take(pattern, text, what):
    match = re.search(pattern, text)
    if match is None:
        fail(what + ' found')
    return match.group(0)


hotkeys = take(r'(?ms)^(?:static\n)?UINT FASTCALL\n(?:UserModifierFromVk|IntGetModifiers)\(.*?(?=^/\*\n \* DefWndGetHotKey)', hotkey, 'the hot key functions')
event = take(r'(?ms)^BOOL NTAPI\nProcessKeyEvent\(.*?co_UserProcessHotKeys\(.*?^    \}\n', keyboard, 'the start of ProcessKeyEvent')
state = take(r'(?ms)^static\nVOID NTAPI\nUpdateAsyncKeyState\(.*?^\}\n', keyboard, 'UpdateAsyncKeyState')
release = take(r'(?m)^    wFixedVk = IntFixVk\(wSimpleVk, bExt\);', keyboard, 'the left or right key') + '\n'
release += take(r'(?m)^    UpdateAsyncKeyState\(wFixedVk, bIsDown\);\n', keyboard, 'the update of the left or right key')
globals_ = ''.join(re.findall(r'(?m)^static UINT gfs\w+;\n', keyboard))
types = take(r'(?ms)^typedef struct _HOT_KEY\n.*?#define IDHK_SNAP_DOWN[^\n]*\n', header, 'the hot key type')

fixture = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#define VOID void
typedef void *PVOID, *HANDLE, *HWND;
typedef int BOOL, INT, LONG;
typedef unsigned int UINT, DWORD;
typedef unsigned char BYTE, *PBYTE, BOOLEAN, UCHAR;
typedef unsigned short WORD;
typedef long long LPARAM;
typedef unsigned long long WPARAM;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define FASTCALL
#define _In_
#define ASSERT assert
#define TRACE(...)
#define WARN(...)
#define ERR(...)
#define MOD_ALT 1
#define MOD_CONTROL 2
#define MOD_SHIFT 4
#define MOD_WIN 8
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_DELETE 0x2E
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_PACKET 0xE7
#define VK_OEM_ATTN 0xF0
#define VK_OEM_FINISH 0xF1
#define VK_OEM_COPY 0xF2
#define LANG_JAPANESE 0x11
#define PRIMARYLANGID(l) ((l) & 0x3ff)
#define KEYEVENTF_EXTENDEDKEY 1
#define KEYEVENTF_KEYUP 2
#define KEYEVENTF_UNICODE 4
#define WM_KEYDOWN 0x100
#define WM_SYSCOMMAND 0x112
#define WM_HOTKEY 0x312
#define SC_TASKLIST 0xF130
#define SC_HOTKEY 0xF150
#define HSHELL_TASKMAN 7
#define USERTAG_HOTKEY 0
#define MAKELONG(a, b) ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define GET_KS_BYTE(vk) ((vk) * 2 / 8)
#define GET_KS_DOWN_BIT(vk) (1 << (((vk) % 4) * 2))
#define GET_KS_LOCK_BIT(vk) (1 << (((vk) % 4) * 2 + 1))
#define IS_KEY_DOWN(ks, vk) (((ks)[GET_KS_BYTE(vk)] & GET_KS_DOWN_BIT(vk)) ? TRUE : FALSE)
#define IS_KEY_LOCKED(ks, vk) (((ks)[GET_KS_BYTE(vk)] & GET_KS_LOCK_BIT(vk)) ? TRUE : FALSE)
#define SET_KEY_DOWN(ks, vk, b) do { if (b) (ks)[GET_KS_BYTE(vk)] |= GET_KS_DOWN_BIT(vk); \
    else (ks)[GET_KS_BYTE(vk)] &= ~GET_KS_DOWN_BIT(vk); } while (0)
#define SET_KEY_LOCKED(ks, vk, b) do { if (b) (ks)[GET_KS_BYTE(vk)] |= GET_KS_LOCK_BIT(vk); \
    else (ks)[GET_KS_BYTE(vk)] &= ~GET_KS_LOCK_BIT(vk); } while (0)
typedef struct { UINT message; } MSG;
typedef struct { int Id; } PROCESSINFO, *PPROCESSINFO;
typedef struct { PPROCESSINFO ppi; PVOID pEThread; } THREADINFO, *PTHREADINFO;
typedef struct _WND { struct { PTHREADINFO pti; } head; } WND, *PWND;
#define PWND_BOTTOM ((PWND)1)
typedef struct { PWND spwndFocus, spwndActive; } USER_MESSAGE_QUEUE, *PUSER_MESSAGE_QUEUE;
typedef struct { BOOL LastInputWasMouse; } DESKTOPINFO;
typedef struct { DESKTOPINFO *pDeskInfo; } DESKTOP;
typedef struct { HWND ShellWindow; } WINSTA;
static DESKTOP *gpdeskInputDesktop;
static WINSTA InputStation;
static PUSER_MESSAGE_QUEUE gpqForeground;
static PPROCESSINFO gppiLastInput;
static WORD gusLanguageID = 0x409;
static BYTE gafAsyncKeyState[64], gafAsyncKeyStateRecentDown[32], gafRawKeyState[64];
''' + types + r'''
static PHOT_KEY gphkFirst;
static UINT gfsModOnlyCandidate;
#define IsWindowHotKey(pHK) ((pHK)->pti == NULL && (pHK)->id == IDHK_WNDKEY)

static BOOL HookSwallows;
static int Hooked, Posted[2];
static PROCESSINFO Logon = { 1 }, Other = { 2 };
static THREADINFO LogonThread = { &Logon, &Logon }, OtherThread = { &Other, &Other };
static WND LogonWindow = { { &LogonThread } }, OtherWindow = { { &OtherThread } };
static void ExFreePoolWithTag(PVOID p, int t) { (void)p; (void)t; }
static HANDLE PsGetThreadProcessId(PVOID Thread) { return Thread; }
static BOOLEAN UserIsLogonProcess(HANDLE Id) { return Id == &Logon; }
static WINSTA *UserGetDisplayInputWindowStation(void) { return &InputStation; }
static PWND ValidateHwndNoErr(HWND h) { return h; }
static HWND UserHMGetHandle(PWND w) { return w; }
static HWND UserGetForegroundWindow(void) { return NULL; }
static void co_IntShellHookNotify(WPARAM a, WPARAM b, LPARAM c) { (void)a; (void)b; (void)c; }
static void UserPostThreadMessage(PTHREADINFO t, UINT m, WPARAM w, LPARAM l) { (void)t; (void)m; (void)w; (void)l; }
static BOOL UserPostMessage(HWND h, UINT m, WPARAM w, LPARAM l)
{
    (void)w; (void)l;
    if (m == WM_HOTKEY)
        Posted[h == &LogonWindow ? 0 : 1]++;
    return TRUE;
}
static WORD IntSimplifyVk(WORD v)
{
    if (v == VK_LSHIFT || v == VK_RSHIFT) return VK_SHIFT;
    if (v == VK_LCONTROL || v == VK_RCONTROL) return VK_CONTROL;
    if (v == VK_LMENU || v == VK_RMENU) return VK_MENU;
    return v;
}
static WORD IntFixVk(WORD v, BOOL Ext)
{
    if (v == VK_SHIFT) return Ext ? VK_RSHIFT : VK_LSHIFT;
    if (v == VK_CONTROL) return Ext ? VK_RCONTROL : VK_LCONTROL;
    if (v == VK_MENU) return Ext ? VK_RMENU : VK_LMENU;
    return v;
}
static BOOL IntHandleAltNumpad(WORD v, BOOL d, DWORD t) { (void)v; (void)d; (void)t; return FALSE; }
static void IntKeyboardUpdateLeds(WORD v, WORD s) { (void)v; (void)s; }
static long co_CallLowLevelKeyboardHook(WORD a, WORD b, DWORD c, BOOL d, DWORD e, DWORD f, WORD g, BOOL h)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
    Hooked++;
    return HookSwallows;
}
''' + globals_ + state + hotkeys + event + release + r'''
    (void)pFocusQueue; (void)pti; (void)bPostMsg; (void)bStateOnly; (void)Msg; (void)bMenuDownRecently;
    (void)bLangToggled; (void)bPacket; (void)wFixedVk; (void)bWasSimpleDown;
    return TRUE;
}

static int Failures;
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
static void Key(WORD v, BOOL Down, BOOL Injected)
{
    ProcessKeyEvent(v, 0, Down ? 0 : KEYEVENTF_KEYUP, Injected, 0, 0);
}
static void Press(const WORD *Keys, int Count, BOOL Injected)
{
    int i;

    Posted[0] = Posted[1] = Hooked = 0;
    for (i = 0; i < Count; i++)
        Key(Keys[i], TRUE, Injected);
    for (i = Count; i-- > 0;)
        Key(Keys[i], FALSE, Injected);
}
static BOOL AllUp(void)
{
    int v;

    for (v = 0; v < 256; v++)
        if (IS_KEY_DOWN(gafAsyncKeyState, v))
            return FALSE;
    return TRUE;
}
#define PRESS(Injected, ...) do { const WORD k[] = { __VA_ARGS__ }; Press(k, sizeof(k) / sizeof(k[0]), Injected); } while (0)

int main(void)
{
    HOT_KEY TaskMan = { &LogonThread, &LogonWindow, MOD_CONTROL | MOD_SHIFT, VK_ESCAPE, 1, NULL };
    HOT_KEY Lock = { &LogonThread, &LogonWindow, MOD_WIN, 'L', 2, &TaskMan };
    HOT_KEY Cad = { &LogonThread, &LogonWindow, MOD_CONTROL | MOD_ALT, VK_DELETE, 3, &Lock };
    HOT_KEY Desktop = { &OtherThread, &OtherWindow, MOD_WIN, 'D', 4, &Cad };

    gphkFirst = &Desktop;

    PRESS(FALSE, VK_LCONTROL, VK_LMENU, VK_DELETE);
    Check(Posted[0] == 1, "Ctrl+Alt+Del reaches the logon process without a hook");
    PRESS(FALSE, VK_LWIN, 'D');
    Check(Posted[1] == 1, "Win+D reaches its window without a hook");

    HookSwallows = TRUE;
    PRESS(FALSE, VK_LCONTROL, VK_LMENU, VK_DELETE);
    Check(Posted[0] == 1, "Ctrl+Alt+Del reaches the logon process through a hook that swallows every key");
    Check(Hooked == 6, "the hook sees the six events of Ctrl+Alt+Del");
    Check(AllUp(), "no key stays down after a swallowed Ctrl+Alt+Del");
    PRESS(FALSE, VK_RCONTROL, VK_RMENU, VK_DELETE);
    Check(Posted[0] == 1, "Ctrl+Alt+Del with the right-hand keys passes the hook");
    PRESS(FALSE, VK_LWIN, 'L');
    Check(Posted[0] == 1, "Win+L reaches the logon process through the hook");

    PRESS(FALSE, VK_LCONTROL, VK_LSHIFT, VK_ESCAPE);
    Check(Posted[0] == 0, "the hook swallows Ctrl+Shift+Esc");
    PRESS(FALSE, VK_LWIN, 'D');
    Check(Posted[1] == 0, "the hook swallows Win+D");
    PRESS(TRUE, VK_LCONTROL, VK_LMENU, VK_DELETE);
    Check(Posted[0] == 0, "the hook swallows an injected Ctrl+Alt+Del");
    PRESS(FALSE, VK_LCONTROL, VK_LMENU, VK_LSHIFT, VK_DELETE);
    Check(Posted[0] == 0, "the hook swallows Ctrl+Alt+Shift+Del");

    Posted[0] = 0;
    Key(VK_LCONTROL, TRUE, TRUE);
    Key(VK_LMENU, TRUE, TRUE);
    Key(VK_DELETE, TRUE, FALSE);
    Key(VK_DELETE, FALSE, FALSE);
    Key(VK_LMENU, FALSE, TRUE);
    Key(VK_LCONTROL, FALSE, TRUE);
    Check(Posted[0] == 0, "injected modifiers do not turn a typed Del into Ctrl+Alt+Del");

    Key(VK_LCONTROL, TRUE, FALSE);
    Key(VK_LCONTROL, FALSE, FALSE);
    PRESS(FALSE, VK_LMENU, VK_DELETE);
    Check(Posted[0] == 0, "a released Ctrl no longer counts");

    Cad.pti = &OtherThread;
    Cad.pWnd = &OtherWindow;
    PRESS(FALSE, VK_LCONTROL, VK_LMENU, VK_DELETE);
    Check(Posted[0] == 0 && Posted[1] == 0, "the hook swallows the same keys registered by another process");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    source = pathlib.Path(temp) / 'secure_hotkey.c'
    binary = pathlib.Path(temp) / 'secure_hotkey'
    source.write_text(fixture)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused', '-Werror=implicit-function-declaration',
                            str(source), '-o', str(binary)], capture_output=True, text=True)
    if build.returncode:
        print(build.stderr)
        fail('the fixture builds')
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    print(run.stdout, end='')
    print('secure hot key: ' + ('PASS' if run.returncode == 0 else 'FAIL'))
    sys.exit(run.returncode != 0)
