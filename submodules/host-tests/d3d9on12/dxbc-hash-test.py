#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the DXBC signature against containers Microsoft's compiler signed
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse, pathlib, re, subprocess, sys, tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cxx', default='c++')
args = parser.parse_args()
component = pathlib.Path(args.root) / 'dll/directx/d3d9on12'

containers = []
for header in sorted((component / 'translationlayer/include').glob('*Shaders.h')):
    for body in re.findall(r'\[\]\s*=\s*\{([^}]*)\}', header.read_text(encoding='utf-8-sig')):
        data = bytes(int(value, 0) for value in re.findall(r'\b(?:0x[0-9a-fA-F]+|\d+)\b', re.sub(r'//.*', '', body)))
        if data[:4] == b'DXBC':
            containers.append(data)
if len(containers) < 5:
    sys.exit('too few signed containers: %d' % len(containers))

source = '''
#include <dxbchash.h>
#include <stdio.h>
#include <vector>
int main(int, char** argv)
{
    std::vector<uint8_t> data;
    FILE* file = fopen(argv[1], "rb");
    for (int c; (c = fgetc(file)) != EOF;) data.push_back(static_cast<uint8_t>(c));
    fclose(file);
    if (!DxbcHash::Sign(data.data(), data.size())) return 2;
    file = fopen(argv[1], "wb");
    fwrite(data.data(), 1, data.size(), file);
    fclose(file);
    return 0;
}
'''
with tempfile.TemporaryDirectory() as temporary:
    work = pathlib.Path(temporary)
    (work / 'test.cpp').write_text(source)
    subprocess.run([args.cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-I', str(component / 'compat'), str(work / 'test.cpp'), '-o', str(work / 'test')], check=True)
    blob = work / 'blob'
    failures = 0
    tails = set()
    for data in containers:
        blob.write_bytes(data[:4] + bytes(16) + data[20:])
        subprocess.run([str(work / 'test'), str(blob)], check=True)
        failures += blob.read_bytes() != data
        tails.add((len(data) - 20) % 64)
    blob.write_bytes(b'NOPE' + containers[0][4:])
    if subprocess.run([str(work / 'test'), str(blob)]).returncode != 2:
        sys.exit('a buffer that is not a container was signed')
if not any(tail < 56 for tail in tails) or not any(tail >= 56 for tail in tails):
    sys.exit('the containers cover one padding case only: %s' % sorted(tails))
print('%d containers, %d wrong signatures' % (len(containers), failures))
sys.exit(failures != 0)
