# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An immersive color notification can destroy the recipient before its procedure runs
# COPYRIGHT:   Copyright 2026 LiberNT
# COPYRIGHT:   Copyright 2026 Earzu Chan

import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'dll/win32/uxtheme/themehooks.c').read_text()
start = source.index('case WM_SETTINGCHANGE:', source.index('ThemePreWindowProc('))
end = source.index('case WM_CREATE:', start)

fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <wchar.h>
typedef const wchar_t *LPCWSTR;
typedef intptr_t LRESULT;
#define TRUE 1
#define FALSE 0
#define WM_SETTINGCHANGE 26
#define SPI_SETDESKWALLPAPER 20
#define GA_ROOT 2
#define DWM_COLOR_SCHEME_LIGHT 0
#define DwmSettingsReadColorScheme() 0
#define UserSetLightColorScheme(light) (light)
#define lstrcmpiW wcscmp
#define GetAncestor(window, kind) (window)
#define UXTHEME_ApplyAdaptiveMica(window) ((void)0)
#define ThemeNotifyProcessColorScheme 1
static int alive, destroy, notified;
static int IsWindow(int window) { return window && alive; }
static void EnumWindows(int cb, int arg) { notified++; alive = !destroy; }

static int pre(int hWnd, unsigned wParam, LPCWSTR lParam, LRESULT *ret)
{
    switch (WM_SETTINGCHANGE)
    {
        CASE_BODY
    }
    return FALSE;
}

int main(void)
{
    LRESULT result = 7;
    alive = 1;
    assert(!pre(1, 0, L"ImmersiveColorSet", &result));
    assert(notified == 1 && alive);
    destroy = 1;
    assert(pre(1, 0, L"ImmersiveColorSet", &result));
    assert(notified == 2 && !alive && result == 0);
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = pathlib.Path(tmp) / 'notify'
    subprocess.run([args.cc, '-std=c11', '-x', 'c', '-', '-o', str(exe)],
                   input=fixture.replace('CASE_BODY', source[start:end]), text=True, check=True)
    subprocess.run([str(exe)], cwd=tmp, check=True)
