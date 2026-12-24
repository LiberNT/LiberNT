#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     32-bit programs get the DirectX runtime and the system DLLs that 64-bit programs get
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
args = parser.parse_args()

FAMILIES = r'(?:d3dx9|d3dx10|d3dx11|d3dcompiler)_\d+|(?:x3daudio|xactengine|xapofx|xaudio)\d+_\d+|dsdmo|dsound'

built = set(re.findall(r'^\s*add_subdirectory\((' + FAMILIES + r')\)',
                       (args.root / 'dll/directx/wine/CMakeLists.txt').read_text(), re.M))
modules = (args.root / 'sdk/cmake/compat_runtime_targets.cmake').read_text()
modules = modules[modules.index('set(COMPAT_RUNTIME_MODULES'):]
packaged = re.findall(r'^\s+([\w.]+)$', modules[:modules.index('\n)') if '\n)' in modules else modules.index(')')], re.M)

failures = 0
checks = 0
for number in range(24, 44):
    checks += 1
    if 'd3dx9_%d' % number not in built:
        print('d3dx9_%d is not built' % number)
        failures += 1
for module in sorted(built):
    checks += 1
    if packaged.count(module) != 1:
        print('%s is packaged %d times for 32-bit programs' % (module, packaged.count(module)))
        failures += 1

SYSTEM = '''acgenral aclayers acppage appxdeploymentclient certmgr coremessaging cryptowinrt dbgeng feclient framedyn
graphicscapture installservice mdmregistration microsoft.internal.frameworkudk.system mi msctfp msports msvcp_win
netcfgx netid netshell ntprint pid portabledeviceapi pstorec sapi security serialui storprop tbs threadpoolwinrt ufat untfs
winbrand windows.devices.bluetooth windows.devices.enumeration windows.devices.radios windows.devices.usb
windows.gaming.input windows.gaming.ui.gamebar windows.globalization windows.graphics windows.media
windows.media.devices windows.media.mediacontrol windows.media.playback.backgroundmediaplayer
windows.media.playback.mediaplayer windows.media.speech windows.networking windows.networking.connectivity
windows.networking.hostname windows.perception.stub windows.security.authentication.onlineid
windows.security.credentials.ui.userconsentverifier windows.storage.applicationdata
windows.system.profile.systemmanufacturers windows.ui.core.textinput windows.ui.xaml windows.web wpdshext
wpnapps'''.split()
for name in SYSTEM:
    lists = [args.root / directory / name / 'CMakeLists.txt' for directory in ('dll/win32', 'dll/shellext', 'dll/appcompat')]
    lists = [path for path in lists if path.exists()]
    target = re.search(r'add_library\(\s*(\S+)', lists[0].read_text()).group(1) if lists and '.' in name else name
    checks += 1
    if packaged.count(target) != 1:
        print('%s is packaged %d times for 32-bit programs' % (name, packaged.count(target)))
        failures += 1
for runtime, variable in (('arm64ec', 'ARM64EC_RUNTIME_MODULES'), ('emu_amd64', 'EMU_AMD64_MODULES'), ('wow64', 'WOW64_I386_MODULES')):
    text = (args.root / 'sdk/cmake' / (runtime + '_targets.cmake')).read_text()
    added = re.search(r'set\(' + variable + r' \$\{COMPAT_RUNTIME_MODULES\}([^)]*)\)', text).group(1).split()
    for module in sorted(set(packaged + added)):
        checks += 1
        if (packaged + added).count(module) != 1:
            print('%s has %s %d times' % (runtime, module, (packaged + added).count(module)))
            failures += 1

for runtime in ('arm64ec', 'emu_amd64', 'wow64'):
    checks += 1
    if 'compat_runtime_check_dynamic_modules(' not in (args.root / 'sdk/cmake' / (runtime + '.cmake')).read_text():
        print('%s does not check the modules loaded at run time' % runtime)
        failures += 1
print('%d checks, %d failures' % (checks, failures))
sys.exit(failures != 0)
