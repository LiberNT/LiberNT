#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The taskbar saves the session state at end-session even before the desktop window exists
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cxx', required=True)
args = parser.parse_args()
traywnd = (pathlib.Path(args.root) / 'base/shell/explorer/traywnd.cpp').read_text()

savestate = re.search(r'(?ms)^    void SaveState\(\)\n    \{\n.*?^    \}\n', traywnd)
if savestate is None:
    print('FAIL CTrayWindow::SaveState found')
    print('tray endsession: FAIL')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
typedef struct HWND__ *HWND;
typedef unsigned int UINT;
typedef unsigned long long WPARAM;
typedef long long LPARAM;
typedef long long LRESULT;
typedef int BOOL;
#define WM_USER 0x400
#define WM_PROGMAN_SAVESTATE (WM_USER + 77)
enum { REST_NOSAVESET = 1, REST_CLEARRECENTDOCSONEXIT = 2 };
static HWND LiveWindow = (HWND)0x5018a;
static int AssertFailures, Sent, Cleared, Restrictions;
static BOOL IsWindow(HWND hWnd) { return hWnd != NULL && hWnd == LiveWindow; }
static LRESULT SendMessageW(HWND hWnd, UINT Msg, WPARAM, LPARAM)
{
    if (IsWindow(hWnd) && Msg == WM_PROGMAN_SAVESTATE)
        Sent++;
    return 0;
}
static int SHRestricted(int Restriction) { return (Restrictions & Restriction) != 0; }
struct CWindow
{
    /* ATL's static CWindow::SendMessage: ATLASSERT(::IsWindow(hWnd)) first. */
    static LRESULT SendMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
    {
        if (!::IsWindow(hWnd))
        {
            printf("FAIL assertion ::IsWindow(hWnd)\n");
            AssertFailures++;
        }
        return ::SendMessageW(hWnd, Msg, wParam, lParam);
    }
};
struct CTrayWindow : CWindow
{
    HWND m_DesktopWnd;
    void ClearRecentAndMru() { Cleared++; }
''' + savestate.group(0) + r'''
};
static int Failures;
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
int main()
{
    CTrayWindow Tray;

    /* End-session reaches the taskbar while it is still being created: the desktop does not exist yet. */
    Tray.m_DesktopWnd = NULL;
    Tray.SaveState();
    Check(AssertFailures == 0, "end-session before the desktop window exists raises no assertion");
    Check(Sent == 0, "nothing is sent without a desktop window");

    AssertFailures = Sent = 0;
    Tray.m_DesktopWnd = LiveWindow;
    Tray.SaveState();
    Check(AssertFailures == 0 && Sent == 1, "the desktop window is asked to save its state once");

    AssertFailures = Sent = 0;
    Restrictions = REST_NOSAVESET;
    Tray.SaveState();
    Check(Sent == 0, "REST_NOSAVESET saves nothing");

    AssertFailures = Sent = 0;
    Restrictions = REST_CLEARRECENTDOCSONEXIT;
    Tray.m_DesktopWnd = NULL;
    Tray.SaveState();
    Check(AssertFailures == 0 && Cleared == 1, "recent documents are cleared without a desktop window");
    return Failures != 0 || AssertFailures != 0;
}
'''

failures = 0
with tempfile.TemporaryDirectory() as temp:
    source = pathlib.Path(temp) / 'tray_endsession.cpp'
    binary = pathlib.Path(temp) / 'tray_endsession'
    source.write_text(fixture)
    build = subprocess.run([args.cxx, '-std=c++11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(source)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    if run.returncode != 0:
        failures += 1

print('tray endsession: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
