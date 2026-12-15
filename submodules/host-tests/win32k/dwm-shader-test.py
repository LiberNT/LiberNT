# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Compiles every shader entry point the compositor asks for
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

import argparse
import ast
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
parser.add_argument('--glslang', default='glslangValidator')
args = parser.parse_args()
dwm = pathlib.Path(args.root) / 'base/system/dwm'

with tempfile.TemporaryDirectory() as temporary:
    directory = pathlib.Path(temporary)
    text = subprocess.run([args.cc, '-E', '-P', '-x', 'c', str(dwm / 'gpud3dshader.h')], check=True, capture_output=True, text=True).stdout
    shader = ''.join(ast.literal_eval(part) for part in re.findall(r'"(?:\\.|[^"\\])*"', text))
    source = directory / 'compositor.hlsl'
    source.write_text(shader)
    declared = set(re.findall(r'(?m)^(?:float4|Vertex) (\w+[PV]S)\(', shader))
    requested = set(re.findall(r'"(\w+[PV]S)"', (dwm / 'gpud3d.cpp').read_text()))
    assert {name[-2:] for name in requested} == {'PS', 'VS'}
    failures = 0
    for name in sorted(requested | declared):
        if name not in declared:
            print(f'FAIL {name} is requested by gpud3d.cpp and not declared')
            failures += 1
            continue
        stage = {'PS': 'frag', 'VS': 'vert'}[name[-2:]]
        result = subprocess.run([args.glslang, '-D', '-V', '-S', stage, '-e', name, '-o', str(directory / 'out.spv'), str(source)],
                                capture_output=True, text=True)
        if result.returncode:
            print(f'FAIL {name}\n{result.stdout}{result.stderr}')
            failures += 1
print(f'{len(requested)} requested entry points, {len(declared)} declared, {failures} failures')
raise SystemExit(failures != 0)
