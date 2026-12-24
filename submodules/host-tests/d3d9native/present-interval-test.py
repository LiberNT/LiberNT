#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify that ReactX turns presentation intervals into counts of refreshes
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=pathlib.Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'dll/directx/reactx/d3d9/swapchain.cpp').read_text()
match = re.search(r'(?ms)^UINT\nD9RefreshInterval\(.*?^\}\n', source)
if match is None:
    raise SystemExit('FAIL: D9RefreshInterval was not found')

program = r'''
#include <cstdint>
#include <cstdio>
using DWORD = uint32_t;
using UINT = uint32_t;
#define _In_
constexpr DWORD D3DPRESENT_FORCEIMMEDIATE = 0x100;
constexpr UINT D3DPRESENT_INTERVAL_DEFAULT = 0, D3DPRESENT_INTERVAL_ONE = 1, D3DPRESENT_INTERVAL_TWO = 2;
constexpr UINT D3DPRESENT_INTERVAL_THREE = 4, D3DPRESENT_INTERVAL_FOUR = 8, D3DPRESENT_INTERVAL_IMMEDIATE = 0x80000000;
'''
program += match.group()
program += r'''
int main()
{
    static const struct { UINT interval; DWORD flags; UINT refreshes; } cases[] =
    {
        { D3DPRESENT_INTERVAL_DEFAULT, 0, 1 }, { D3DPRESENT_INTERVAL_ONE, 0, 1 }, { D3DPRESENT_INTERVAL_TWO, 0, 2 },
        { D3DPRESENT_INTERVAL_THREE, 0, 3 }, { D3DPRESENT_INTERVAL_FOUR, 0, 4 }, { D3DPRESENT_INTERVAL_IMMEDIATE, 0, 0 },
        { D3DPRESENT_INTERVAL_FOUR, D3DPRESENT_FORCEIMMEDIATE, 0 },
    };
    int failures = 0;
    for (const auto &test : cases)
    {
        UINT refreshes = D9RefreshInterval(test.interval, test.flags);
        if (refreshes == test.refreshes) continue;
        std::fprintf(stderr, "FAIL: interval 0x%x flags 0x%x: %u refreshes, expected %u\n", test.interval, test.flags,
                     refreshes, test.refreshes);
        ++failures;
    }
    std::printf("%zu checks, %d failures\n", sizeof(cases) / sizeof(cases[0]), failures);
    return failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'present-interval'
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Werror', '-', '-o', binary],
                   input=program, text=True, check=True)
    raise SystemExit(subprocess.run([binary], cwd=directory).returncode)
