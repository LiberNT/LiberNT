# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Compiles every entry point of the compositor's shader source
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
header = pathlib.Path(args.root) / 'base/system/dwm/gpud3dshader.h'

with tempfile.TemporaryDirectory() as temporary:
    directory = pathlib.Path(temporary)
    text = subprocess.run([args.cc, '-E', '-P', '-x', 'c', str(header)], check=True, capture_output=True, text=True).stdout
    shader = ''.join(ast.literal_eval(part) for part in re.findall(r'"(?:\\.|[^"\\])*"', text))
    source = directory / 'compositor.hlsl'
    source.write_text(shader)
    entries = re.findall(r'(?m)^(?:float4|Vertex) (\w+(PS|VS))\(', shader)
    assert len(entries) > 2 and {kind for _, kind in entries} == {'PS', 'VS'}
    failures = 0
    for name, kind in entries:
        stage = {'PS': 'frag', 'VS': 'vert'}[kind]
        result = subprocess.run([args.glslang, '-D', '-V', '-S', stage, '-e', name, '-o', str(directory / 'out.spv'), str(source)],
                                capture_output=True, text=True)
        if result.returncode:
            print(f'FAIL {name}\n{result.stdout}{result.stderr}')
            failures += 1
print(f'{len(entries)} entry points, {failures} failures')
raise SystemExit(failures != 0)
