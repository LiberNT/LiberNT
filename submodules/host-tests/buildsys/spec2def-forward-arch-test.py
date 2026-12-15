#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     MSVC spec forwarders follow the spec2def architecture filters
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=pathlib.Path, required=True)
parser.add_argument("--cmake", default="cmake")
args = parser.parse_args()

msvc = (args.root / "sdk/cmake/msvc.cmake").read_text()
match = re.search(r"^function\(_spec2def_arch_included .*?^endfunction\(\)\n", msvc, re.M | re.S)
if not match:
    raise ValueError("Cannot locate _spec2def_arch_included")
helper = match.group(0)

loop = msvc[msvc.index("foreach(_line IN LISTS _spec_lines)"):msvc.index("set_property(GLOBAL PROPERTY _SPEC2DEF_UNRESOLVABLE_${_file}")]
assert re.search(r"_spec2def_arch_included\(\"\$\{_line\}\" _included\)\s*\n\s*if\(_included AND _line MATCHES", loop), \
    "MSVC forward collection must skip exports spec2def leaves out for the target architecture"
forward_regex = re.search(r'_line MATCHES "(\[ \\t\]\(\[A-Za-z0-9_\]\+\)[^"]*)"', loop).group(1)

kernelbase = args.root / "dll/win32/kernelbase/kernelbase.spec"

script = f"""cmake_minimum_required(VERSION 3.17)
{helper}
function(expect _arch _line _expected)
    set(SPEC2DEF_ARCH ${{_arch}})
    _spec2def_arch_included("${{_line}}" _included)
    if(NOT _included STREQUAL _expected)
        message(FATAL_ERROR "${{_arch}}: '${{_line}}' included=${{_included}}, expected ${{_expected}}")
    endif()
endfunction()

expect(i386 "@ stdcall Foo() bar.Foo" TRUE)
expect(arm64 "@ cdecl -arch=arm64ec __chkstk_arm64ec() ntdll_chpe.__chkstk_arm64ec" FALSE)
expect(x86_64 "@ cdecl -arch=arm64ec __chkstk_arm64ec() ntdll_chpe.__chkstk_arm64ec" FALSE)
expect(i386 "@ cdecl -arch=arm64ec __chkstk_arm64ec() ntdll_chpe.__chkstk_arm64ec" FALSE)
expect(arm "@ cdecl -arch=arm64ec __chkstk_arm64ec() ntdll_chpe.__chkstk_arm64ec" FALSE)
expect(x86_64 "@ stdcall -arch=x86_64,arm64 __chkstk() ntdll.__chkstk" TRUE)
expect(arm64 "@ stdcall -arch=x86_64,arm64 __chkstk() ntdll.__chkstk" TRUE)
expect(i386 "@ stdcall -arch=x86_64,arm64 __chkstk() ntdll.__chkstk" FALSE)
expect(arm64 "@ stdcall -arch=win64 Foo() bar.Foo" TRUE)
expect(x86_64 "@ stdcall -arch=win64 Foo() bar.Foo" TRUE)
expect(arm "@ stdcall -arch=win64 Foo() bar.Foo" FALSE)
expect(i386 "@ stdcall -arch=win32 Foo() bar.Foo" TRUE)
expect(arm "@ stdcall -arch=win32 Foo() bar.Foo" TRUE)
expect(arm64 "@ stdcall -arch=win32 Foo() bar.Foo" FALSE)
expect(i386 "@ stdcall -arch=!i386 Foo() bar.Foo" FALSE)
expect(arm64 "@ stdcall -arch=!i386 Foo() bar.Foo" TRUE)
expect(i386 "@ stdcall -i386 Foo() bar.Foo" TRUE)
expect(x86_64 "@ stdcall -i386 Foo() bar.Foo" FALSE)
expect(arm64 "@ stdcall -arch=arm64 -version=0x602+ Foo() bar.Foo" TRUE)

file(STRINGS "{kernelbase.as_posix()}" _spec_lines REGEX "^[ \\t]*[@0-9]")
foreach(_arch i386 x86_64 arm arm64)
    set(SPEC2DEF_ARCH ${{_arch}})
    set(_targets)
    foreach(_line IN LISTS _spec_lines)
        string(REGEX REPLACE "[ \\t]#.*$" "" _line "${{_line}}")
        _spec2def_arch_included("${{_line}}" _included)
        if(_included AND _line MATCHES "{forward_regex}")
            list(APPEND _targets "${{CMAKE_MATCH_1}}")
        endif()
    endforeach()
    if("ntdll_chpe" IN_LIST _targets)
        message(FATAL_ERROR "${{_arch}}: kernelbase links the ARM64EC bridge import library")
    endif()
    if(NOT "ntdll" IN_LIST _targets)
        message(FATAL_ERROR "${{_arch}}: kernelbase lost its ntdll forwarders")
    endif()
endforeach()
"""

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / "test.cmake"
    path.write_text(script)
    subprocess.run([args.cmake, "-P", str(path)], check=True)

print("buildsys: MSVC spec forwarders follow the spec2def architecture filters")
